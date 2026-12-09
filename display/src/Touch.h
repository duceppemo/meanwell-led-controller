#pragma once
#include <Arduino.h>

// Resistive touch, calibrated per device with a guided run (one cross at a time) and
// stored in NVS. The display runs in rotation 1 (landscape 320 x 240).
void touchBegin();              // load calibration, or import the bring-up test's, or run it
void touchCalibrate();          // guided calibration on screen, saved to NVS
bool touchRead(int& x, int& y); // true while pressed; short dropouts during a drag are bridged
