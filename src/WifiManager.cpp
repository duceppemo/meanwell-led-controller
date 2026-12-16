#include "WifiManager.h"
#include "Config.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include "WebUi.h"

static DNSServer s_dns;
static bool s_ap = false, s_otaReady = false, s_mdns = false;
static uint32_t s_staAttemptAt = 0, s_apStartedAt = 0, s_connectedAt = 0;
static uint32_t s_staTriedAt = 0;            // last real connection attempt (beginSTA or a lost link)
static String s_apSsid;
static char s_mdnsName[33] = "";             // the name mDNS announces (boot hostname until mDNS starts)
static const uint32_t STA_TIMEOUT = 20000, STA_RETRY = 120000, AP_LINGER = 180000;
// While someone is on the setup network the retries wait for them to leave, but never longer
// than this: a phone left on it (an open AP, "stay connected") must not keep the board off
// the home network for good.
static const uint32_t STA_RETRY_MAX = 15 * 60000UL;
// After new credentials are saved and work, the AP closes this long after the connection,
// instead of after AP_LINGER: phones stay on the AP until it goes away.
static const uint32_t AP_CLOSE_AFTER_SAVE = 60000;
static bool s_closeAfterSave = false;
static uint32_t s_attempt = 0;               // counts wifiConnect() calls, so a page can tell its own attempt
static volatile uint8_t s_lastReason = 0;    // last STA disconnect reason (esp_wifi wifi_err_reason_t)

String wifiApSsid() { return s_apSsid; }
const char* wifiMdnsName() { return s_mdnsName; }
bool wifiIsAP() { return s_ap; }
bool wifiConnected() { return WiFi.status() == WL_CONNECTED; }

static void startServices() {
  if (!s_mdns) {
    if (MDNS.begin(cfg.hostname)) {
      MDNS.addService("http", "tcp", 80); s_mdns = true;
      strlcpy(s_mdnsName, cfg.hostname, sizeof(s_mdnsName));
    }
  }
  if (!s_otaReady) {
    ArduinoOTA.setHostname(cfg.hostname);
    // keep the web upload path from taking an ArduinoOTA session for an abandoned upload
    ArduinoOTA.onStart([]() { webNoteArduinoOta(true); });
    ArduinoOTA.onProgress([](unsigned int, unsigned int) { webNoteArduinoOta(true); });
    ArduinoOTA.onEnd([]() { webNoteArduinoOta(false); });
    ArduinoOTA.onError([](ota_error_t) { webNoteArduinoOta(false); });
    ArduinoOTA.begin();
    s_otaReady = true;
  }
}

