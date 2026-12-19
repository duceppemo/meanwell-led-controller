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
#include <mdns.h>

// Shared between the worker task (HTTP) and loop() (UI, Wi-Fi, portal, OTA): s_ctrl,
// s_count, s_selId, s_pend, s_nextId and s_saveDue, always under s_lock. No HTTP and no
// NVS write happens while the lock is held.
static SemaphoreHandle_t s_lock = nullptr;
struct Guard { Guard() { xSemaphoreTake(s_lock, portMAX_DELAY); } ~Guard() { xSemaphoreGive(s_lock); } };

static Controller s_ctrl[MAX_CTRL];
static int s_count = 0;
static uint16_t s_selId = 0;                  // the selection follows the controller, not its IP
static uint16_t s_nextId = 1;
static bool s_saveDue = false;                // known list / selection changed: worker writes NVS
static uint32_t s_version = 1;                // atomic access only
static volatile NetState s_state = NetState::Connecting;
static volatile bool s_mdnsReady = false, s_rescan = true, s_clearSkips = false, s_otaActive = false;
static String s_ssid, s_pass, s_name, s_host, s_portalPass;
static String s_otaPass;   // optional password for updates over Wi-Fi (empty = none)
static bool s_otaStarted = false;
static uint32_t s_rebootAt = 0, s_portalAt = 0, s_connectingSince = 0;
static void (*s_otaStart)() = nullptr;
static void (*s_otaProgress)(unsigned, unsigned) = nullptr;
static void (*s_otaError)() = nullptr;

// Pending commands: one slot per controller, so a command for one controller is never
// replaced by one for another. Within a slot the newest mode and master replace older ones,
// and so does the newest off / sync of each channel.
struct Pend {
  uint16_t id = 0;
  bool mode = false, manual = false, master = false;
  char modeName[8] = "";
  uint32_t timeoutS = 0;              // Off / pause only; Manual takes the controller's knob timeout
  float levels[MAX_CH] = {};
  uint8_t n = 0;
  float masterPct = 0;
  // one bit per channel: which off / sync flags to send, and their values
  uint8_t offMask = 0, offVal = 0, syncMask = 0, syncVal = 0;
  uint32_t at = 0;                    // when the newest command was queued
  bool chans() const { return offMask || syncMask; }
  bool any() const { return mode || master || chans(); }
};
static const int MAX_PEND = 4;
static Pend s_pend[MAX_PEND];
static int s_pendNext = 0;

static WebServer* s_web = nullptr;
static DNSServer* s_dns = nullptr;
static String s_scanOptions;

static void bump() { __atomic_fetch_add(&s_version, 1, __ATOMIC_RELAXED); }

// The last command that could not be delivered, for a short message on the screen (lock held).
static char s_err[40] = "";
static uint32_t s_errSeq = 0;
static uint16_t s_errId = 0;   // the controller the command was for: shown only while it is on screen
static void netError(uint16_t id, const char* msg) {
  strlcpy(s_err, msg, sizeof(s_err));
  s_errId = id;
  s_errSeq++;
  bump();
}

uint32_t netLastError(char* out, size_t n, uint16_t* id) {
  Guard g;
  strlcpy(out, s_err, n);
  if (id) *id = s_errId;
  return s_errSeq;
}

// ---------------------------------------------------------------- labels
#ifdef PANEL_SCREENSHOT
// keep board IDs (the last bytes of their MAC address) and the home network's addresses out
// of the pictures
static void maskId(char* s) {
  for (const char* pre : { "ledctrl-", "ledpanel-" }) {
    size_t k = strlen(pre);
    if (!strncasecmp(s, pre, k) && s[k]) { for (char* p = s + k; *p; p++) *p = 'x'; return; }
  }
}
static String ipText(IPAddress ip) { return "192.168.1." + String(51 + ip[3] % 40); }   // placeholder
#else
static void maskId(char*) {}
static String ipText(IPAddress ip) { return ip.toString(); }
#endif

void ctrlLabel(const Controller& c, char* out, size_t n) {
  if (c.st.valid && c.st.name[0] && strcmp(c.st.name, "LED Controller") != 0) { strlcpy(out, c.st.name, n); return; }
  if (c.st.hostname[0]) strlcpy(out, c.st.hostname, n);
  else strlcpy(out, ipText(c.ip).c_str(), n);
  maskId(out);
}

void ctrlAddress(const Controller& c, char* out, size_t n) {
  if (c.ip != IPAddress()) strlcpy(out, ipText(c.ip).c_str(), n);
  else { strlcpy(out, c.st.hostname[0] ? c.st.hostname : "?", n); maskId(out); }
}

// ---------------------------------------------------------------- list helpers (lock held)
static int findIp(IPAddress ip) {
  if (ip == IPAddress()) return -1;
  for (int i = 0; i < s_count; i++) if (s_ctrl[i].ip == ip) return i;
  return -1;
}

