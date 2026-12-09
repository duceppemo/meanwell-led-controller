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

static SemaphoreHandle_t s_lock = nullptr;
struct Guard { Guard() { xSemaphoreTake(s_lock, portMAX_DELAY); } ~Guard() { xSemaphoreGive(s_lock); } };

static Controller s_ctrl[MAX_CTRL];
static int s_count = 0;
static IPAddress s_selIp;                     // selection is kept by IP across re-sorts
static volatile uint32_t s_version = 1;
static volatile NetState s_state = NetState::Connecting;
static volatile bool s_mdnsReady = false, s_rescan = true;
static String s_ssid, s_pass, s_name, s_host;
static bool s_otaStarted = false;
static uint32_t s_rebootAt = 0;
static void (*s_otaStart)() = nullptr;
static void (*s_otaProgress)(unsigned, unsigned) = nullptr;

// pending commands: one slot per endpoint, the newest replaces an unsent older one
static struct { bool mode; char modeBody[220]; bool master; float masterPct; IPAddress target; } s_pend;

static WebServer* s_web = nullptr;
static DNSServer* s_dns = nullptr;
static String s_scanOptions;

static void bump() { s_version = s_version + 1; }

const char* ctrlLabel(const Controller& c) {
  static char buf[40];
  if (c.st.valid && c.st.name[0] && strcmp(c.st.name, "LED Controller") != 0) return c.st.name;
  if (c.st.valid && c.st.hostname[0]) return c.st.hostname;
  snprintf(buf, sizeof(buf), "%s", c.ip.toString().c_str());
  return buf;
}

// ---------------------------------------------------------------- persistence
static void saveKnown() {
  String s;
  for (int i = 0; i < s_count; i++) { if (i) s += ','; s += s_ctrl[i].ip.toString(); }
  Preferences p; p.begin("panel", false);
  p.putString("known", s);
  p.putString("sel", s_selIp.toString());
  p.end();
}

static int findIp(IPAddress ip) {
  for (int i = 0; i < s_count; i++) if (s_ctrl[i].ip == ip) return i;
  return -1;
}

static void sortList() {   // by label, so the order on screen is stable
  for (int i = 1; i < s_count; i++) {
    Controller k = s_ctrl[i]; int j = i - 1;
    String kl = ctrlLabel(k);   // copy: ctrlLabel may return a shared buffer
    while (j >= 0 && strcasecmp(String(ctrlLabel(s_ctrl[j])).c_str(), kl.c_str()) > 0) { s_ctrl[j + 1] = s_ctrl[j]; j--; }
    s_ctrl[j + 1] = k;
  }
}

