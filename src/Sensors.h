#pragma once
#include <Arduino.h>

// Local sensors: a Sensirion SHT31-D on I2C (temperature and humidity, e.g. hung at canopy
// height) and/or a DS18B20 on 1-Wire (temperature, e.g. on the heat sink), plus values an
// external system can post (Home Assistant, a separate climate sensor...).
void  sensorsBegin();
void  sensorsLoop();
float sensorTemperature();   // NAN when unavailable: SHT31-D, then DS18B20, then external if fresh
float sensorHumidity();      // NAN when unavailable: SHT31-D, then external if fresh
// For thermal protection: the hottest of every valid reading (SHT31-D, DS18B20, fresh
// external value), so a hot heat sink is not hidden by cool air at canopy height. NAN if none.
float sensorProtectionTemperature();
bool  sensorLocalPresent();
const char* sensorSource();  // "sht31" | "ds18b20" | "external" | nullptr: where the temperature comes from
// false (and nothing stored) when tempC is outside -50..125 °C
bool  sensorsSetExternal(float tempC, float humidity);