static int findId(uint16_t id) {
  if (!id) return -1;
  for (int i = 0; i < s_count; i++) if (s_ctrl[i].id == id) return i;
  return -1;
}

static int addEntry(IPAddress ip) {   // room must have been made
  int i = s_count++;
  s_ctrl[i] = Controller();
  s_ctrl[i].id = s_nextId++; if (!s_nextId) s_nextId = 1;
  s_ctrl[i].ip = ip;
  return i;
}

static void removeAt(int i) {
  for (auto& p : s_pend) if (p.id == s_ctrl[i].id) p = Pend();
  for (int j = i; j + 1 < s_count; j++) s_ctrl[j] = s_ctrl[j + 1];
  s_count--;
  s_ctrl[s_count] = Controller();
  if (findId(s_selId) < 0) s_selId = s_count ? s_ctrl[0].id : 0;
  s_saveDue = true;
}

// Whether two statuses are the same controller: by MAC when both know it, else by hostname
// (case ignored). 1 = same, 0 = different, -1 = cannot tell (neither is known on both sides).
static int sameCtrl(const CtrlStatus& a, const CtrlStatus& b) {
  if (a.mac[0] && b.mac[0]) return strcasecmp(a.mac, b.mac) ? 0 : 1;
  if (a.hostname[0] && b.hostname[0]) return strcasecmp(a.hostname, b.hostname) ? 0 : 1;
  return -1;
}

// Two entries turned out to be one controller: `drop` goes, `keep` takes its selection, its
// pending commands (the newer of each kind) and, if it has none, its controller settings.
// Returns keep's index after the removal.
static int mergeEntry(int keep, int drop) {
  Controller& k = s_ctrl[keep]; const Controller& d = s_ctrl[drop];
  if (s_selId == d.id) s_selId = k.id;
  if (!k.cfgOk && d.cfgOk) {
    k.cfgOk = true; k.cfgAtMs = d.cfgAtMs; k.autoReturnMin = d.autoReturnMin;
    k.clock12 = d.clock12; k.tempF = d.tempF;
  }
  if (!k.st.mac[0] && d.st.mac[0]) strlcpy(k.st.mac, d.st.mac, sizeof(k.st.mac));
  Pend* pd = nullptr; Pend* pk = nullptr;
  for (auto& p : s_pend) {
    if (!p.any()) continue;
    if (p.id == d.id) pd = &p; else if (p.id == k.id) pk = &p;
  }
  if (pd && !pk) pd->id = k.id;
  else if (pd) {
    bool newer = (int32_t)(pd->at - pk->at) > 0;
    if (pd->mode && (!pk->mode || newer)) {
      pk->mode = true; pk->manual = pd->manual; strlcpy(pk->modeName, pd->modeName, sizeof(pk->modeName));
      pk->timeoutS = pd->timeoutS; memcpy(pk->levels, pd->levels, sizeof(pk->levels)); pk->n = pd->n;
    }
    if (pd->master && (!pk->master || newer)) { pk->master = true; pk->masterPct = pd->masterPct; }
    // per channel: the newer entry's flag wins where both have one
    auto take = [newer](uint8_t& mk, uint8_t& vk, uint8_t md, uint8_t vd) {
      uint8_t from = newer ? md : (uint8_t)(md & ~mk);
      vk = (vk & ~from) | (vd & from); mk |= from;
    };
    take(pk->offMask, pk->offVal, pd->offMask, pd->offVal);
    take(pk->syncMask, pk->syncVal, pd->syncMask, pd->syncVal);
    if (newer) pk->at = pd->at;
  }
  uint16_t keepId = k.id;
  Serial.printf("entries %u and %u are one controller: merged\n", (unsigned)keepId, (unsigned)d.id);
  removeAt(drop);   // also clears drop's slot, if it still has one
  s_saveDue = true;
  return findId(keepId);
}

static void sortList() {   // by label, so the order on screen is stable; the selection follows the id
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
  String known, macs, sel, selMac;
  {
    Guard g;
    if (!s_saveDue) return;
    s_saveDue = false;
    // "known": ip=hostname, so an IP change while off is followed; "macs": the MACs in the same
    // order (empty where not learnt yet), a key of its own so older panel firmware still reads "known"
    for (int i = 0; i < s_count; i++) {
      if (i) { known += ','; macs += ','; }
      known += s_ctrl[i].ip.toString();
      if (s_ctrl[i].st.hostname[0]) { known += '='; known += s_ctrl[i].st.hostname; }
      macs += s_ctrl[i].st.mac;
    }
    int s = findId(s_selId);   // by MAC and hostname when known, so it survives an IP change
    if (s >= 0) {
      sel = s_ctrl[s].st.hostname[0] ? String(s_ctrl[s].st.hostname) : s_ctrl[s].ip.toString();
      selMac = s_ctrl[s].st.mac;
    }
  }
  Preferences p; p.begin("panel", false);
  p.putString("known", known);
  p.putString("macs", macs);
  p.putString("macsof", known);   // "macs" belongs to this "known", not to one an older firmware wrote later
  p.putString("sel", sel);
  p.putString("selmac", selMac);
  p.putString("selof", sel);      // likewise "selmac" belongs to this "sel"
  p.end();
}

