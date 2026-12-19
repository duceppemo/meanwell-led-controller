// Runs the real src/Engine.cpp on a PC: synced channels and the per-channel off switch.
// Build and run from the repository root (ArduinoJson comes with any firmware build):
//   g++ -std=c++17 -DBOARD_XIAO_C3 -Itest/engine/stubs -Iinclude -Isrc
//       -I.pio/libdeps/xiao-c3/ArduinoJson/src test/engine/engine_test.cpp src/Engine.cpp
//       src/Effects.cpp -o engine_test && ./engine_test        (one line)
#include "Config.h"
#include "Engine.h"
#include "Schedule.h"
#include "Channels.h"
#include "Sensors.h"
#include "TimeKeeper.h"

// --- stand-ins for the rest of the firmware
Config cfg;
Profiles profiles;
static uint32_t s_ms = 1000;
static float s_written[MAX_CHANNELS];
uint32_t millis() { return s_ms; }
void stateLock() {}
void stateUnlock() {}
bool configSave() { return true; }
float sensorProtectionTemperature() { return NAN; }
bool timeKnown() { return true; }
float timeMinuteOfDay() { return 720; }
time_t timeNow() { return 1790000000; }
void channelWrite(uint8_t i, float pct) { s_written[i] = pct; }
float channelDriverPct(uint8_t i) { return s_written[i]; }
float scheduleLevelAt(const ChannelSchedule& s, float, bool) { return s.n ? s.pts[0].level : 0; }   // flat curves

static int s_fails = 0;
static void out(const char* what, float a, float b, float c) {
  const float want[3] = { a, b, c };
  for (int i = 0; i < 3; i++)
    if (fabsf(s_written[i] - want[i]) > 0.6f) { s_fails++; printf("FAIL %s: channel %d is %.1f, expected %.1f\n", what, i + 1, s_written[i], want[i]); }
}
static void run(float seconds = 60) { for (int i = 0; i < seconds * 20; i++) { s_ms += 50; engineLoop(); } }
static void manual(float a, float b, float c) { const float l[3] = { a, b, c }; engineSetManual(l, 3); engineSetMode(MODE_MANUAL); run(); }
static void off(bool a, bool b, bool c) { cfg.ch[0].off = a; cfg.ch[1].off = b; cfg.ch[2].off = c; engineChannelsChanged(); }
static void sync(bool a, bool b, bool c) { cfg.ch[0].sync = a; cfg.ch[1].sync = b; cfg.ch[2].sync = c; engineChannelsChanged(); run(); }

