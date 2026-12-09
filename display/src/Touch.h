#pragma once
#include <Arduino.h>

// Resistive touch, calibrated per device with a guided run (one cross at a time) and
// stored in NVS. The display runs in rotation 1 (landscape 320 x 240).
bool touchBegin();              // load calibration or import the bring-up test's; false if none
bool touchCalibrate();          // guided calibration; keeps the previous one if it fails
bool touchCalibrated();
// Sensitivity. Firm: the XPT2046 pen-detect line must also be active, which needs a fairly
// hard press. Light: any touch with valid position readings counts. Saved in NVS.
void touchSetLight(bool light);
bool touchLight();
bool touchRead(int& x, int& y); // true while pressed; short dropouts during a drag are bridged
