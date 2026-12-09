#include "Ui.h"
#include "Board.h"
#include "Touch.h"
#include "Net.h"

#ifndef PANEL_VERSION
#define PANEL_VERSION "dev"
#endif

namespace {

// palette of the web UI
constexpr uint16_t BG = rgb(0x0f1318), CARD = rgb(0x171d25), CARD2 = rgb(0x1e2630), FG = rgb(0xe6edf3),
                   MUTED = rgb(0x8b98a5), LINE = rgb(0x2a3441), ACC = rgb(0xf6c344), ACC2 = rgb(0x4fc3f7),
                   DANGER = rgb(0xff6b6b), OK = rgb(0x7ddc8a);
constexpr uint16_t CH_COL[3] = { rgb(0xf6c344), rgb(0x4fc3f7), rgb(0xff7b7b) };

const lgfx::IFont* F_SMALL = &lgfx::fonts::Font2;   // 16 px
const lgfx::IFont* F_BIG = &lgfx::fonts::Font4;     // 26 px

enum Screen { S_NONE, S_SETUP, S_CONNECTING, S_SEARCH, S_DASH, S_SETTINGS };
enum : uint8_t { B_PREV = 1, B_NEXT, B_SETTINGS, B_AUTO, B_MANUAL, B_OFF, B_PAUSE, B_BACK, B_RESCAN, B_CAL, B_WIFI,
                 SL_MASTER = 40, SL_CH = 50 };

Screen s_scr = S_NONE;
bool s_settings = false, s_full = true, s_changed = true;
uint32_t s_seenVer = 0;
Controller s_list[MAX_CTRL];
int s_n = 0, s_sel = 0;

// visible channel rows: indexes of enabled channels, at most 3
int s_rows[3], s_nRows = -1;

// touch
struct Hit { int16_t x, y, w, h; uint8_t id; };
Hit s_hits[20]; int s_nHits = 0;
bool s_down = false, s_swallow = false;
uint8_t s_pressId = 0;
int s_dragId = 0; float s_dragVal = 0; uint32_t s_dragSentAt = 0; float s_dragSent = -1;
uint32_t s_lastTouch = 0; bool s_dimmed = false;

// text cache: redraw a slot only when its text changes, so nothing flickers
char s_cache[32][48];

const int BAR_X = 14, BAR_W = 292;
const int ROW_Y0 = 66, ROW_H = 32, MASTER_Y = 164, BTN_Y = 200, BTN_H = 36;

void addHit(int x, int y, int w, int h, uint8_t id) {
  if (s_nHits < 20) s_hits[s_nHits++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id };
}
uint8_t hitAt(int x, int y) {
  for (int i = 0; i < s_nHits; i++) {
    const Hit& h = s_hits[i];
    if (x >= h.x && x < h.x + h.w && y >= h.y && y < h.y + h.h) return h.id;
  }
  return 0;
}

void text(int slot, int x, int y, int w, int h, const char* s, uint16_t fg, uint16_t bg,
          lgfx::textdatum_t datum = lgfx::textdatum_t::middle_left, const lgfx::IFont* font = nullptr) {
  char key[48];
  snprintf(key, sizeof(key), "%04X%04X%s", fg, bg, s);
  if (slot >= 0 && !strcmp(s_cache[slot], key)) return;
  if (slot >= 0) strlcpy(s_cache[slot], key, sizeof(s_cache[slot]));
  gfx->fillRect(x, y, w, h, bg);
  gfx->setFont(font ? font : F_SMALL);
  gfx->setTextColor(fg, bg);
  gfx->setTextDatum(datum);
  int tx = x + 4;
  if (datum == lgfx::textdatum_t::middle_center) tx = x + w / 2;
  else if (datum == lgfx::textdatum_t::middle_right) tx = x + w - 4;
  gfx->drawString(s, tx, y + h / 2);
}

void button(int x, int y, int w, int h, const char* label, uint8_t id, bool active = false, uint16_t col = ACC2) {
  gfx->fillRoundRect(x, y, w, h, 7, active ? col : CARD2);
  gfx->drawRoundRect(x, y, w, h, 7, active ? col : LINE);
  gfx->setFont(F_SMALL);
  gfx->setTextColor(active ? BG : FG, active ? col : CARD2);
  gfx->setTextDatum(lgfx::textdatum_t::middle_center);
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

int countRows(const Controller& c) {
  int n = 0;
  for (int i = 0; i < c.st.nch && n < 3; i++) if (c.st.ch[i].enabled) s_rows[n++] = i;
  return n;
}

// ---------------------------------------------------------------- dashboard
void dashDynamic() {
  const Controller* c = cur();
  if (!c) return;
  const CtrlStatus& st = c->st;

  // title (shrinks for long names)
  const char* label = ctrlLabel(*c);
  text(0, 46, 0, 182, 32, label, c->online ? FG : MUTED, CARD, lgfx::textdatum_t::middle_center,
       strlen(label) > 11 ? F_SMALL : F_BIG);

  if (!st.valid) {
    char w[48]; snprintf(w, sizeof(w), "Waiting for %s ...", c->ip.toString().c_str());
    text(1, 8, 36, 304, 24, w, MUTED, BG);
    return;
  }

  // mode pill
  char pill[40];
  uint16_t pc = modeColour(st.mode);
  if (st.shutdown) { snprintf(pill, sizeof(pill), "THERMAL SHUTDOWN"); pc = DANGER; }
  else if (!strcmp(st.mode, "auto")) snprintf(pill, sizeof(pill), "AUTO  %s", st.profile);
  else if (!strcmp(st.mode, "manual")) snprintf(pill, sizeof(pill), "MANUAL%s", !strcmp(st.source, "knob") ? "  knob" : "");
  else if (!strcmp(st.mode, "off") && st.timeoutS > 0) snprintf(pill, sizeof(pill), "OFF  %ld min", (long)((st.timeoutS + 59) / 60));
  else { snprintf(pill, sizeof(pill), "%s", st.mode); for (char* p = pill; *p; p++) *p = toupper(*p); }
  pill[22] = 0;
  char key[48]; snprintf(key, sizeof(key), "%04X%s", pc, pill);
  if (strcmp(s_cache[1], key)) {
    strlcpy(s_cache[1], key, sizeof(s_cache[1]));
    gfx->fillRect(6, 35, 196, 26, BG);
    gfx->drawRoundRect(8, 36, 192, 24, 12, pc);
    gfx->setFont(F_SMALL); gfx->setTextColor(pc, BG); gfx->setTextDatum(lgfx::textdatum_t::middle_center);
    gfx->drawString(pill, 104, 48);
  }

  // clock and temperature, or the offline warning
  char info[40];
  if (!c->online) snprintf(info, sizeof(info), "not answering");
  else if (st.hasTemp) snprintf(info, sizeof(info), "%.5s  %.1f C", strlen(st.clock) >= 16 ? st.clock + 11 : "--:--", st.temp);
  else snprintf(info, sizeof(info), "%.5s", strlen(st.clock) >= 16 ? st.clock + 11 : "--:--");
  text(2, 204, 36, 110, 24, info, c->online ? MUTED : DANGER, BG, lgfx::textdatum_t::middle_right);

  bool manual = !strcmp(st.mode, "manual");
  for (int r = 0; r < s_nRows; r++) {
    const ChanState& ch = st.ch[s_rows[r]];
    int y = ROW_Y0 + r * ROW_H;
    bool dragging = s_dragId == SL_CH + r;
    float v = dragging ? s_dragVal : (manual ? ch.manual : ch.output);
    char val[16]; snprintf(val, sizeof(val), "%.0f %%", v);
    text(4 + r * 3, 8, y, 200, 16, ch.name, FG, BG);
    text(5 + r * 3, 208, y, 104, 16, val, FG, BG, lgfx::textdatum_t::middle_right);
    snprintf(key, sizeof(key), "%d,%d,%d", (int)v, manual ? -1 : (int)ch.target, (int)manual);
    if (strcmp(s_cache[6 + r * 3], key)) {
      strlcpy(s_cache[6 + r * 3], key, sizeof(s_cache[6 + r * 3]));
      bar(y + 18, v, manual ? -1 : ch.target, CH_COL[r % 3], manual);
    }
  }

  // master
  float mv = s_dragId == SL_MASTER ? s_dragVal : st.master;
  char mval[16]; snprintf(mval, sizeof(mval), "%.0f %%", mv);
  text(20, 8, MASTER_Y, 200, 16, "Master", MUTED, BG);
  text(21, 208, MASTER_Y, 104, 16, mval, FG, BG, lgfx::textdatum_t::middle_right);
  snprintf(key, sizeof(key), "%d", (int)mv);
  if (strcmp(s_cache[22], key)) { strlcpy(s_cache[22], key, sizeof(s_cache[22])); bar(MASTER_Y + 18, mv, -1, MUTED, true); }

  // mode buttons, redrawn when the mode changes
  bool paused = !strcmp(st.mode, "off") && st.timeoutS > 0;
  snprintf(key, sizeof(key), "%s%d", st.mode, (int)paused);
  if (strcmp(s_cache[23], key)) {
    strlcpy(s_cache[23], key, sizeof(s_cache[23]));
    s_nHits = 0;   // the buttons are re-added below; re-add the rest too
    addHit(0, 0, 46, 32, B_PREV); addHit(228, 0, 46, 32, B_NEXT); addHit(274, 0, 46, 32, B_SETTINGS);
    for (int r = 0; r < s_nRows; r++) addHit(0, ROW_Y0 + r * ROW_H, 320, ROW_H, SL_CH + r);
    addHit(0, MASTER_Y, 320, 34, SL_MASTER);
    int w = 75, g = 4, x = 6;
    button(x, BTN_Y, w, BTN_H, "Auto", B_AUTO, !strcmp(st.mode, "auto"), OK); x += w + g;
    button(x, BTN_Y, w, BTN_H, "Manual", B_MANUAL, manual, ACC2); x += w + g;
    button(x, BTN_Y, w, BTN_H, "Off", B_OFF, !strcmp(st.mode, "off") && !paused, DANGER); x += w + g;
    button(x, BTN_Y, w, BTN_H, "30 min off", B_PAUSE, paused, ACC);
  }
}

void dashFull() {
  gfx->fillScreen(BG);
  gfx->fillRect(0, 0, 320, 32, CARD);
  gfx->setFont(F_BIG); gfx->setTextDatum(lgfx::textdatum_t::middle_center);
  gfx->setTextColor(s_n > 1 ? FG : LINE, CARD);
  gfx->drawString("<", 22, 16);
  gfx->drawString(">", 250, 16);
  // settings icon: three lines
  for (int i = 0; i < 3; i++) gfx->fillRect(286, 9 + i * 6, 22, 3, FG);
  const Controller* c = cur();
  s_nRows = c ? countRows(*c) : 0;
  s_cache[23][0] = 0;   // forces the buttons, which also register the touch areas
  dashDynamic();
  if (c && !c->st.valid) {   // no buttons yet: keep the top bar usable
    s_nHits = 0;
    addHit(0, 0, 46, 32, B_PREV); addHit(228, 0, 46, 32, B_NEXT); addHit(274, 0, 46, 32, B_SETTINGS);
  }
}

// ---------------------------------------------------------------- other screens
void lines(const char* const* l, int n, int y0) {
  for (int i = 0; i < n; i++) text(-1, 10, y0 + i * 22, 300, 20, l[i], i == 0 ? FG : MUTED, BG, lgfx::textdatum_t::middle_center);
}

void setupFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 14, 320, 30, "Wi-Fi setup", FG, BG, lgfx::textdatum_t::middle_center, F_BIG);
  String ap = "1. On your phone, join " + netPanelName();
  String url = "2. If no page opens, go to http://" + netIp();
  const char* l[] = { ap.c_str(), url.c_str(), "3. Pick your network, enter its password", "The panel then restarts and joins it." };
  lines(l, 4, 70);
}

void connectingFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 40, 320, 30, "Connecting", FG, BG, lgfx::textdatum_t::middle_center, F_BIG);
  String l1 = "to " + netSsid() + " ...";
  const char* l[] = { l1.c_str(), "Wrong network or password?" };
  lines(l, 2, 84);
  button(80, 170, 160, 40, "Wi-Fi setup", B_WIFI);
}

void searchFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 30, 320, 30, "Looking for controllers", FG, BG, lgfx::textdatum_t::middle_center, F_BIG);
  String l1 = "on " + netSsid() + "  (panel " + netIp() + ")";
  const char* l[] = { l1.c_str(), "Controllers must be on the same network." };
  lines(l, 2, 74);
  button(20, 170, 130, 40, "Search again", B_RESCAN);
  button(170, 170, 130, 40, "Settings", B_SETTINGS);
}

void settingsFull() {
  gfx->fillScreen(BG);
  text(-1, 0, 8, 320, 30, "Panel settings", FG, BG, lgfx::textdatum_t::middle_center, F_BIG);
  char l1[48], l2[64], l3[48], l4[48];
  snprintf(l1, sizeof(l1), "Panel: %s", netPanelName().c_str());
  snprintf(l2, sizeof(l2), "Wi-Fi: %s  %s", netSsid().c_str(), netIp().c_str());
  snprintf(l3, sizeof(l3), "Controllers found: %d", s_n);
  snprintf(l4, sizeof(l4), "Firmware: %s", PANEL_VERSION);
  text(-1, 10, 46, 300, 20, l1, MUTED, BG);
  text(-1, 10, 68, 300, 20, l2, MUTED, BG);
  text(-1, 10, 90, 300, 20, l3, MUTED, BG);
  text(-1, 10, 112, 300, 20, l4, MUTED, BG);
  button(10, 144, 145, 40, "Back", B_BACK, true, ACC2);
  button(165, 144, 145, 40, "Search again", B_RESCAN);
  button(10, 192, 145, 40, "Calibrate touch", B_CAL);
  button(165, 192, 145, 40, "Wi-Fi setup", B_WIFI);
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
    default: break;
  }
}

