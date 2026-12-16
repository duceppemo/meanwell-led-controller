#include "WebUi.h"
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <Update.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include "Config.h"
#include "Schedule.h"
#include "Channels.h"
#include "Engine.h"
#include "TimeKeeper.h"
#include "WifiManager.h"
#include "Sensors.h"
#include "Knob.h"

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

static AsyncWebServer server(80);

// deferred actions (set from the async task, executed in webLoop)
enum : uint32_t {
  ACT_APPLY_CONFIG = 1 << 0, ACT_SAVE_CONFIG = 1 << 1, ACT_SAVE_PROFILES = 1 << 2,
  ACT_WIFI_CONNECT = 1 << 3, ACT_WIFI_AP = 1 << 4, ACT_REBOOT = 1 << 5,
  ACT_FACTORY = 1 << 6, ACT_TIME_APPLY = 1 << 7, ACT_REMOUNT_FS = 1 << 8,
  ACT_WIFI_AP_CLOSE = 1 << 9,
};
static uint32_t s_actions = 0;            // atomic access only: set by the web / BLE tasks
static uint32_t s_actionAt = 0;
static char s_newSsid[33], s_newPass[65];
static uint32_t s_updateLastAt = 0;        // last chunk of the running upload, to clean up an abandoned one
static bool s_updateFs = false;            // the running upload writes the filesystem
static char s_bootHost[33];                // hostname at boot: mDNS keeps announcing it until a restart
static bool s_otaChecked = false;          // the running image has been confirmed (or needed no confirming)

// Per-upload state, kept in the request (the server frees _tempObject with free()), so a
// second or forbidden upload cannot disturb the one that owns Update.
struct UploadState { bool owner; bool ok; char err[64]; };

// A new OTA image boots "pending verify": the bootloader goes back to the previous image if
// it restarts before the new one is confirmed. Confirmed once the web server has answered
// a request that needed it (reboot, factory, next upload) or after 60 s with a network up.
extern "C" bool verifyRollbackLater() { return true; }
static void otaConfirm() {
  if (s_otaChecked) return;
  s_otaChecked = true;
  esp_ota_img_states_t st;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    log_i("new firmware confirmed");
  }
}
static void otaCheckLoop() {
  if (s_otaChecked) return;
  uint32_t t = millis();
  if (t > 60000 && (wifiConnected() || wifiIsAP())) { otaConfirm(); return; }
  if (t > 180000) {   // no network of any kind for 3 min: this image is broken
    esp_ota_img_states_t st;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY) {
      log_e("new firmware never brought up a network: rolling back");
      esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    s_otaChecked = true;
  }
}

static void queue(uint32_t a) { __atomic_fetch_or(&s_actions, a, __ATOMIC_SEQ_CST); s_actionAt = millis(); }

void webQueueWifiConnect(const char* ssid, const char* pass) {
  StateGuard g;
  strlcpy(s_newSsid, ssid, sizeof(s_newSsid));
  strlcpy(s_newPass, pass, sizeof(s_newPass));
  queue(ACT_WIFI_CONNECT);
}

// Requests must name this device in the Host header (its IP, hostname or hostname.local).
// A web page that rebinds its own domain to the controller's IP sends its domain instead.
// The current hostname and the one from boot both count: after a rename, mDNS keeps
// announcing the old name until the next restart, and the page is still open under it.
static String hostOf(AsyncWebServerRequest* r) {
  String host = r->host();
  int colon = host.indexOf(':'); if (colon > 0) host = host.substring(0, colon);
  host.toLowerCase();
  return host;
}
static bool isOwnName(const String& host) {
  for (const char* n : { (const char*)cfg.hostname, (const char*)s_bootHost }) {
    if (!n[0]) continue;
    String hn = n; hn.toLowerCase();
    if (host == hn || host == hn + ".local") return true;
  }
  return false;
}
static bool hostAllowed(AsyncWebServerRequest* r) {
  String host = hostOf(r);
  if (host.length() == 0) return true;
  bool ip = true;
  for (size_t i = 0; i < host.length(); i++) if (!isdigit((unsigned char)host[i]) && host[i] != '.') { ip = false; break; }
  if (ip) return true;
  return isOwnName(host);
}

