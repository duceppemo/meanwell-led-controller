#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Boot: try saved STA credentials for 20 s. On failure (or no credentials) start
// the "LEDctrl-xxxx" access point with a captive portal. While in AP mode the
// STA connection is retried every 2 min (put off while a device is on the AP, at most
// 15 min since the last try); once connected the AP is closed after 3 min,
// or 1 min after the connection when the credentials were just saved through the AP.
void wifiBegin();
void wifiLoop();
bool wifiIsAP();
bool wifiConnected();
void wifiStartAP();                                   // force AP (button / API)
void wifiConnect(const char* ssid, const char* pass); // save + reconnect
uint32_t wifiAttempt();                               // number of wifiConnect() calls since boot
bool wifiCloseAP();                                   // close the AP now, only while connected
void wifiStatusJson(JsonObject o);
void wifiScanJson(JsonArray a);                       // async scan; returns last result
String wifiApSsid();
const char* wifiMdnsName();                           // hostname mDNS announces (the boot hostname until mDNS starts)
