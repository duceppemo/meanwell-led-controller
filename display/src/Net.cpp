#include "Net.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>

// Shared between the worker task (HTTP) and loop() (UI, Wi-Fi, portal, OTA): s_ctrl,
// s_count, s_selIp, s_pend and s_saveDue, always under s_lock. No HTTP and no NVS write
// happens while the lock is held.
static SemaphoreHandle_t s_lock = nullptr;
struct Guard { Guard() { xSemaphoreTake(s_lock, portMAX_DELAY); } ~Guard() { xSemaphoreGive(s_lock); } };

static Controller s_ctrl[MAX_CTRL];
static int s_count = 0;
static IPAddress s_selIp;                     // selection is kept by IP across re-sorts
static bool s_saveDue = false;                // known list / selection changed: worker writes NVS
static uint32_t s_version = 1;                // atomic access only
static volatile NetState s_state = NetState::Connecting;
static volatile bool s_mdnsReady = false, s_rescan = true, s_otaActive = false;
static String s_ssid, s_pass, s_name, s_host, s_portalPass;
static String s_otaPass;   // optional password for updates over Wi-Fi (empty = none)
static bool s_otaStarted = false;
static uint32_t s_rebootAt = 0, s_portalAt = 0, s_connectingSince = 0;
static void (*s_otaStart)() = nullptr;
static void (*s_otaProgress)(unsigned, unsigned) = nullptr;
static void (*s_otaError)() = nullptr;

// pending commands, one slot per endpoint, each with its own target controller
static struct {
  bool mode; char modeBody[240]; IPAddress modeTarget;
  bool master; float masterPct; IPAddress masterTarget;
} s_pend;

static WebServer* s_web = nullptr;
static DNSServer* s_dns = nullptr;
static String s_scanOptions;

static void bump() { __atomic_fetch_add(&s_version, 1, __ATOMIC_RELAXED); }

void ctrlLabel(const Controller& c, char* out, size_t n) {
  if (c.st.valid && c.st.name[0] && strcmp(c.st.name, "LED Controller") != 0) strlcpy(out, c.st.name, n);
  else if (c.st.hostname[0]) strlcpy(out, c.st.hostname, n);
  else strlcpy(out, c.ip.toString().c_str(), n);
}

// ---------------------------------------------------------------- list helpers (lock held)
static int findIp(IPAddress ip) {
  for (int i = 0; i < s_count; i++) if (s_ctrl[i].ip == ip) return i;
  return -1;
}

static void removeAt(int i) {
  for (int j = i; j + 1 < s_count; j++) s_ctrl[j] = s_ctrl[j + 1];
  s_count--;
  s_ctrl[s_count] = Controller();
  if (findIp(s_selIp) < 0) s_selIp = s_count ? s_ctrl[0].ip : IPAddress();
  s_saveDue = true;
}

static void sortList() {   // by label, so the order on screen is stable; selection follows the IP
  char a[40], b[40];
  for (int i = 1; i < s_count; i++) {
    Controller k = s_ctrl[i]; int j = i - 1;
    ctrlLabel(k, b, sizeof(b));
    while (j >= 0) {
      ctrlLabel(s_ctrl[j], a, sizeof(a));
      if (strcasecmp(a, b) <= 0) break;
      s_ctrl[j + 1] = s_ctrl[j]; j--;
    }
    s_ctrl[j + 1] = k;
  }
}

// write the known list and the selection when they changed, outside the lock
static void flushSave() {
  String known, sel;
  {
    Guard g;
    if (!s_saveDue) return;
    s_saveDue = false;
    for (int i = 0; i < s_count; i++) {   // ip=hostname, so an IP change while off is followed
      if (i) known += ',';
      known += s_ctrl[i].ip.toString();
      if (s_ctrl[i].st.hostname[0]) { known += '='; known += s_ctrl[i].st.hostname; }
    }
    sel = s_selIp.toString();
  }
  Preferences p; p.begin("panel", false);
  p.putString("known", known);
  p.putString("sel", sel);
  p.end();
}