// ---------------------------------------------------------------- HTTP
// Collects a response body up to a hard limit, whether or not the server sent its length
// (HTTPClient's writeToStream also undoes chunked encoding).
class CapSink : public Stream {
 public:
  CapSink(String& s, size_t cap) : s_(s), cap_(cap) {}
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* b, size_t n) override {
    if (s_.length() + n > cap_) { over = true; return 0; }
    if (!s_.concat((const char*)b, n)) { noMem = true; return 0; }   // heap too fragmented
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
  bool over = false, noMem = false;
 private:
  String& s_;
  size_t cap_;
};

static const size_t MAX_BODY = 16384;   // far bigger than a controller's status or config

static int httpGet(IPAddress ip, const char* path, String& out) {   // HTTP code, or < 0
  WiFiClient client; HTTPClient h;
  h.setConnectTimeout(1500); h.setTimeout(2500);
  if (!h.begin(client, "http://" + ip.toString() + path)) return -1;
  int code = h.GET();
  out = "";
  if (code == 200) {
    int size = h.getSize();
    if (size > (int)MAX_BODY) code = 413;                // answered, but not like a controller
    else {
      out.reserve(size > 0 ? size : 1024);
      CapSink sink(out, MAX_BODY);
      // too big: answered, but not like a controller; out of memory or cut off: a failed
      // read (< 0), never taken for "not a controller"
      if (h.writeToStream(&sink) < 0) { code = sink.over && !sink.noMem ? 413 : -3; out = ""; }
    }
  }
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
static void readConfig(uint16_t id) {
  IPAddress ip;
  { Guard g; int i = findId(id); if (i < 0 || s_ctrl[i].ip == IPAddress()) return; ip = s_ctrl[i].ip; }
  String body;
  int code = httpGet(ip, "/api/config", body);
  JsonDocument filter; filter["knob"]["timeoutMin"] = true; filter["units"] = true; filter["device"]["hostname"] = true;
  JsonDocument d;
  bool ok = code == 200 && !deserializeJson(d, body, DeserializationOption::Filter(filter));
  Guard g;
  int i = findId(id);
  if (i < 0 || s_ctrl[i].ip != ip) return;
  s_ctrl[i].cfgAtMs = millis() | 1;   // again in 60 s, or in 5 s after a failure
  // another controller took this address since the last poll: its settings are not this one's.
  // /api/config carries no MAC, so the hostname tells here; the poll that runs before a command
  // to a controller not heard from for 2 s compares the MAC.
  const char* host = d["device"]["hostname"] | "";
  if (ok && host[0] && s_ctrl[i].st.hostname[0] && strcasecmp(host, s_ctrl[i].st.hostname)) {
    Serial.printf("%s now answers as %s: config not taken\n", ip.toString().c_str(), host);
    return;   // the next poll moves the entry off this address
  }
  if (!ok) { Serial.printf("config of %s not read (%d)\n", ip.toString().c_str(), code); return; }
  s_ctrl[i].cfgOk = true;
  s_ctrl[i].autoReturnMin = constrain((int)(d["knob"]["timeoutMin"] | 0), 0, 1440);
  s_ctrl[i].clock12 = !strcmp(d["units"]["clock"] | "24h", "12h");
  s_ctrl[i].tempF = !strcmp(d["units"]["temp"] | "C", "F");
  bump();
}

// 1 = a controller's status, 0 = not a controller, -1 = could not tell (out of memory)
static int parseStatus(const String& body, CtrlStatus& st) {
  JsonDocument filter;
  filter["name"] = true; filter["master"] = true;
  filter["time"]["now"] = true; filter["time"]["known"] = true;
  filter["sensors"]["temp"] = true; filter["sensors"]["hum"] = true; filter["wifi"]["hostname"] = true;
  filter["wifi"]["mac"] = true;
  JsonObject e = filter["engine"].to<JsonObject>();
  e["mode"] = true; e["manualSource"] = true; e["modeTimeoutS"] = true; e["profile"] = true;
  e["shutdown"] = true; e["thermal"] = true;
  JsonObject c = e["channels"][0].to<JsonObject>();
  c["name"] = true; c["enabled"] = true; c["output"] = true; c["target"] = true; c["manual"] = true; c["base"] = true;
  c["off"] = true; c["sync"] = true;

  JsonDocument d;
  DeserializationError err = deserializeJson(d, body, DeserializationOption::Filter(filter));
  if (err == DeserializationError::NoMemory) return -1;
  if (err) return 0;
  JsonObjectConst eng = d["engine"];
  if (eng.isNull() || !eng["mode"].is<const char*>()) return 0;   // not an LED controller

  st = CtrlStatus();
  st.valid = true;
  strlcpy(st.name, d["name"] | "", sizeof(st.name));
  strlcpy(st.hostname, d["wifi"]["hostname"] | "", sizeof(st.hostname));
  strlcpy(st.mac, d["wifi"]["mac"] | "", sizeof(st.mac));
  strlcpy(st.mode, eng["mode"] | "", sizeof(st.mode));
  strlcpy(st.source, eng["manualSource"] | "", sizeof(st.source));
  strlcpy(st.profile, eng["profile"] | "", sizeof(st.profile));
  strlcpy(st.clock, d["time"]["now"] | "", sizeof(st.clock));
  st.timeKnown = d["time"]["known"] | true;   // controllers that do not send it had a set clock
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
    s.off = ch["off"] | false; s.sync = ch["sync"] | false;
    if (ch["off"].is<bool>()) st.switches = true;
    s.base = ch["base"].is<float>() ? ch["base"].as<float>() : (scale > 0.01f ? min(100.0f, s.output / scale) : s.output);
  }
  return 1;
}

