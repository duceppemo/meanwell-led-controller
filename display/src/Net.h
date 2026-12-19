#pragma once
// Wi-Fi, controller discovery and the REST API client. HTTP runs on its own task so the
// screen never waits for the network; the UI reads snapshots and posts commands.
#include <Arduino.h>
#include <IPAddress.h>

static const int MAX_CTRL = 8;
static const int MAX_CH = 8;

struct ChanState { char name[16]; bool enabled, off, sync; float output, target, manual, base; };

struct CtrlStatus {
  bool valid;
  char name[32];       // device name ("LED Controller" unless renamed)
  char hostname[32];   // e.g. ledctrl-a1b2: identifies a controller while its MAC is not known
  char mac[18];        // wifi.mac ("E8:F6:0A:16:39:14"): tells controllers apart, even two with one hostname
  char mode[10];       // auto | manual | off | preview
  char source[6];      // knob | web (manual only)
  char profile[24];
  char clock[24];      // "2026-12-09 10:51:21"
  bool timeKnown;      // false: the controller's clock was never set (no NTP since boot)
  bool hasTemp; float temp;
  bool hasHum; float hum;   // %RH, from an SHT31-D (controller 0.3.0) or posted to the API
  float master;
  int32_t timeoutS;
  bool shutdown; float thermal;
  bool switches;       // channels can be switched off and synced one by one (controller 0.3.7)
  uint8_t nch; ChanState ch[MAX_CH];
};

struct Controller {
  uint16_t id = 0;              // stable while the panel runs: the selection and commands follow it, not the IP
  IPAddress ip;                 // 0.0.0.0 when its address went to another controller
  bool online = false;
  uint8_t failures = 0;
  uint32_t lastOkMs = 0;
  uint32_t lastTryMs = 0;       // last poll, answered or not (offline ones are polled less often)
  CtrlStatus st = {};
  uint16_t autoReturnMin = 0;   // the controller's knob "Back to Auto after" (0 = never); the panel's Manual uses it too
  uint32_t cfgAtMs = 0;         // last attempt to read /api/config (0 = not yet)
  bool cfgOk = false;           // /api/config was read: autoReturnMin and the units are the controller's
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
void netSelect(uint16_t id);
void netRescan();
int  netForgetOffline();                 // drop controllers that do not answer; returns how many
void ctrlLabel(const Controller& c, char* out, size_t n);     // name if renamed, else hostname, else IP
void ctrlAddress(const Controller& c, char* out, size_t n);   // IP, or the hostname while the IP is unknown

// Commands, each to one controller (by id), with one slot per controller: the newest
// replaces an unsent older one for the same controller, never one for another controller.
void netSetMode(uint16_t id, const char* mode, uint32_t timeoutS = 0);
// Manual returns to Auto after the controller's own knob timeout, read from /api/config
// before the command is sent.
void netSetManual(uint16_t id, const float* levels, int n);
void netSetMaster(uint16_t id, float pct);
// Switch one channel off or on, tie it to the other synced ones, or sync / unsync them all.
void netSetChannelOff(uint16_t id, int ch, bool off);
void netSetChannelSync(uint16_t id, int ch, bool sync);   // ch -1 = every channel
// The last command that could not be delivered ("Command failed", "Manual not sent", ...):
// copies its message and the id of the controller it was for, and returns a number that
// changes with each new one (0 = none yet).
uint32_t netLastError(char* out, size_t n, uint16_t* id);

bool netSetOtaPassword(const String& pw);   // "" removes it; saved in NVS; the panel restarts
bool netHasOtaPassword();
void netStartPortal();                   // Wi-Fi setup access point with a web page
void netSetOtaHooks(void (*start)(), void (*progress)(unsigned, unsigned), void (*error)());