// ---------------------------------------------------------------- HTTP
static int httpGet(IPAddress ip, const char* path, String& out) {   // HTTP code, or < 0
  WiFiClient client; HTTPClient h;
  h.setConnectTimeout(1500); h.setTimeout(2500);
  if (!h.begin(client, "http://" + ip.toString() + path)) return -1;
  int code = h.GET();
  if (code == 200 && h.getSize() > 16384) code = -2;   // far bigger than a controller's status
  if (code == 200) out = h.getString();
  h.end();
  return code;
}

static bool httpPost(IPAddress ip, const char* path, const char* body) {
  WiFiClient client; HTTPClient h;
  h.setConnectTimeout(1500); h.setTimeout(2500);
  if (!h.begin(client, "http://" + ip.toString() + path)) return false;
  h.addHeader("Content-Type", "application/json");
  h.addHeader("X-Requested-With", "ledpanel");
  int code = h.POST((uint8_t*)body, strlen(body));
  h.end();
  if (code != 200) Serial.printf("POST %s%s -> %d\n", ip.toString().c_str(), path, code);
  return code == 200;
}

// The controller's knob "Back to Auto after" setting, which the panel's Manual follows too,
// so a level set on the panel returns to the schedule just like one set with the knob, and
// its display units (12 / 24 h clock, °C / °F).
static void readConfig(IPAddress ip) {
  String body;
  int code = httpGet(ip, "/api/config", body);
  JsonDocument filter; filter["knob"]["timeoutMin"] = true; filter["units"] = true;
  JsonDocument d;
  bool ok = code == 200 && !deserializeJson(d, body, DeserializationOption::Filter(filter));
  Guard g;
  int i = findIp(ip);
  if (i < 0) return;
  s_ctrl[i].cfgAtMs = millis() | 1;   // retried in 60 s even when it failed
  if (!ok) return;
  s_ctrl[i].autoReturnMin = constrain((int)(d["knob"]["timeoutMin"] | 0), 0, 1440);
  s_ctrl[i].clock12 = !strcmp(d["units"]["clock"] | "24h", "12h");
  s_ctrl[i].tempF = !strcmp(d["units"]["temp"] | "C", "F");
}

static bool parseStatus(const String& body, CtrlStatus& st) {
  JsonDocument filter;
  filter["name"] = true; filter["master"] = true;
  filter["time"]["now"] = true; filter["sensors"]["temp"] = true; filter["sensors"]["hum"] = true; filter["wifi"]["hostname"] = true;
  JsonObject e = filter["engine"].to<JsonObject>();
  e["mode"] = true; e["manualSource"] = true; e["modeTimeoutS"] = true; e["profile"] = true;
  e["shutdown"] = true; e["thermal"] = true;
  JsonObject c = e["channels"][0].to<JsonObject>();
  c["name"] = true; c["enabled"] = true; c["output"] = true; c["target"] = true; c["manual"] = true; c["base"] = true;

  JsonDocument d;
  if (deserializeJson(d, body, DeserializationOption::Filter(filter))) return false;
  JsonObjectConst eng = d["engine"];
  if (eng.isNull() || !eng["mode"].is<const char*>()) return false;   // not an LED controller

  st = CtrlStatus();
  st.valid = true;
  strlcpy(st.name, d["name"] | "", sizeof(st.name));
  strlcpy(st.hostname, d["wifi"]["hostname"] | "", sizeof(st.hostname));
  strlcpy(st.mode, eng["mode"] | "", sizeof(st.mode));
  strlcpy(st.source, eng["manualSource"] | "", sizeof(st.source));
  strlcpy(st.profile, eng["profile"] | "", sizeof(st.profile));
  strlcpy(st.clock, d["time"]["now"] | "", sizeof(st.clock));
  st.hasTemp = d["sensors"]["temp"].is<float>();
  st.temp = d["sensors"]["temp"] | 0.0f;
  st.hasHum = d["sensors"]["hum"].is<float>();
  st.hum = d["sensors"]["hum"] | 0.0f;
  st.master = d["master"] | 100.0f;
  st.timeoutS = eng["modeTimeoutS"] | 0;
  st.shutdown = eng["shutdown"] | false;
  st.thermal = eng["thermal"] | 1.0f;
  // controllers before 0.2.0 send no "base": take the scaling back out of the output
  float scale = (st.master / 100.0f) * st.thermal;
  for (JsonObjectConst ch : eng["channels"].as<JsonArrayConst>()) {
    if (st.nch >= MAX_CH) break;
    ChanState& s = st.ch[st.nch++];
    strlcpy(s.name, ch["name"] | "", sizeof(s.name));
    s.enabled = ch["enabled"] | false;
    s.output = ch["output"] | 0.0f; s.target = ch["target"] | 0.0f;
    s.manual = ch["manual"] | 0.0f;
    s.base = ch["base"].is<float>() ? ch["base"].as<float>() : (scale > 0.01f ? min(100.0f, s.output / scale) : s.output);
  }
  return true;
}

