// Bring-up test for the ESP32-2432S028 ("cheap yellow display"): identifies the display
// controller, shows a colour test pattern and reports touch coordinates, so the real
// client can be configured correctly. Nothing here talks to the LED controllers yet.
//
// Serial console (115200), one command per line:
//   id          read the display controller's ID registers again
//   st | ili    use the ST7789 or ILI9341 driver (saved, then reboots)
//   inv         toggle colour inversion (live)
//   bgr         toggle RGB / BGR colour order (saved, then reboots)
//   rot N       rotation 0..3 (live)
//   draw        redraw the test pattern
//   cal         run the guided touch calibration again (also runs on first boot)
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>

// ---- pins of the ESP32-2432S028 (both the original and the 2-USB revision)
static const int TFT_SCLK = 14, TFT_MOSI = 13, TFT_MISO = 12, TFT_CS = 15, TFT_DC = 2, TFT_BL = 21;
static const int TP_SCLK = 25, TP_MOSI = 32, TP_MISO = 39, TP_CS = 33, TP_IRQ = 36;

class CydDisplay : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  m_st;
  lgfx::Panel_ILI9341 m_ili;
  lgfx::Bus_SPI       m_bus;
  lgfx::Touch_XPT2046 m_touch;

 public:
  CydDisplay(bool st7789, bool bgr) {
    {
      auto c = m_bus.config();
      c.spi_host = HSPI_HOST;          // display on HSPI, touch on its own VSPI bus
      c.spi_mode = 0;
      c.freq_write = 40000000;
      c.freq_read = 16000000;
      c.spi_3wire = false;
      c.use_lock = true;
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = TFT_SCLK; c.pin_mosi = TFT_MOSI; c.pin_miso = TFT_MISO; c.pin_dc = TFT_DC;
      m_bus.config(c);
    }
    lgfx::Panel_Device* p = st7789 ? static_cast<lgfx::Panel_Device*>(&m_st) : &m_ili;
    p->setBus(&m_bus);
    {
      auto c = p->config();
      c.pin_cs = TFT_CS; c.pin_rst = -1; c.pin_busy = -1;
      c.panel_width = 240; c.panel_height = 320;
      c.memory_width = 240; c.memory_height = 320;
      c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = true;
      c.invert = false;
      c.rgb_order = bgr;
      c.dlen_16bit = false;
      c.bus_shared = false;
      p->config(c);
    }
    {
      auto c = m_touch.config();
      c.x_min = 0; c.x_max = 4095; c.y_min = 0; c.y_max = 4095;   // raw for now: calibrated later
      c.pin_int = TP_IRQ;
      c.bus_shared = false;
      c.offset_rotation = 0;
      c.spi_host = VSPI_HOST;
      c.freq = 1000000;
      c.pin_sclk = TP_SCLK; c.pin_mosi = TP_MOSI; c.pin_miso = TP_MISO; c.pin_cs = TP_CS;
      m_touch.config(c);
      p->setTouch(&m_touch);
    }
    setPanel(p);
  }
};

// Touch calibration for the current rotation, from a guided run (one cross at a time, so
// the order of the taps is known). swap = the panel's raw x follows the screen's y.
// x0 / x1 are the raw values at screen x = CAL_M and x = W - 1 - CAL_M, same for y.
struct TouchCal { bool valid; bool swap; int32_t x0, x1, y0, y1; };
static TouchCal cal = { false, false, 0, 0, 0, 0 };
static const int CAL_M = 20;   // targets are 20 px in from the edges

static bool touchToScreen(const lgfx::touch_point_t& t, int& x, int& y);

static Preferences prefs;
static CydDisplay* gfx = nullptr;
static bool useSt = true, useBgr = false, inverted = false;
static uint8_t rot = 1;

// index 1 skips the dummy read cycle these controllers insert before the data
static uint32_t readId(uint8_t cmd, uint8_t len) { return gfx->getPanel()->readCommand(cmd, 1, len); }

// true if bytes a, b appear next to each other in v, in either byte order
static bool hasPair(uint32_t v, uint8_t a, uint8_t b) {
  for (int s = 0; s <= 16; s += 8) {
    uint8_t x = (v >> s) & 0xFF, y = (v >> (s + 8)) & 0xFF;
    if ((x == a && y == b) || (x == b && y == a)) return true;
  }
  return false;
}

