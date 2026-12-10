#include "Config.h"
#include "Schedule.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <soc/soc_caps.h>
#include <sdkconfig.h>

Config cfg;
// Settings and schedules live in NVS, not on LittleFS: LittleFS only holds the web UI,
// so uploading a new UI image can never erase them.
static const char* NVS_NS = "cfg";
static const char* LEGACY_PATH = "/config.json";   // where firmware before 2026-12 kept them

const char* deviceId() {
  static char id[5] = "";
  if (!id[0]) {
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);   // eFuse base MAC: valid before Wi-Fi starts
    snprintf(id, sizeof(id), "%02X%02X", mac[4], mac[5]);
  }
  return id;
}

static SemaphoreHandle_t s_lock = nullptr;
void stateLock() {
  if (!s_lock) s_lock = xSemaphoreCreateRecursiveMutex();   // first call is in setup(), before any task
  xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
}
void stateUnlock() { xSemaphoreGiveRecursive(s_lock); }

static bool s_storageFailed = false;
bool storageFailed() { return s_storageFailed; }

bool pinOk(int pin, bool output) {
  if (pin == -1) return true;
  if (pin < 0 || pin >= SOC_GPIO_PIN_COUNT) return false;
  uint64_t mask = output ? (uint64_t)SOC_GPIO_VALID_OUTPUT_GPIO_MASK : (uint64_t)SOC_GPIO_VALID_GPIO_MASK;
  if (!((1ULL << pin) & mask)) return false;
#if CONFIG_IDF_TARGET_ESP32
  if (pin >= 6 && pin <= 11) return false;                 // SPI flash
#elif CONFIG_IDF_TARGET_ESP32C3
  if (pin >= 12 && pin <= 17) return false;                // SPI flash
  if (pin == 18 || pin == 19) return false;                // USB
#elif CONFIG_IDF_TARGET_ESP32S3
  if (pin >= 26 && pin <= 37) return false;                // SPI flash, octal PSRAM on R8 modules
  if (pin == 19 || pin == 20) return false;                // USB
#endif
  return true;
}

// Pin from JSON: keep the current value when the new one is missing or not usable, so a
// backup from another board type cannot put a flash pin into service and crash the board.
static int8_t pinFrom(JsonVariantConst v, int8_t cur, bool output, const char* what) {
  if (!v.is<int>()) return cur;
  int p = v.as<int>();
  if (!pinOk(p, output)) { log_w("%s: GPIO %d is not usable on this chip, keeping %d", what, p, cur); return cur; }
  return (int8_t)p;
}

bool nvsPutJson(const char* ns, const char* key, JsonDocument& doc) {
  size_t len = measureJson(doc);
  char* buf = (char*)malloc(len + 1);
  if (!buf) return false;
  serializeJson(doc, buf, len + 1);
  Preferences p;
  bool ok = p.begin(ns, false) && p.putBytes(key, buf, len) == len;
  p.end();
  free(buf);
  if (!ok) { log_e("NVS write %s/%s (%u bytes) failed", ns, key, (unsigned)len); s_storageFailed = true; }
  return ok;
}

bool nvsGetJson(const char* ns, const char* key, JsonDocument& doc) {
  Preferences p;
  // read-write: a read-only open of a namespace that does not exist yet logs an error
  if (!p.begin(ns, false)) return false;
  size_t len = p.isKey(key) ? p.getBytesLength(key) : 0;
  bool ok = false;
  if (len) {
    char* buf = (char*)malloc(len);
    if (buf && p.getBytes(key, buf, len) == len) {
      DeserializationError err = deserializeJson(doc, buf, len);
      if (err) log_e("NVS %s/%s parse error: %s", ns, key, err.c_str());
      ok = !err;
    }
    free(buf);
  }
  p.end();
  return ok;
}

static void setStr(char* dst, size_t n, JsonVariantConst v) {
  if (v.is<const char*>()) strlcpy(dst, v.as<const char*>(), n);
}