// Poll one controller. 1 = answered as a controller, 0 = answered but is not one,
// -1 = unreachable. With allowAdd a new controller joins the list.
static int poll(IPAddress ip, bool allowAdd) {
  String body; CtrlStatus st;
  int code = httpGet(ip, "/api/status", body);
  bool ok = code == 200 && parseStatus(body, st);
  Guard g;
  int i = findIp(ip);
  if (ok && st.hostname[0]) {
    // the same controller under an older IP (DHCP gave it a new one): move that entry here.
    // Only an entry that stopped answering, so two boards sharing a hostname both stay.
    for (int j = 0; j < s_count; j++) {
      if (j == i || s_ctrl[j].online || !s_ctrl[j].st.hostname[0] || strcmp(s_ctrl[j].st.hostname, st.hostname)) continue;
      if (s_selIp == s_ctrl[j].ip) s_selIp = ip;
      if (i < 0) { s_ctrl[j].ip = ip; i = j; s_saveDue = true; }
      else { removeAt(j); i = findIp(ip); }
      break;
    }
  }
  if (i < 0) {
    if (!ok || !allowAdd) return ok ? 1 : (code > 0 ? 0 : -1);
    if (s_count >= MAX_CTRL) {   // full: make room by dropping the longest-silent offline entry
      int old = -1;
      for (int j = 0; j < s_count; j++)
        if (!s_ctrl[j].online && (old < 0 || s_ctrl[j].lastOkMs < s_ctrl[old].lastOkMs)) old = j;
      if (old < 0) { Serial.printf("controller list full, %s not added\n", ip.toString().c_str()); return 1; }
      removeAt(old);
    }
    i = s_count++;
    s_ctrl[i] = Controller();
    s_ctrl[i].ip = ip;
    if (s_selIp == IPAddress()) s_selIp = ip;
    s_saveDue = true;
  }
  Controller& c = s_ctrl[i];
  char before[40], after[40];
  ctrlLabel(c, before, sizeof(before));
  if (ok && strcmp(c.st.hostname, st.hostname)) s_saveDue = true;   // learnt (or changed) hostname
  if (ok) { c.st = st; c.online = true; c.failures = 0; c.lastOkMs = millis(); }
  else if (c.failures < 255 && ++c.failures >= 2) c.online = false;
  ctrlLabel(c, after, sizeof(after));
  if (strcmp(before, after)) sortList();   // a name arrived or changed
  bump();
  return ok ? 1 : (code > 0 ? 0 : -1);
}

