#pragma once
#include <Arduino.h>

// Resistive touch, calibrated per device with a guided run (one cross at a time) and
// stored in NVS. The display runs in rotation 1 (landscape 320 x 240).
bool touchBegin();              // load calibration or import the bring-up test's; false if none
bool touchCalibrate();          // guided calibration; keeps the previous one if it fails
bool touchCalibrated();
void touchSetIdleHook(void (*fn)());   // called every 10 ms while calibration waits
// Touch pressure needed for a touch to count, five levels from Extra light to Extra firm,
// read from the XPT2046's own pressure measurement. Saved in NVS.
static const uint8_t TOUCH_LEVELS = 5;
void touchSetLevel(uint8_t level);
uint8_t touchLevel();
const char* touchLevelName(uint8_t level);
int touchLevelPressure(uint8_t level);   // the pressure value a level needs
int touchLastPressure();                 // peak pressure of the current or last touch
bool touchRead(int& x, int& y); // true while pressed; short dropouts during a drag are bridged
#ifdef PANEL_SCREENSHOT
void touchInject(int x, int y, uint32_t ms);   // screenshot build: a simulated tap
#endif
