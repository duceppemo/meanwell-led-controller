#include "Channels.h"

static float    s_driverPct[MAX_CHANNELS];
static int8_t   s_attachedPin[MAX_CHANNELS];
static bool     s_attachedInv[MAX_CHANNELS];
static uint32_t s_maxDuty = 4095;

// Everything the PWM setup depends on. channelsReconfigure() skips the detach / re-attach
// (which blanks every output for a moment) when a settings save did not change it.
struct HwSig {
  uint32_t freq; uint8_t bits, num;
  int8_t pin[MAX_CHANNELS]; bool en[MAX_CHANNELS], inv[MAX_CHANNELS];
  int8_t relay, oneWire, i2cSda, i2cScl, knobA, knobB, knobBtn;
};
static HwSig s_applied;
static bool  s_haveApplied = false;
static HwSig currentSig() {
  HwSig s; memset(&s, 0, sizeof(s));
  s.freq = cfg.pwmFreq; s.bits = cfg.pwmBits; s.num = cfg.numChannels;
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) { s.pin[i] = cfg.ch[i].pin; s.en[i] = cfg.ch[i].enabled; s.inv[i] = cfg.ch[i].invert; }
  s.relay = cfg.relayPin; s.oneWire = cfg.oneWirePin; s.i2cSda = cfg.i2cSda; s.i2cScl = cfg.i2cScl; s.knobA = cfg.knobA; s.knobB = cfg.knobB; s.knobBtn = cfg.knobBtn;
  return s;
}

static void detachAll() {
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
    if (s_attachedPin[i] >= 0) { ledcDetach(s_attachedPin[i]); s_attachedPin[i] = -1; }
    s_driverPct[i] = 0;
  }
}

// A disabled / unused channel pin must not float: with an open-collector stage a
// floating GPIO means the transistor is off and the driver runs at 100 %.
static bool pinReserved(int8_t pin) {
  if (pin == cfg.relayPin || pin == cfg.oneWirePin || pin == PIN_BUTTON || pin == PIN_STATUS_LED) return true;
  if (pin == cfg.i2cSda || pin == cfg.i2cScl) return true;   // driving them would stop the I2C bus
  if (pin == cfg.knobA || pin == cfg.knobB || pin == cfg.knobBtn) return true;
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) if (s_attachedPin[i] == pin) return true;
  return false;
}
static void parkUnusedPins() {
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
    const ChannelCfg& c = cfg.ch[i];
    if (s_attachedPin[i] >= 0 || c.pin < 0 || !pinOk(c.pin, true) || pinReserved(c.pin)) continue;
    pinMode(c.pin, OUTPUT);
    digitalWrite(c.pin, c.invert ? HIGH : LOW);
  }
}

void channelsReconfigure() {
  HwSig sig = currentSig();
  if (s_haveApplied && memcmp(&sig, &s_applied, sizeof(sig)) == 0) return;   // nothing to redo
  s_applied = sig; s_haveApplied = true;

  int8_t oldPin[MAX_CHANNELS]; bool oldInv[MAX_CHANNELS];
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) { oldPin[i] = s_attachedPin[i]; oldInv[i] = s_attachedInv[i]; }
  detachAll();
  s_maxDuty = (1UL << cfg.pwmBits) - 1;
  for (uint8_t i = 0; i < cfg.numChannels; i++) {
    const ChannelCfg& c = cfg.ch[i];
    if (!c.enabled || c.pin < 0) continue;
    if (!pinOk(c.pin, true)) { log_e("ch%u pin %d is not usable on this chip", i, c.pin); continue; }
    if (c.pin == cfg.knobA || c.pin == cfg.knobB || c.pin == cfg.knobBtn) {
      log_e("ch%u pin %d is used by the knob, channel not started", i, c.pin);
      continue;
    }
    if (!ledcAttach(c.pin, cfg.pwmFreq, cfg.pwmBits)) {
      log_e("ledcAttach failed ch%u pin %d", i, c.pin);
      continue;
    }
    ledcOutputInvert(c.pin, c.invert);
    s_attachedPin[i] = c.pin;
    s_attachedInv[i] = c.invert;
    ledcWrite(c.pin, 0);
    s_driverPct[i] = 0;
  }
  parkUnusedPins();
  // A pin a channel no longer uses would keep the level ledcDetach left (low), which an
  // inverting stage turns into 100 %. Hold it at the "off" level it had while attached.
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) {
    int8_t p = oldPin[i];
    if (p < 0 || pinReserved(p)) continue;
    bool stillChannel = false;
    for (uint8_t j = 0; j < MAX_CHANNELS; j++) if (cfg.ch[j].pin == p) stillChannel = true;
    if (stillChannel) continue;   // parkUnusedPins() handled it with its current invert
    pinMode(p, OUTPUT);
    digitalWrite(p, oldInv[i] ? HIGH : LOW);
  }
}

void channelsBegin() {
  for (uint8_t i = 0; i < MAX_CHANNELS; i++) { s_attachedPin[i] = -1; s_attachedInv[i] = false; s_driverPct[i] = 0; }
  channelsReconfigure();
}

void channelWrite(uint8_t i, float pct) {
  if (i >= cfg.numChannels || s_attachedPin[i] < 0) return;
  const ChannelCfg& c = cfg.ch[i];
  float out;
  if (pct <= 0.0f) {
    out = 0.0f;
  } else {
    float x = constrain(pct, 0.0f, 100.0f) / 100.0f;
    if (c.gamma != 1.0f) x = powf(x, c.gamma);
    out = c.minPct + (c.maxPct - c.minPct) * x;
    out = constrain(out, 0.0f, 100.0f);
  }
  s_driverPct[i] = out;
  ledcWrite(s_attachedPin[i], (uint32_t)lroundf(out / 100.0f * s_maxDuty));   // the pin actually attached
}

float channelDriverPct(uint8_t i) { return i < MAX_CHANNELS ? s_driverPct[i] : 0; }