// State-changing requests need a JSON body or an X-Requested-With header. A form or link
// on another site can send neither without the browser asking (CORS preflight) first,
// and this server answers no preflight.
static bool callerAllowed(AsyncWebServerRequest* r) {
  if (r->method() == HTTP_GET || r->method() == HTTP_HEAD) return true;
  if (r->hasHeader("X-Requested-With")) return true;
  return r->contentType().startsWith("application/json");
}

static void sendJson(AsyncWebServerRequest* req, JsonDocument& doc, int code = 200) {
  AsyncResponseStream* res = req->beginResponseStream("application/json");
  res->setCode(code);
  serializeJson(doc, *res);
  req->send(res);
}
static void sendOk(AsyncWebServerRequest* req) { req->send(200, "application/json", "{\"ok\":true}"); }
static void sendErr(AsyncWebServerRequest* req, int code, const char* msg) {
  JsonDocument d; d["ok"] = false; d["error"] = msg; sendJson(req, d, code);
}

static void statusJson(JsonObject o) {
  o["fw"] = FW_VERSION;
  o["name"] = cfg.devName;
  o["uptimeS"] = millis() / 1000;
  o["heap"] = ESP.getFreeHeap();
  JsonObject t = o["time"].to<JsonObject>();
  t["now"] = timeString(); t["epoch"] = (uint32_t)timeNow(); t["synced"] = timeSynced();
  t["approx"] = timeApprox(); t["known"] = timeKnown(); t["minute"] = timeMinuteOfDay(); t["tz"] = cfg.tz;
  wifiStatusJson(o["wifi"].to<JsonObject>());
  JsonObject s = o["sensors"].to<JsonObject>();
  float tc = sensorTemperature(), h = sensorHumidity();
  if (!isnan(tc)) s["temp"] = tc; else s["temp"] = nullptr;
  if (!isnan(h)) s["hum"] = h; else s["hum"] = nullptr;
  s["local"] = sensorLocalPresent();
  if (const char* src = sensorSource()) s["source"] = src; else s["source"] = nullptr;
  engineStatusJson(o["engine"].to<JsonObject>());
  o["master"] = cfg.master;
  o["knob"] = knobPresent();
  knobDiagJson(o["knobDiag"].to<JsonObject>());
  o["storageError"] = storageFailed();   // a settings / schedule save to NVS has failed since boot
}

// A request that reached the board through its setup network under a name that is not
// the board's own: a phone's connectivity check or a page typed in by hand. Requests
// from the home network are never redirected, even while the setup network lingers.
static bool isCaptiveHost(AsyncWebServerRequest* req) {
  if (!wifiIsAP()) return false;
  if (req->client() && req->client()->localIP() != WiFi.softAPIP()) return false;
  String host = hostOf(req);
  if (host.length() == 0 || host == WiFi.softAPIP().toString()) return false;
  return !isOwnName(host);
}

// ---------- OTA ----------
static void uploadFail(UploadState* u, const char* msg) { if (u && !u->err[0]) strlcpy(u->err, msg, sizeof(u->err)); }

static void onUpdateBody(AsyncWebServerRequest* req, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
  if (index == 0) {
    if (!req->_tempObject) req->_tempObject = calloc(1, sizeof(UploadState));
    UploadState* u = (UploadState*)req->_tempObject;
    if (!u) return;
    // checked here: the body arrives before the middleware and the handler run
    if (!(hostAllowed(req) && req->hasHeader("X-Requested-With"))) return uploadFail(u, "forbidden");
    bool fs = (req->hasParam("type") && req->getParam("type")->value() == "fs") || filename.indexOf("littlefs") >= 0;
    // a live upload sends chunks continuously: one silent for 5 s was abandoned
    if (Update.isRunning() && millis() - s_updateLastAt > 5000) {
      log_w("OTA: dropping an abandoned upload");
      Update.abort();
      if (s_updateFs && !fs) queue(ACT_REMOUNT_FS);
    }
    if (Update.isRunning()) return uploadFail(u, "another upload is in progress");
    if (fs && len && data[0] == 0xE9) return uploadFail(u, "this is a firmware image, not a web UI image");
    log_i("OTA start: %s (%s)", filename.c_str(), fs ? "filesystem" : "firmware");
    otaConfirm();   // the running image works well enough to take this upload
    if (fs) LittleFS.end();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, fs ? U_SPIFFS : U_FLASH)) {
      uploadFail(u, Update.errorString()); if (fs) queue(ACT_REMOUNT_FS); return;
    }
    u->owner = true; s_updateFs = fs;
  }
  UploadState* u = (UploadState*)req->_tempObject;
  if (!u || !u->owner || u->err[0]) return;
  s_updateLastAt = millis();
  if (len && Update.write(data, len) != len) {
    uploadFail(u, Update.errorString()); Update.abort(); queue(ACT_REMOUNT_FS); return;
  }
  if (final) {
    if (Update.end(true)) { u->ok = true; log_i("OTA done (%u bytes)", (unsigned)(index + len)); }
    else { uploadFail(u, Update.errorString()); queue(ACT_REMOUNT_FS); }
  }
}

