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

static void otaStart() { uiShowUpdating(0, 1); }
static void otaProgress(unsigned done, unsigned total) { uiShowUpdating(done, total); }

static void console() {
  static char line[16]; static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\r' && c != '\n') { if (n < sizeof(line) - 1) line[n++] = c; continue; }
    line[n] = 0; n = 0;
    if (!strcmp(line, "cal")) touchCalibrate();
    else if (!strcmp(line, "wifi")) netStartPortal();
  }
}

// hold BOOT for 5 s: Wi-Fi setup (e.g. after moving the panel to another network)
static void bootButton() {
  static uint32_t pressedAt = 0;
  if (digitalRead(PIN_BOOT) == LOW) {
    if (!pressedAt) pressedAt = millis();
    else if (millis() - pressedAt > 5000) { pressedAt = 0; netStartPortal(); }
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
  touchBegin();
  netSetOtaHooks(otaStart, otaProgress);
  netBegin();
}

void loop() {
  console();
  bootButton();
  netLoop();
  uiLoop();
  delay(5);
}
