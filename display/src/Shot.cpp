// Screenshot build only (env cyd-shot-ota, -D PANEL_SCREENSHOT): an HTTP server on port
// 8080 that returns the screen as a BMP and can simulate taps, to make the pictures in
// docs/DISPLAY.md. Not in the normal firmware: it has no access control.
#ifdef PANEL_SCREENSHOT
#include "Board.h"
#include "Touch.h"
#include <WiFi.h>
#include <WebServer.h>

static WebServer* s_srv = nullptr;

static void putLe(uint8_t* p, uint32_t v, int n) { for (int i = 0; i < n; i++) p[i] = (v >> (8 * i)) & 0xFF; }

// GET /screen.bmp: 24-bit BMP read back from the display's own memory
static void handleScreen() {
  const int W = gfx->width(), H = gfx->height();
  const uint32_t row = W * 3, size = 54 + row * H;   // 320 * 3 is a multiple of 4: no padding
  uint8_t hdr[54] = { 'B', 'M' };
  putLe(hdr + 2, size, 4); putLe(hdr + 10, 54, 4); putLe(hdr + 14, 40, 4);
  putLe(hdr + 18, W, 4); putLe(hdr + 22, H, 4); putLe(hdr + 26, 1, 2); putLe(hdr + 28, 24, 2);
  putLe(hdr + 34, row * H, 4);
  s_srv->setContentLength(size);
  s_srv->send(200, "image/bmp", "");
  s_srv->sendContent((const char*)hdr, sizeof(hdr));
  static uint8_t line[320 * 3];
  for (int y = H - 1; y >= 0; y--) {                 // BMP rows go bottom-up, pixels as B, G, R
    gfx->readRectRGB(0, y, W, 1, line);
    // leave the build's red corner marker (Ui.cpp, top right 8 x 8) out of the picture:
    // fill that corner with the pixel to its left, which is plain background on every screen
    if (y < 8) for (int x = W - 8; x < W; x++) memcpy(line + 3 * x, line + 3 * (W - 9), 3);
    for (int x = 0; x < W; x++) { uint8_t t = line[3 * x]; line[3 * x] = line[3 * x + 2]; line[3 * x + 2] = t; }
    s_srv->sendContent((const char*)line, row);
  }
}

// GET /tap?x=..&y=..&ms=..: a finger on (x, y) for ms milliseconds
static void handleTap() {
  touchInject(s_srv->arg("x").toInt(), s_srv->arg("y").toInt(), s_srv->hasArg("ms") ? s_srv->arg("ms").toInt() : 150);
  s_srv->send(200, "text/plain", "ok\n");
}

void shotLoop() {
  if (!s_srv) {
    if (WiFi.status() != WL_CONNECTED) return;
    s_srv = new WebServer(8080);
    s_srv->on("/screen.bmp", handleScreen);
    s_srv->on("/tap", handleTap);
    s_srv->begin();
    Serial.printf("screenshot server: http://%s:8080/screen.bmp\n", WiFi.localIP().toString().c_str());
  }
  s_srv->handleClient();
}
#endif
