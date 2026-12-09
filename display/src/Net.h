#pragma once
// Wi-Fi, controller discovery and the REST API client. HTTP runs on its own task so the
// screen never waits for the network; the UI reads snapshots and posts commands.
#include <Arduino.h>
#include <IPAddress.h>

static const int MAX_CTRL = 8;
static const int MAX_CH = 8;

struct ChanState { char name[16]; bool enabled; float output, target, manual, base; };

struct CtrlStatus {
  bool valid;
  char name[32];       // device name ("LED Controller" unless renamed)
  char hostname[32];   // e.g. ledctrl-3914
  char mode[10];       // auto | manual | off | preview
  char source[6];      // knob | web (manual only)
  char profile[24];
  char clock[24];      // "2026-12-09 10:51:21"
  bool hasTemp; float temp;
  float master;
  int32_t timeoutS;
  bool shutdown; float thermal;
  uint8_t nch; ChanState ch[MAX_CH];
};

struct Controller {
  IPAddress ip;
  bool online;
  uint8_t failures;
  CtrlStatus st;
};

enum class NetState : uint8_t { Connecting, Connected, Portal };

void     netBegin();
void     netLoop();                      // call from loop(): Wi-Fi state, setup portal, OTA
NetState netState();
uint32_t netVersion();                   // changes whenever anything the UI shows changes
String   netPanelName();                 // LEDpanel-XXXX (also the setup access point)
String   netSsid();
String   netIp();

int  netControllers(Controller* out, int max);   // copy of the list, sorted by label
int  netSelected();                              // index into that list
void netSelect(int index);
void netRescan();
const char* ctrlLabel(const Controller& c);      // name if renamed, else hostname, else IP

// commands to the selected controller (latest wins while one is in flight)
void netSetMode(const char* mode, uint32_t timeoutS = 0);
void netSetManual(const float* levels, int n);
void netSetMaster(float pct);

void netStartPortal();                   // Wi-Fi setup access point with a web page
void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned));
