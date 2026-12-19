#include "Engine.h"
#include "Config.h"
#include "Schedule.h"
#include "Channels.h"
#include "Effects.h"
#include "TimeKeeper.h"
#include "Sensors.h"

static Mode     s_mode = MODE_AUTO;
static uint32_t s_modeEnd = 0;           // ms, 0 = no timeout
static float    s_manual[MAX_CHANNELS];
static float    s_base[MAX_CHANNELS];     // level before master / acclimation / thermal scaling
static bool     s_knob = false;           // Manual levels currently come from the knob
static float    s_knobRatio[MAX_CHANNELS];
static float    s_knobLevel = 0;          // brightest channel while the knob is in control
static float    s_target[MAX_CHANNELS];
static float    s_output[MAX_CHANNELS];
static float    s_sent[MAX_CHANNELS];     // Manual levels as a client last sent them, -1 = none since
static bool     s_back[MAX_CHANNELS];     // switched on again, still ramping up to its level
static float    s_thermal = 1, s_accl = 1, s_cloud = 1;
static bool     s_shutdown = false, s_flash = false;
static double   s_moon = 0;
static uint32_t s_lastTick = 0;
static uint32_t s_previewStart = 0, s_previewLen = 0;
static float    s_simMinute = 0;
static CloudSim s_clouds;
static LightningSim s_lightning;
static bool     s_relayOn = false;
static int8_t   s_relayPin = -1;
static bool     s_relayActiveLow = false;   // of s_relayPin, kept to switch an old pin off
static bool     s_hadTemp = false;          // a temperature has been read since boot
static float    s_lastThermal = 1;
static uint32_t s_relayOffAt = 0;

bool engineRelayOn() { return s_relayOn; }

static void relayWrite(bool on) {
  s_relayOn = on;
  if (s_relayPin >= 0) digitalWrite(s_relayPin, (on != s_relayActiveLow) ? HIGH : LOW);
}

// Synced channels act as one light: they follow the schedule of the first of them (the
// leader) and share one manual level. Each keeps its own pin, min / max, gamma, effects and
// off switch, so drivers with different minimums still match. The other channels' own
// schedules stay stored and apply again once they leave the group.
static bool synced(uint8_t i) { return i < cfg.numChannels && cfg.ch[i].enabled && cfg.ch[i].sync; }
static int8_t syncLeader() {
  for (uint8_t i = 0; i < cfg.numChannels; i++) if (synced(i)) return i;
  return -1;
}

void engineChannelsChanged() {
  for (float& v : s_sent) v = -1;
  int8_t lead = syncLeader();
  for (uint8_t i = 0; i < cfg.numChannels; i++) if (synced(i)) { s_manual[i] = s_manual[lead]; s_knobRatio[i] = s_knobRatio[lead]; }
  if (!s_knob) return;
  // The knob is in control: its level is that of the brightest channel that is on, which may
  // be another one now. Without this it could stop short of 100 %.
  float mx = 0;
  for (uint8_t i = 0; i < cfg.numChannels; i++) {
    if (s_knobLevel > 0.01f) s_knobRatio[i] = s_manual[i] / s_knobLevel;
    if (cfg.ch[i].enabled && !cfg.ch[i].off) mx = max(mx, s_knobRatio[i]);
  }
  if (mx < 0.001f) return;
  s_knobLevel *= mx;
  for (uint8_t i = 0; i < cfg.numChannels; i++) s_knobRatio[i] /= mx;
}

void engineConfigChanged() {
  engineChannelsChanged();
  s_clouds.setParams(cfg.cloudDepth, cfg.cloudMinGap, cfg.cloudMaxGap);
  if (cfg.relayPin != s_relayPin || cfg.relayActiveLow != s_relayActiveLow) {
    // leave a pin that is no longer the relay pin switched off, not stuck in its last state
    if (s_relayPin >= 0 && s_relayPin != cfg.relayPin) digitalWrite(s_relayPin, s_relayActiveLow ? HIGH : LOW);
    s_relayPin = cfg.relayPin;
    s_relayActiveLow = cfg.relayActiveLow;
    if (s_relayPin >= 0) { pinMode(s_relayPin, OUTPUT); relayWrite(s_relayOn); }
  }
}

static void relayLoop(uint32_t now, bool anyOn) {
  if (anyOn) { s_relayOffAt = 0; if (!s_relayOn) relayWrite(true); return; }
  if (s_relayOffAt == 0) s_relayOffAt = now + cfg.relayOffDelayS * 1000UL;
  if (s_relayOn && (int32_t)(now - s_relayOffAt) >= 0) relayWrite(false);
}