// ---------------------------------------------------------------- HTTP
static bool httpGet(IPAddress ip, const char* path, String& out) {
  WiFiClient client; HTTPClient h;
  h.setConnectTimeout(1500); h.setTimeout(2500);
  if (!h.begin(client, "http://" + ip.toString() + path)) return false;
  int code = h.GET();
  bool ok = code == 200;
  if (ok) out = h.getString();
  h.end();
  return ok;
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

static bool parseStatus(const String& body, CtrlStatus& st) {
  JsonDocument filter;
  filter["name"] = true; filter["master"] = true;
  filter["time"]["now"] = true; filter["sensors"]["temp"] = true; filter["wifi"]["hostname"] = true;
  JsonObject e = filter["engine"].to<JsonObject>();
  e["mode"] = true; e["manualSource"] = true; e["modeTimeoutS"] = true; e["profile"] = true;
  e["shutdown"] = true; e["thermal"] = true;
  JsonObject c = e["channels"][0].to<JsonObject>();
  c["name"] = true; c["enabled"] = true; c["output"] = true; c["target"] = true; c["manual"] = true; c["base"] = true;

  JsonDocument d;
  if (deserializeJson(d, body, DeserializationOption::Filter(filter))) return false;
  JsonObjectConst eng = d["engine"];
  if (eng.isNull() || !eng["mode"].is<const char*>()) return false;   // not an LED controller

  memset(&st, 0, sizeof(st));
  st.valid = true;
  strlcpy(st.name, d["name"] | "", sizeof(st.name));
  strlcpy(st.hostname, d["wifi"]["hostname"] | "", sizeof(st.hostname));
  strlcpy(st.mode, eng["mode"] | "", sizeof(st.mode));
  strlcpy(st.source, eng["manualSource"] | "", sizeof(st.source));
  strlcpy(st.profile, eng["profile"] | "", sizeof(st.profile));
  strlcpy(st.clock, d["time"]["now"] | "", sizeof(st.clock));
  st.hasTemp = d["sensors"]["temp"].is<float>();
  st.temp = d["sensors"]["temp"] | 0.0f;
  st.master = d["master"] | 100.0f;
  st.timeoutS = eng["modeTimeoutS"] | 0;
  st.shutdown = eng["shutdown"] | false;
  st.thermal = eng["thermal"] | 1.0f;
  for (JsonObjectConst ch : eng["channels"].as<JsonArrayConst>()) {
    if (st.nch >= MAX_CH) break;
    ChanState& s = st.ch[st.nch++];
    strlcpy(s.name, ch["name"] | "", sizeof(s.name));
    s.enabled = ch["enabled"] | false;
    s.output = ch["output"] | 0.0f; s.target = ch["target"] | 0.0f;
    s.manual = ch["manual"] | 0.0f; s.base = ch["base"] | s.output;
  }
  return true;
}

// Poll one controller; adds it if it answers and is not in the list yet.
static bool poll(IPAddress ip) {
  String body; CtrlStatus st;
  bool ok = httpGet(ip, "/api/status", body) && parseStatus(body, st);
  Guard g;
  int i = findIp(ip);
  if (i < 0) {
    if (!ok || s_count >= MAX_CTRL) return ok;
    i = s_count++;
    memset(&s_ctrl[i], 0, sizeof(Controller));
    s_ctrl[i].ip = ip;
    if (s_selIp == IPAddress()) s_selIp = ip;
    sortList(); i = findIp(ip);
    saveKnown();
  }
  Controller& c = s_ctrl[i];
  if (ok) { c.st = st; c.online = true; c.failures = 0; }
  else if (++c.failures >= 2) c.online = false;
  bump();
  return ok;
}

static void discover() {
  int n = MDNS.queryService("http", "tcp");
  Serial.printf("mDNS: %d http services\n", n);
  for (int i = 0; i < n; i++) {
    IPAddress ip = MDNS.address(i);
    if (ip == IPAddress() || ip == WiFi.localIP()) continue;
    bool known; { Guard g; known = findIp(ip) >= 0; }
    if (!known) {
      bool ok = poll(ip);
      Serial.printf("  %s (%s): %s\n", MDNS.hostname(i).c_str(), ip.toString().c_str(), ok ? "controller" : "not a controller");
    }
  }
  bump();
}

static void worker(void*) {
  uint32_t lastPoll = 0, lastOthers = 0, lastDiscovery = 0;
  for (;;) {
    if (s_state != NetState::Connected || !s_mdnsReady) { vTaskDelay(pdMS_TO_TICKS(300)); continue; }
    uint32_t now = millis();
    int count; { Guard g; count = s_count; }
    if (s_rescan || (count == 0 && now - lastDiscovery > 20000) || now - lastDiscovery > 600000) {
      s_rescan = false; lastDiscovery = now;
      discover();
      lastOthers = 0;
      continue;
    }
    // one pending command, newest first
    char body[220]; const char* path = nullptr; IPAddress target;
    {
      Guard g;
      if (s_pend.mode) { strlcpy(body, s_pend.modeBody, sizeof(body)); path = "/api/mode"; s_pend.mode = false; }
      else if (s_pend.master) { snprintf(body, sizeof(body), "{\"master\":%.0f}", s_pend.masterPct); path = "/api/master"; s_pend.master = false; }
      target = s_pend.target;
    }
    if (path) { httpPost(target, path, body); poll(target); lastPoll = millis(); continue; }

    IPAddress sel; { Guard g; sel = s_selIp; }
    if (count && sel != IPAddress() && now - lastPoll > 1500) { poll(sel); lastPoll = millis(); }
    if (count > 0 && (lastOthers == 0 || now - lastOthers > 15000)) {   // keep online flags fresh
      IPAddress ips[MAX_CTRL]; int n;
      { Guard g; n = s_count; for (int i = 0; i < n; i++) ips[i] = s_ctrl[i].ip; }
      for (int i = 0; i < n; i++) if (ips[i] != sel) poll(ips[i]);
      lastOthers = millis();
    }
    vTaskDelay(pdMS_TO_TICKS(30));
  }
}

// ---------------------------------------------------------------- setup portal
static String htmlEsc(const String& s) {
  String o; o.reserve(s.length() + 8);
  for (char c : s) {
    if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '&') o += "&amp;";
    else if (c == '"') o += "&quot;"; else o += c;
  }
  return o;
}

