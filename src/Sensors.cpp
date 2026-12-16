#include "Sensors.h"
#include "Config.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>

static OneWire* s_ow = nullptr;
static DallasTemperature* s_ds = nullptr;
static bool s_present = false, s_pending = false, s_saw85 = false;
static float s_local = NAN, s_extT = NAN, s_extH = NAN;
static uint32_t s_lastReq = 0, s_extAt = 0;
static const uint32_t EXT_STALE_MS = 600000, READ_EVERY_MS = 10000;
static bool extFresh();

// ---- SHT31-D: single-shot reads, high repeatability, no clock stretching (so a long
// cable or a missing sensor never holds the bus). Plain Wire, no library.
static bool s_i2c = false, s_shtPending = false;
static uint8_t s_shtAddr = 0, s_shtFails = 0;
static float s_shtT = NAN, s_shtH = NAN;
static uint32_t s_shtReq = 0;

static uint8_t crc8(const uint8_t* d, int n) {   // Sensirion CRC-8: poly 0x31, init 0xFF
  uint8_t c = 0xFF;
  for (int i = 0; i < n; i++) { c ^= d[i]; for (int b = 0; b < 8; b++) c = c & 0x80 ? (c << 1) ^ 0x31 : c << 1; }
  return c;
}

static bool shtCommand(uint8_t addr, uint16_t cmd) {
  Wire.beginTransmission(addr);
  Wire.write(cmd >> 8); Wire.write(cmd & 0xFF);
  return Wire.endTransmission() == 0;
}

static bool shtFind() {   // 0x44 (ADDR low, the breakout's default) or 0x45
  for (uint8_t a : { (uint8_t)0x44, (uint8_t)0x45 }) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { s_shtAddr = a; log_i("SHT31 found at 0x%02X", a); return true; }
  }
  s_shtAddr = 0;
  return false;
}

// a pin another function already uses: the sensor is skipped rather than fight over it
static bool pinTaken(int pin) {
  if (pin < 0) return false;
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) if (cfg.ch[i].enabled && cfg.ch[i].pin == pin) return true;
  return pin == cfg.relayPin || pin == cfg.knobA || pin == cfg.knobB || pin == cfg.knobBtn;
}

void sensorsBegin() {
  if (cfg.i2cSda >= 0 && cfg.i2cScl >= 0 && cfg.i2cSda != cfg.i2cScl) {
    if (pinTaken(cfg.i2cSda) || pinTaken(cfg.i2cScl)) {
      log_w("SHT31: I2C pins %d/%d are used by something else, sensor off", cfg.i2cSda, cfg.i2cScl);
    } else {
      s_i2c = Wire.begin(cfg.i2cSda, cfg.i2cScl, 100000);   // 100 kHz: fine over ~1 m of cable
      if (s_i2c) { Wire.setTimeOut(50); shtFind(); }
    }
  }
  if (cfg.oneWirePin < 0) return;
  if (s_i2c && (cfg.oneWirePin == cfg.i2cSda || cfg.oneWirePin == cfg.i2cScl)) {
    log_w("1-Wire pin %d is an I2C pin, DS18B20 off", cfg.oneWirePin);
    return;
  }
  if (pinTaken(cfg.oneWirePin)) { log_w("1-Wire pin %d is used by something else, DS18B20 off", cfg.oneWirePin); return; }
  s_ow = new OneWire(cfg.oneWirePin);
  s_ds = new DallasTemperature(s_ow);
  s_ds->begin();
  s_ds->setWaitForConversion(false);
  s_ds->setResolution(11);
  s_present = s_ds->getDS18Count() > 0;
  log_i("DS18B20 sensors: %u", s_ds->getDS18Count());
}