// Off / sync flags still waiting to be sent: show them as set, so a tap shows at once and a
// second tap undoes the first instead of repeating it.
static void overlayPending(Controller& c) {
  for (const auto& p : s_pend) {
    if (p.id != c.id || !p.chans()) continue;
    for (int i = 0; i < c.st.nch; i++) {
      uint8_t b = 1 << i;
      if (p.offMask & b) c.st.ch[i].off = p.offVal & b;
      if (p.syncMask & b) c.st.ch[i].sync = p.syncVal & b;
    }
  }
}

// Poll one address. 1 = answered as a controller, 0 = answered but is not one,
// -1 = unreachable. With allowAdd a new controller joins the list.
static int poll(IPAddress ip, bool allowAdd) {
  String body; CtrlStatus st;
  int code = httpGet(ip, "/api/status", body);
  // a reply other than 200 (404, too big, ...) came from a device that is not a controller;
  // no reply, a cut-off one or no memory to read it is "no answer"
  int parsed = code == 200 ? parseStatus(body, st) : (code > 0 ? 0 : -1);
  bool ok = parsed == 1;
  int result = ok ? 1 : (parsed == 0 ? 0 : -1);   // out of memory counts as no answer
  Guard g;
  int i = findIp(ip);
  if (ok && (st.mac[0] || st.hostname[0])) {
    // The router gave this address to a different controller: the entry that had it keeps
    // its settings and loses the address until it is found again; this one is another
    // controller, with its own entry and settings.
    if (i >= 0 && sameCtrl(s_ctrl[i].st, st) == 0) {
      Serial.printf("%s is now %s %s, no longer %s %s\n", ip.toString().c_str(), st.hostname, st.mac,
                    s_ctrl[i].st.hostname, s_ctrl[i].st.mac);
      s_ctrl[i].ip = IPAddress(); s_ctrl[i].online = false; s_ctrl[i].failures = 2;
      s_saveDue = true;
      i = -1;
      allowAdd = true;   // the controller that answered is known to be one: list it at once
    }
    // The same controller in other entries (an older address, or one it lost): the entry at
    // this address, or else the first of them, moves here and the rest merge into it. With
    // the hostname alone (a MAC not learnt yet) two boards may share it (a backup restored
    // onto a second board): an entry still answering at its own address is left alone.
    bool moved = false;
    for (int j = 0; j < s_count; j++) {
      if (j == i || sameCtrl(s_ctrl[j].st, st) != 1) continue;
      bool byMac = s_ctrl[j].st.mac[0] && st.mac[0];
      if (!byMac) {
        if (moved) continue;   // one move by hostname at most
        if (s_ctrl[j].online && s_ctrl[j].ip != IPAddress()) continue;
        if (i >= 0 && (s_ctrl[i].st.hostname[0] || s_ctrl[i].st.mac[0]) && s_ctrl[j].ip != IPAddress()) continue;
      }
      if (i < 0) { s_ctrl[j].ip = ip; i = j; moved = true; s_saveDue = true; }
      else { i = mergeEntry(i, j); moved = true; j = -1; }   // indices shifted: scan again
    }
  }
  if (i < 0) {
    if (!ok || !allowAdd) { bump(); return result; }
    if (s_count >= MAX_CTRL) {   // full: make room by dropping the longest-silent offline entry
      int old = -1;
      for (int j = 0; j < s_count; j++)
        if (!s_ctrl[j].online && (old < 0 || s_ctrl[j].lastOkMs < s_ctrl[old].lastOkMs)) old = j;
      if (old < 0) { Serial.printf("controller list full, %s not added\n", ip.toString().c_str()); return 1; }
      removeAt(old);
    }
    i = addEntry(ip);
    if (!s_selId) s_selId = s_ctrl[i].id;
    s_saveDue = true;
  }
  Controller& c = s_ctrl[i];
  char before[40], after[40];
  ctrlLabel(c, before, sizeof(before));
  if (ok && (strcmp(c.st.hostname, st.hostname) || (st.mac[0] && strcasecmp(c.st.mac, st.mac)))) s_saveDue = true;   // learnt (or changed) hostname or MAC
  c.lastTryMs = millis();
  if (ok) {
    if (!st.mac[0]) strlcpy(st.mac, c.st.mac, sizeof(st.mac));   // a status without one keeps the learnt MAC
    c.st = st; c.online = true; c.failures = 0; c.lastOkMs = millis();
    overlayPending(c);
  }
  else if (c.failures < 255 && ++c.failures >= 2) c.online = false;
  ctrlLabel(c, after, sizeof(after));
  if (strcmp(before, after)) sortList();   // a name arrived or changed
  bump();
  return result;
}

