#include "Ui.h"
#include "Board.h"
#include "Touch.h"
#include "Net.h"

#ifndef PANEL_VERSION
#define PANEL_VERSION "dev"
#endif

namespace {

// palette of the web UI; channel colours by channel number, as in the web UI
constexpr uint16_t BG = rgb(0x0f1318), CARD = rgb(0x171d25), CARD2 = rgb(0x1e2630), FG = rgb(0xe6edf3),
                   MUTED = rgb(0x8b98a5), LINE = rgb(0x2a3441), ACC = rgb(0xf6c344), ACC2 = rgb(0x4fc3f7),
                   DANGER = rgb(0xff6b6b), OK = rgb(0x7ddc8a);
constexpr uint16_t CH_COL[8] = { rgb(0xf6c344), rgb(0x4fc3f7), rgb(0xff7b7b), rgb(0x7ddc8a),
                                 rgb(0xc792ea), rgb(0xffab70), rgb(0x64ffda), rgb(0xf48fb1) };

const lgfx::IFont* F_SMALL = &lgfx::fonts::Font2;   // 16 px, ASCII only
const lgfx::IFont* F_BIG = &lgfx::fonts::Font4;     // 26 px, ASCII only
using Datum = lgfx::textdatum_t;

enum Screen { S_NONE, S_SETUP, S_CONNECTING, S_SEARCH, S_DASH, S_SETTINGS, S_CHANNEL };
enum : uint8_t { B_PREV = 1, B_NEXT, B_SETTINGS, B_AUTO, B_MANUAL, B_OFF, B_PAUSE, B_BACK, B_RESCAN, B_CAL,
                 B_WIFI, B_FORGET, B_CANCEL, B_PRESSURE, B_CH_ON, B_CH_SYNC, B_SYNC_ALL, SL_MASTER = 40, SL_CH = 50 };

Screen s_scr = S_NONE;
int s_chan = -1;                     // channel whose screen is open (index in the controller's list)
bool s_settings = false, s_full = true, s_changed = true, s_wasValid = false;
uint32_t s_seenVer = 0;
Controller s_list[MAX_CTRL];
int s_n = 0, s_sel = 0;
uint16_t s_selId = 0;
char s_msg[64] = "";                 // one-line feedback on the settings screen
uint32_t s_msgAt = 0;                // when it was set: it gives way to the pressure line after 5 s
uint32_t s_wifiArmUntil = 0;         // "Wi-Fi setup" needs a second tap within 4 s
char s_netMsg[40] = "";              // a command that did not get through: shown on the dashboard for 5 s
uint32_t s_netMsgAt = 0, s_netErrSeen = 0;

// visible channel rows: indexes of enabled channels, at most 3, plus how many more exist
int s_rows[3], s_nRows = -1, s_more = 0;

// a value the panel just sent, shown until the controller reports it (or 3 s pass), so a
// slider does not jump back while the command is on its way
struct Hold { float v; uint32_t until; };
Hold s_holdCh[MAX_CH], s_holdMaster;

// touch
struct Hit { int16_t x, y, w, h; uint8_t id; };
Hit s_hits[24]; int s_nHits = 0;
bool s_down = false, s_swallow = false;
uint8_t s_pressId = 0;
int s_pressX = 0, s_pressY = 0, s_travel = 0;   // where the press began, and how far it went from there
int s_dragId = 0, s_dragOffset = 0; bool s_dragActive = false;
float s_dragVal = 0, s_dragSent = -1; uint32_t s_dragSentAt = 0;
uint32_t s_lastTouch = 0; bool s_dimmed = false;

// text cache: redraw a slot only when its text changes, so nothing flickers
char s_cache[32][80];

const int BAR_X = 14, BAR_W = 292;
const int ROW_Y0 = 66, ROW_H = 32, MASTER_Y = 164, BTN_Y = 200, BTN_H = 36;

// ---------------------------------------------------------------- helpers
void addHit(int x, int y, int w, int h, uint8_t id) {
  if (s_nHits < 24) s_hits[s_nHits++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id };
}
uint8_t hitAt(int x, int y) {
  for (int i = 0; i < s_nHits; i++) {
    const Hit& h = s_hits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return h.id;
  }
  return 0;
}

// The fonts are ASCII only: fold accented Latin letters from UTF-8 to plain ones
// ("Récif" -> "Recif") and turn anything else into '?'.
void ascii(const char* in, char* out, size_t n) {
  static const char* LATIN = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
  size_t k = 0;
  for (const uint8_t* p = (const uint8_t*)in; *p && k + 1 < n; p++) {
    if (*p < 0x80) out[k++] = *p;
    else if (*p == 0xC3 && p[1] >= 0x80 && p[1] <= 0xBF) { out[k++] = LATIN[p[1] - 0x80]; p++; }
    else if ((*p & 0xC0) == 0xC0) { out[k++] = '?'; while ((p[1] & 0xC0) == 0x80) p++; }
  }
  out[k] = 0;
}

// shorten s with "..." until it fits maxW pixels in the given font
void fit(const char* s, char* out, size_t n, const lgfx::IFont* font, int maxW) {
  gfx->setFont(font);
  strlcpy(out, s, n);
  if (gfx->textWidth(out) <= maxW) return;
  for (size_t len = strlen(out); len > 0; len--) {
    out[len] = 0;
    char t[64]; snprintf(t, sizeof(t), "%s...", out);
    if (gfx->textWidth(t) <= maxW) { strlcpy(out, t, n); return; }
  }
}

void text(int slot, int x, int y, int w, int h, const char* s, uint16_t fg, uint16_t bg,
          Datum datum = Datum::middle_left, const lgfx::IFont* font = nullptr) {
  // the key holds a hash of the whole text, so two long texts that only differ past what
  // fits in the key are still told apart
  uint32_t hash = 2166136261u;
  for (const char* p = s; *p; p++) hash = (hash ^ (uint8_t)*p) * 16777619u;
  char key[80];
  snprintf(key, sizeof(key), "%04X%04X%d%08lX%s", fg, bg, font == F_BIG, (unsigned long)hash, s);
  if (slot >= 0 && !strcmp(s_cache[slot], key)) return;
  if (slot >= 0) strlcpy(s_cache[slot], key, sizeof(s_cache[slot]));
  char shown[64];
  fit(s, shown, sizeof(shown), font ? font : F_SMALL, w - 8);   // never spill out of the box
  gfx->fillRect(x, y, w, h, bg);
  gfx->setFont(font ? font : F_SMALL);
  gfx->setTextColor(fg, bg);
  gfx->setTextDatum(datum);
  int tx = x + 4;
  if (datum == Datum::middle_center) tx = x + w / 2;
  else if (datum == Datum::middle_right) tx = x + w - 4;
  gfx->drawString(shown, tx, y + h / 2);
}

void button(int x, int y, int w, int h, const char* label, uint8_t id, bool active = false, uint16_t col = ACC2) {
  gfx->fillRoundRect(x, y, w, h, 7, active ? col : CARD2);
  gfx->drawRoundRect(x, y, w, h, 7, active ? col : LINE);
  gfx->setFont(F_SMALL);
  gfx->setTextColor(active ? BG : FG, active ? col : CARD2);
  gfx->setTextDatum(Datum::middle_center);
  gfx->drawString(label, x + w / 2, y + h / 2);
  addHit(x, y, w, h, id);
}

// track with a filled part; a knob when it can be dragged, a marker for the target level
void bar(int y, float val, float marker, uint16_t col, bool knob) {
  int h = 10;
  // knob (radius 7 around y + 5) and marker cover y - 3 .. y + 13: clear exactly that band,
  // which stays clear of the label above (ends at y - 3) and the next row (starts at y + 14)
  gfx->fillRect(BAR_X - 9, y - 3, BAR_W + 18, h + 7, BG);
  gfx->fillRoundRect(BAR_X, y, BAR_W, h, h / 2, LINE);
  int fw = (int)(BAR_W * constrain(val, 0.0f, 100.0f) / 100.0f);
  if (fw > 0) gfx->fillRoundRect(BAR_X, y, max(fw, h), h, h / 2, col);
  if (marker >= 0 && !knob) gfx->fillRect(BAR_X + (int)(BAR_W * constrain(marker, 0.0f, 100.0f) / 100.0f) - 1, y - 3, 2, h + 6, FG);
  if (knob) { gfx->fillCircle(BAR_X + fw, y + h / 2, 7, FG); gfx->drawCircle(BAR_X + fw, y + h / 2, 7, col); }
}

uint16_t modeColour(const char* m) {
  if (!strcmp(m, "auto")) return OK;
  if (!strcmp(m, "manual")) return ACC2;
  if (!strcmp(m, "off")) return DANGER;
  return ACC;
}

const Controller* cur() { return (s_n > 0 && s_sel < s_n) ? &s_list[s_sel] : nullptr; }
bool isManual(const Controller* c) { return c && c->st.valid && !strcmp(c->st.mode, "manual"); }

int countRows(const Controller& c) {
  int n = 0, all = 0;
  for (int i = 0; i < c.st.nch; i++) {
    if (!c.st.ch[i].enabled) continue;
    all++;
    if (n < 3) s_rows[n++] = i;
  }
  s_more = all - n;
  return n;
}

// Tapping a channel's row opens its screen, unless there is nothing to set there: one
// channel has nothing to sync with, and Off does the same as switching it off.
bool chanMenu(const Controller* c) {
  if (!c || !c->st.valid || !c->st.switches) return false;
  int used = 0; bool off = false;
  for (int i = 0; i < c->st.nch; i++) if (c->st.ch[i].enabled) { used++; off |= c->st.ch[i].off; }
  return used > 1 || off;
}
bool synced(const Controller& c, int i) { return c.st.ch[i].enabled && c.st.ch[i].sync; }
bool allSynced(const Controller& c) {
  for (int i = 0; i < c.st.nch; i++) if (c.st.ch[i].enabled && !c.st.ch[i].sync) return false;
  return true;
}

void clearHolds() { for (auto& h : s_holdCh) h.until = 0; s_holdMaster.until = 0; }
bool held(const Hold& h) { return h.until && (int32_t)(h.until - millis()) > 0; }
float shown(Hold& h, float reported) {
  if (!held(h)) return reported;
  if (fabsf(reported - h.v) < 0.6f) { h.until = 0; return reported; }   // the controller caught up
  return h.v;
}

float chanValue(const Controller& c, int r) {     // what row r shows right now
  int idx = s_rows[r];
  if (s_dragActive && s_dragId >= SL_CH) {       // a synced slider takes the other synced ones along
    int moved = s_rows[s_dragId - SL_CH];
    if (moved == idx || (synced(c, moved) && synced(c, idx))) return s_dragVal;
  }
  const ChanState& ch = c.st.ch[idx];
  return isManual(&c) ? shown(s_holdCh[idx], ch.manual) : ch.output;
}
float masterValue(const Controller& c) {
  if (s_dragId == SL_MASTER && s_dragActive) return s_dragVal;
  return shown(s_holdMaster, c.st.master);
}

// ---------------------------------------------------------------- dashboard
void registerDashHits() {
  s_nHits = 0;
  addHit(0, 0, 46, 32, B_PREV); addHit(228, 0, 46, 32, B_NEXT); addHit(274, 0, 46, 32, B_SETTINGS);
  // sliders: the band around each bar only, with a gap above the mode buttons
  // the rest of a channel's row, its name and level, also opens the channel's screen
  bool menu = chanMenu(cur());
  for (int r = 0; r < s_nRows; r++) addHit(0, ROW_Y0 + r * ROW_H + (menu ? 0 : 8), 320, menu ? 32 : 24, SL_CH + r);
  addHit(0, MASTER_Y + 8, 320, 25, SL_MASTER);
}

void dashDynamic() {
  const Controller* c = cur();
  if (!c) return;
  const CtrlStatus& st = c->st;
  char raw[40], label[40], key[56];

  // title: big font if it fits, otherwise small, shortened with "..." if still too long
  ctrlLabel(*c, raw, sizeof(raw)); ascii(raw, label, sizeof(label));
  gfx->setFont(F_BIG);
  const lgfx::IFont* tf = gfx->textWidth(label) <= 172 ? F_BIG : F_SMALL;
  text(0, 48, 0, 180, 32, label, c->online ? FG : MUTED, CARD, Datum::middle_center, tf);

  // arrows: lit only when there is another controller to go to
  snprintf(key, sizeof(key), "%d", s_n > 1);
  if (strcmp(s_cache[3], key)) {
    strlcpy(s_cache[3], key, sizeof(s_cache[3]));
    gfx->setFont(F_BIG); gfx->setTextDatum(Datum::middle_center);
    gfx->setTextColor(s_n > 1 ? FG : LINE, CARD);
    gfx->drawString("<", 22, 16);
    gfx->drawString(">", 250, 16);
  }

  if (!st.valid) {
    char w[64], addr[40];
    ctrlAddress(*c, addr, sizeof(addr));
    snprintf(w, sizeof(w), c->failures >= 2 ? "Not answering: %s" : "Waiting for %s ...", addr);
    text(1, 6, 35, 308, 26, w, c->failures >= 2 ? DANGER : MUTED, BG);
    return;
  }

  // mode pill, with the time left of any timed mode
  char pill[48], prof[24];
  uint16_t pc = modeColour(st.mode);
  ascii(st.profile, prof, sizeof(prof));
  if (st.shutdown) { snprintf(pill, sizeof(pill), "THERMAL SHUTDOWN"); pc = DANGER; }
  else if (!strcmp(st.mode, "auto")) snprintf(pill, sizeof(pill), "AUTO  %s", prof);
  else if (!strcmp(st.mode, "manual")) snprintf(pill, sizeof(pill), "MANUAL%s", !strcmp(st.source, "knob") ? "  knob" : "");
  else { snprintf(pill, sizeof(pill), "%s", st.mode); for (char* p = pill; *p; p++) *p = toupper(*p); }
  if (!st.shutdown && st.timeoutS > 0) {
    size_t k = strlen(pill);
    snprintf(pill + k, sizeof(pill) - k, "  %ld min", (long)((st.timeoutS + 59) / 60));
  }
  snprintf(key, sizeof(key), "%04X%s", pc, pill);
  if (strcmp(s_cache[1], key)) {
    strlcpy(s_cache[1], key, sizeof(s_cache[1]));
    char fitted[48]; fit(pill, fitted, sizeof(fitted), F_SMALL, 144);
    gfx->fillRect(6, 35, 164, 26, BG);
    gfx->drawRoundRect(8, 36, 160, 24, 12, pc);
    gfx->setFont(F_SMALL); gfx->setTextColor(pc, BG); gfx->setTextDatum(Datum::middle_center);
    gfx->drawString(fitted, 88, 48);
  }

  // clock, temperature and humidity, or the offline warning
  // in the controller's units (Settings → Units in its web UI); the API is always 24 h and °C
  char info[40], hhmm[8] = "--:--";   // also while the controller's clock was never set
  if (st.timeKnown && strlen(st.clock) >= 16) {
    int h = atoi(st.clock + 11);
    if (c->clock12) snprintf(hhmm, sizeof(hhmm), "%d:%.2s%c", (h % 12) ? h % 12 : 12, st.clock + 14, h < 12 ? 'a' : 'p');
    else snprintf(hhmm, sizeof(hhmm), "%.5s", st.clock + 11);
  }
  float t = c->tempF ? st.temp * 9 / 5 + 32 : st.temp;
  char u = c->tempF ? 'F' : 'C';
  bool warn = !c->online || s_netMsg[0];
  if (s_netMsg[0]) snprintf(info, sizeof(info), "%s", s_netMsg);
  else if (!c->online) snprintf(info, sizeof(info), "not answering");
  else if (st.hasTemp && st.hasHum) snprintf(info, sizeof(info), "%s %.1f%c %.0f%%", hhmm, t, u, st.hum);
  else if (st.hasTemp) snprintf(info, sizeof(info), "%s  %.1f %c", hhmm, t, u);
  else snprintf(info, sizeof(info), "%s", hhmm);
  text(2, 172, 36, 142, 24, info, warn ? DANGER : MUTED, BG, Datum::middle_right);

  bool manual = isManual(c), menu = chanMenu(c);
  for (int r = 0; r < s_nRows; r++) {
    int idx = s_rows[r];
    const ChanState& ch = st.ch[idx];
    int y = ROW_Y0 + r * ROW_H;
    float v = chanValue(*c, r);
    char name[80], nm[24], val[16];
    ascii(ch.name, nm, sizeof(nm));
    if (r == 2 && s_more > 0) snprintf(name, sizeof(name), "%s%s  (+%d in the web UI)", nm, synced(*c, idx) ? " (synced)" : "", s_more);
    else snprintf(name, sizeof(name), "%s%s", nm, synced(*c, idx) ? "  (synced)" : "");
    if (ch.off) snprintf(val, sizeof(val), menu ? "off  >" : "off");
    else snprintf(val, sizeof(val), menu ? "%.0f %%  >" : "%.0f %%", v);
    text(4 + r * 3, 8, y, 230, 16, name, c->online && !ch.off ? FG : MUTED, BG);
    text(5 + r * 3, 238, y, 76, 16, val, ch.off ? DANGER : FG, BG, Datum::middle_right);
    snprintf(key, sizeof(key), "%d,%d,%d,%d,%d", idx, (int)v, manual ? -1 : (int)ch.target, (int)manual, (int)ch.off);
    if (strcmp(s_cache[6 + r * 3], key)) {
      strlcpy(s_cache[6 + r * 3], key, sizeof(s_cache[6 + r * 3]));
      bar(y + 18, v, manual ? -1 : ch.target, ch.off ? MUTED : CH_COL[idx % 8], manual);
    }
  }

  float mv = masterValue(*c);
  char mval[16]; snprintf(mval, sizeof(mval), "%.0f %%", mv);
  text(20, 8, MASTER_Y, 200, 16, "Master", MUTED, BG);
  text(21, 208, MASTER_Y, 106, 16, mval, FG, BG, Datum::middle_right);
  snprintf(key, sizeof(key), "%d", (int)mv);
  if (strcmp(s_cache[22], key)) { strlcpy(s_cache[22], key, sizeof(s_cache[22])); bar(MASTER_Y + 18, mv, -1, MUTED, true); }

  // mode buttons, redrawn when the mode changes; "30 min off" lights only for a pause of up
  // to 30 min, a longer one (set from the web UI) lights Off
  bool off = !strcmp(st.mode, "off");
  bool paused = off && st.timeoutS > 0 && st.timeoutS <= 1800;
  snprintf(key, sizeof(key), "%s%d%d%d", st.mode, (int)paused, (int)c->online, (int)menu);
  if (strcmp(s_cache[23], key)) {
    strlcpy(s_cache[23], key, sizeof(s_cache[23]));
    registerDashHits();
    int w = 75, g = 4, x = 6;
    button(x, BTN_Y, w, BTN_H, "Auto", B_AUTO, !strcmp(st.mode, "auto"), OK); x += w + g;
    button(x, BTN_Y, w, BTN_H, "Manual", B_MANUAL, manual, ACC2); x += w + g;
    button(x, BTN_Y, w, BTN_H, "Off", B_OFF, off && !paused, DANGER); x += w + g;
    button(x, BTN_Y, w, BTN_H, "30 min off", B_PAUSE, paused, ACC);
  }
}

void dashFull() {
  gfx->fillScreen(BG);
  gfx->fillRect(0, 0, 320, 32, CARD);
  for (int i = 0; i < 3; i++) gfx->fillRect(286, 9 + i * 6, 22, 3, FG);   // settings icon
  const Controller* c = cur();
  s_nRows = c ? countRows(*c) : 0;
  s_wasValid = c && c->st.valid;
  registerDashHits();   // also usable before the first status arrives
  dashDynamic();
}

// ---------------------------------------------------------------- one channel: on / off, sync
bool chanOpen() {   // still there, and still something to set
  const Controller* c = cur();
  return s_chan >= 0 && chanMenu(c) && s_chan < c->st.nch && c->st.ch[s_chan].enabled;
}

void channelDynamic() {
  const Controller* c = cur();
  if (!c || !chanOpen()) return;
  const ChanState& ch = c->st.ch[s_chan];
  char nm[24], l[96], key[16];
  ascii(ch.name, nm, sizeof(nm));
  text(0, 10, 4, 300, 30, nm, CH_COL[s_chan % 8], BG, Datum::middle_center, F_BIG);

  if (s_netMsg[0]) snprintf(l, sizeof(l), "%s", s_netMsg);
  else if (!c->online) snprintf(l, sizeof(l), "not answering");
  else if (ch.off) snprintf(l, sizeof(l), "Switched off");
  else snprintf(l, sizeof(l), "%.0f %%", ch.output);
  text(1, 6, 38, 308, 18, l, s_netMsg[0] || !c->online || ch.off ? DANGER : FG, BG, Datum::middle_center);

  // what it is tied to
  size_t k = 0; l[0] = 0;
  for (int i = 0; i < c->st.nch; i++) {
    if (i == s_chan || !synced(*c, i)) continue;
    char o[24]; ascii(c->st.ch[i].name, o, sizeof(o));
    k += snprintf(l + k, sizeof(l) - k, "%s%s", k ? ", " : ch.sync ? "Synced with " : "Synced: ", o);
    if (k >= sizeof(l)) break;
  }
  if (!l[0]) strlcpy(l, ch.sync ? "Sync another channel to move them together" : "Moves on its own", sizeof(l));
  text(2, 6, 58, 308, 18, l, MUTED, BG, Datum::middle_center);

  bool all = allSynced(*c);
  snprintf(key, sizeof(key), "%d%d%d", (int)ch.off, (int)ch.sync, (int)all);
  if (!strcmp(s_cache[3], key)) return;
  strlcpy(s_cache[3], key, sizeof(s_cache[3]));
  s_nHits = 0;
  button(8, 86, 149, 44, ch.off ? "Switch on" : "Switch off", B_CH_ON, ch.off, DANGER);
  button(163, 86, 149, 44, ch.sync ? "Synced" : "Sync", B_CH_SYNC, ch.sync, ACC2);
  button(8, 138, 304, 40, all ? "Unsync all channels" : "Sync all channels", B_SYNC_ALL);
  button(8, 190, 304, 42, "Back", B_BACK);
}

void channelFull() {
  gfx->fillScreen(BG);
  channelDynamic();
}

// ---------------------------------------------------------------- other screens
void lines(const char* const* l, int n, int y0) {
  for (int i = 0; i < n; i++) text(-1, 6, y0 + i * 22, 308, 20, l[i], i == 0 ? FG : MUTED, BG, Datum::middle_center);
}

void wifiButton(int x, int y, int w, int h) {
  bool armed = s_wifiArmUntil && (int32_t)(s_wifiArmUntil - millis()) > 0;
  button(x, y, w, h, armed ? "Tap again" : "Wi-Fi setup", B_WIFI, armed, ACC);
}

void setupFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 8, 320, 30, "Wi-Fi setup", FG, BG, Datum::middle_center, F_BIG);
  String l1 = "1. On your phone, join " + netPanelName();
  String l2 = "2. Wi-Fi password: " + netPortalPassword();
  String l3 = "3. If no page opens, go to http://" + netIp();
  const char* l[] = { l1.c_str(), l2.c_str(), l3.c_str(), "4. Pick your network, enter its password" };
  for (int i = 0; i < 4; i++) text(-1, 6, 48 + i * 24, 308, 22, l[i], i == 1 ? ACC : FG, BG, Datum::middle_center);
  if (netHasCredentials()) button(90, 186, 140, 40, "Cancel", B_CANCEL);
}

void connectingFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 40, 320, 30, "Connecting", FG, BG, Datum::middle_center, F_BIG);
  char ss[40]; ascii(netSsid().c_str(), ss, sizeof(ss));
  String l1 = String("to ") + ss + " ...";
  const char* l[] = { l1.c_str(), "Wrong network or password?" };
  lines(l, 2, 84);
  wifiButton(80, 170, 160, 40);
}

void searchFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 30, 320, 30, "Looking for controllers", FG, BG, Datum::middle_center, F_BIG);
  char ss[40]; ascii(netSsid().c_str(), ss, sizeof(ss));
  String l1 = String("Panel ") + netIp() + " on " + ss;
  const char* l[] = { l1.c_str(), "Controllers must be on the same network." };
  lines(l, 2, 74);
  button(20, 170, 130, 40, "Search again", B_RESCAN);
  button(170, 170, 130, 40, "Settings", B_SETTINGS);
}

void settingsInfo() {
  char l[4][64], ss[40];
  ascii(netSsid().c_str(), ss, sizeof(ss));
  int online = 0; for (int i = 0; i < s_n; i++) online += s_list[i].online;
  snprintf(l[0], sizeof(l[0]), "Panel: %s   firmware %s", netPanelName().c_str(), PANEL_VERSION);
  snprintf(l[1], sizeof(l[1]), "Wi-Fi: %s   %s", netIp().c_str(), ss);
  snprintf(l[2], sizeof(l[2]), "Controllers: %d known, %d answering", s_n, online);
  // a message after an action, otherwise the pressure of the last touch against the level
  if (s_msg[0]) snprintf(l[3], sizeof(l[3]), "%s", s_msg);
  else snprintf(l[3], sizeof(l[3]), "Last touch %d, needs %d", touchLastPressure(),
                touchLevelPressure(touchLevel()));
  for (int i = 0; i < 4; i++) text(24 + i, 6, 38 + i * 20, 308, 18, l[i], i == 3 ? ACC : MUTED, BG);
}

void settingsFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 4, 320, 30, "Panel settings", FG, BG, Datum::middle_center, F_BIG);
  settingsInfo();
  int w = 149, h = 32;
  button(8, 124, w, h, "Back", B_BACK, true, ACC2);
  button(163, 124, w, h, "Search again", B_RESCAN);
  button(8, 162, w, h, "Calibrate touch", B_CAL);
  button(163, 162, w, h, "Forget offline", B_FORGET);
  wifiButton(8, 200, 100, h);
  // the label shows the level in use; each tap moves to the next one
  char tp[40]; snprintf(tp, sizeof(tp), "Touch: %s", touchLevelName(touchLevel()));
  button(114, 200, 198, h, tp, B_PRESSURE);
}

void drawFull() {
  s_nHits = 0;
  memset(s_cache, 0, sizeof(s_cache));
  switch (s_scr) {
    case S_SETUP: setupFull(); break;
    case S_CONNECTING: connectingFull(); break;
    case S_SEARCH: searchFull(); break;
    case S_DASH: dashFull(); break;
    case S_SETTINGS: settingsFull(); break;
    case S_CHANNEL: channelFull(); break;
    default: break;
  }
#ifdef PANEL_SCREENSHOT
  // a small red corner on every screen: this build runs an open screenshot server on :8080
  // (Shot.cpp leaves it out of /screen.bmp)
  gfx->fillTriangle(312, 0, 319, 0, 319, 7, DANGER);
#endif
}

