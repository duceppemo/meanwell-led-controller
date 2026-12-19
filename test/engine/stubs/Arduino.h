// Just enough of the Arduino core to compile src/Engine.cpp and src/Effects.cpp on a PC.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
using std::max; using std::min; using std::isnan;
typedef std::string String;
#ifndef PI
#define PI 3.14159265358979
#endif
#ifndef M_PI
#define M_PI PI
#endif
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
enum { LOW = 0, HIGH = 1, OUTPUT = 2 };
uint32_t millis();
inline long random(long lo, long hi) { return hi > lo ? lo + rand() % (hi - lo) : lo; }
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
