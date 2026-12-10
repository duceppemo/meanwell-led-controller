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
  char hostname[32];   // e.g. ledctrl-3914: identifies a controller across IP changes
  char mode[10];       // auto | manual | off | preview
  char source[6];      // knob | web (manual only)
  char profile[24];
  char clock[24];      // "2026-12-09 10:51:21"
  bool hasTemp; float temp;
  bool hasHum; float hum;   // %RH, from an SHT31-D (controller 0.3.0) or posted to the API
  float master;
  int32_t timeoutS;
  bool shutdown; float thermal;
  uint8_t nch; ChanState ch[MAX_CH];
};

struct Controller {
  IPAddress ip;
  bool online = false;
  uint8_t failures = 0;
  uint32_t lastOkMs = 0;
  CtrlStatus st = {};
  uint16_t autoReturnMin = 0;   // the controller's knob "Back to Auto after" (0 = never); the panel's Manual uses it too
  uint32_t cfgAtMs = 0;         // when it was last read from /api/config (0 = not yet)
  bool clock12 = false;         // the controller's Settings → Units (controller 0.3.3+)
  bool tempF = false;
};

enum class NetState : uint8_t { Connecting, Connected, Portal };

void     netBegin();
void     netLoop();                      // call from loop(): Wi-Fi state, setup portal, OTA
NetState netState();
uint32_t netVersion();                   // changes whenever anything the UI shows changes
String   netPanelName();                 // LEDpanel-XXXX (also the setup access point)
String   netPortalPassword();            // password of the setup access point
bool     netHasCredentials();
String   netSsid();
String   netIp();

// copy of the list (sorted by label) and the index of the selected controller in it
int  netControllers(Controller* out, int max, int* selected);
void netSelectIp(IPAddress ip);
void netRescan();
int  netForgetOffline();                 // drop controllers that do not answer; returns how many
void ctrlLabel(const Controller& c, char* out, size_t n);   // name if renamed, else hostname, else IP

// commands, each to an explicit controller; the newest replaces an unsent older one
void netSetMode(IPAddress target, const char* mode, uint32_t timeoutS = 0);
void netSetManual(IPAddress target, const float* levels, int n, uint32_t timeoutS = 0);   // timeoutS: back to Auto after
void netSetMaster(IPAddress target, float pct);

bool netSetOtaPassword(const String& pw);   // "" removes it; saved in NVS
bool netHasOtaPassword();
void netStartPortal();                   // Wi-Fi setup access point with a web page
void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned), void (*error)());