static void reportIds() {
  uint32_t rddid = readId(0x04, 3);   // ST7789: 85 85 52
  uint32_t id4 = readId(0xD3, 3);     // ILI9341: 00 93 41
  uint8_t id1 = readId(0xDA, 1), id2 = readId(0xDB, 1), id3 = readId(0xDC, 1);
  Serial.printf("ID: RDDID(04)=%06lX  ID4(D3)=%06lX  DA/DB/DC=%02X %02X %02X\n",
                (unsigned long)(rddid & 0xFFFFFF), (unsigned long)(id4 & 0xFFFFFF), id1, id2, id3);
  const char* guess = "unknown";
  if (hasPair(rddid, 0x85, 0x52) || id1 == 0x85) guess = "ST7789";
  else if (hasPair(id4, 0x93, 0x41)) guess = "ILI9341";
  Serial.printf("ID guess: %s   (driver in use: %s, %s, inversion %s)\n", guess,
                useSt ? "ST7789" : "ILI9341", useBgr ? "BGR" : "RGB", inverted ? "on" : "off");
}

static void cross(int x, int y, uint16_t col) {
  gfx->drawFastHLine(x - 8, y, 17, col);
  gfx->drawFastVLine(x, y - 8, 17, col);
}

static void drawPattern() {
  int W = gfx->width(), H = gfx->height();
  gfx->fillScreen(TFT_BLACK);
  gfx->setTextColor(TFT_WHITE, TFT_BLACK);
  gfx->setTextSize(1);
  gfx->setCursor(30, 26);
  gfx->printf("Driver: %s %s  inv:%s  rot:%u", useSt ? "ST7789" : "ILI9341", useBgr ? "BGR" : "RGB",
              inverted ? "on" : "off", rot);
  // four colour boxes with their names: the box must match its label
  const char* names[] = { "RED", "GREEN", "BLUE", "WHITE" };
  const uint16_t cols[] = { TFT_RED, TFT_GREEN, TFT_BLUE, TFT_WHITE };
  int bw = (W - 60) / 4;
  for (int i = 0; i < 4; i++) {
    int x = 30 + i * bw;
    gfx->fillRect(x + 2, 50, bw - 4, 70, cols[i]);
    gfx->setCursor(x + 6, 126);
    gfx->print(names[i]);
  }
  gfx->setCursor(30, 150); gfx->print("Background must be BLACK, text WHITE.");
  gfx->setCursor(30, 166); gfx->print("Tap each corner cross, then anywhere.");
  cross(12, 12, TFT_YELLOW); cross(W - 13, 12, TFT_YELLOW);
  cross(12, H - 13, TFT_YELLOW); cross(W - 13, H - 13, TFT_YELLOW);
}

static bool touchToScreen(const lgfx::touch_point_t& t, int& x, int& y) {
  if (!cal.valid) return false;
  int W = gfx->width(), H = gfx->height();
  int32_t ax = cal.swap ? t.y : t.x, ay = cal.swap ? t.x : t.y;
  x = CAL_M + (int)((int64_t)(ax - cal.x0) * (W - 1 - 2 * CAL_M) / (cal.x1 - cal.x0));
  y = CAL_M + (int)((int64_t)(ay - cal.y0) * (H - 1 - 2 * CAL_M) / (cal.y1 - cal.y0));
  x = constrain(x, 0, W - 1); y = constrain(y, 0, H - 1);
  return true;
}

// Wait for one press and return its raw position, averaged while the finger is down.
static void readPress(int32_t& rx, int32_t& ry) {
  lgfx::touch_point_t tp;
  while (gfx->getTouchRaw(&tp, 1)) delay(10);        // finger from the previous target
  delay(150);
  while (!gfx->getTouchRaw(&tp, 1)) delay(10);
  delay(40);                                          // let the reading settle
  int64_t sx = 0, sy = 0; int n = 0;
  while (gfx->getTouchRaw(&tp, 1)) { sx += tp.x; sy += tp.y; n++; delay(10); }
  if (n == 0) { rx = tp.x; ry = tp.y; } else { rx = sx / n; ry = sy / n; }
}

