#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Optional rotary encoder with push button (EC11 / KY-040 style) for dimming at the
// fixture without the web UI. Turn: switch to Manual starting from the current level
// and step it. Press: return to Auto. Pins come from cfg.knobA / knobB / knobBtn
// (-1 = not fitted) and are applied at boot.
void knobBegin();
void knobLoop();
bool knobPresent();
// Live pin levels and counters since boot, for troubleshooting a knob that does nothing:
// raw changes = any level change seen, edges = changes that passed the debounce,
// skips = edges where A and B changed together, clicks = counted detents (net),
// presses = push-button presses.
void knobDiagJson(JsonObject o);