void webBegin() {
  strlcpy(s_bootHost, cfg.hostname, sizeof(s_bootHost));

  // Runs before every handler: reject foreign hosts and cross-site writes, and hold the
  // state lock so handlers never change cfg / profiles while loop() reads them.
  server.addMiddleware([](AsyncWebServerRequest* r, ArMiddlewareNext next) {
    if (r->url().startsWith("/api/")) {
      if (!hostAllowed(r)) { r->send(403, "application/json", "{\"ok\":false,\"error\":\"unknown host\"}"); return; }
      if (!callerAllowed(r)) { r->send(403, "application/json", "{\"ok\":false,\"error\":\"missing X-Requested-With header\"}"); return; }
    } else if (isCaptiveHost(r)) {
      // the page would load under a foreign name and every API call would get 403
      r->redirect("http://" + WiFi.softAPIP().toString() + "/"); return;
    }
    StateGuard g;
    next();
  });

  // ---- status / live data
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument d; statusJson(d.to<JsonObject>()); sendJson(r, d);
  });

  // ---- config
  server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument d; configToJson(d.to<JsonObject>(), false);
    d["maxChannels"] = MAX_CHANNELS; d["maxProfiles"] = MAX_PROFILES; d["maxPoints"] = MAX_POINTS;
    sendJson(r, d);
  });
  auto* hCfg = new AsyncCallbackJsonWebHandler("/api/config", [](AsyncWebServerRequest* r, JsonVariant& json) {
    if (!json.is<JsonObject>()) return sendErr(r, 400, "object expected");
    configFromJson(json.as<JsonObjectConst>());
    queue(ACT_APPLY_CONFIG | ACT_SAVE_CONFIG | ACT_TIME_APPLY);
    sendOk(r);
  });
  hCfg->setMethod(HTTP_POST | HTTP_PUT);
  hCfg->setMaxContentLength(16384);
  server.addHandler(hCfg);

  // ---- profiles / schedules
  server.on("/api/profiles", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument d; profilesToJson(d.to<JsonObject>()); sendJson(r, d);
  });
  // registered before /api/profiles: that handler also matches every path below it
  auto* hActive = new AsyncCallbackJsonWebHandler("/api/profiles/active", [](AsyncWebServerRequest* r, JsonVariant& json) {
    int idx = json["index"] | -1;
    if (idx < 0 || idx >= profiles.count) return sendErr(r, 400, "bad index");
    profiles.active = idx;
    queue(ACT_SAVE_PROFILES);
    sendOk(r);
  });
  hActive->setMethod(HTTP_POST);
  server.addHandler(hActive);

  auto* hProf = new AsyncCallbackJsonWebHandler("/api/profiles", [](AsyncWebServerRequest* r, JsonVariant& json) {
    if (!json.is<JsonObject>()) return sendErr(r, 400, "object expected");
    profilesFromJson(json.as<JsonObjectConst>());
    if (profiles.count == 0) profilesDefaults();
    queue(ACT_SAVE_PROFILES);
    sendOk(r);
  });
  hProf->setMethod(HTTP_POST | HTTP_PUT);
  hProf->setMaxContentLength(49152);
  server.addHandler(hProf);

  // ---- control
  auto* hMode = new AsyncCallbackJsonWebHandler("/api/mode", [](AsyncWebServerRequest* r, JsonVariant& json) {
    const char* m = json["mode"] | "auto";
    uint32_t timeout = json["timeoutS"] | 0;
    if (!strcmp(m, "auto")) engineSetMode(MODE_AUTO);
    else if (!strcmp(m, "off")) engineSetMode(MODE_OFF, timeout);
    else if (!strcmp(m, "manual")) {
      JsonArrayConst lv = json["levels"];
      if (!lv.isNull()) {
        float levels[MAX_CHANNELS]; uint8_t n = 0;
        for (JsonVariantConst v : lv) { if (n >= MAX_CHANNELS) break; levels[n++] = v.as<float>(); }
        engineSetManual(levels, n);
      }
      engineSetMode(MODE_MANUAL, timeout);
    } else return sendErr(r, 400, "mode must be auto|manual|off");
    sendOk(r);
  });
  hMode->setMethod(HTTP_POST);
  server.addHandler(hMode);

  auto* hMaster = new AsyncCallbackJsonWebHandler("/api/master", [](AsyncWebServerRequest* r, JsonVariant& json) {
    cfg.master = constrain((float)(json["master"] | cfg.master), 0.0f, 100.0f);
    queue(ACT_SAVE_CONFIG);
    sendOk(r);
  });
  hMaster->setMethod(HTTP_POST);
  server.addHandler(hMaster);

  auto* hPreview = new AsyncCallbackJsonWebHandler("/api/preview", [](AsyncWebServerRequest* r, JsonVariant& json) {
    bool stop = json["stop"] | false;
    if (stop) engineSetMode(MODE_AUTO); else engineStartPreview(json["seconds"] | 60);
    sendOk(r);
  });
  hPreview->setMethod(HTTP_POST);
  server.addHandler(hPreview);

  auto* hStorm = new AsyncCallbackJsonWebHandler("/api/storm", [](AsyncWebServerRequest* r, JsonVariant& json) {
    bool stop = json["stop"] | false;
    if (stop) engineStopStorm(); else engineTriggerStorm(json["seconds"] | 60);
    sendOk(r);
  });
  hStorm->setMethod(HTTP_POST);
  server.addHandler(hStorm);

  auto* hAccl = new AsyncCallbackJsonWebHandler("/api/acclimation/start", [](AsyncWebServerRequest* r, JsonVariant& json) {
    cfg.acclEnabled = true;
    cfg.acclStartEpoch = (uint32_t)timeNow();
    if (json["start"].is<float>()) cfg.acclStart = constrain(json["start"].as<float>(), 0.0f, 100.0f);
    if (json["days"].is<int>()) cfg.acclDays = constrain(json["days"].as<int>(), 1, 365);
    queue(ACT_SAVE_CONFIG);
    sendOk(r);
  });
  hAccl->setMethod(HTTP_POST);
  server.addHandler(hAccl);

  // ---- sensors posted by an external system (Home Assistant etc.)
  auto* hSens = new AsyncCallbackJsonWebHandler("/api/sensors", [](AsyncWebServerRequest* r, JsonVariant& json) {
    float t = json["temp"] | NAN, h = json["hum"] | NAN;
    sensorsSetExternal(t, h);
    sendOk(r);
  });
  hSens->setMethod(HTTP_POST);
  server.addHandler(hSens);

  // ---- time
  auto* hTime = new AsyncCallbackJsonWebHandler("/api/time", [](AsyncWebServerRequest* r, JsonVariant& json) {
    uint32_t epoch = json["epoch"] | 0;
    if (epoch < 1600000000UL) return sendErr(r, 400, "bad epoch");
    timeSetManual((time_t)epoch);
    sendOk(r);
  });
  hTime->setMethod(HTTP_POST);
  server.addHandler(hTime);

  // ---- wifi
  server.on("/api/wifi/scan", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument d; wifiScanJson(d["networks"].to<JsonArray>()); sendJson(r, d);
  });
  auto* hWifi = new AsyncCallbackJsonWebHandler("/api/wifi", [](AsyncWebServerRequest* r, JsonVariant& json) {
    const char* ssid = json["ssid"] | "";
    if (!ssid[0]) return sendErr(r, 400, "ssid required");
    strlcpy(s_newSsid, ssid, sizeof(s_newSsid));
    strlcpy(s_newPass, json["pass"] | "", sizeof(s_newPass));
    queue(ACT_WIFI_CONNECT);
    // the attempt number this save will get: the page waits for it in /api/status
    JsonDocument d; d["ok"] = true; d["attempt"] = wifiAttempt() + 1; sendJson(r, d);
  });
  hWifi->setMethod(HTTP_POST);
  server.addHandler(hWifi);
  server.on("/api/wifi/apclose", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!wifiConnected()) return sendErr(r, 409, "not connected to a network yet");
    queue(ACT_WIFI_AP_CLOSE); sendOk(r);
  });
  server.on("/api/wifi/ap", HTTP_POST, [](AsyncWebServerRequest* r) { queue(ACT_WIFI_AP); sendOk(r); });

  // ---- backup / restore
  server.on("/api/backup", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument d;
    d["fw"] = FW_VERSION;
    // Wi-Fi passwords only go to clients on the home network, never to someone who joined
    // the fallback access point (which may be open)
    bool viaAp = wifiIsAP() && r->client() && r->client()->localIP() == WiFi.softAPIP();
    configToJson(d["config"].to<JsonObject>(), !viaAp);
    profilesToJson(d["profiles"].to<JsonObject>());
    AsyncResponseStream* res = r->beginResponseStream("application/json");
    res->addHeader("Content-Disposition", "attachment; filename=\"ledctrl-backup.json\"");
    serializeJsonPretty(d, *res);
    r->send(res);
  });
  auto* hRestore = new AsyncCallbackJsonWebHandler("/api/restore", [](AsyncWebServerRequest* r, JsonVariant& json) {
    if (json["config"].is<JsonObjectConst>()) {
      char oldSsid[sizeof(cfg.ssid)], oldPass[sizeof(cfg.pass)];
      strlcpy(oldSsid, cfg.ssid, sizeof(oldSsid)); strlcpy(oldPass, cfg.pass, sizeof(oldPass));
      configFromJson(json["config"].as<JsonObjectConst>());
      queue(ACT_APPLY_CONFIG | ACT_SAVE_CONFIG | ACT_TIME_APPLY);
      // other Wi-Fi details: join that network now, as a save on the Wi-Fi page does,
      // so the status matches the saved network (it falls back to the setup network if it fails)
      if (cfg.ssid[0] && (strcmp(oldSsid, cfg.ssid) || strcmp(oldPass, cfg.pass))) {
        strlcpy(s_newSsid, cfg.ssid, sizeof(s_newSsid)); strlcpy(s_newPass, cfg.pass, sizeof(s_newPass));
        queue(ACT_WIFI_CONNECT);
      }
    }
    if (json["profiles"].is<JsonObjectConst>()) { profilesFromJson(json["profiles"].as<JsonObjectConst>()); queue(ACT_SAVE_PROFILES); }
    sendOk(r);
  });
  hRestore->setMethod(HTTP_POST);
  hRestore->setMaxContentLength(65536);
  server.addHandler(hRestore);

  // ---- system
  server.on("/api/reboot", HTTP_POST, [](AsyncWebServerRequest* r) { queue(ACT_REBOOT); sendOk(r); });
  server.on("/api/factory", HTTP_POST, [](AsyncWebServerRequest* r) { queue(ACT_FACTORY); sendOk(r); });
  server.on("/api/update", HTTP_POST, [](AsyncWebServerRequest* r) {
    UploadState* u = (UploadState*)r->_tempObject;
    if (u && u->ok) { queue(ACT_REBOOT); sendOk(r); }
    else if (u && !strcmp(u->err, "another upload is in progress")) sendErr(r, 409, u->err);
    else sendErr(r, 500, u && u->err[0] ? u->err : u ? "upload failed" : "no file received");
  }, onUpdateBody);

  // ---- captive portal probes
  static const char* probes[] = { "/generate_204", "/gen_204", "/hotspot-detect.html", "/connecttest.txt", "/ncsi.txt",
                                  "/fwlink", "/redirect", "/success.txt", "/canonical.html", "/library/test/success.html" };
  for (const char* p : probes) {
    server.on(p, HTTP_GET, [](AsyncWebServerRequest* r) {
      if (wifiIsAP()) r->redirect("http://" + WiFi.softAPIP().toString() + "/");
      else r->send(204);
    });
  }

  // ---- static UI
  // no-cache: the browser revalidates, so a new web UI shows up at once after an update
  server.serveStatic("/", LittleFS, "/www/").setDefaultFile("index.html").setCacheControl("no-cache");

  server.onNotFound([](AsyncWebServerRequest* r) {
    if (r->url().startsWith("/api/")) {
      // the JSON handlers only match this exact Content-Type: say so instead of "not found"
      String ct = r->contentType();
      if ((r->method() == HTTP_POST || r->method() == HTTP_PUT) && ct.length() && !ct.equalsIgnoreCase("application/json")) {
        sendErr(r, 415, "Content-Type must be exactly application/json (no charset)"); return;
      }
      sendErr(r, 404, "not found"); return;
    }
    if (isCaptiveHost(r)) { r->redirect("http://" + WiFi.softAPIP().toString() + "/"); return; }
    if (!LittleFS.exists("/www/index.html")) {
      // minimal page with an upload form, so a lost or half-written UI can be put back from a browser
      r->send(200, "text/html",
        "<!doctype html><meta name=viewport content='width=device-width'><h2>LED controller</h2>"
        "<p>Web UI not installed. Upload <code>littlefs.bin</code> here, or run <code>pio run -t uploadfs</code>. "
        "The REST API under /api/ still works.</p>"
        "<input type=file id=f accept=.bin> <button onclick=u()>Upload web UI</button><p id=m></p>"
        "<script>function u(){var f=document.getElementById('f').files[0];if(!f)return;var d=new FormData();"
        "d.append('update',f,f.name);var x=new XMLHttpRequest();x.open('POST','/api/update?type=fs');"
        "x.setRequestHeader('X-Requested-With','ledctrl');x.onload=function(){document.getElementById('m').textContent="
        "x.status==200?'Done, rebooting. Reload in 20 s.':'Failed: '+x.responseText};x.send(d)}</script>");
      return;
    }
    r->send(404, "text/plain", "Not found");
  });

  // No CORS headers on purpose: the API has no authentication, so a page on another
  // origin must not be able to drive the lights from the user's browser.
  server.begin();
  log_i("HTTP server started");
}

