#pragma once
// Screens: Wi-Fi setup, connecting, searching, dashboard (one controller at a time) and
// settings. Redraws only what changed; touch actions go to Net as commands.
void uiBegin();
void uiLoop();
void uiShowUpdating(unsigned done, unsigned total);   // OTA progress, drawn from the OTA hook