void engineBegin() {
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) { s_manual[i] = 0; s_base[i] = 0; s_target[i] = 0; s_output[i] = 0; s_knobRatio[i] = 0; s_back[i] = false; }
  engineConfigChanged();
  s_lastTick = millis();
}

void engineSetMode(Mode m, uint32_t timeoutS) {
  if (m != MODE_MANUAL || s_mode != MODE_MANUAL) for (float& v : s_sent) v = -1;
  s_mode = m;
  s_knob = false;
  timeoutS = min<uint32_t>(timeoutS, 7UL * 86400UL);   // keeps the wrap-safe comparison valid
  s_modeEnd = timeoutS ? millis() + timeoutS * 1000UL : 0;
  if (timeoutS && s_modeEnd == 0) s_modeEnd = 1;       // 0 means "no timeout"
}

// Clients send the level of every channel. For the synced ones, the one that was moved sets
// the level of all, so a client that knows nothing about syncing can still move any of them.
// That is the one furthest from the current level (over 0.5 %, as clients round), but not one
// that only repeats what was sent before: such a client keeps sending the old level of the
// channels it did not move.
void engineSetManual(const float* levels, uint8_t n) {
  n = min<uint8_t>(n, MAX_CHANNELS);
  bool manual = s_mode == MODE_MANUAL;
  int8_t pick = -1; float most = 0.5f;
  for (uint8_t i = 0; i < n; i++) {
    if (!synced(i)) continue;
    float d = fabsf(levels[i] - (manual ? s_manual[i] : s_base[i]));
    if (d > most && !(manual && fabsf(levels[i] - s_sent[i]) < 0.05f)) { most = d; pick = i; }
  }
  for (uint8_t i = 0; i < n && pick < 0; i++)   // nothing moved: the level they already have
    if (synced(i) && fabsf(levels[i] - (manual ? s_manual[i] : s_base[i])) <= 0.5f) pick = i;
  for (uint8_t i = 0; i < n && pick < 0; i++) if (synced(i)) pick = i;
  for (uint8_t i = 0; i < n; i++) s_manual[i] = constrain(levels[i], 0.0f, 100.0f);
  if (pick >= 0) {
    float v = s_manual[pick];
    for (uint8_t i = 0; i < cfg.numChannels; i++) if (synced(i)) s_manual[i] = v;
  }
  s_knob = false;
  if (!manual) engineSetMode(MODE_MANUAL, 0);
  for (uint8_t i = 0; i < n; i++) s_sent[i] = levels[i];
}

// The knob moves all enabled channels together and keeps their ratio, so a
// multi-channel spectrum is dimmed, not re-mixed. Ratios are captured when the knob
// takes over; if everything was dark, all channels come up equally.
// It starts from what the light shows right now (the slewed output, with master,
// acclimation and thermal scaling taken back out), not from where it was heading:
// otherwise the first click during a slow fade jumps straight to the fade's end.
// A channel that is switched off, or was just switched on and is still ramping up, counts
// with the level it is meant to have, so it comes back in step. In Off that level is not
// known: it comes up with the brightest. Synced channels stay equal.
void engineKnobTurn(float deltaPct) {
  if (s_mode != MODE_MANUAL || !s_knob) {
    float seen[MAX_CHANNELS];   // -1 = not known
    float scale = (cfg.master / 100.0f) * s_accl * (s_mode == MODE_OFF ? 1.0f : s_thermal);
    bool anyOn = false;
    for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
      bool hidden = cfg.ch[i].off || s_back[i];
      seen[i] = hidden && s_mode == MODE_OFF ? -1.0f
              : hidden || scale <= 0.01f ? s_base[i] : constrain(s_output[i] / scale, 0.0f, 100.0f);
      anyOn |= i < cfg.numChannels && cfg.ch[i].enabled && !cfg.ch[i].off;
    }
    int8_t lead = syncLeader();   // or the first synced one that is on
    for (uint8_t i = 0; i < cfg.numChannels; i++) if (synced(i) && !cfg.ch[i].off && seen[i] >= 0) { lead = i; break; }
    if (lead >= 0) {
      float v = seen[lead];
      for (uint8_t i = 0; i < cfg.numChannels; i++) if (synced(i)) seen[i] = v;
    }
    // the brightest one that is on; with all of them switched off, the brightest
    float mx = 0;
    for (uint8_t i = 0; i < cfg.numChannels; i++) if (cfg.ch[i].enabled && (!anyOn || !cfg.ch[i].off)) mx = max(mx, seen[i]);
    for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
      bool on = i < cfg.numChannels && cfg.ch[i].enabled;
      s_knobRatio[i] = !on ? 0.0f : (mx > 0.01f && seen[i] >= 0 ? seen[i] / mx : 1.0f);
    }
    s_knobLevel = mx;
  }
  for (float& v : s_sent) v = -1;
  s_knobLevel = constrain(s_knobLevel + deltaPct, 0.0f, 100.0f);
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) s_manual[i] = constrain(s_knobRatio[i] * s_knobLevel, 0.0f, 100.0f);
  engineSetMode(MODE_MANUAL, (uint32_t)cfg.knobTimeoutMin * 60UL);   // each click restarts the timeout
  s_knob = true;
}