int main() {
  cfg.numChannels = 3; cfg.master = 100; cfg.slewPctPerSec = 5; cfg.relayPin = -1; cfg.relayOffDelayS = 1;
  for (int i = 0; i < 3; i++) {
    cfg.ch[i].enabled = cfg.ch[i].effects = true;
    profiles.p[0].ch[i].n = 1; profiles.p[0].ch[i].pts[0] = { 0, 20.0f + 30 * i };   // 20, 50, 80
  }
  profiles.count = 1;
  engineBegin();

  run();                          out("auto, each on its own curve", 20, 50, 80);
  sync(false, true, true);        out("auto, 2 and 3 synced: curve of 2", 20, 50, 50);
  sync(true, true, true);         out("auto, all synced: curve of 1", 20, 20, 20);
  cfg.ch[1].off = true; run();    out("only 2 switched off", 20, 0, 20);
  cfg.ch[0].off = true; run();    out("the leader off still leads", 0, 0, 20);
  cfg.ch[0].off = cfg.ch[1].off = false; run(); out("back on", 20, 20, 20);
  sync(false, false, false);      out("unsynced: own curves again", 20, 50, 80);

  manual(10, 40, 70);             out("manual, independent", 10, 40, 70);
  sync(false, true, true);        out("synced in manual: level of 2", 10, 40, 40);
  manual(10, 40, 65);             out("old client moves 3 only", 10, 65, 65);
  manual(10, 30, 65);             out("old client moves 2 only", 10, 30, 30);
  manual(90, 30.4f, 30);          out("1 alone, 2 only rounded", 90, 30.4f, 30.4f);
  engineSetMode(MODE_AUTO); run();
  manual(20, 50, 50);             out("from auto, at the shown levels", 20, 50, 50);

  cfg.ch[2].off = true; run();    out("3 off in manual", 20, 50, 0);
  engineKnobTurn(10); run();      out("knob, 3 stays off", 24, 60, 0);
  cfg.ch[2].off = false; run();   out("3 comes back in step", 24, 60, 60);
  sync(true, true, true);         out("synced while the knob has control", 24, 24, 24);
  engineKnobTurn(10); run();
  if (fabsf(s_written[0] - s_written[1]) > 0.01f || fabsf(s_written[0] - s_written[2]) > 0.01f) { s_fails++; puts("FAIL knob pulls synced channels apart"); }

  // an old client sends the stale level of the channels it did not move
  auto send = [](float a, float b, float c) { const float l[3] = { a, b, c }; engineSetManual(l, 3); engineSetMode(MODE_MANUAL); run(); };   // as /api/mode does
  engineSetMode(MODE_AUTO); sync(false, false, false); manual(50, 50, 10); sync(true, true, false);
  send(50, 60, 10);               out("stale client: 2 to 60", 60, 60, 10);
  send(50, 65, 10);               out("stale client: 2 on to 65", 65, 65, 10);
  send(50, 63, 10);               out("stale client: 2 back to 63", 63, 63, 10);
  send(80, 63, 10);               out("then 1 to 80", 80, 80, 10);
  send(80, 82, 10); send(80, 84, 10); out("then 2 to 84 in small steps", 84, 84, 10);
  send(84, 84, 10);               out("nothing moved", 84, 84, 10);
  engineKnobTurn(-34); run(); send(84, 84, 10); out("same levels again after the knob", 84, 84, 10);
  engineSetMode(MODE_AUTO); run(); out("auto, 1 and 2 synced", 20, 20, 80);
  send(20, 70, 80);               out("straight from auto, 2 asked for", 70, 70, 80);

  // the knob, right after a channel was switched on (it is still ramping up)
  engineSetMode(MODE_AUTO); sync(false, true, true); run();
  off(false, true, false); run(); off(false, false, false); run(1);
  engineKnobTurn(2); run();       out("knob while 2 ramps up: 3 does not drop", 20.8f, 52, 52);
  engineSetMode(MODE_AUTO); sync(false, false, false);
  off(true, false, false); run(); off(false, false, false); run(1);
  engineKnobTurn(2); run();       out("the same, not synced", 20.5f, 51.25f, 82);

  // the knob still reaches 100 % when the brightest channel changes
  sync(true, true, true); engineKnobTurn(100); run(); out("full after sync", 100, 100, 100);
  engineSetMode(MODE_AUTO); sync(false, false, false); engineKnobTurn(2);
  off(false, false, true); run(); out("brightest one off: the others stay", 20.5f, 51.25f, 0);
  engineKnobTurn(100); run();     out("full with the brightest off", 40, 100, 0);
  off(false, false, false); run(); out("it comes back, the others stay", 40, 100, 100);
  engineKnobTurn(-100); off(true, false, false); off(false, false, false);
  engineKnobTurn(50); run();      out("ratios survive a trip to 0", 20, 50, 50);

  // turned while channels are switched off
  manual(20, 50, 80); off(true, true, true); run(); engineKnobTurn(2);
  off(false, false, false); run(); out("turned with all switched off", 20.5f, 51.25f, 82);
  engineSetMode(MODE_AUTO); off(false, true, false); run(); engineSetMode(MODE_OFF); run(1);
  engineKnobTurn(20); off(false, false, false); run();
  if (s_written[1] < 90) { s_fails++; puts("FAIL switched off during Off, then the knob: stays dark"); }

  cfg.ch[0].off = cfg.ch[1].off = cfg.ch[2].off = true; run(80); out("all off", 0, 0, 0);
  if (engineRelayOn()) { s_fails++; puts("FAIL relay still on with every channel switched off"); }
  cfg.ch[0].off = cfg.ch[1].off = cfg.ch[2].off = false;
  cfg.ch[1].off = true; cfg.lightningEnabled = true; engineSetMode(MODE_AUTO); run();
  engineTriggerStorm(60);
  bool flashed = false;
  for (int i = 0; i < 1200; i++) { s_ms += 50; engineLoop(); flashed |= s_written[0] > 99; if (s_written[1] > 0) { s_fails++; puts("FAIL lightning on a channel that is off"); break; } }
  if (!flashed) { s_fails++; puts("FAIL no lightning at all"); }
  engineSetMode(MODE_OFF); run(); out("off mode", 0, 0, 0);

  puts(s_fails ? "engine tests FAILED" : "all engine tests passed");
  return s_fails != 0;
}