// ---------------------------------------------------------------- actions
float sliderValue(int x) { return constrain((x - BAR_X) * 100.0f / BAR_W, 0.0f, 100.0f); }

void sendDrag(bool final) {
  const Controller* c = cur();
  if (!c || !c->st.valid) return;
  if (!final && (millis() - s_dragSentAt < 250 || (int)s_dragVal == (int)s_dragSent)) return;
  s_dragSentAt = millis(); s_dragSent = s_dragVal;
  if (s_dragId == SL_MASTER) { netSetMaster(s_dragVal); return; }
  float levels[MAX_CH];
  for (int i = 0; i < c->st.nch; i++) levels[i] = c->st.ch[i].manual;
  levels[s_rows[s_dragId - SL_CH]] = s_dragVal;
  netSetManual(levels, c->st.nch);
}

void action(uint8_t id) {
  const Controller* c = cur();
  switch (id) {
    case B_PREV: if (s_n > 1) { netSelect((s_sel + s_n - 1) % s_n); } break;
    case B_NEXT: if (s_n > 1) { netSelect((s_sel + 1) % s_n); } break;
    case B_SETTINGS: s_settings = true; break;
    case B_BACK: s_settings = false; break;
    case B_RESCAN: netRescan(); break;
    case B_CAL: touchCalibrate(); s_full = true; break;
    case B_WIFI: s_settings = false; netStartPortal(); break;
    case B_AUTO: netSetMode("auto"); break;
    case B_OFF: netSetMode("off"); break;
    case B_PAUSE: netSetMode("off", 1800); break;
    case B_MANUAL:
      // like the web UI: start Manual from the level before master scaling
      if (c && c->st.valid) {
        float levels[MAX_CH];
        for (int i = 0; i < c->st.nch; i++) levels[i] = roundf(c->st.ch[i].base);
        netSetManual(levels, c->st.nch);
      }
      break;
  }
}