// ---------------------------------------------------------------- actions
float sliderValue(int x) { return constrain((x - BAR_X) * 100.0f / BAR_W, 0.0f, 100.0f); }

bool sliderAllowed(int id) {
  const Controller* c = cur();
  if (!c || !c->st.valid || !c->online) return false;
  if (id == SL_MASTER) return true;
  return id >= SL_CH && id < SL_CH + s_nRows && isManual(c);   // channels only in Manual
}

int knobX(int id) {
  const Controller* c = cur();
  float v = id == SL_MASTER ? masterValue(*c) : chanValue(*c, id - SL_CH);
  return BAR_X + (int)(BAR_W * v / 100.0f);
}

// the rest of the press does nothing either: a drag cut short must not count as a tap on the row
void cancelDrag() {
  if (s_dragId || s_pressId >= SL_CH) s_pressId = 0;
  s_dragId = 0; s_dragActive = false; s_changed = true;
}

// Channel levels go out while dragging (4 per second); master only on release, because
// the controller saves its settings to flash on every master change.
void sendDrag(bool final) {
  const Controller* c = cur();
  if (!c || !c->st.valid) return;
  // s_dragSent starts at the knob's value: touching the knob without moving it sends nothing
  if ((int)s_dragVal == (int)s_dragSent) return;
  if (s_dragId == SL_MASTER) {
    if (!final) return;
    s_dragSent = s_dragVal;
    netSetMaster(c->id, s_dragVal);
    s_holdMaster = { s_dragVal, millis() + 3000 };
    return;
  }
  if (!final && millis() - s_dragSentAt < 250) return;
  s_dragSentAt = millis(); s_dragSent = s_dragVal;
  int idx = s_rows[s_dragId - SL_CH];
  for (int i = 0; i < c->st.nch; i++)
    if (i == idx || (synced(*c, idx) && synced(*c, i))) s_holdCh[i] = { s_dragVal, millis() + 3000 };
  // other channels: what the panel itself sent last, so a quick second drag does not
  // carry the first channel's old level
  float levels[MAX_CH];
  for (int i = 0; i < c->st.nch; i++) levels[i] = held(s_holdCh[i]) ? s_holdCh[i].v : c->st.ch[i].manual;
  netSetManual(c->id, levels, c->st.nch);   // each drag restarts the auto-return, like a knob click
}