void wifiStartAP() {
  s_closeAfterSave = false;   // started on purpose: keep it for the usual AP_LINGER
  if (s_ap) return;
  WiFi.mode(WIFI_AP_STA);
  bool ok = cfg.apPass[0] ? WiFi.softAP(s_apSsid.c_str(), cfg.apPass) : WiFi.softAP(s_apSsid.c_str());
  if (!ok && cfg.apPass[0]) {
    // e.g. a password saved by older firmware that WPA2 rejects: an open AP beats none
    log_e("AP with password failed, starting it open");
    ok = WiFi.softAP(s_apSsid.c_str());
  }
  if (!ok) { log_e("AP start failed"); return; }
  s_dns.setErrorReplyCode(DNSReplyCode::NoError);
  s_dns.start(53, "*", WiFi.softAPIP());
  s_ap = true; s_apStartedAt = millis();
  log_i("AP started: %s  %s", s_apSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

static void stopAP() {
  if (!s_ap) return;
  s_dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  s_ap = false; s_closeAfterSave = false;
  log_i("AP stopped");
}

bool wifiCloseAP() {
  if (!s_ap || !wifiConnected()) return false;   // never strand a board with no network at all
  stopAP();
  return true;
}

static bool s_staIdle = false;   // STA stopped between retries while the setup network is up

static void beginSTA() {
  if (!cfg.ssid[0]) return;
  WiFi.setHostname(cfg.hostname);
  s_lastReason = 0;
  WiFi.setAutoReconnect(true);   // retries within this attempt (first AUTH_FAIL, lost beacons)
  WiFi.begin(cfg.ssid, cfg.pass);
  s_staAttemptAt = s_staTriedAt = millis();
  s_staIdle = false;
  log_i("connecting to %s", cfg.ssid);
}

// The core's auto-reconnect retries at once and for ever on "network not found": each try
// scans every channel, and the setup network hops along and drops the phone on it. Between
// attempts, while the setup network is up, the STA is stopped and STA_RETRY decides when to
// try again. The credentials stay in cfg.
static void idleSTA() {
  if (s_staIdle) return;
  uint8_t reason = s_lastReason;
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false, false);   // ASSOC_LEAVE: the core does not reconnect after it
  s_lastReason = reason;           // keep the failure reason for the setup page
  s_staIdle = true;
}

void wifiBegin() {
  s_apSsid = String("LEDctrl-") + deviceId();
  // the boot-time name until mDNS starts: a rename on the setup AP before the first home
  // connection must not lock out a page still addressed by the old name (WebUi host check)
  strlcpy(s_mdnsName, cfg.hostname, sizeof(s_mdnsName));
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.onEvent([](arduino_event_id_t, arduino_event_info_t info) {
    uint8_t r = info.wifi_sta_disconnected.reason;
    if (r != WIFI_REASON_ASSOC_LEAVE) s_lastReason = r;   // ASSOC_LEAVE is our own disconnect()
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  WiFi.mode(WIFI_STA);
  if (cfg.ssid[0]) beginSTA(); else wifiStartAP();
}

void wifiLoop() {
  if (s_ap) s_dns.processNextRequest();
  if (s_otaReady) ArduinoOTA.handle();

  bool up = wifiConnected();
  if (up) {
    if (s_connectedAt == 0) {
      s_connectedAt = millis();
      log_i("STA connected: %s", WiFi.localIP().toString().c_str());
      startServices();
    }
    if (s_ap && (s_closeAfterSave ? millis() - s_connectedAt > AP_CLOSE_AFTER_SAVE
                                  : millis() - s_apStartedAt > AP_LINGER && millis() - s_connectedAt > 30000)) stopAP();
  } else {
    if (s_connectedAt) { s_connectedAt = 0; s_staAttemptAt = s_staTriedAt = millis(); log_w("STA link lost"); }  // grace period before AP
    if (!s_ap && (!cfg.ssid[0] || millis() - s_staAttemptAt > STA_TIMEOUT)) wifiStartAP();
    if (s_ap && cfg.ssid[0] && millis() - s_staAttemptAt > STA_TIMEOUT) idleSTA();
    // retrying scans other channels and drops phones on the AP for a moment: wait while
    // someone is connected to it (probably configuring the board), up to STA_RETRY_MAX
    if (s_ap && cfg.ssid[0] && millis() - s_staAttemptAt > STA_RETRY) {
      if (WiFi.softAPgetStationNum() == 0 || millis() - s_staTriedAt > STA_RETRY_MAX) beginSTA();
      else s_staAttemptAt = millis();
    }
  }
}

void wifiConnect(const char* ssid, const char* pass) {
  strlcpy(cfg.ssid, ssid, sizeof(cfg.ssid));
  strlcpy(cfg.pass, pass, sizeof(cfg.pass));
  configSave();
  s_attempt++;
  s_closeAfterSave = s_ap;
  s_connectedAt = 0;   // report "connecting" for the new network, not the old link
  WiFi.disconnect();
  beginSTA();
}

uint32_t wifiAttempt() { return s_attempt; }

// Why the last connection attempt failed, in words for the setup page.
static const char* reasonText(uint8_t r) {
  switch (r) {
    case 0: return "no answer from the network";
    case WIFI_REASON_AUTH_FAIL: case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: case WIFI_REASON_AUTH_EXPIRE:
      return "wrong password";
    case WIFI_REASON_NO_AP_FOUND: case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return "network not found (out of range, or a 5 GHz-only network)";
    case WIFI_REASON_BEACON_TIMEOUT: return "signal too weak";
    default: return "the network refused the connection";
  }
}

void wifiStatusJson(JsonObject o) {
  o["ap"] = s_ap;
  o["apSsid"] = s_apSsid;
  o["apIp"] = s_ap ? WiFi.softAPIP().toString() : String("");
  o["connected"] = wifiConnected();
  // connecting / connected / failed / none: lets the setup page report the result
  // (the network name is compared because the old link can still read as up for a moment
  // after new credentials are saved)
  const char* state = wifiConnected() && WiFi.SSID() == cfg.ssid ? "connected" : !cfg.ssid[0] ? "none"
                    : !s_staIdle && millis() - s_staAttemptAt < STA_TIMEOUT ? "connecting" : "failed";
  o["state"] = state;
  if (!strcmp(state, "failed")) o["reason"] = reasonText(s_lastReason);
  o["attempt"] = s_attempt;
  o["apClosesInS"] = s_ap && s_closeAfterSave && s_connectedAt
                   ? (int)((AP_CLOSE_AFTER_SAVE - min((uint32_t)(millis() - s_connectedAt), AP_CLOSE_AFTER_SAVE)) / 1000) : -1;
  o["ssid"] = cfg.ssid;
  o["ip"] = wifiConnected() ? WiFi.localIP().toString() : String("");
  o["rssi"] = wifiConnected() ? WiFi.RSSI() : 0;
  o["hostname"] = cfg.hostname;
  o["mac"] = WiFi.macAddress();
}

void wifiScanJson(JsonArray a) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) { WiFi.scanNetworks(true, false); return; }
  if (n == WIFI_SCAN_RUNNING) return;
  for (int i = 0; i < n; i++) {
    JsonObject j = a.add<JsonObject>();
    j["ssid"] = WiFi.SSID(i); j["rssi"] = WiFi.RSSI(i); j["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);   // keep results fresh for the next call
}