bool isSlider(uint8_t id) {
  if (id == SL_MASTER) return true;
  const Controller* c = cur();
  return id >= SL_CH && id < SL_CH + 3 && c && !strcmp(c->st.mode, "manual");   // channels only in Manual
}

void handleTouch() {
  int x, y;
  bool p = touchRead(x, y);
  if (p) s_lastTouch = millis();
  if (p && !s_down) {
    s_down = true;
    if (s_dimmed) { s_swallow = true; return; }   // the first touch only wakes the screen
    s_pressId = hitAt(x, y);
    if (s_scr == S_DASH && isSlider(s_pressId)) { s_dragId = s_pressId; s_dragVal = sliderValue(x); s_dragSent = -1; s_changed = true; }
  } else if (p && s_down) {
    if (s_swallow || !s_dragId) return;
    float v = sliderValue(x);
    if ((int)v != (int)s_dragVal) { s_dragVal = v; s_changed = true; sendDrag(false); }
  } else if (!p && s_down) {
    s_down = false;
    if (s_swallow) { s_swallow = false; return; }
    if (s_dragId) { sendDrag(true); s_dragId = 0; s_changed = true; }
    else if (s_pressId && hitAt(x, y) == s_pressId) action(s_pressId);
    s_pressId = 0;
  }
}