static String portalPage(const String& msg) {
  String p = F("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
               "<title>LED panel Wi-Fi</title><style>body{font-family:system-ui;margin:20px;max-width:420px}"
               "input,select,button{font-size:16px;width:100%;padding:8px;margin:6px 0 14px;box-sizing:border-box}</style>"
               "<h2>LED panel: Wi-Fi setup</h2>");
  if (msg.length()) p += "<p><b>" + htmlEsc(msg) + "</b></p>";
  p += F("<form method=post action=/save><label>Network<select name=ssid>");
  p += s_scanOptions;
  p += F("</select></label><label>or type its name<input name=ssid2 placeholder='hidden network'></label>"
         "<label>Password<input name=pass type=password></label><button>Save and connect</button></form>");
  return p;
}

void netStartPortal() {
  if (s_state == NetState::Portal) return;
  s_state = NetState::Portal; bump();
  if (WiFi.getMode() != WIFI_MODE_NULL) WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(s_name.c_str());
  int n = WiFi.scanNetworks();
  s_scanOptions = "";
  for (int i = 0; i < n; i++) {
    String ss = WiFi.SSID(i);
    if (!ss.length() || s_scanOptions.indexOf(">" + htmlEsc(ss) + "<") >= 0) continue;
    s_scanOptions += "<option value=\"" + htmlEsc(ss) + "\">" + htmlEsc(ss) + "</option>";
  }
  WiFi.scanDelete();
  s_dns = new DNSServer();
  s_dns->start(53, "*", WiFi.softAPIP());
  s_web = new WebServer(80);
  s_web->on("/", HTTP_GET, []() { s_web->send(200, "text/html", portalPage("")); });
  s_web->on("/save", HTTP_POST, []() {
    String ssid = s_web->arg("ssid2"); ssid.trim();
    if (!ssid.length()) ssid = s_web->arg("ssid");
    if (!ssid.length()) { s_web->send(200, "text/html", portalPage("Pick or type a network name.")); return; }
    Preferences p; p.begin("panel", false);
    p.putString("ssid", ssid); p.putString("pass", s_web->arg("pass"));
    p.end();
    s_web->send(200, "text/html", "<meta name=viewport content='width=device-width'><h2>Saved</h2>"
                                  "<p>The panel restarts and joins " + htmlEsc(ssid) + ".</p>");
    s_rebootAt = millis() + 1500;
  });
  s_web->onNotFound([]() {   // captive portal: every other URL leads to the form
    s_web->sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
    s_web->send(302, "text/plain", "");
  });
  s_web->begin();
  Serial.printf("Wi-Fi setup: join %s and open http://%s\n", s_name.c_str(), WiFi.softAPIP().toString().c_str());
}