void action(uint8_t id) {
  const Controller* c = cur();
  bool live = c && c->st.valid && c->online;
  if (id >= SL_CH) {   // a tap on a channel's row, not a drag of its knob
    if (chanMenu(c) && id - SL_CH < s_nRows) s_chan = s_rows[id - SL_CH];
    return;
  }
  switch (id) {
    case B_PREV: if (s_n > 1) netSelect(s_list[(s_sel + s_n - 1) % s_n].id); break;
    case B_NEXT: if (s_n > 1) netSelect(s_list[(s_sel + 1) % s_n].id); break;
    case B_SETTINGS: s_settings = true; s_msg[0] = 0; break;
    case B_BACK: s_settings = false; s_chan = -1; break;
    case B_CH_ON: if (live && chanOpen()) netSetChannelOff(c->id, s_chan, !c->st.ch[s_chan].off); break;
    case B_CH_SYNC: if (live && chanOpen()) { clearHolds(); netSetChannelSync(c->id, s_chan, !c->st.ch[s_chan].sync); } break;
    case B_SYNC_ALL: if (live) { clearHolds(); netSetChannelSync(c->id, -1, !allSynced(*c)); } break;
    case B_RESCAN: netRescan(); snprintf(s_msg, sizeof(s_msg), "Searching ..."); s_msgAt = millis(); s_changed = true; break;
    case B_CAL:
      snprintf(s_msg, sizeof(s_msg), touchCalibrate() ? "Touch calibrated" : "Calibration failed, old one kept");
      s_msgAt = millis();
      uiInvalidate();
      break;
    case B_FORGET: snprintf(s_msg, sizeof(s_msg), "Forgot %d controller(s)", netForgetOffline()); s_msgAt = millis(); s_changed = true; break;
    case B_WIFI:
      if (s_wifiArmUntil && (int32_t)(s_wifiArmUntil - millis()) > 0) {
        s_wifiArmUntil = 0; s_settings = false;
        netStartPortal();
        uiInvalidate();
      } else { s_wifiArmUntil = millis() + 4000; s_full = true; }
      break;
    case B_CANCEL: ESP.restart(); break;   // the saved Wi-Fi details are still there
    case B_PRESSURE:
      touchSetLevel(touchLevel() + 1);   // wraps from Extra firm back to Extra light
      s_msg[0] = 0;                      // show the live pressure line
      s_full = true;
      break;
    case B_AUTO: if (live) netSetMode(c->id, "auto"); break;
    case B_OFF: if (live) netSetMode(c->id, "off"); break;
    case B_PAUSE: if (live) netSetMode(c->id, "off", 1800); break;
    case B_MANUAL:
      // like the web UI: start Manual from the level before master scaling
      if (live) {
        float levels[MAX_CH];
        for (int i = 0; i < c->st.nch; i++) levels[i] = roundf(c->st.ch[i].base);
        clearHolds();
        netSetManual(c->id, levels, c->st.nch);
      }
      break;
  }
}

