// Touch panel for the Mean Well LED controllers, on an ESP32-2432S028 "cheap yellow
// display". A passive client of the controllers' REST API: it finds them on the Wi-Fi
// network and shows / sets mode, levels and master for one controller at a time.
// The controller firmware is not involved beyond its existing API.
//
// Serial console (115200): "cal" re-runs the touch calibration, "wifi" starts Wi-Fi setup,
// "lcd" shows or overrides the screen driver.
#include <Arduino.h>
#include "Board.h"
#include "Touch.h"
#include "Net.h"
#include "Ui.h"

CydDisplay* gfx = nullptr;

static void otaStart() { uiOtaStart(); }
static void otaProgress(unsigned done, unsigned total) { uiShowUpdating(done, total); }
static void otaError() { uiOtaError(); }

// lcd: show; lcd auto | st7789 | ili9341: driver; lcd invert: swap light and dark. The
// board restarts with a new choice, which is kept.
static void lcdCommand(const char* arg) {
  CydDisplay::Driver d = gfx->forced; bool inv = gfx->inverted;
  if (!*arg) { gfx->printInfo(); return; }
  if (!strcmp(arg, "auto")) { d = CydDisplay::Auto; inv = false; }
  else if (!strcmp(arg, "st7789")) d = CydDisplay::ST7789;
  else if (!strcmp(arg, "ili9341")) d = CydDisplay::ILI9341;
  else if (!strcmp(arg, "invert")) inv = !inv;
  else { Serial.println("lcd [auto | st7789 | ili9341 | invert]"); return; }
  CydDisplay::save(d, inv);
  Serial.println("saved, restarting"); Serial.flush();
  ESP.restart();
}

static void console() {
  static char line[80]; static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\r' && c != '\n') { if (n < sizeof(line) - 1) line[n++] = c; continue; }
    line[n] = 0; n = 0;
    char* s = line; while (*s == ' ') s++;                        // trim
    for (char* e = s + strlen(s); e > s && e[-1] == ' '; ) *--e = 0;
    if (!*s) continue;
    if (!strcmp(s, "cal")) { Serial.println(touchCalibrate() ? "calibrated" : "calibration failed, old one kept"); uiInvalidate(); }
    else if (!strcmp(s, "wifi")) { netStartPortal(); uiInvalidate(); }
    else if (!strcmp(s, "lcd")) lcdCommand("");
    else if (!strncmp(s, "lcd ", 4)) lcdCommand(s + 4);
    else if (!strcmp(s, "otapass")) { netSetOtaPassword(""); Serial.println("update password removed, restarting"); }
    else if (!strncmp(s, "otapass ", 8)) {   // the panel restarts so the update service picks it up
      Serial.println(netSetOtaPassword(s + 8) ? "update password set, restarting: flash with PANEL_OTA_PASS set to it"
                                              : "too long: 63 characters at most");
    }
    else Serial.println("commands: cal (touch calibration), wifi (Wi-Fi setup), lcd [auto | st7789 | ili9341 | invert] (screen driver), otapass <password> (set; alone: remove)");
  }
}

// hold BOOT for 5 s: Wi-Fi setup (e.g. after moving the panel to another network)
static void bootButton() {
  static uint32_t pressedAt = 0;
  if (digitalRead(PIN_BOOT) == LOW) {
    if (!pressedAt) pressedAt = millis();
    else if (millis() - pressedAt > 5000) { pressedAt = 0; netStartPortal(); uiInvalidate(); }
  } else pressedAt = 0;
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.printf("\nLED panel %s\n", PANEL_VERSION);
  pinMode(PIN_BOOT, INPUT_PULLUP);
  gfx = new CydDisplay();
  gfx->begin();
  gfx->printInfo();
  gfx->setRotation(1);
  uiBegin();
  netSetOtaHooks(otaStart, otaProgress, otaError);
  netBegin();   // before calibration, so Wi-Fi comes up even if the touch panel is faulty
  touchSetIdleHook(netLoop);   // and the setup portal and OTA keep running while it waits
  if (!touchBegin() && !touchCalibrate()) Serial.println("no touch calibration: type 'cal' to try again");
}

void loop() {
  console();
  bootButton();
  netLoop();
  uiLoop();
  delay(5);
}