void configDefaults() {
  memset(&cfg, 0, sizeof(cfg));
  strlcpy(cfg.devName, "LED Controller", sizeof(cfg.devName));
  snprintf(cfg.hostname, sizeof(cfg.hostname), "ledctrl-%s", deviceId());   // unique per board
  strlcpy(cfg.tz, "EST5EDT,M3.2.0,M11.1.0", sizeof(cfg.tz));
  strlcpy(cfg.ntp, "pool.ntp.org", sizeof(cfg.ntp));
  cfg.pwmFreq = 1000;
  cfg.pwmBits = 12;
  const int8_t pins[] = DEFAULT_CH_PINS;
  cfg.numChannels = DEFAULT_NUM_CHANNELS;
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
    ChannelCfg& c = cfg.ch[i];
    snprintf(c.name, sizeof(c.name), "Channel %u", i + 1);
    c.pin = pins[i];
    c.enabled = i < cfg.numChannels;
    c.invert = DEFAULT_INVERT;
    c.minPct = 8;
    c.maxPct = 100;
    c.gamma = 1.0f;
    c.moon = false;
    c.effects = true;
  }
  cfg.master = 100;
  cfg.slewPctPerSec = 5;
  cfg.fallbackLevel = 50;
  cfg.lunarEnabled = false;  cfg.lunarMax = 5;
  cfg.cloudsEnabled = false; cfg.cloudDepth = 30; cfg.cloudMinGap = 60; cfg.cloudMaxGap = 600;
  cfg.lightningEnabled = false;
  cfg.acclEnabled = false; cfg.acclStart = 50; cfg.acclDays = 14; cfg.acclStartEpoch = 0;
  cfg.tempDimStart = 45; cfg.tempDimFull = 55; cfg.tempDimFloor = 30; cfg.tempShutdown = 65;
  cfg.oneWirePin = PIN_ONEWIRE;
  cfg.i2cSda = PIN_I2C_SDA; cfg.i2cScl = PIN_I2C_SCL;
  cfg.relayPin = -1; cfg.relayActiveLow = false; cfg.relayOffDelayS = 60;
  cfg.knobA = DEFAULT_KNOB_A; cfg.knobB = DEFAULT_KNOB_B; cfg.knobBtn = DEFAULT_KNOB_BTN;
  cfg.knobStepPct = 2; cfg.knobDivider = 4; cfg.knobReverse = false; cfg.knobTimeoutMin = 0;
  cfg.clock12 = false; cfg.tempF = false;
}

void configToJson(JsonObject o, bool includeSecrets) {
  JsonObject d = o["device"].to<JsonObject>();
  d["name"] = cfg.devName; d["hostname"] = cfg.hostname;
  JsonObject w = o["wifi"].to<JsonObject>();
  w["ssid"] = cfg.ssid;
  w["pass"] = includeSecrets ? cfg.pass : (cfg.pass[0] ? "********" : "");
  w["apPass"] = includeSecrets ? cfg.apPass : (cfg.apPass[0] ? "********" : "");
  JsonObject t = o["time"].to<JsonObject>();
  t["tz"] = cfg.tz; t["ntp"] = cfg.ntp;
  JsonObject p = o["pwm"].to<JsonObject>();
  p["freq"] = cfg.pwmFreq; p["bits"] = cfg.pwmBits;
  o["numChannels"] = cfg.numChannels;
  JsonArray chs = o["channels"].to<JsonArray>();
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
    const ChannelCfg& c = cfg.ch[i];
    JsonObject j = chs.add<JsonObject>();
    j["name"] = c.name; j["pin"] = c.pin; j["enabled"] = c.enabled; j["invert"] = c.invert;
    j["min"] = c.minPct; j["max"] = c.maxPct; j["gamma"] = c.gamma;
    j["moon"] = c.moon; j["effects"] = c.effects;
  }
  o["master"] = cfg.master;
  o["slew"] = cfg.slewPctPerSec;
  o["fallbackLevel"] = cfg.fallbackLevel;
  JsonObject e = o["effects"].to<JsonObject>();
  JsonObject l = e["lunar"].to<JsonObject>();   l["enabled"] = cfg.lunarEnabled; l["max"] = cfg.lunarMax;
  JsonObject c = e["clouds"].to<JsonObject>();  c["enabled"] = cfg.cloudsEnabled; c["depth"] = cfg.cloudDepth;
  c["minGap"] = cfg.cloudMinGap; c["maxGap"] = cfg.cloudMaxGap;
  JsonObject li = e["lightning"].to<JsonObject>(); li["enabled"] = cfg.lightningEnabled;
  JsonObject a = o["acclimation"].to<JsonObject>();
  a["enabled"] = cfg.acclEnabled; a["start"] = cfg.acclStart; a["days"] = cfg.acclDays; a["startEpoch"] = cfg.acclStartEpoch;
  JsonObject pr = o["protection"].to<JsonObject>();
  pr["dimStart"] = cfg.tempDimStart; pr["dimFull"] = cfg.tempDimFull; pr["dimFloor"] = cfg.tempDimFloor; pr["shutdown"] = cfg.tempShutdown;
  JsonObject s = o["sensors"].to<JsonObject>();
  s["oneWirePin"] = cfg.oneWirePin;
  s["i2cSda"] = cfg.i2cSda; s["i2cScl"] = cfg.i2cScl;
  JsonObject r = o["relay"].to<JsonObject>();
  r["pin"] = cfg.relayPin; r["activeLow"] = cfg.relayActiveLow; r["offDelay"] = cfg.relayOffDelayS;
  JsonObject k = o["knob"].to<JsonObject>();
  k["a"] = cfg.knobA; k["b"] = cfg.knobB; k["btn"] = cfg.knobBtn;
  k["step"] = cfg.knobStepPct; k["div"] = cfg.knobDivider; k["reverse"] = cfg.knobReverse;
  k["timeoutMin"] = cfg.knobTimeoutMin;
  JsonObject u = o["units"].to<JsonObject>();
  u["clock"] = cfg.clock12 ? "12h" : "24h"; u["temp"] = cfg.tempF ? "F" : "C";
}

