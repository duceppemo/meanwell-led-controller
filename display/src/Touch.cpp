#include "Touch.h"
#include "Board.h"
#include <Preferences.h>
#include <SPI.h>

// swap = the panel's raw x follows the screen's y. x0 / x1 are the raw values at
// screen x = CAL_M and x = W - 1 - CAL_M, the same for y.
struct TouchCal { bool valid; bool swap; int32_t x0, x1, y0, y1; };
static TouchCal s_cal = { false, false, 0, 0, 0, 0 };
static const int CAL_M = 20;
static const uint32_t TAP_TIMEOUT_MS = 20000;   // per cross: a dead panel must not hang the panel
static const int32_t MIN_SPAN = 500;             // raw units between the two target columns / rows

// ---- XPT2046, read directly (not through LovyanGFX) to get its pressure measurement.
// Pressure z = Z1 + 4095 - Z2 grows the harder the press (the method of the Arduino
// XPT2046_Touchscreen library). A touch counts when z reaches the chosen level.
static SPIClass s_spi(VSPI);
static const int16_t LEVEL_Z[TOUCH_LEVELS] = { 120, 250, 400, 650, 1000 };
static const char* LEVEL_NAME[TOUCH_LEVELS] = { "Extra light", "Light", "Medium", "Firm", "Extra firm" };
static uint8_t s_level = 1;                     // Light
static int s_peakZ = 0, s_lastPeakZ = 0;        // pressure of the touch in progress / the last one

static int16_t best2(int16_t a, int16_t b, int16_t c) {   // average of the two closest readings
  int16_t da = abs(a - b), db = abs(a - c), dc = abs(c - b);
  if (da <= db && da <= dc) return (a + b) / 2;
  if (db <= da && db <= dc) return (a + c) / 2;
  return (b + c) / 2;
}

// One reading: pressure, and the position (raw x = 0xD1 channel, raw y = 0x91 channel, the
// same axes LovyanGFX reported, so stored calibrations stay valid).
static int readXpt(int16_t& rx, int16_t& ry) {
  s_spi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TP_CS, LOW);
  s_spi.transfer(0xB1);                              // Z1
  int z = (s_spi.transfer16(0xC1) >> 3) + 4095;      // Z1 result, start Z2
  z -= s_spi.transfer16(0x91) >> 3;                  // Z2 result, start Y
  int16_t d[6];
  s_spi.transfer16(0x91);                            // the first conversion is noisy: drop it
  d[0] = s_spi.transfer16(0xD1) >> 3;                // y
  d[1] = s_spi.transfer16(0x91) >> 3;                // x
  d[2] = s_spi.transfer16(0xD1) >> 3;                // y
  d[3] = s_spi.transfer16(0x91) >> 3;                // x
  d[4] = s_spi.transfer16(0xD0) >> 3;                // y, then power down
  d[5] = s_spi.transfer16(0) >> 3;                   // x
  digitalWrite(TP_CS, HIGH);
  s_spi.endTransaction();
  ry = best2(d[0], d[2], d[4]);
  rx = best2(d[1], d[3], d[5]);
  return z < 0 ? 0 : z;
}

// A touch at the chosen pressure, with a position away from the panel's edges.
static bool rawTouch(lgfx::touch_point_t* tp) {
  int16_t rx, ry;
  int z = readXpt(rx, ry);
  if (z > 40) { if (z > s_peakZ) s_peakZ = z; }
  else if (s_peakZ) { s_lastPeakZ = s_peakZ; s_peakZ = 0; }
  if (z < LEVEL_Z[s_level] || rx < 100 || rx > 4000 || ry < 100 || ry > 4000) return false;
  tp->x = rx; tp->y = ry; tp->size = z >> 4;
  return true;
}

void touchSetLevel(uint8_t level) {
  s_level = level % TOUCH_LEVELS;
  Preferences p; p.begin("panel", false); p.putUChar("tpress", s_level); p.end();
}
uint8_t touchLevel() { return s_level; }
const char* touchLevelName(uint8_t level) { return LEVEL_NAME[level % TOUCH_LEVELS]; }
int touchLevelPressure(uint8_t level) { return LEVEL_Z[level % TOUCH_LEVELS]; }
int touchLastPressure() { return s_peakZ ? s_peakZ : s_lastPeakZ; }

