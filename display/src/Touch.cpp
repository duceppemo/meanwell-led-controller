#include "Touch.h"
#include "Board.h"
#include <Preferences.h>

// swap = the panel's raw x follows the screen's y. x0 / x1 are the raw values at
// screen x = CAL_M and x = W - 1 - CAL_M, the same for y.
struct TouchCal { bool valid; bool swap; int32_t x0, x1, y0, y1; };
static TouchCal s_cal = { false, false, 0, 0, 0, 0 };
static const int CAL_M = 20;

static bool loadFrom(const char* ns, bool needRot1) {
  Preferences p;
  if (!p.begin(ns, false)) return false;   // read-write: read-only logs an error if it is missing
  bool ok = p.isKey("cal") && p.getBytesLength("cal") == sizeof(TouchCal) &&
            (!needRot1 || p.getUChar("calrot", 255) == 1);
  if (ok) p.getBytes("cal", &s_cal, sizeof(s_cal));
  p.end();
  return ok && s_cal.valid;
}

static void save() {
  Preferences p;
  p.begin("panel", false);
  p.putBytes("cal", &s_cal, sizeof(s_cal));
  p.end();
}

// Wait for one press and return its raw position, averaged while the finger is down.
static void readPress(int32_t& rx, int32_t& ry) {
  lgfx::touch_point_t tp;
  while (gfx->getTouchRaw(&tp, 1)) delay(10);
  delay(150);
  while (!gfx->getTouchRaw(&tp, 1)) delay(10);
  delay(40);
  int64_t sx = 0, sy = 0; int n = 0;
  while (gfx->getTouchRaw(&tp, 1)) { sx += tp.x; sy += tp.y; n++; delay(10); }
  if (n == 0) { rx = tp.x; ry = tp.y; } else { rx = sx / n; ry = sy / n; }
}

void touchCalibrate() {
  int W = gfx->width(), H = gfx->height();
  const int px[4] = { CAL_M, W - 1 - CAL_M, W - 1 - CAL_M, CAL_M };
  const int py[4] = { CAL_M, CAL_M, H - 1 - CAL_M, H - 1 - CAL_M };
  const char* names[4] = { "top left", "top right", "bottom right", "bottom left" };
  int32_t rx[4], ry[4];
  for (int i = 0; i < 4; i++) {
    gfx->fillScreen(rgb(0x0f1318));
    gfx->setFont(&lgfx::fonts::Font4);
    gfx->setTextColor(rgb(0xe6edf3), rgb(0x0f1318));
    gfx->setTextDatum(lgfx::textdatum_t::middle_center);
    gfx->drawString("Touch calibration", W / 2, H / 2 - 18);
    gfx->setFont(&lgfx::fonts::Font2);
    char line[48];
    snprintf(line, sizeof(line), "Tap the red cross (%s), %d of 4", names[i], i + 1);
    gfx->drawString(line, W / 2, H / 2 + 12);
    gfx->drawFastHLine(px[i] - 12, py[i], 25, rgb(0xff6b6b));
    gfx->drawFastVLine(px[i], py[i] - 12, 25, rgb(0xff6b6b));
    gfx->drawCircle(px[i], py[i], 6, rgb(0xff6b6b));
    readPress(rx[i], ry[i]);
  }
  int32_t dRawX = labs((rx[1] + rx[2]) - (rx[0] + rx[3]));
  int32_t dRawY = labs((ry[1] + ry[2]) - (ry[0] + ry[3]));
  s_cal.swap = dRawY > dRawX;
  auto A = [&](int i) { return s_cal.swap ? ry[i] : rx[i]; };
  auto B = [&](int i) { return s_cal.swap ? rx[i] : ry[i]; };
  s_cal.x0 = (A(0) + A(3)) / 2; s_cal.x1 = (A(1) + A(2)) / 2;
  s_cal.y0 = (B(0) + B(1)) / 2; s_cal.y1 = (B(3) + B(2)) / 2;
  s_cal.valid = labs(s_cal.x1 - s_cal.x0) > 500 && labs(s_cal.y1 - s_cal.y0) > 500;
  Serial.printf("touch calibration: valid=%d swap=%d x0=%ld x1=%ld y0=%ld y1=%ld\n", s_cal.valid,
                s_cal.swap, (long)s_cal.x0, (long)s_cal.x1, (long)s_cal.y0, (long)s_cal.y1);
  if (s_cal.valid) save();
  else touchCalibrate();   // a tap was missed or doubled: do it again
  lgfx::touch_point_t tp;
  while (gfx->getTouchRaw(&tp, 1)) delay(10);   // wait for the last finger to lift
}

void touchBegin() {
  if (loadFrom("panel", false)) return;
  if (loadFrom("cydtest", true)) { save(); return; }   // from the bring-up test
  touchCalibrate();
}

bool touchRead(int& x, int& y) {
  static int lx = 0, ly = 0;
  static uint32_t lastSeen = 0;
  static bool down = false;
  lgfx::touch_point_t tp;
  if (s_cal.valid && gfx->getTouchRaw(&tp, 1)) {
    int W = gfx->width(), H = gfx->height();
    int32_t ax = s_cal.swap ? tp.y : tp.x, ay = s_cal.swap ? tp.x : tp.y;
    lx = CAL_M + (int)((int64_t)(ax - s_cal.x0) * (W - 1 - 2 * CAL_M) / (s_cal.x1 - s_cal.x0));
    ly = CAL_M + (int)((int64_t)(ay - s_cal.y0) * (H - 1 - 2 * CAL_M) / (s_cal.y1 - s_cal.y0));
    lx = constrain(lx, 0, W - 1); ly = constrain(ly, 0, H - 1);
    lastSeen = millis(); down = true;
  } else if (down && millis() - lastSeen > 60) {
    down = false;   // released: resistive panels drop out for a few ms while dragging
  }
  x = lx; y = ly;
  return down;
}