void engineKnobPress() {
  engineSetMode(MODE_AUTO);
}

void engineStartPreview(uint16_t seconds) {
  s_previewStart = millis(); s_previewLen = max<uint32_t>(seconds, 10) * 1000UL;
  s_mode = MODE_PREVIEW; s_modeEnd = 0; s_knob = false;
}

void engineTriggerStorm(uint16_t seconds) { s_lightning.start(seconds); }
void engineStopStorm() { s_lightning.stop(); }

// A missing reading (sensor unplugged, CRC error, external value gone stale) holds the
// last state: a latched shutdown stays latched and derating stays where it was, so losing
// the sensor never sends a hot fixture back to full power. Without any reading since
// boot there is no thermal control at all.
static float thermalFactor() {
  float t = sensorProtectionTemperature();
  if (isnan(t)) return s_hadTemp ? (s_shutdown ? 0.0f : s_lastThermal) : 1.0f;
  s_hadTemp = true;
  if (t >= cfg.tempShutdown) s_shutdown = true;
  if (s_shutdown && t < cfg.tempDimStart) s_shutdown = false;
  float f;
  if (s_shutdown) f = 0.0f;
  else if (t <= cfg.tempDimStart) f = 1.0f;
  else if (t >= cfg.tempDimFull || cfg.tempDimFull <= cfg.tempDimStart) f = cfg.tempDimFloor / 100.0f;
  else f = 1.0f - (t - cfg.tempDimStart) / (cfg.tempDimFull - cfg.tempDimStart) * (1.0f - cfg.tempDimFloor / 100.0f);
  if (!s_shutdown) s_lastThermal = f;
  return f;
}

// startEpoch 0: never started (older firmware let Enabled be ticked without a start), so
// full level, as before. 1 = "start when the clock is known": hold the start level until
// then, and count from that moment. 2..EPOCH_VALID-1 is an uptime that 0.3.4's "Start now"
// stored before the clock was set: that acclimation began long ago and cannot be placed in
// time, so it counts as finished rather than starting over at the low level.
static const uint32_t EPOCH_VALID = 1600000000UL;   // 2020-09: anything earlier is uptime
static float acclFactor() {
  if (!cfg.acclEnabled) return 1.0f;
  time_t now = timeNow();
  if (cfg.acclStartEpoch == 0) return 1.0f;   // enabled but never started (0.3.4 and older)
  if (cfg.acclStartEpoch != 1 && cfg.acclStartEpoch < EPOCH_VALID) return 1.0f;   // legacy uptime
  if (cfg.acclStartEpoch == 1) {              // waiting for the clock
    if (!timeKnown() || (uint32_t)now < EPOCH_VALID) return cfg.acclStart / 100.0f;
    cfg.acclStartEpoch = (uint32_t)now;
    configSave();                         // once: the start must survive a reboot
  }
  float days = ((float)now - (float)cfg.acclStartEpoch) / 86400.0f;
  float p = constrain(days / (float)cfg.acclDays, 0.0f, 1.0f);
  return cfg.acclStart / 100.0f + (1.0f - cfg.acclStart / 100.0f) * p;
}

