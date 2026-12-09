#pragma once
// Screens: Wi-Fi setup, connecting, searching, dashboard (one controller at a time) and
// settings. Redraws only what changed; touch actions go to Net as commands.
void uiBegin();
void uiLoop();
void uiInvalidate();                                  // full redraw, screen bright (after blocking work)
void uiOtaStart();
void uiShowUpdating(unsigned done, unsigned total);   // OTA progress, drawn from the OTA hook
void uiOtaError();