static bool sendPending() {
  char body[240]; const char* path = nullptr; IPAddress target;
  {
    Guard g;
    if (s_pend.mode) { strlcpy(body, s_pend.modeBody, sizeof(body)); target = s_pend.modeTarget; path = "/api/mode"; s_pend.mode = false; }
    else if (s_pend.master) { snprintf(body, sizeof(body), "{\"master\":%.0f}", s_pend.masterPct); target = s_pend.masterTarget; path = "/api/master"; s_pend.master = false; }
  }
  if (!path) return false;
  httpPost(target, path, body);
  poll(target, false);
  return true;
}

static bool s_hitUnreachable = false;   // an mDNS hit did not answer: search again sooner

static void discover() {
  int n = MDNS.queryService("http", "tcp");
  Serial.printf("mDNS: %d http services\n", n);
  s_hitUnreachable = false;
  for (int i = 0; i < n; i++) {
    sendPending();   // a tap must not wait for the whole search
    IPAddress ip = MDNS.address(i);
    if (ip == IPAddress() || ip == WiFi.localIP()) continue;
    bool known; { Guard g; known = findIp(ip) >= 0; }
    if (known) continue;
    int r = poll(ip, true);
    if (r < 0) s_hitUnreachable = true;
    Serial.printf("  %s (%s): %s\n", MDNS.hostname(i).c_str(), ip.toString().c_str(),
                  r > 0 ? "controller" : r == 0 ? "not a controller" : "no answer");
  }
  bump();
}

static void worker(void*) {
  uint32_t lastPoll = 0, lastOther = 0, lastDiscovery = 0;
  int otherIdx = 0;
  for (;;) {
    if (s_state != NetState::Connected || !s_mdnsReady || s_otaActive) { vTaskDelay(pdMS_TO_TICKS(300)); continue; }
    flushSave();
    uint32_t now = millis();
    int count; bool anyOffline = false; IPAddress sel;
    { Guard g; count = s_count; sel = s_selIp; for (int i = 0; i < count; i++) if (!s_ctrl[i].online) anyOffline = true; }

    // search: often while nothing is found or something is missing, otherwise every 10 min
    uint32_t every = count == 0 ? 20000 : (anyOffline || s_hitUnreachable) ? 60000 : 600000;
    if (s_rescan || lastDiscovery == 0 || now - lastDiscovery > every) {
      s_rescan = false; lastDiscovery = millis();
      discover();
      continue;
    }
    if (sendPending()) { lastPoll = millis(); continue; }
    if (count && sel != IPAddress() && now - lastPoll > 1500) { poll(sel, false); lastPoll = millis(); continue; }
    // the selected controller's auto-return time: at once after a selection, then every minute
    {
      bool due = false;
      { Guard g; int i = findIp(sel); due = i >= 0 && s_ctrl[i].online && (!s_ctrl[i].cfgAtMs || now - s_ctrl[i].cfgAtMs > 60000); }
      if (due) { readConfig(sel); continue; }
    }
    // the others, one per pass every 5 s, so a dead one never holds up the shown controller
    if (count > 1 && now - lastOther > 5000) {
      IPAddress ip;
      { Guard g; if (s_count > 1) { otherIdx = (otherIdx + 1) % s_count; if (s_ctrl[otherIdx].ip == sel) otherIdx = (otherIdx + 1) % s_count; ip = s_ctrl[otherIdx].ip; } }
      if (ip != IPAddress() && ip != sel) poll(ip, false);
      lastOther = millis();
      continue;
    }
    vTaskDelay(pdMS_TO_TICKS(30));
  }
}

// ---------------------------------------------------------------- setup portal
static String htmlEsc(const String& s) {
  String o; o.reserve(s.length() + 8);
  for (char c : s) {
    if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;";
    else if (c == '"') o += "&quot;"; else if (c == '\'') o += "&#39;"; else o += c;
  }
  return o;
}