// ---------------------------------------------------------------- commands
static Pend* pendFor(uint16_t id) {   // lock held
  Pend* freeSlot = nullptr; Pend* oldest = nullptr;
  for (auto& p : s_pend) {
    bool busy = p.any();
    if (busy && p.id == id) { p.at = millis(); return &p; }
    if (!busy && !freeSlot) freeSlot = &p;
    if (busy && (!oldest || (int32_t)(p.at - oldest->at) < 0)) oldest = &p;
  }
  Pend* p = freeSlot ? freeSlot : oldest;   // four other controllers waiting: the oldest gives way
  if (!freeSlot) Serial.println("command queue full: oldest command dropped");
  *p = Pend(); p->id = id; p->at = millis();
  return p;
}

static void modeBody(const Pend& p, uint32_t timeoutS, char* body, size_t n) {
  int k;
  if (p.manual) {
    k = snprintf(body, n, "{\"mode\":\"manual\",\"timeoutS\":%lu,\"levels\":[", (unsigned long)timeoutS);
    for (int i = 0; i < p.n && k < (int)n - 12; i++)
      k += snprintf(body + k, n - k, "%s%.1f", i ? "," : "", constrain(p.levels[i], 0.0f, 100.0f));
    snprintf(body + k, n - k, "]}");
  } else if (timeoutS) snprintf(body, n, "{\"mode\":\"%s\",\"timeoutS\":%lu}", p.modeName, (unsigned long)timeoutS);
  else snprintf(body, n, "{\"mode\":\"%s\"}", p.modeName);
}

static void chansBody(const Pend& p, char* body, size_t n) {
  int k = snprintf(body, n, "{\"channels\":[");
  bool first = true;
  for (int i = 0; i < MAX_CH && k < (int)n - 48; i++) {
    uint8_t b = 1 << i;
    if (!((p.offMask | p.syncMask) & b)) continue;
    k += snprintf(body + k, n - k, "%s{\"index\":%d", first ? "" : ",", i); first = false;
    if (p.offMask & b) k += snprintf(body + k, n - k, ",\"off\":%s", p.offVal & b ? "true" : "false");
    if (p.syncMask & b) k += snprintf(body + k, n - k, ",\"sync\":%s", p.syncVal & b ? "true" : "false");
    k += snprintf(body + k, n - k, "}");
  }
  snprintf(body + k, n - k, "]}");
}

// Send one pending command. Manual waits until the controller's knob timeout is known, so
// it is never sent as "stay in Manual" by mistake; after 8 s without it the command is dropped.
// A controller not heard from for 2 s is polled first, so a command never reaches another
// controller that took its address in the meantime.
static bool sendPending() {
  bool checked = false, cfgTried = false;   // each at most once per call
  for (int attempt = 0; attempt < 3; attempt++) {
    char body[400]; const char* path = nullptr; IPAddress ip; uint16_t cfgId = 0, checkId = 0, sentId = 0;
    {
      Guard g;
      int k = -1;
      for (int t = 0; t < MAX_PEND; t++) {
        int j = (s_pendNext + t) % MAX_PEND;
        if (s_pend[j].any()) { k = j; break; }
      }
      if (k < 0) return false;
      Pend& p = s_pend[k];
      int i = findId(p.id);
      if (i < 0 || s_ctrl[i].ip == IPAddress()) {   // gone, or its address went to another controller
        uint16_t id = p.id; p = Pend(); netError(id, "Not sent: moved"); return true;
      }
      const Controller& c = s_ctrl[i];
      ip = c.ip; sentId = p.id;
      if (!checked && millis() - c.lastOkMs > 2000) checkId = p.id;
      else if (!c.online) { p = Pend(); netError(sentId, "Not sent: offline"); return true; }
      else if (p.chans()) {   // before the levels: those were chosen with the new sync flags in view
        chansBody(p, body, sizeof(body));
        path = "/api/channels"; p.offMask = p.syncMask = 0;
      } else if (p.mode && p.manual && !c.cfgOk) {
        if ((int32_t)(millis() - p.at) > 8000) {
          Serial.printf("Manual for %s not sent: its settings could not be read\n", ip.toString().c_str());
          p.mode = false;
          if (!p.any()) s_pendNext = (k + 1) % MAX_PEND;
          netError(sentId, "Manual not sent");
          return true;
        }
        if (!cfgTried && (!c.cfgAtMs || millis() - c.cfgAtMs > 2000)) cfgId = p.id;
        else { s_pendNext = (k + 1) % MAX_PEND; return false; }   // others first, this one shortly
      } else if (p.mode) {
        modeBody(p, p.manual ? c.autoReturnMin * 60UL : p.timeoutS, body, sizeof(body));
        path = "/api/mode"; p.mode = false;
      } else {
        snprintf(body, sizeof(body), "{\"master\":%.0f}", p.masterPct);
        path = "/api/master"; p.master = false;
      }
      if (path && !p.any()) s_pendNext = (k + 1) % MAX_PEND;
    }
    // poll first: it moves the entry off this address if another controller answers there,
    // and marks it offline if nothing does; the next pass then sends or drops the command
    if (checkId) { checked = true; poll(ip, false); continue; }
    if (cfgId) { cfgTried = true; readConfig(cfgId); continue; }
    if (!httpPost(ip, path, body)) { Guard g; netError(sentId, "Command failed"); }
    poll(ip, false);
    return true;
  }
  return true;   // did some work (a check or a config read); the command goes on the next call
}