void handleTouch() {
  int x, y;
  bool p = touchRead(x, y);
  if (p) s_lastTouch = millis();
  if (p && !s_down) {
    s_down = true;
    if (s_dimmed) { s_swallow = true; return; }   // the first touch only wakes the screen
    s_pressId = hitAt(x, y); s_pressX = x; s_pressY = y; s_travel = 0;
    // a slider moves only when the press starts on its knob; a tap anywhere else on the
    // row opens the channel's screen, if it has one. The knob keeps its offset from the
    // finger, so it does not jump to the finger either.
    bool label = s_pressId >= SL_CH && y < ROW_Y0 + (s_pressId - SL_CH) * ROW_H + 14;   // the name and level above the bar
    if (s_scr == S_DASH && !label && sliderAllowed(s_pressId)) {
      // read the knob before the drag is active: during a drag knobX() follows s_dragVal
      int kx = knobX(s_pressId);
      if (abs(x - kx) <= 24) {
        s_dragOffset = kx - x;
        s_dragVal = sliderValue(kx); s_dragSent = s_dragVal;
        s_dragId = s_pressId; s_dragActive = true;
        s_changed = true;
      }
    }
  } else if (p && s_down) {
    if (s_swallow) return;
    s_travel = max(s_travel, max(abs(x - s_pressX), abs(y - s_pressY)));
    if (!s_dragId) return;
    if (!sliderAllowed(s_dragId)) { cancelDrag(); return; }   // e.g. the mode left Manual mid-drag
    if (s_travel < 4) return;   // a finger resting on the knob changes nothing
    // the knob keeps its offset from the finger, except at the ends of the bar, so 0 and
    // 100 % stay reachable however far off-centre the finger landed
    float v = x <= BAR_X ? 0.0f : x >= BAR_X + BAR_W ? 100.0f : sliderValue(x + s_dragOffset);
    if ((int)v != (int)s_dragVal) { s_dragVal = v; s_changed = true; sendDrag(false); }
  } else if (!p && s_down) {
    s_down = false;
    if (s_swallow) { s_swallow = false; return; }
    if (s_dragId) {
      if (s_dragActive && sliderAllowed(s_dragId)) sendDrag(true);
      cancelDrag();
    } else if (s_pressId && hitAt(x, y) == s_pressId && (s_pressId < SL_CH || s_travel <= 12)) action(s_pressId);   // a swipe along a row is not a tap
    s_pressId = 0;
  }
}