void backlight() {
  // dim after a minute without touch; the next touch only wakes it
  bool dim = millis() - s_lastTouch > 60000 && s_scr != S_SETUP;
  if (dim != s_dimmed) { s_dimmed = dim; ledcWrite(TFT_BL, dim ? 30 : 255); }
}

}  // namespace

void uiBegin() {
  ledcAttach(TFT_BL, 5000, 8);
  ledcWrite(TFT_BL, 255);
  s_lastTouch = millis();
}

void uiShowUpdating(unsigned done, unsigned total) {
  static int last = -1;
  int pct = total ? (int)(done * 100ULL / total) : 0;
  if (last < 0) { gfx->fillScreen(BG); ledcWrite(TFT_BL, 255); }
  if (pct == last) return;
  last = pct;
  char t[32]; snprintf(t, sizeof(t), "Updating panel  %d %%", pct);
  text(-1, 0, 100, 320, 30, t, FG, BG, lgfx::textdatum_t::middle_center, F_BIG);
  gfx->fillRect(20, 150, 280 * pct / 100, 10, ACC2);
}

void uiLoop() {
  uint32_t v = netVersion();
  if (v != s_seenVer) {
    s_seenVer = v;
    s_n = netControllers(s_list, MAX_CTRL);
    int sel = netSelected();
    if (sel != s_sel) { s_sel = sel; s_full = true; }
    s_changed = true;
  }
  NetState ns = netState();
  Screen want = ns == NetState::Portal ? S_SETUP
              : s_settings ? S_SETTINGS
              : ns == NetState::Connecting ? S_CONNECTING
              : s_n == 0 ? S_SEARCH : S_DASH;
  if (want != s_scr) { s_scr = want; s_full = true; }
  if (s_scr == S_DASH && cur() && countRows(*cur()) != s_nRows) s_full = true;   // channels enabled / disabled

  if (s_full) { drawFull(); s_full = false; s_changed = false; }
  else if (s_changed) {
    if (s_scr == S_DASH) dashDynamic();
    s_changed = false;
  }
  handleTouch();
  backlight();
}