// ---------------------------------------------------------------- discovery
// Addresses that answered but are not controllers (or did not answer) are not probed again
// for a while; "Search again" clears the list.
// Start and length rather than an end time: millis() - start never wraps into a false hit.
struct Skip { IPAddress ip; uint32_t start = 0, dur = 0; };
static Skip s_skip[16];
static bool skipLive(Skip& s) {
  if (s.dur && millis() - s.start >= s.dur) s = Skip();   // expired: free the slot
  return s.dur != 0;
}
static bool skipped(IPAddress ip) {
  for (auto& s : s_skip) if (skipLive(s) && s.ip == ip) return true;
  return false;
}
static void skip(IPAddress ip, uint32_t ms) {
  Skip* slot = nullptr;
  for (auto& s : s_skip) if (skipLive(s) && s.ip == ip) { slot = &s; break; }       // renew
  if (!slot) for (auto& s : s_skip) if (!skipLive(s)) { slot = &s; break; }         // a free slot
  if (!slot) {                                                                       // the one with least time left
    slot = &s_skip[0];
    for (auto& s : s_skip)
      if (s.dur - (millis() - s.start) < slot->dur - (millis() - slot->start)) slot = &s;
  }
  slot->ip = ip; slot->start = millis(); slot->dur = ms;
}

static bool s_hitUnreachable = false;   // an mDNS hit did not answer: search again sooner
static mdns_search_once_t* s_search = nullptr;

static void startDiscovery() {
  // asynchronous: the worker keeps sending commands and polling while mDNS waits for answers
  s_search = mdns_query_async_new(nullptr, "_http", "_tcp", MDNS_TYPE_PTR, 3000, 20, nullptr);
  if (!s_search) Serial.println("mDNS: query could not start");
}

static bool discoveryDone() {   // true once the search ended and its hits were probed
  mdns_result_t* res = nullptr; uint8_t n = 0;
  if (!mdns_query_async_get_results(s_search, 0, &res, &n)) return false;
  mdns_query_async_delete(s_search); s_search = nullptr;
  IPAddress hits[20]; int nh = 0;
  for (mdns_result_t* r = res; r && nh < 20; r = r->next)
    for (mdns_ip_addr_t* a = r->addr; a; a = a->next)
      if (a->addr.type == ESP_IPADDR_TYPE_V4) { hits[nh++] = IPAddress(a->addr.u_addr.ip4.addr); break; }
  mdns_query_results_free(res);
  Serial.printf("mDNS: %d http services\n", nh);
  s_hitUnreachable = false;
  for (int i = 0; i < nh; i++) {
    sendPending();   // a tap must not wait for the whole search
    IPAddress ip = hits[i];
    if (ip == IPAddress() || ip == WiFi.localIP() || skipped(ip)) continue;
    bool known; { Guard g; known = findIp(ip) >= 0; }
    if (known) continue;
    int r = poll(ip, true);
    if (r == 0) skip(ip, 3600000);                                   // not a controller: 1 h
    else if (r < 0) { skip(ip, 300000); s_hitUnreachable = true; }  // no answer: 5 min
    Serial.printf("  %s: %s\n", ip.toString().c_str(), r > 0 ? "controller" : r == 0 ? "not a controller" : "no answer");
  }
  bump();
  return true;
}

// how long an entry rests between polls: 5 s while it answers, then 10, 20, 40, 60 s
static uint32_t pollGap(const Controller& c) {
  if (c.online) return 5000;
  int k = constrain((int)c.failures - 1, 0, 4);
  return min<uint32_t>(60000, 5000UL << k);
}