void webRequestFactoryReset() { queue(ACT_FACTORY); }

void webLoop() {
  otaCheckLoop();
  // an upload the client abandoned never gets its final chunk: free Update and remount the UI
  if (Update.isRunning() && millis() - s_updateLastAt > 30000) {
    log_w("OTA upload abandoned");
    Update.abort();
    if (s_updateFs && !LittleFS.begin(false)) log_e("LittleFS remount failed");
  }
  if (!__atomic_load_n(&s_actions, __ATOMIC_SEQ_CST)) return;
  if (millis() - s_actionAt < 150) return;   // let the HTTP response go out first
  uint32_t a = __atomic_exchange_n(&s_actions, 0, __ATOMIC_SEQ_CST);
  StateGuard guard;

  // a restart asked for through the web server (or the button) proves the image works:
  // confirm it first, or the bootloader would go back to the previous firmware
  if (a & (ACT_FACTORY | ACT_REBOOT)) otaConfirm();
  if (a & ACT_FACTORY) {
    log_w("factory reset");
    configErase();                 // settings, Wi-Fi credentials and schedules (NVS)
    Preferences p; p.begin("time", false); p.clear(); p.end();
    WiFi.disconnect(true, true);
    delay(200); ESP.restart();
  }
  if (a & ACT_REMOUNT_FS)    { if (!LittleFS.begin(false)) log_e("LittleFS remount failed"); }
  if (a & ACT_SAVE_CONFIG)   configSave();
  if (a & ACT_SAVE_PROFILES) profilesSave();
  if (a & ACT_APPLY_CONFIG)  { channelsReconfigure(); engineConfigChanged(); }
  if (a & ACT_TIME_APPLY)    timeApplyConfig();
  if (a & ACT_WIFI_CONNECT)  wifiConnect(s_newSsid, s_newPass);
  if (a & ACT_WIFI_AP)       wifiStartAP();
  if (a & ACT_WIFI_AP_CLOSE) wifiCloseAP();
  if (a & ACT_REBOOT)        { log_w("reboot"); delay(200); ESP.restart(); }
}
