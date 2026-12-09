#include "Knob.h"
#include "Config.h"
#include "Engine.h"
#include "esp_timer.h"

// The encoder pins are sampled every 0.5 ms from an esp_timer callback instead of pin
// interrupts. A level only counts once it has been read twice in a row, which removes
// contact bounce, and a click only counts when the encoder reaches a rest position
// after moving at least half a cycle in one direction. Wobbling around a detent or a
// bouncing contact therefore never produces a step, and never a step backwards.
// (Simulated with bounce: exact up to ~2.5 turns/s; faster spins may drop clicks but
// do not reverse, and the acceleration below makes up for the drops.)

static const uint32_t SAMPLE_US = 500;

static int8_t s_a = -1, s_b = -1, s_btn = -1;
static esp_timer_handle_t s_timer = nullptr;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile int32_t s_clicks = 0;      // signed clicks, written by the sampler

// sampler state (timer task only)
static uint8_t s_raw = 3, s_same = 0, s_stable = 3;
static int8_t  s_acc = 0;

static uint32_t s_lastDetentAt = 0;
static int8_t   s_lastDir = 0;
static bool     s_btnRaw = false, s_btnStable = false;
static uint32_t s_btnChangedAt = 0;

// index = previous state << 2 | new state, state = A << 1 | B; skipped states count 0
static const int8_t QDEC[16] = { 0, -1, 1, 0,  1, 0, 0, -1,  -1, 0, 0, 1,  0, 1, -1, 0 };

// diagnostics, written by the sampler only
static volatile uint32_t s_rawChanges = 0, s_edges = 0, s_skips = 0;
static volatile int32_t  s_clicksNet = 0;
static uint32_t s_presses = 0;

static void sample(void*) {
  uint8_t cur = (uint8_t)((digitalRead(s_a) << 1) | digitalRead(s_b));
  if (cur != s_raw) { s_raw = cur; s_same = 1; s_rawChanges = s_rawChanges + 1; return; }
  if (s_same < 2) s_same++;
  if (s_same < 2 || cur == s_stable) return;
  s_edges = s_edges + 1;
  if ((s_stable ^ cur) == 3) s_skips = s_skips + 1;   // A and B changed together: a state was missed

  int8_t step = QDEC[(s_stable << 2) | cur];
  s_stable = cur;
  int32_t click = 0;
  uint8_t div = cfg.knobDivider;
  if (div == 1) {
    click = step;                            // every transition is a click
  } else {
    s_acc += step;
    // full-step parts rest at A=B=1; half-step parts also rest at A=B=0
    bool rest = cur == 3 || (div == 2 && cur == 0);
    if (rest) {
      if (s_acc >= 2) click = 1; else if (s_acc <= -2) click = -1;
      s_acc = 0;
    }
  }
  if (click) {
    s_clicksNet = s_clicksNet + click;
    portENTER_CRITICAL(&s_mux);
    s_clicks += click;
    portEXIT_CRITICAL(&s_mux);
  }
}

bool knobPresent() { return s_a >= 0 && s_b >= 0; }

void knobBegin() {
  if (cfg.knobA >= 0 && cfg.knobB >= 0 && cfg.knobA != cfg.knobB) {
    s_a = cfg.knobA; s_b = cfg.knobB;
    pinMode(s_a, INPUT_PULLUP);
    pinMode(s_b, INPUT_PULLUP);
    delay(1);
    s_raw = s_stable = (uint8_t)((digitalRead(s_a) << 1) | digitalRead(s_b));
    s_same = 2;
    const esp_timer_create_args_t args = { .callback = sample, .arg = nullptr,
                                           .dispatch_method = ESP_TIMER_TASK,
                                           .name = "knob", .skip_unhandled_events = true };
    if (esp_timer_create(&args, &s_timer) == ESP_OK && esp_timer_start_periodic(s_timer, SAMPLE_US) == ESP_OK) {
      log_i("knob on GPIO %d / %d", s_a, s_b);
    } else {
      log_e("knob timer failed");
      s_a = s_b = -1;
    }
  }
  if (cfg.knobBtn >= 0 && cfg.knobBtn != PIN_BUTTON) {
    s_btn = cfg.knobBtn;
    pinMode(s_btn, INPUT_PULLUP);
  }
}

void knobLoop() {
  uint32_t now = millis();

  if (s_a >= 0) {
    portENTER_CRITICAL(&s_mux);
    int32_t clicks = s_clicks; s_clicks = 0;
    portEXIT_CRITICAL(&s_mux);
    if (clicks) {
      if (cfg.knobReverse) clicks = -clicks;
      int8_t dir = clicks > 0 ? 1 : -1;
      // acceleration for fast spins, only while turning the same way
      uint32_t gap = now - s_lastDetentAt;
      float mult = 1.0f;
      if (dir == s_lastDir) mult = gap < 40 ? 4.0f : gap < 100 ? 2.0f : 1.0f;
      s_lastDetentAt = now;
      s_lastDir = dir;
      StateGuard g;
      engineKnobTurn((float)clicks * cfg.knobStepPct * mult);
    }
  }

  if (s_btn >= 0) {
    bool raw = digitalRead(s_btn) == LOW;
    if (raw != s_btnRaw) { s_btnRaw = raw; s_btnChangedAt = now; }
    if (raw != s_btnStable && now - s_btnChangedAt > 30) {
      s_btnStable = raw;
      if (s_btnStable) { s_presses++; StateGuard g; engineKnobPress(); }   // act on press, not release
    }
  }
}

void knobDiagJson(JsonObject o) {
  o["a"] = cfg.knobA; o["b"] = cfg.knobB; o["btn"] = cfg.knobBtn;
  o["running"] = knobPresent();
  if (cfg.knobA >= 0) o["levelA"] = digitalRead(cfg.knobA);
  if (cfg.knobB >= 0) o["levelB"] = digitalRead(cfg.knobB);
  if (cfg.knobBtn >= 0) o["levelBtn"] = digitalRead(cfg.knobBtn);
  o["rawChanges"] = s_rawChanges; o["edges"] = s_edges; o["skips"] = s_skips;
  o["clicks"] = s_clicksNet; o["presses"] = s_presses;
  o["stepsPerClick"] = cfg.knobDivider;
}