void backlight() {
  // dim after 1 min without touch, off after 5 min; the next touch only wakes it. The
  // setup screen stays bright while someone is configuring the panel.
  static uint8_t level = 255;
  uint32_t idle = millis() - s_lastTouch;
  if (idle > 300000) { s_lastTouch = millis() - 300000; idle = 300000; }   // never let it wrap (49.7 days)
  uint8_t want = s_scr == S_SETUP || idle < 60000 ? 255 : idle < 300000 ? 30 : 0;
  s_dimmed = want < 255;
  if (want != level) { level = want; ledcWrite(TFT_BL, want); }
}

int s_otaLast = -1;

}  // namespace

void uiBegin() {
  ledcAttach(TFT_BL, 5000, 8);
  ledcWrite(TFT_BL, 255);
  s_lastTouch = millis();
}

void uiInvalidate() {
  s_full = true;
  s_lastTouch = millis();
  s_dimmed = false;
  ledcWrite(TFT_BL, 255);
}

void uiOtaStart() { s_otaLast = -1; uiShowUpdating(0, 1); }

void uiShowUpdating(unsigned done, unsigned total) {
  int pct = total ? (int)(done * 100ULL / total) : 0;
  if (s_otaLast < 0) { gfx->fillScreen(BG); ledcWrite(TFT_BL, 255); s_dimmed = false; }
  if (pct == s_otaLast) return;
  s_otaLast = pct;
  char t[32]; snprintf(t, sizeof(t), "Updating panel  %d %%", pct);
  text(-1, 0, 100, 320, 30, t, FG, BG, Datum::middle_center, F_BIG);
  gfx->fillRect(20, 150, 280 * pct / 100, 10, ACC2);
}