void configFromJson(JsonObjectConst o) {
  JsonObjectConst d = o["device"];
  setStr(cfg.devName, sizeof(cfg.devName), d["name"]);
  setStr(cfg.hostname, sizeof(cfg.hostname), d["hostname"]);
  JsonObjectConst w = o["wifi"];
  setStr(cfg.ssid, sizeof(cfg.ssid), w["ssid"]);
  if (w["pass"].is<const char*>() && strcmp(w["pass"], "********") != 0) setStr(cfg.pass, sizeof(cfg.pass), w["pass"]);
  if (w["apPass"].is<const char*>() && strcmp(w["apPass"], "********") != 0) {
    size_t n = strlen(w["apPass"].as<const char*>());
    // WPA2 needs 8-63 characters; a shorter one would stop the access point from starting
    if (n == 0 || (n >= 8 && n <= 63)) setStr(cfg.apPass, sizeof(cfg.apPass), w["apPass"]);
    else log_w("AP password must be empty or 8-63 characters, kept the old one");
  }
  JsonObjectConst t = o["time"];
  setStr(cfg.tz, sizeof(cfg.tz), t["tz"]);
  setStr(cfg.ntp, sizeof(cfg.ntp), t["ntp"]);
  JsonObjectConst p = o["pwm"];
  cfg.pwmFreq = constrain((int)(p["freq"] | (int)cfg.pwmFreq), 100, 3000);
  cfg.pwmBits = constrain((int)(p["bits"] | (int)cfg.pwmBits), 8, 14);
  cfg.numChannels = constrain((int)(o["numChannels"] | (int)cfg.numChannels), 1, MAX_CHANNELS);
  JsonArrayConst chs = o["channels"];
  uint8_t i = 0;
  for (JsonObjectConst j : chs) {
    if (i >= MAX_CHANNELS) break;
    ChannelCfg& c = cfg.ch[i];
    setStr(c.name, sizeof(c.name), j["name"]);
    c.pin = pinFrom(j["pin"], c.pin, true, "channel pin");
    c.enabled = j["enabled"] | c.enabled;
    c.invert = j["invert"] | c.invert;
    c.minPct = constrain((float)(j["min"] | c.minPct), 0.0f, 100.0f);
    c.maxPct = constrain((float)(j["max"] | c.maxPct), 0.0f, 100.0f);
    c.gamma = constrain((float)(j["gamma"] | c.gamma), 0.2f, 4.0f);
    c.moon = j["moon"] | c.moon;
    c.effects = j["effects"] | c.effects;
    i++;
  }
  cfg.master = constrain((float)(o["master"] | cfg.master), 0.0f, 100.0f);
  cfg.slewPctPerSec = constrain((float)(o["slew"] | cfg.slewPctPerSec), 0.1f, 1000.0f);
  cfg.fallbackLevel = constrain((float)(o["fallbackLevel"] | cfg.fallbackLevel), 0.0f, 100.0f);
  JsonObjectConst e = o["effects"];
  cfg.lunarEnabled = e["lunar"]["enabled"] | cfg.lunarEnabled;
  cfg.lunarMax = constrain((float)(e["lunar"]["max"] | cfg.lunarMax), 0.0f, 100.0f);
  cfg.cloudsEnabled = e["clouds"]["enabled"] | cfg.cloudsEnabled;
  cfg.cloudDepth = constrain((float)(e["clouds"]["depth"] | cfg.cloudDepth), 0.0f, 100.0f);
  cfg.cloudMinGap = constrain((int)(e["clouds"]["minGap"] | (int)cfg.cloudMinGap), 5, 7200);
  cfg.cloudMaxGap = constrain((int)(e["clouds"]["maxGap"] | (int)cfg.cloudMaxGap), (int)cfg.cloudMinGap, 7200);
  cfg.lightningEnabled = e["lightning"]["enabled"] | cfg.lightningEnabled;
  JsonObjectConst a = o["acclimation"];
  cfg.acclEnabled = a["enabled"] | cfg.acclEnabled;
  cfg.acclStart = constrain((float)(a["start"] | cfg.acclStart), 0.0f, 100.0f);
  cfg.acclDays = constrain((int)(a["days"] | (int)cfg.acclDays), 1, 365);
  cfg.acclStartEpoch = a["startEpoch"] | cfg.acclStartEpoch;
  JsonObjectConst pr = o["protection"];
  cfg.tempDimStart = constrain((float)(pr["dimStart"] | cfg.tempDimStart), 0.0f, 150.0f);
  cfg.tempDimFull = constrain((float)(pr["dimFull"] | cfg.tempDimFull), 0.0f, 150.0f);
  cfg.tempDimFloor = constrain((float)(pr["dimFloor"] | cfg.tempDimFloor), 0.0f, 100.0f);
  cfg.tempShutdown = constrain((float)(pr["shutdown"] | cfg.tempShutdown), 0.0f, 150.0f);
  // keep start < full <= shutdown, otherwise the latch would set and clear in one step
  if (cfg.tempDimFull <= cfg.tempDimStart) cfg.tempDimFull = cfg.tempDimStart + 1.0f;
  if (cfg.tempShutdown < cfg.tempDimFull) cfg.tempShutdown = cfg.tempDimFull;
  cfg.oneWirePin = pinFrom(o["sensors"]["oneWirePin"], cfg.oneWirePin, true, "1-Wire pin");
  cfg.i2cSda = pinFrom(o["sensors"]["i2cSda"], cfg.i2cSda, true, "I2C SDA");
  cfg.i2cScl = pinFrom(o["sensors"]["i2cScl"], cfg.i2cScl, true, "I2C SCL");
  JsonObjectConst r = o["relay"];
  cfg.relayPin = pinFrom(r["pin"], cfg.relayPin, true, "relay pin");
  cfg.relayActiveLow = r["activeLow"] | cfg.relayActiveLow;
  cfg.relayOffDelayS = constrain((int)(r["offDelay"] | (int)cfg.relayOffDelayS), 0, 3600);
  JsonObjectConst k = o["knob"];
  cfg.knobA = pinFrom(k["a"], cfg.knobA, false, "knob A");
  cfg.knobB = pinFrom(k["b"], cfg.knobB, false, "knob B");
  cfg.knobBtn = pinFrom(k["btn"], cfg.knobBtn, false, "knob button");
  cfg.knobStepPct = constrain((float)(k["step"] | cfg.knobStepPct), 0.5f, 25.0f);
  int div = k["div"] | (int)cfg.knobDivider;
  cfg.knobDivider = (div == 1 || div == 2) ? div : 4;
  cfg.knobReverse = k["reverse"] | cfg.knobReverse;
  cfg.knobTimeoutMin = constrain((int)(k["timeoutMin"] | (int)cfg.knobTimeoutMin), 0, 1440);
  JsonObjectConst u = o["units"];
  if (u["clock"].is<const char*>()) cfg.clock12 = !strcmp(u["clock"], "12h");
  if (u["temp"].is<const char*>()) cfg.tempF = !strcmp(u["temp"], "F");
}

bool configLoad() {
  configDefaults();
  JsonDocument doc;
  if (nvsGetJson(NVS_NS, "json", doc)) {
    configFromJson(doc.as<JsonObjectConst>());
    return true;
  }
  // one-time migration from older firmware, which kept the settings on LittleFS
  File f = LittleFS.open(LEGACY_PATH, "r");
  if (!f) { log_w("no config, using defaults"); return false; }
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) { log_e("config parse error: %s", err.c_str()); return false; }
  configFromJson(doc.as<JsonObjectConst>());
  if (configSave()) { LittleFS.remove(LEGACY_PATH); log_w("config moved from LittleFS to NVS"); }
  return true;
}

bool configSave() {
  JsonDocument doc;
  configToJson(doc.to<JsonObject>(), true);
  return nvsPutJson(NVS_NS, "json", doc);
}

void configErase() {
  Preferences p;
  if (p.begin(NVS_NS, false)) { p.clear(); p.end(); }
  profilesErase();
  LittleFS.remove(LEGACY_PATH);
}