static void worker(void*) {
  uint32_t lastDiscovery = 0, lastOther = 0;
  int otherIdx = 0;
  for (;;) {
    if (s_state != NetState::Connected || !s_mdnsReady || s_otaActive) { vTaskDelay(pdMS_TO_TICKS(300)); continue; }
    flushSave();
    if (s_clearSkips) { s_clearSkips = false; for (auto& s : s_skip) s = Skip(); }
    uint32_t now = millis();
    int count, sel; bool anyOffline = false; IPAddress selIp; uint32_t selTry = 0; bool selOnline = false;
    {
      Guard g;
      count = s_count; sel = findId(s_selId);
      for (int i = 0; i < count; i++) if (!s_ctrl[i].online) anyOffline = true;
      if (sel >= 0) { selIp = s_ctrl[sel].ip; selTry = s_ctrl[sel].lastTryMs; selOnline = s_ctrl[sel].online; }
    }

    // search: often while nothing is found or something is missing, otherwise every 10 min
    uint32_t every = count == 0 ? 20000 : (anyOffline || s_hitUnreachable) ? 60000 : 600000;
    if (!s_search && (s_rescan || lastDiscovery == 0 || now - lastDiscovery > every)) {
      s_rescan = false; lastDiscovery = now;
      startDiscovery();
    }
    if (s_search && discoveryDone()) { lastDiscovery = millis(); continue; }

    if (sendPending()) continue;
    now = millis();   // sendPending may have read a config: times stamped since are not "in the future"
    // the shown controller: every 1.5 s, every 5 s while it does not answer
    if (selIp != IPAddress() && now - selTry > (selOnline ? 1500u : 5000u)) { poll(selIp, false); continue; }
    // the shown controller's auto-return time and units: at once after a selection, then every
    // minute; 5 s after a failed read
    {
      uint16_t due = 0;
      {
        Guard g; int i = findId(s_selId);
        if (i >= 0 && s_ctrl[i].online && (!s_ctrl[i].cfgAtMs || now - s_ctrl[i].cfgAtMs > (s_ctrl[i].cfgOk ? 60000u : 5000u)))
          due = s_ctrl[i].id;
      }
      if (due) { readConfig(due); continue; }
    }
    // the others, one at a time, at most one every 0.5 s; one that does not answer is asked
    // less and less often, so it never holds up the shown controller
    if (count > 1 && now - lastOther > 500) {
      IPAddress ip;
      {
        Guard g;
        for (int t = 1; t <= s_count; t++) {
          int j = (otherIdx + t) % s_count;
          const Controller& c = s_ctrl[j];
          if (c.id == s_selId || c.ip == IPAddress() || now - c.lastTryMs < pollGap(c)) continue;
          otherIdx = j; ip = c.ip; break;
        }
      }
      lastOther = millis();
      if (ip != IPAddress()) { poll(ip, false); continue; }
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
  { Guard g; for (auto& p : s_pend) p = Pend(); }
  WiFi.setAutoReconnect(false);
  if (WiFi.getMode() != WIFI_MODE_NULL) WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  // An access point with a password shown on the panel's screen, so nobody nearby can slip
  // in other Wi-Fi details while it is open. Drawn only now: with the radio on, esp_random()
  // is a true random source. 10 characters without look-alikes (no 0/o, 1/l/i).
  static const char ALPHA[] = "abcdefghjkmnpqrstuvwxyz23456789";
  char pw[11];
  for (int i = 0; i < 10; i++) pw[i] = ALPHA[esp_random() % (sizeof(ALPHA) - 1)];
  pw[10] = 0;
  s_portalPass = pw;
  bump();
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
  String known = get("known"), macs = get("macs"), sel = get("sel"), selMac = get("selmac");
  if (get("macsof") != known) { macs = ""; selMac = ""; }   // the list was rewritten without them
  if (get("selof") != sel) selMac = "";                       // the selection was changed without it
  p.end();
  // remembered controllers come back at once, before discovery has run
  auto nth = [](const String& list, int k) {   // the k-th comma-separated item, or ""
    int start = 0;
    for (; k > 0 && start >= 0; k--) { start = list.indexOf(',', start); if (start >= 0) start++; }
    if (start < 0) return String();
    int comma = list.indexOf(',', start);
    return list.substring(start, comma < 0 ? list.length() : comma);
  };
  int start = 0;
  for (int k = 0; start < (int)known.length() && s_count < MAX_CTRL; k++) {
    int comma = known.indexOf(',', start); if (comma < 0) comma = known.length();
    String item = known.substring(start, comma);   // "ip" (before 0.3.2) or "ip=hostname"
    int eq = item.indexOf('=');
    IPAddress ip;
    if (ip.fromString(eq < 0 ? item : item.substring(0, eq)) && (ip == IPAddress() ? eq >= 0 : findIp(ip) < 0)) {
      int i = addEntry(ip);
      if (eq >= 0) strlcpy(s_ctrl[i].st.hostname, item.c_str() + eq + 1, sizeof(s_ctrl[i].st.hostname));
      // "macs" (0.3.9): the k-th item's MAC. A list saved before 0.3.9 has none: its entries
      // learn theirs from their first answer.
      String m = nth(macs, k);
      if (m.length() == 17) strlcpy(s_ctrl[i].st.mac, m.c_str(), sizeof(s_ctrl[i].st.mac));
    }
    start = comma + 1;
  }
  // the selection: saved as a MAC (0.3.9), a hostname (0.3.8) or an IP (before)
  for (int i = 0; i < s_count && !s_selId; i++)
    if (selMac.length() && selMac.equalsIgnoreCase(s_ctrl[i].st.mac)) s_selId = s_ctrl[i].id;
  for (int i = 0; i < s_count && !s_selId; i++)
    if (sel.length() && (sel.equalsIgnoreCase(s_ctrl[i].st.hostname) || sel == s_ctrl[i].ip.toString())) s_selId = s_ctrl[i].id;
  if (s_count && !s_selId) s_selId = s_ctrl[0].id;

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
    Guard g; for (auto& p : s_pend) p = Pend();   // stale by the time the link is back
  } else if (!up && s_ssid.length() && millis() - s_connectingSince > 30000) {
    s_connectingSince = millis();   // auto-reconnect does not cover every case: retry ourselves
    WiFi.disconnect(); WiFi.begin(s_ssid.c_str(), s_pass.c_str());
  }
  if (s_otaStarted) ArduinoOTA.handle();
#ifdef PANEL_SCREENSHOT
  void shotLoop(); shotLoop();
#endif
}

// ArduinoOTA reads the password (and announces whether one is needed over mDNS) when it
// starts, so a change takes effect through a restart, 1 s later.
bool netSetOtaPassword(const String& pw) {
  if (pw.length() > 63) return false;
  s_otaPass = pw;
  Preferences p; p.begin("panel", false);
  if (pw.length()) p.putString("otapass", pw); else if (p.isKey("otapass")) p.remove("otapass");
  p.end();
  if (!s_rebootAt) s_rebootAt = millis() + 1000;
  return true;
}
bool netHasOtaPassword() { return s_otaPass.length() > 0; }

NetState netState() { return s_state; }
uint32_t netVersion() { return __atomic_load_n(&s_version, __ATOMIC_RELAXED); }
#ifdef PANEL_SCREENSHOT
String netPanelName() { return "LEDpanel-xxxx"; }   // the real one carries part of the MAC address
#else
String netPanelName() { return s_name; }
#endif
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
  int s = findId(s_selId);
  if (selected) *selected = s < 0 ? 0 : s;
  return n;
}