static bool sane(const TouchCal& c) {
  return c.valid && labs(c.x1 - c.x0) > MIN_SPAN && labs(c.y1 - c.y0) > MIN_SPAN;
}

static bool loadFrom(const char* ns, bool needRot1) {
  Preferences p;
  if (!p.begin(ns, false)) return false;   // read-write: read-only logs an error if it is missing
  TouchCal c = {};
  bool ok = p.isKey("cal") && p.getBytesLength("cal") == sizeof(TouchCal) &&
            (!needRot1 || p.getUChar("calrot", 255) == 1);
  if (ok) p.getBytes("cal", &c, sizeof(c));
  p.end();
  if (!ok || !sane(c)) return false;        // also rejects a corrupted record (no divide by zero)
  s_cal = c;
  return true;
}

static void save() {
  Preferences p;
  p.begin("panel", false);
  p.putBytes("cal", &s_cal, sizeof(s_cal));
  p.end();
}

// Calibration blocks the UI loop for up to a minute; this keeps the network side (setup
// portal, OTA, Wi-Fi retries) running meanwhile.
static void (*s_idle)() = nullptr;
void touchSetIdleHook(void (*fn)()) { s_idle = fn; }
static void pause10() { if (s_idle) s_idle(); delay(10); }

// A finger counts as lifted once the panel has read "no touch" for LIFT_MS in a row: on a
// light level, the pressure of a finger still down can dip below it for one sample.
static const uint32_t LIFT_MS = 60;
static bool waitLift(uint32_t timeoutMs) {
  lgfx::touch_point_t tp;
  uint32_t t0 = millis(), freeSince = millis();
  while (millis() - freeSince < LIFT_MS) {
    if (rawTouch(&tp)) freeSince = millis();
    if (millis() - t0 > timeoutMs) return false;
    pause10();
  }
  return true;
}

enum Press { P_OK, P_TIMEOUT, P_SHORT };

// Wait for one press and return its raw position, averaged while the finger is down,
// leaving out the first and last samples (resistive panels read skewed while pressing
// and lifting). P_TIMEOUT after TAP_TIMEOUT_MS without a tap; P_SHORT for a tap too short
// to measure, which the caller asks for again.
static Press readPress(int32_t& rx, int32_t& ry) {
  lgfx::touch_point_t tp;
  if (!waitLift(TAP_TIMEOUT_MS)) return P_TIMEOUT;
  delay(150);
  uint32_t t0 = millis();
  while (!rawTouch(&tp)) { if (millis() - t0 > TAP_TIMEOUT_MS) return P_TIMEOUT; pause10(); }
  delay(40);
  int32_t xs[64], ys[64]; int n = 0;
  uint32_t freeSince = 0;
  while (true) {   // read until lifted, bridging single dropouts
    if (rawTouch(&tp)) { freeSince = 0; if (n < 64) { xs[n] = tp.x; ys[n] = tp.y; n++; } }
    else if (!freeSince) freeSince = millis();
    else if (millis() - freeSince >= LIFT_MS) break;
    pause10();
  }
  if (n == 0) return P_SHORT;
  int from = n > 4 ? 1 : 0, to = n > 4 ? n - 1 : n;
  int64_t sx = 0, sy = 0;
  for (int i = from; i < to; i++) { sx += xs[i]; sy += ys[i]; }
  rx = sx / (to - from); ry = sy / (to - from);
  return P_OK;
}