static void shtLoop(uint32_t now) {
  if (!s_i2c) return;
  if (!s_shtPending) {
    if (now - s_shtReq < READ_EVERY_MS && s_shtReq) return;
    s_shtReq = now;
    if (!s_shtAddr && !shtFind()) { s_shtT = s_shtH = NAN; return; }   // plugged in later: found here
    if (shtCommand(s_shtAddr, 0x2400)) s_shtPending = true;           // measure, ~15 ms
    else if (++s_shtFails >= 3) { s_shtT = s_shtH = NAN; s_shtAddr = 0; }
    return;
  }
  if (now - s_shtReq < 20) return;
  s_shtPending = false;
  uint8_t b[6]; int n = 0;
  if (Wire.requestFrom((uint16_t)s_shtAddr, (size_t)6) == 6) while (n < 6 && Wire.available()) b[n++] = Wire.read();
  if (n == 6 && crc8(b, 2) == b[2] && crc8(b + 3, 2) == b[5]) {
    s_shtT = -45.0f + 175.0f * (float)((b[0] << 8) | b[1]) / 65535.0f;
    s_shtH = constrain(100.0f * (float)((b[3] << 8) | b[4]) / 65535.0f, 0.0f, 100.0f);
    s_shtFails = 0;
  } else if (++s_shtFails >= 3) {   // three bad reads in a row: unplugged or broken
    s_shtT = s_shtH = NAN; s_shtAddr = 0;
  }
}

void sensorsLoop() {
  uint32_t now = millis();
  extFresh();   // drops a stale external value
  shtLoop(now);
  if (!s_ds) return;
  if (!s_pending && now - s_lastReq > READ_EVERY_MS) {
    s_ds->requestTemperatures(); s_pending = true; s_lastReq = now;
  } else if (s_pending && now - s_lastReq > 800) {
    s_pending = false;
    float t = s_ds->getTempCByIndex(0);
    if (t == DEVICE_DISCONNECTED_C || t < -50 || t > 125) { s_local = NAN; s_present = false; s_saw85 = false; }
    else if (t == 85.0f && !s_saw85 && !(s_local >= 80.0f)) {
      // 85.0 is the DS18B20's power-on value (brown-out, conversion not run): only believe
      // it when the next reading says the same or the sensor was already that hot.
      s_saw85 = true;
    } else { s_local = t; s_present = true; s_saw85 = (t == 85.0f); }
  }
}

// Cleared once stale, so millis() wrapping round (49.7 days) cannot make it fresh again.
// The web server task posts new values: test and clear in one step, so a post that lands
// in between is never wiped.
static portMUX_TYPE s_extMux = portMUX_INITIALIZER_UNLOCKED;
static bool extFresh() {
  bool fresh;
  portENTER_CRITICAL(&s_extMux);
  if (isnan(s_extT) && isnan(s_extH)) fresh = false;
  else if (millis() - s_extAt < EXT_STALE_MS) fresh = true;
  else { s_extT = s_extH = NAN; fresh = false; }
  portEXIT_CRITICAL(&s_extMux);
  return fresh;
}

bool  sensorLocalPresent() { return !isnan(s_shtT) || s_present; }
float sensorTemperature() {
  if (!isnan(s_shtT)) return s_shtT;
  if (!isnan(s_local)) return s_local;
  if (!isnan(s_extT) && extFresh()) return s_extT;
  return NAN;
}
float sensorHumidity() {
  if (!isnan(s_shtH)) return s_shtH;
  if (!isnan(s_extH) && extFresh()) return s_extH;
  return NAN;
}
float sensorProtectionTemperature() {
  float t = NAN;
  if (!isnan(s_shtT)) t = s_shtT;
  if (!isnan(s_local) && (isnan(t) || s_local > t)) t = s_local;
  if (extFresh() && !isnan(s_extT) && (isnan(t) || s_extT > t)) t = s_extT;
  return t;
}
const char* sensorSource() {
  if (!isnan(s_shtT)) return "sht31";
  if (!isnan(s_local)) return "ds18b20";
  if (!isnan(s_extT) && extFresh()) return "external";
  return nullptr;
}
// A posted value drives thermal protection: refuse ones no sensor could give (a °F value,
// a typo), the same range the DS18B20 path accepts.
bool sensorsSetExternal(float t, float h) {
  if (!isnan(t) && (t < -50.0f || t > 125.0f)) { log_w("external temperature %.1f C ignored (outside -50..125)", t); return false; }
  if (!isnan(h)) h = constrain(h, 0.0f, 100.0f);
  portENTER_CRITICAL(&s_extMux);
  s_extT = t; s_extH = h; s_extAt = millis();
  portEXIT_CRITICAL(&s_extMux);
  return true;
}