static String portalPage(const String& msg) {
  String p = F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
               "<title>LED panel Wi-Fi</title><style>body{font-family:system-ui;margin:20px;max-width:420px}"
               "input,select,button{font-size:16px;width:100%;padding:8px;margin:6px 0 14px;box-sizing:border-box}</style>"
               "<h2>LED panel: Wi-Fi setup</h2>");
  if (msg.length()) p += "<p><b>" + htmlEsc(msg) + "</b></p>";
  p += F("<form method=post action=/save accept-charset=utf-8><label>Network<select name=ssid>");
  p += s_scanOptions;
  p += F("</select></label><label>or type its name<input name=ssid2 maxlength=32 placeholder='hidden network'></label>"
         "<label>Password (empty for an open network)<input name=pass type=password maxlength=64></label>");
  p += s_otaPass.length()
     ? F("<label>Update password (optional; one is set: leave empty to keep it)<input name=ota type=password maxlength=63></label>"
         "<label><input name=otaclear type=checkbox style='width:auto'> remove the update password</label>")
     : F("<label>Update password (optional: needed to flash the panel over Wi-Fi)<input name=ota type=password maxlength=63></label>");
  p += F("<button>Save and connect</button></form>");
  return p;
}

static bool isHex(const String& s) {
  for (char c : s) if (!isxdigit((unsigned char)c)) return false;
  return true;
}

static void handleSave() {
  String ssid = s_web->arg("ssid2"); ssid.trim();
  if (!ssid.length()) ssid = s_web->arg("ssid");
  String pass = s_web->arg("pass");
  // what WPA2 accepts: SSID 1-32 bytes; password empty, 8-63 characters or 64 hex digits
  const char* err = nullptr;
  if (!ssid.length()) err = "Pick or type a network name.";
  else if (ssid.length() > 32) err = "That network name is longer than 32 bytes.";
  else if (pass.length() && (pass.length() < 8 || pass.length() > 64 || (pass.length() == 64 && !isHex(pass))))
    err = "A Wi-Fi password has 8 to 63 characters.";
  if (err) { s_web->send(200, "text/html; charset=utf-8", portalPage(err)); return; }
  Preferences p; p.begin("panel", false);
  p.putString("ssid", ssid); p.putString("pass", pass);
  p.end();
  if (s_web->hasArg("otaclear")) netSetOtaPassword("");
  else if (s_web->arg("ota").length()) netSetOtaPassword(s_web->arg("ota"));
  s_web->send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><h2>Saved</h2>"
              "<p>The panel restarts and joins " + htmlEsc(ssid) + ".</p>");
  s_rebootAt = millis() + 1500;
}

void netStartPortal() {
  if (s_state == NetState::Portal) return;
  s_state = NetState::Portal; s_portalAt = millis();
  { Guard g; s_pend.mode = s_pend.master = false; }
  // an access point with a password shown on the panel's screen, so nobody nearby can
  // slip in other Wi-Fi details while it is open
  char pw[9]; snprintf(pw, sizeof(pw), "%08lu", (unsigned long)(esp_random() % 100000000UL));
  s_portalPass = pw;
  bump();
  WiFi.setAutoReconnect(false);
  if (WiFi.getMode() != WIFI_MODE_NULL) WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(s_name.c_str(), s_portalPass.c_str());
  int n = WiFi.scanNetworks();
  s_scanOptions = "";
  for (int i = 0; i < n; i++) {
    String ss = WiFi.SSID(i);
    String opt = "<option value=\"" + htmlEsc(ss) + "\">" + htmlEsc(ss) + "</option>";
    if (ss.length() && s_scanOptions.indexOf(opt) < 0) s_scanOptions += opt;
  }
  WiFi.scanDelete();
  s_dns = new DNSServer();
  s_dns->start(53, "*", WiFi.softAPIP());
  s_web = new WebServer(80);
  s_web->on("/", HTTP_GET, []() { s_web->send(200, "text/html; charset=utf-8", portalPage("")); });
  s_web->on("/save", HTTP_POST, handleSave);
  s_web->onNotFound([]() {   // captive portal: every other URL leads to the form
    s_web->sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    s_web->send(302, "text/plain", "");
  });
  s_web->begin();
  Serial.printf("Wi-Fi setup: join %s (password %s), open http://%s\n", s_name.c_str(), pw, WiFi.softAPIP().toString().c_str());
}