static void screen(int W, int H, int px, int py, const char* name, int i, int attempt) {
  gfx->fillScreen(rgb(0x0f1318));
  gfx->setFont(&lgfx::fonts::Font4);
  gfx->setTextColor(rgb(0xe6edf3), rgb(0x0f1318));
  gfx->setTextDatum(lgfx::textdatum_t::middle_center);
  gfx->drawString("Touch calibration", W / 2, H / 2 - 22);
  gfx->setFont(&lgfx::fonts::Font2);
  char line[56];
  snprintf(line, sizeof(line), "Tap the red cross (%s), %d of 4", name, i + 1);
  gfx->drawString(line, W / 2, H / 2 + 8);
  if (attempt > 0) {
    gfx->setTextColor(rgb(0xff6b6b), rgb(0x0f1318));
    gfx->drawString("The last run did not add up: once more, please", W / 2, H / 2 + 30);
  }
  gfx->drawFastHLine(px - 12, py, 25, rgb(0xff6b6b));
  gfx->drawFastVLine(px, py - 12, 25, rgb(0xff6b6b));
  gfx->drawCircle(px, py, 6, rgb(0xff6b6b));
}

// One guided run: P_OK, P_TIMEOUT if nobody tapped, P_SHORT if the taps do not form a
// rectangle.
static Press runOnce(TouchCal& c, int attempt) {
  int W = gfx->width(), H = gfx->height();
  const int px[4] = { CAL_M, W - 1 - CAL_M, W - 1 - CAL_M, CAL_M };
  const int py[4] = { CAL_M, CAL_M, H - 1 - CAL_M, H - 1 - CAL_M };
  const char* names[4] = { "top left", "top right", "bottom right", "bottom left" };
  int32_t rx[4], ry[4];
  for (int i = 0; i < 4; i++) {
    screen(W, H, px[i], py[i], names[i], i, attempt);
    Press r;
    while ((r = readPress(rx[i], ry[i])) == P_SHORT) {}
    if (r == P_TIMEOUT) { Serial.println("touch calibration: no tap, giving up"); return P_TIMEOUT; }
  }
  int32_t dRawX = labs((rx[1] + rx[2]) - (rx[0] + rx[3]));
  int32_t dRawY = labs((ry[1] + ry[2]) - (ry[0] + ry[3]));
  c.swap = dRawY > dRawX;
  auto A = [&](int i) { return c.swap ? ry[i] : rx[i]; };   // follows screen x
  auto B = [&](int i) { return c.swap ? rx[i] : ry[i]; };   // follows screen y
  c.x0 = (A(0) + A(3)) / 2; c.x1 = (A(1) + A(2)) / 2;
  c.y0 = (B(0) + B(1)) / 2; c.y1 = (B(3) + B(2)) / 2;
  c.valid = true;
  int32_t spanX = labs(c.x1 - c.x0), spanY = labs(c.y1 - c.y0);
  // the two taps of each column / row must agree, and one raw axis must clearly follow x
  bool consistent = spanX > MIN_SPAN && spanY > MIN_SPAN &&
                    labs(A(0) - A(3)) < spanX * 15 / 100 && labs(A(1) - A(2)) < spanX * 15 / 100 &&
                    labs(B(0) - B(1)) < spanY * 15 / 100 && labs(B(3) - B(2)) < spanY * 15 / 100 &&
                    max(dRawX, dRawY) > 2 * min(dRawX, dRawY);
  Serial.printf("touch calibration: %s swap=%d x0=%ld x1=%ld y0=%ld y1=%ld\n", consistent ? "ok" : "inconsistent",
                c.swap, (long)c.x0, (long)c.x1, (long)c.y0, (long)c.y1);
  return consistent ? P_OK : P_SHORT;
}

bool touchCalibrate() {
  for (int attempt = 0; attempt < 3; attempt++) {
    TouchCal c = {};
    Press r = runOnce(c, attempt);
    if (r == P_OK) { s_cal = c; save(); }
    // the last finger must be off the glass before the UI reads it as a new press
    if (r != P_SHORT || attempt == 2) { waitLift(5000); return r == P_OK; }
  }
  return false;   // the previous calibration, if any, stays in use
}