void netSelect(uint16_t id) {
  { Guard g; if (findId(id) < 0 || id == s_selId) return; s_selId = id; s_saveDue = true; }
  bump();
}

void netRescan() { s_clearSkips = true; s_rescan = true; }

int netForgetOffline() {
  int n = 0;
  {
    Guard g;
    for (int i = s_count - 1; i >= 0; i--) if (!s_ctrl[i].online) { removeAt(i); n++; }
  }
  bump();
  return n;
}

void netSetMode(uint16_t id, const char* mode, uint32_t timeoutS) {
  Guard g;
  Pend* p = pendFor(id);
  p->mode = true; p->manual = false;
  strlcpy(p->modeName, mode, sizeof(p->modeName));
  p->timeoutS = timeoutS;
}

void netSetManual(uint16_t id, const float* levels, int n) {
  Guard g;
  Pend* p = pendFor(id);
  p->mode = true; p->manual = true;
  p->n = constrain(n, 0, MAX_CH);
  for (int i = 0; i < p->n; i++) p->levels[i] = levels[i];
}

void netSetMaster(uint16_t id, float pct) {
  Guard g;
  Pend* p = pendFor(id);
  p->master = true; p->masterPct = constrain(pct, 0.0f, 100.0f);
}

void netSetChannelOff(uint16_t id, int ch, bool off) {
  if (ch < 0 || ch >= MAX_CH) return;
  {
    Guard g;
    int i = findId(id);
    if (i < 0) return;
    Pend* p = pendFor(id);
    uint8_t b = 1 << ch;
    p->offMask |= b; p->offVal = off ? p->offVal | b : p->offVal & ~b;
    overlayPending(s_ctrl[i]);
  }
  bump();
}

void netSetChannelSync(uint16_t id, int ch, bool sync) {
  if (ch >= MAX_CH) return;
  {
    Guard g;
    int i = findId(id);
    if (i < 0) return;
    Pend* p = pendFor(id);
    uint8_t b = ch >= 0 ? 1 << ch : 0, v = b;
    if (ch < 0)   // all; a disabled channel is never marked: enabled later, it would take over the group
      for (int k = 0; k < s_ctrl[i].st.nch; k++) { b |= 1 << k; if (s_ctrl[i].st.ch[k].enabled) v |= 1 << k; }
    p->syncMask |= b; p->syncVal = (p->syncVal & ~b) | (sync ? v : 0);
    overlayPending(s_ctrl[i]);
  }
  bump();
}

void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned), void (*error)()) {
  s_otaStart = start; s_otaProgress = progress; s_otaError = error;
}