void uiOtaError() { s_otaLast = -1; uiInvalidate(); }

void uiLoop() {
  uint32_t v = netVersion();
  if (v != s_seenVer) {
    s_seenVer = v;
    int sel = 0;
    s_n = netControllers(s_list, MAX_CTRL, &sel);
    uint16_t id = s_n ? s_list[sel].id : 0;
    s_sel = sel;
    // another controller on screen: a message about the last one's command goes
    if (id != s_selId) { s_selId = id; s_full = true; clearHolds(); cancelDrag(); s_netMsg[0] = 0; s_chan = -1; }
    s_changed = true;
    char m[40]; uint16_t errId = 0;
    uint32_t seq = netLastError(m, sizeof(m), &errId);
    if (seq != s_netErrSeen) {
      s_netErrSeen = seq;
      // shown only when it is about the controller on screen, not one switched away from
      if (errId == s_selId) { strlcpy(s_netMsg, m, sizeof(s_netMsg)); s_netMsgAt = millis(); }
    }
  }
  if (s_netMsg[0] && millis() - s_netMsgAt > 5000) { s_netMsg[0] = 0; s_changed = true; }
  if (s_chan >= 0 && !chanOpen()) s_chan = -1;
  NetState ns = netState();
  Screen want = ns == NetState::Portal ? S_SETUP
              : s_settings ? S_SETTINGS
              : ns == NetState::Connecting ? S_CONNECTING
              : s_n == 0 ? S_SEARCH
              : s_chan >= 0 ? S_CHANNEL : S_DASH;
  if (want != s_scr) { s_scr = want; s_full = true; cancelDrag(); s_pressId = 0; }   // no drag survives a screen change
  if (s_scr == S_DASH && cur()) {
    const Controller& c = *cur();
    int oldMore = s_more, oldRows[3] = { s_rows[0], s_rows[1], s_rows[2] };
    int rows = countRows(c);
    bool layout = rows != s_nRows || s_more != oldMore || memcmp(oldRows, s_rows, sizeof(oldRows));
    if (layout || c.st.valid != s_wasValid) { s_full = true; cancelDrag(); }
  }
  if (s_wifiArmUntil && (int32_t)(s_wifiArmUntil - millis()) <= 0) { s_wifiArmUntil = 0; s_full = true; }
  static int shownPressure = -1;   // keep the settings pressure line live
  if (s_scr == S_SETTINGS && touchLastPressure() != shownPressure) { shownPressure = touchLastPressure(); s_changed = true; }
  if (s_msg[0] && millis() - s_msgAt > 5000) { s_msg[0] = 0; if (s_scr == S_SETTINGS) s_changed = true; }

  if (s_full) { drawFull(); s_full = false; s_changed = false; }
  else if (s_changed) {
    if (s_scr == S_DASH) dashDynamic();
    else if (s_scr == S_CHANNEL) channelDynamic();
    else if (s_scr == S_SETTINGS) settingsInfo();
    s_changed = false;
  }
  handleTouch();
  backlight();
}