bool touchBegin() {
  pinMode(TP_CS, OUTPUT); digitalWrite(TP_CS, HIGH);
  s_spi.begin(TP_SCLK, TP_MISO, TP_MOSI, TP_CS);
  {
    Preferences p; p.begin("panel", false);
    if (p.isKey("tpress")) s_level = p.getUChar("tpress", 1) % TOUCH_LEVELS;
    else if (p.isKey("tlight")) s_level = p.getBool("tlight", true) ? 1 : 3;   // 0.2.3 / 0.2.4 setting
    p.end();
  }
  if (loadFrom("panel", false)) return true;
  if (loadFrom("cydtest", true)) { save(); return true; }   // from the bring-up test
  return false;
}

bool touchCalibrated() { return s_cal.valid; }

// A resistive panel reads skewed while the finger presses down and while it lifts, often
// by many pixels. So a touch only counts once it has lasted PRESS_MS, and the position
// reported is the median of the readings between LAG_MS and LAG_MS + WIN_MS old: the
// pressing edge is over by then, and the lifting edge (the last LAG_MS) is never used.
static const uint32_t PRESS_MS = 60, LAG_MS = 25, WIN_MS = 35, RELEASE_MS = 60;

static int median(int* v, int n) {
  for (int i = 1; i < n; i++) { int k = v[i], j = i - 1; while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; } v[j + 1] = k; }
  return v[n / 2];
}

#ifdef PANEL_SCREENSHOT
static int s_injX = 0, s_injY = 0;
static uint32_t s_injUntil = 0;
void touchInject(int x, int y, uint32_t ms) { s_injX = x; s_injY = y; s_injUntil = millis() + ms; }
#endif

bool touchRead(int& x, int& y) {
#ifdef PANEL_SCREENSHOT
  static bool injDown = false;   // a simulated finger: down until s_injUntil, then one release
  if ((int32_t)(s_injUntil - millis()) > 0) { x = s_injX; y = s_injY; injDown = true; return true; }
  if (injDown) { injDown = false; x = s_injX; y = s_injY; return false; }
#endif
  struct Sample { uint32_t t; int16_t x, y; };
  static Sample hist[24]; static int hn = 0;
  static int lx = 0, ly = 0;
  static uint32_t firstSeen = 0, lastSeen = 0;
  static bool down = false;
  uint32_t now = millis();
  lgfx::touch_point_t tp;
  if (s_cal.valid && rawTouch(&tp)) {
    int W = gfx->width(), H = gfx->height();
    int32_t ax = s_cal.swap ? tp.y : tp.x, ay = s_cal.swap ? tp.x : tp.y;
    int mx = CAL_M + (int)((int64_t)(ax - s_cal.x0) * (W - 1 - 2 * CAL_M) / (s_cal.x1 - s_cal.x0));
    int my = CAL_M + (int)((int64_t)(ay - s_cal.y0) * (H - 1 - 2 * CAL_M) / (s_cal.y1 - s_cal.y0));
    if (!lastSeen || now - lastSeen > RELEASE_MS) { hn = 0; firstSeen = now; }   // a new touch
    hist[hn % 24] = { now, (int16_t)constrain(mx, 0, W - 1), (int16_t)constrain(my, 0, H - 1) };
    hn++;
    lastSeen = now;
    if (now - firstSeen >= PRESS_MS) {
      int xs[24], ys[24], n = 0;
      for (int k = hn - 1; k >= 0 && k >= hn - 24; k--) {
        uint32_t age = now - hist[k % 24].t;
        if (age >= LAG_MS && age < LAG_MS + WIN_MS) { xs[n] = hist[k % 24].x; ys[n] = hist[k % 24].y; n++; }
      }
      if (!n) {   // a slow loop pass left no sample in the window: use the newest old enough
        for (int k = hn - 1; k >= 0 && k >= hn - 24; k--)
          if (now - hist[k % 24].t >= LAG_MS) { xs[0] = hist[k % 24].x; ys[0] = hist[k % 24].y; n = 1; break; }
      }
      if (n) { lx = median(xs, n); ly = median(ys, n); down = true; }
    }
  } else if (down && now - lastSeen > RELEASE_MS) {
    down = false;   // released (short dropouts while dragging are bridged)
  }
  x = lx; y = ly;
  return down;
}