// Guided calibration: one cross at a time, in a known order.
static void runCalibration() {
  int W = gfx->width(), H = gfx->height();
  const int px[4] = { CAL_M, W - 1 - CAL_M, W - 1 - CAL_M, CAL_M };
  const int py[4] = { CAL_M, CAL_M, H - 1 - CAL_M, H - 1 - CAL_M };
  const char* names[4] = { "top left", "top right", "bottom right", "bottom left" };
  int32_t rx[4], ry[4];
  for (int i = 0; i < 4; i++) {
    gfx->fillScreen(TFT_BLACK);
    gfx->setTextColor(TFT_WHITE, TFT_BLACK);
    gfx->setTextSize(2);
    gfx->setCursor(40, H / 2 - 24); gfx->print("Touch calibration");
    gfx->setTextSize(1);
    gfx->setCursor(40, H / 2 + 4);  gfx->printf("Tap the red cross (%s), %d of 4", names[i], i + 1);
    gfx->drawFastHLine(px[i] - 12, py[i], 25, TFT_RED);
    gfx->drawFastVLine(px[i], py[i] - 12, 25, TFT_RED);
    gfx->drawCircle(px[i], py[i], 6, TFT_RED);
    readPress(rx[i], ry[i]);
    Serial.printf("cal %s: raw x=%ld y=%ld\n", names[i], (long)rx[i], (long)ry[i]);
  }
  // Moving right (left targets 0,3 -> right targets 1,2) changes one raw axis much more
  // than the other: that axis is the screen's x.
  int32_t dRawX = labs((rx[1] + rx[2]) - (rx[0] + rx[3]));
  int32_t dRawY = labs((ry[1] + ry[2]) - (ry[0] + ry[3]));
  cal.swap = dRawY > dRawX;
  auto A = [&](int i) { return cal.swap ? ry[i] : rx[i]; };   // follows screen x
  auto B = [&](int i) { return cal.swap ? rx[i] : ry[i]; };   // follows screen y
  cal.x0 = (A(0) + A(3)) / 2; cal.x1 = (A(1) + A(2)) / 2;
  cal.y0 = (B(0) + B(1)) / 2; cal.y1 = (B(3) + B(2)) / 2;
  cal.valid = labs(cal.x1 - cal.x0) > 500 && labs(cal.y1 - cal.y0) > 500;
  Serial.printf("cal result: valid=%d swap=%d x0=%ld x1=%ld y0=%ld y1=%ld (rotation %u)\n", cal.valid,
                cal.swap, (long)cal.x0, (long)cal.x1, (long)cal.y0, (long)cal.y1, rot);
  if (cal.valid) { prefs.putBytes("cal", &cal, sizeof(cal)); prefs.putUChar("calrot", rot); }
}

static void saveAndReboot() {
  prefs.putBool("st", useSt); prefs.putBool("bgr", useBgr);
  Serial.println("saved, rebooting");
  delay(200);
  ESP.restart();
}

static void console() {
  static char line[24]; static uint8_t n = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\r' && ch != '\n') { if (n < sizeof(line) - 1) line[n++] = ch; continue; }
    line[n] = 0; n = 0;
    if (!strcmp(line, "id")) reportIds();
    else if (!strcmp(line, "st"))  { useSt = true;  saveAndReboot(); }
    else if (!strcmp(line, "ili")) { useSt = false; saveAndReboot(); }
    else if (!strcmp(line, "bgr")) { useBgr = !useBgr; saveAndReboot(); }
    else if (!strcmp(line, "inv")) { inverted = !inverted; gfx->invertDisplay(inverted); prefs.putBool("inv", inverted); drawPattern(); reportIds(); }
    else if (!strncmp(line, "rot ", 4)) { rot = atoi(line + 4) & 3; prefs.putUChar("rot", rot); gfx->setRotation(rot); runCalibration(); drawPattern(); }
    else if (!strcmp(line, "cal")) { runCalibration(); drawPattern(); }
    else if (!strcmp(line, "draw")) drawPattern();
    else if (line[0]) Serial.printf("unknown command: %s\n", line);
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  prefs.begin("cydtest", false);
  useSt = prefs.getBool("st", true);       // the 2-USB revision is reported to use an ST7789
  useBgr = prefs.getBool("bgr", false);
  inverted = prefs.getBool("inv", false);  // measured on the 2-USB board: inversion off
  rot = prefs.getUChar("rot", 1);

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, HIGH);              // backlight on

  gfx = new CydDisplay(useSt, useBgr);
  gfx->init();
  gfx->invertDisplay(inverted);
  gfx->setRotation(rot);
  Serial.println("\nCYD bring-up test");
  reportIds();
  // saved calibration for this rotation, otherwise run the guided calibration now
  if (prefs.getBytesLength("cal") == sizeof(cal) && prefs.getUChar("calrot", 255) == rot) {
    prefs.getBytes("cal", &cal, sizeof(cal));
    Serial.printf("cal loaded: swap=%d x0=%ld x1=%ld y0=%ld y1=%ld\n", cal.swap, (long)cal.x0,
                  (long)cal.x1, (long)cal.y0, (long)cal.y1);
  }
  if (!cal.valid) runCalibration();
  drawPattern();
}

void loop() {
  console();
  static uint32_t last = 0;
  lgfx::touch_point_t tp;
  if (gfx->getTouchRaw(&tp, 1) && millis() - last > 120) {
    last = millis();
    int x = -1, y = -1;
    bool ok = touchToScreen(tp, x, y);
    Serial.printf("touch raw x=%d y=%d size=%d  screen x=%d y=%d\n", tp.x, tp.y, tp.size, x, y);
    if (ok) gfx->fillCircle(x, y, 3, TFT_YELLOW);
  }
  delay(5);
}
