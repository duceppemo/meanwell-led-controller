#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "pins.h"

struct ChannelCfg {
  char  name[16];
  int8_t pin;
  bool  enabled;
  bool  invert;     // true when a direct NPN/MOSFET shorts DIM+ (GPIO high = 0 % output)
  float minPct;     // driver minimum usable level (XLG-AB ~8 %, HLG-C-B ~6 %); 0 % is still "off"
  float maxPct;     // cap, e.g. 80 % to derate a fixture
  float gamma;      // perceptual curve, 1.0 = linear
  bool  moon;       // channel participates in the lunar cycle
  bool  effects;    // channel participates in clouds / lightning
  bool  sync;       // moves with the other synced channels: one schedule, one manual level
  bool  off;        // switched off on its own, in every mode, until switched on again
};

struct Config {
  // device
  char devName[32];
  char hostname[32];
  // wifi
  char ssid[33];
  char pass[65];
  char apPass[65];      // empty = open AP
  // time
  char tz[64];          // POSIX TZ string, e.g. "EST5EDT,M3.2.0,M11.1.0"
  char ntp[64];
  // pwm
  uint16_t pwmFreq;     // Mean Well 3-in-1: 100 Hz .. 3 kHz, keep <= 2 kHz for XLG
  uint8_t  pwmBits;
  // channels
  uint8_t numChannels;
  ChannelCfg ch[MAX_CHANNELS];
  // behaviour
  float master;         // 0..100 global scale
  float slewPctPerSec;  // max change rate of outputs (anti-flicker, soft start)
  float fallbackLevel;  // used while the clock is unknown
  // effects
  bool  lunarEnabled;  float lunarMax;              // max % at full moon
  bool  cloudsEnabled; float cloudDepth; uint16_t cloudMinGap; uint16_t cloudMaxGap; // gap in s
  bool  lightningEnabled;
  // acclimation (new plants / corals): start at acclStart %, reach 100 % after acclDays
  bool  acclEnabled; float acclStart; uint16_t acclDays; uint32_t acclStartEpoch;
  // thermal protection (needs a local sensor or an externally posted temperature)
  float tempDimStart;   // begin dimming above this (C)
  float tempDimFull;    // reach tempDimFloor at this temperature
  float tempDimFloor;   // % of normal level at tempDimFull
  float tempShutdown;   // latch outputs off above this, until T < tempDimStart
  int8_t oneWirePin;            // DS18B20 (-1 = none)
  int8_t i2cSda, i2cScl;         // SHT31-D temperature / humidity sensor (-1 = none)
  // optional mains / DC relay: older HLG-xxxH-B drivers only dim to ~10 %, so a relay
  // gives a true "off" (and kills standby power on any driver). -1 = not used.
  int8_t   relayPin;
  bool     relayActiveLow;
  uint16_t relayOffDelayS; // keep the relay on this long after all channels reach 0
  // rotary encoder knob (-1 = not fitted); pins applied at boot
  int8_t   knobA, knobB, knobBtn;
  float    knobStepPct;     // % per detent before acceleration
  uint8_t  knobDivider;     // quadrature steps per detent: 4 (most EC11) or 2 (half-step)
  bool     knobReverse;
  uint16_t knobTimeoutMin;  // 0 = stay in Manual until the knob is pressed
  // How the web UI and the touch panel show times and temperatures. Display only: the API
  // and every setting stay in 24 h time and degrees Celsius.
  bool clock12;             // 12-hour clock (6:30 PM) instead of 24-hour (18:30)
  bool tempF;               // degrees Fahrenheit instead of Celsius
};

extern Config cfg;

void configDefaults();
bool configLoad();        // NVS, or a config.json left on LittleFS by older firmware
bool configSave();        // NVS: survives web UI (filesystem) updates
void configErase();       // factory reset of settings and schedules
const char* deviceId();   // last two bytes of the Wi-Fi MAC as 4 hex digits, e.g. "A1B2"
// Build target, e.g. "xiao-c3": written into backups, so a restore onto another board type
// can leave the pins alone (the same GPIO number is a different pin there).
const char* boardId();
// Settings the most recent configFromJson() refused or changed, "; "-joined ("" when none).
const char* configWarnings();
// What configLoad() refused or changed in the stored settings at boot ("" when none). Kept
// apart from configWarnings(), which every later configFromJson() overwrites.
const char* configBootWarnings();

// True if `pin` is -1 (unused) or a GPIO this chip can use for that direction. Excludes
// the SPI flash / PSRAM and USB pins: driving those crashes or disconnects the board.
bool pinOk(int pin, bool output);

// Settings and schedules are changed by the web server task and read by loop().
// Hold this lock around either. Recursive, so nested use is fine.
void stateLock();
void stateUnlock();
struct StateGuard { StateGuard() { stateLock(); } ~StateGuard() { stateUnlock(); } };

// True once an NVS write has failed since boot (shown in /api/status).
bool storageFailed();

// Store a JSON document as an NVS blob / read it back. Shared by Config and Schedule.
bool nvsPutJson(const char* ns, const char* key, JsonDocument& doc);
bool nvsGetJson(const char* ns, const char* key, JsonDocument& doc);
void configToJson(JsonObject o, bool includeSecrets);
void configFromJson(JsonObjectConst o);