// ---------------------------------------------------------------- public
void netBegin() {
  s_lock = xSemaphoreCreateMutex();
  uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char id[5]; snprintf(id, sizeof(id), "%02X%02X", mac[4], mac[5]);
  s_name = String("LEDpanel-") + id;
  s_host = String("ledpanel-") + id; s_host.toLowerCase();

  // read only keys that exist: a missing one makes Preferences log an error
  Preferences p; p.begin("panel", false);
  auto get = [&](const char* k) { return p.isKey(k) ? p.getString(k, "") : String(); };
  s_ssid = get("ssid"); s_pass = get("pass"); s_otaPass = get("otapass");
  String known = get("known"), sel = get("sel");
  p.end();
  // remembered controllers come back at once, before discovery has run
  int start = 0;
  while (start < (int)known.length() && s_count < MAX_CTRL) {
    int comma = known.indexOf(',', start); if (comma < 0) comma = known.length();
    String item = known.substring(start, comma);   // "ip" (before 0.3.2) or "ip=hostname"
    int eq = item.indexOf('=');
    IPAddress ip;
    if (ip.fromString(eq < 0 ? item : item.substring(0, eq)) && findIp(ip) < 0) {
      s_ctrl[s_count] = Controller(); s_ctrl[s_count].ip = ip;
      if (eq >= 0) strlcpy(s_ctrl[s_count].st.hostname, item.c_str() + eq + 1, sizeof(s_ctrl[s_count].st.hostname));
      s_count++;
    }
    start = comma + 1;
  }
  s_selIp.fromString(sel);
  if (s_count && findIp(s_selIp) < 0) s_selIp = s_ctrl[0].ip;

  ArduinoOTA.onStart([]() { s_otaActive = true; if (s_otaStart) s_otaStart(); });
  ArduinoOTA.onProgress([](unsigned a, unsigned b) { if (s_otaProgress) s_otaProgress(a, b); });
  ArduinoOTA.onError([](ota_error_t) { s_otaActive = false; if (s_otaError) s_otaError(); });

  if (!s_ssid.length()) { netStartPortal(); }
  else {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(s_host.c_str());
    WiFi.setAutoReconnect(true);
    WiFi.begin(s_ssid.c_str(), s_pass.c_str());
    s_connectingSince = millis();
  }
  xTaskCreatePinnedToCore(worker, "net", 8192, nullptr, 1, nullptr, 0);
}

void netLoop() {
  if (s_rebootAt && (int32_t)(millis() - s_rebootAt) >= 0) ESP.restart();
  if (s_state == NetState::Portal) {
    s_dns->processNextRequest();
    s_web->handleClient();
    // with saved Wi-Fi details, an abandoned setup ends by itself: after 10 min with nobody
    // connected, or after 30 min in any case (a phone can stay joined to it)
    uint32_t open = millis() - s_portalAt;
    if (s_ssid.length() && ((open > 600000 && WiFi.softAPgetStationNum() == 0) || open > 1800000)) ESP.restart();
    return;
  }
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && s_state != NetState::Connected) {
    if (!s_otaStarted) {   // ArduinoOTA also starts mDNS, which discovery uses
      ArduinoOTA.setHostname(s_host.c_str());
      if (s_otaPass.length()) ArduinoOTA.setPassword(s_otaPass.c_str());
      ArduinoOTA.begin();
      s_otaStarted = true;
    }
    s_mdnsReady = true;
    s_state = NetState::Connected; bump();
    Serial.printf("Wi-Fi up: %s as %s\n", WiFi.localIP().toString().c_str(), s_host.c_str());
  } else if (!up && s_state == NetState::Connected) {
    s_state = NetState::Connecting; s_connectingSince = millis(); bump();
    Guard g; s_pend.mode = s_pend.master = false;   // stale by the time the link is back
  } else if (!up && s_ssid.length() && millis() - s_connectingSince > 30000) {
    s_connectingSince = millis();   // auto-reconnect does not cover every case: retry ourselves
    WiFi.disconnect(); WiFi.begin(s_ssid.c_str(), s_pass.c_str());
  }
  if (s_otaStarted) ArduinoOTA.handle();