// ---------------------------------------------------------------- public
void netBegin() {
  s_lock = xSemaphoreCreateMutex();
  uint8_t mac[6]; esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char id[5]; snprintf(id, sizeof(id), "%02X%02X", mac[4], mac[5]);
  s_name = String("LEDpanel-") + id;
  s_host = String("ledpanel-") + String(id).substring(0, 4); s_host.toLowerCase();

  // read only keys that exist: a missing one makes Preferences log an error
  Preferences p; p.begin("panel", false);
  auto get = [&](const char* k) { return p.isKey(k) ? p.getString(k, "") : String(); };
  s_ssid = get("ssid"); s_pass = get("pass");
  String known = get("known"), sel = get("sel");
  p.end();
  // remembered controllers come back at once, before discovery has run
  int start = 0;
  while (start < (int)known.length() && s_count < MAX_CTRL) {
    int comma = known.indexOf(',', start); if (comma < 0) comma = known.length();
    IPAddress ip; if (ip.fromString(known.substring(start, comma))) {
      memset(&s_ctrl[s_count], 0, sizeof(Controller)); s_ctrl[s_count++].ip = ip;
    }
    start = comma + 1;
  }
  s_selIp.fromString(sel);
  if (s_count && findIp(s_selIp) < 0) s_selIp = s_ctrl[0].ip;

  ArduinoOTA.onStart([]() { if (s_otaStart) s_otaStart(); });
  ArduinoOTA.onProgress([](unsigned a, unsigned b) { if (s_otaProgress) s_otaProgress(a, b); });

  if (!s_ssid.length()) { netStartPortal(); }
  else {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(s_host.c_str());
    WiFi.setAutoReconnect(true);
    WiFi.begin(s_ssid.c_str(), s_pass.c_str());
  }
  xTaskCreatePinnedToCore(worker, "net", 8192, nullptr, 1, nullptr, 0);
}

void netLoop() {
  if (s_rebootAt && millis() > s_rebootAt) ESP.restart();
  if (s_state == NetState::Portal) { s_dns->processNextRequest(); s_web->handleClient(); return; }
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && s_state != NetState::Connected) {
    if (!s_otaStarted) {   // ArduinoOTA also starts mDNS, which discovery uses
      ArduinoOTA.setHostname(s_host.c_str());
      ArduinoOTA.begin();
      s_otaStarted = true;
    }
    s_mdnsReady = true;
    s_state = NetState::Connected; bump();
    Serial.printf("Wi-Fi up: %s as %s\n", WiFi.localIP().toString().c_str(), s_host.c_str());
  } else if (!up && s_state == NetState::Connected) {
    s_state = NetState::Connecting; bump();
  }
  if (s_otaStarted) ArduinoOTA.handle();
}

NetState netState() { return s_state; }
uint32_t netVersion() { return s_version; }
String netPanelName() { return s_name; }
String netSsid() { return s_ssid; }
String netIp() { return s_state == NetState::Portal ? WiFi.softAPIP().toString() : WiFi.localIP().toString(); }

int netControllers(Controller* out, int max) {
  Guard g;
  int n = min(s_count, max);
  for (int i = 0; i < n; i++) out[i] = s_ctrl[i];
  return n;
}
int netSelected() { Guard g; int i = findIp(s_selIp); return i < 0 ? 0 : i; }
void netSelect(int index) {
  { Guard g; if (index < 0 || index >= s_count) return; s_selIp = s_ctrl[index].ip; saveKnown(); }
  bump();
}
void netRescan() { s_rescan = true; }

void netSetMode(const char* mode, uint32_t timeoutS) {
  Guard g;
  if (timeoutS) snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"%s\",\"timeoutS\":%lu}", mode, (unsigned long)timeoutS);
  else snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"%s\"}", mode);
  s_pend.mode = true; s_pend.target = s_selIp;
}

void netSetManual(const float* levels, int n) {
  Guard g;
  int k = snprintf(s_pend.modeBody, sizeof(s_pend.modeBody), "{\"mode\":\"manual\",\"levels\":[");
  for (int i = 0; i < n && k < (int)sizeof(s_pend.modeBody) - 12; i++)
    k += snprintf(s_pend.modeBody + k, sizeof(s_pend.modeBody) - k, "%s%.0f", i ? "," : "", levels[i]);
  snprintf(s_pend.modeBody + k, sizeof(s_pend.modeBody) - k, "]}");
  s_pend.mode = true; s_pend.target = s_selIp;
}

void netSetMaster(float pct) {
  Guard g;
  s_pend.master = true; s_pend.masterPct = constrain(pct, 0.0f, 100.0f); s_pend.target = s_selIp;
}

void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned)) { s_otaStart = start; s_otaProgress = progress; }