void engineLoop() {
  uint32_t now = millis();
  if (now - s_lastTick < 50) return;
  StateGuard guard;   // cfg and profiles may be changed by the web task
  float dt = (now - s_lastTick) / 1000.0f;
  s_lastTick = now;

  if (s_modeEnd && (int32_t)(now - s_modeEnd) >= 0) { s_mode = MODE_AUTO; s_modeEnd = 0; s_knob = false; }
  if (s_mode == MODE_PREVIEW && now - s_previewStart >= s_previewLen) s_mode = MODE_AUTO;

  s_thermal = thermalFactor();
  s_accl    = acclFactor();
  s_cloud   = cfg.cloudsEnabled ? s_clouds.factor(now) : 1.0f;
  s_flash   = cfg.lightningEnabled && s_lightning.flashOn(now);
  s_moon    = moonIllumination(timeNow());

  const Profile& pr = profiles.p[profiles.active];
  float minute;
  bool clockOk = timeKnown();
  if (s_mode == MODE_PREVIEW) {
    s_simMinute = 1440.0f * (float)(now - s_previewStart) / (float)s_previewLen;
    minute = s_simMinute;
  } else {
    minute = timeMinuteOfDay();
  }

  bool anyOn = false;
  int8_t lead = syncLeader();
  for (uint8_t i = 0; i < cfg.numChannels; i++) {
    const ChannelCfg& c = cfg.ch[i];
    float lvl = 0;
    switch (s_mode) {
      case MODE_OFF:    lvl = 0; break;
      case MODE_MANUAL: lvl = s_manual[i]; break;
      case MODE_PREVIEW:
      case MODE_AUTO:
        lvl = (clockOk || s_mode == MODE_PREVIEW) ? scheduleLevelAt(pr.ch[synced(i) ? lead : i], minute, pr.smooth) : cfg.fallbackLevel;
        if (c.effects) lvl *= s_cloud;
        if (cfg.lunarEnabled && c.moon) {
          float moonLvl = cfg.lunarMax * (float)s_moon;
          if (moonLvl > lvl) lvl = moonLvl;
        }
        break;
    }
    s_base[i] = lvl;
    lvl *= (cfg.master / 100.0f) * s_accl;
    if (s_mode != MODE_OFF) lvl *= s_thermal;
    if (c.off) lvl = 0;   // after s_base, which keeps the level it will come back to
    s_target[i] = constrain(lvl, 0.0f, 100.0f);

    // slew limit (bypassed for preview, thermal shutdown and the knob, which must answer
    // each click at once to feel connected to the light)
    float step = cfg.slewPctPerSec * dt;
    bool instant = s_mode == MODE_PREVIEW || s_shutdown || (s_mode == MODE_MANUAL && s_knob);
    if (instant || fabsf(s_target[i] - s_output[i]) <= step) s_output[i] = s_target[i];
    else s_output[i] += (s_target[i] > s_output[i]) ? step : -step;
    if (c.off) s_back[i] = true;
    else if (s_output[i] == s_target[i]) s_back[i] = false;
    // A lightning pulse only overrides what is written to the driver: the slewed level
    // stays where it was, so the light drops straight back when the pulse ends.
    bool flash = s_flash && c.effects && !c.off && s_mode != MODE_OFF && !s_shutdown;
    channelWrite(i, flash ? 100.0f * s_thermal : s_output[i]);   // derating applies to flashes too
    if (c.enabled && (flash || s_output[i] > 0.0f || s_target[i] > 0.0f)) anyOn = true;
  }
  relayLoop(now, anyOn);
}

void engineStatusJson(JsonObject o) {
  static const char* names[] = { "auto", "manual", "off", "preview" };
  o["mode"] = names[s_mode];
  o["manualSource"] = s_knob ? "knob" : "web";
  o["modeTimeoutS"] = s_modeEnd ? (int32_t)(s_modeEnd - millis()) / 1000 : 0;
  o["profile"] = profiles.p[profiles.active].name;
  o["profileIndex"] = profiles.active;
  o["thermal"] = s_thermal; o["acclimation"] = s_accl; o["cloud"] = s_cloud;
  o["shutdown"] = s_shutdown; o["flash"] = s_flash; o["relay"] = s_relayOn;
  o["stormS"] = s_lightning.remainingS(millis());
  o["moon"] = s_moon;
  o["moonPhase"] = moonPhase(timeNow());
  if (s_mode == MODE_PREVIEW) o["simMinute"] = s_simMinute;
  JsonArray ch = o["channels"].to<JsonArray>();
  for (uint8_t i = 0; i < cfg.numChannels; i++) {
    JsonObject j = ch.add<JsonObject>();
    j["name"] = cfg.ch[i].name; j["enabled"] = cfg.ch[i].enabled;
    j["target"] = s_target[i]; j["output"] = s_output[i]; j["driver"] = channelDriverPct(i);
    j["manual"] = s_manual[i];
    j["sync"] = cfg.ch[i].sync; j["off"] = cfg.ch[i].off;
    j["base"] = s_base[i];   // level before master / acclimation / thermal, e.g. to seed Manual
  }
}