#ifdef PANEL_SCREENSHOT
  void shotLoop(); shotLoop();
#endif
}

bool netSetOtaPassword(const String& pw) {
  if (pw.length() > 63) return false;
  s_otaPass = pw;
  Preferences p; p.begin("panel", false);
  if (pw.length()) p.putString("otapass", pw); else if (p.isKey("otapass")) p.remove("otapass");
  p.end();
  ArduinoOTA.setPassword(pw.c_str());   // takes effect at the next update, no restart needed
  return true;
}
bool netHasOtaPassword() { return s_otaPass.length() > 0; }

NetState netState() { return s_state; }
uint32_t netVersion() { return __atomic_load_n(&s_version, __ATOMIC_RELAXED); }
String netPanelName() { return s_name; }
String netPortalPassword() { return s_portalPass; }
bool netHasCredentials() { return s_ssid.length() > 0; }
#ifdef PANEL_SCREENSHOT
String netSsid() { return "HomeWiFi"; }   // keep the real network name out of the pictures
#else
String netSsid() { return s_ssid; }
#endif
#ifdef PANEL_SCREENSHOT
String netIp() { return s_state == NetState::Portal ? WiFi.softAPIP().toString() : String("192.168.1.50"); }   // placeholder
#else
String netIp() { return s_state == NetState::Portal ? WiFi.softAPIP().toString() : WiFi.localIP().toString(); }
#endif

int netControllers(Controller* out, int max, int* selected) {
  Guard g;
  int n = min(s_count, max);
  for (int i = 0; i < n; i++) out[i] = s_ctrl[i];
  int s = findIp(s_selIp);
  if (selected) *selected = s < 0 ? 0 : s;
  return n;
}

void netSelectIp(IPAddress ip) {
  { Guard g; if (findIp(ip) < 0 || ip == s_selIp) return; s_selIp = ip; s_saveDue = true; }
  bump();
}

void netRescan() { s_rescan = true; }

int netForgetOffline() {
  int n = 0;
  {
    Guard g;
    for (int i = s_count - 1; i >= 0; i--) if (!s_ctrl[i].online) { removeAt(i); n++; }
  }
  bump();
  return n;
}

void netSetMode(IPAddress target, const char* mode, uint32_t timeoutS) {
  Guard g;
  if (timeoutS) snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"%s\",\"timeoutS\":%lu}", mode, (unsigned long)timeoutS);
  else snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"%s\"}", mode);
  s_pend.mode = true; s_pend.modeTarget = target;
}

void netSetManual(IPAddress target, const float* levels, int n, uint32_t timeoutS) {
  Guard g;
  int k = snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"manual\",\"timeoutS\":%lu,\"levels\":[", (unsigned long)timeoutS);
  for (int i = 0; i < n && k < (int)sizeof(s_pend.modeBody) - 12; i++)
    k += snprintf(s_pend.modeBody + k, sizeof(s_pend.modeBody) - k, "%s%.1f", i ? "," : "", constrain(levels[i], 0.0f, 100.0f));
  snprintf(s_pend.modeBody + k, sizeof(s_pend.modeBody) - k, "]}");
  s_pend.mode = true; s_pend.modeTarget = target;
}

void netSetMaster(IPAddress target, float pct) {
  Guard g;
  s_pend.master = true; s_pend.masterPct = constrain(pct, 0.0f, 100.0f); s_pend.masterTarget = target;
}

void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned), void (*error)()) {
  s_otaStart = start; s_otaProgress = progress; s_otaError = error;
}
