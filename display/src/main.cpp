// Touch panel for the Mean Well LED controllers, on an ESP32-2432S028 "cheap yellow
// display". A passive client of the controllers' REST API: it finds them on the Wi-Fi
// network and shows / sets mode, levels and master for one controller at a time.
// The controller firmware is not involved beyond its existing API.
//
// Serial console (115200): "cal" re-runs the touch calibration, "wifi" starts Wi-Fi setup.
#include <Arduino.h>
#include "Board.h"
#include "Touch.h"
#include "Net.h"
#include "Ui.h"

CydDisplay* gfx = nullptr;

static void otaStart() { uiOtaStart(); }
static void otaProgress(unsigned done, unsigned total) { uiShowUpdating(done, total); }
static void otaError() { uiOtaError(); }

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
    else if (!strcmp(s, "otapass")) { netSetOtaPassword(""); Serial.println("update password removed"); }
    else if (!strncmp(s, "otapass ", 8)) {
      Serial.println(netSetOtaPassword(s + 8) ? "update password set: flash with PANEL_OTA_PASS set to it"
                                              : "too long: 63 characters at most");
    }
    else Serial.println("commands: cal (touch calibration), wifi (Wi-Fi setup), otapass <password> (set; alone: remove)");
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
  gfx->init();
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
