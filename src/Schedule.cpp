#include "Schedule.h"
#include "Config.h"
#include <LittleFS.h>
#include <Preferences.h>
#include <math.h>

Profiles profiles;
// NVS namespace "prof": "n" = profile count, "a" = active index, "p0".."p4" = one profile
// each as JSON. One key per profile keeps every write small: NVS writes the new copy
// before erasing the old one, and a single blob of all profiles could be ~9 KB.
static const char* NVS_NS = "prof";
static const char* LEGACY_PATH = "/profiles.json";   // firmware before 2026-12

static void sortPoints(ChannelSchedule& s) {
  for (uint8_t i = 1; i < s.n; i++) {
    SchedPoint k = s.pts[i]; int j = i - 1;
    while (j >= 0 && s.pts[j].minute > k.minute) { s.pts[j + 1] = s.pts[j]; j--; }
    s.pts[j + 1] = k;
  }
}

static void setRamp(ChannelSchedule& s, uint16_t riseStart, uint16_t riseEnd, uint16_t setStart, uint16_t setEnd, float peak) {
  s.n = 4;
  s.pts[0] = { riseStart, 0 };
  s.pts[1] = { riseEnd, peak };
  s.pts[2] = { setStart, peak };
  s.pts[3] = { setEnd, 0 };
}

void profilesDefaults() {
  memset(&profiles, 0, sizeof(profiles));
  profiles.count = 3; profiles.active = 0;
  const char* names[3] = { "Veg 18/6", "Bloom 12/12", "Seedling" };
  for (uint8_t p = 0; p < 3; p++) {
    Profile& pr = profiles.p[p];
    strlcpy(pr.name, names[p], sizeof(pr.name));
    pr.smooth = true;
    for (uint8_t c = 0; c < MAX_CHANNELS; c++) {
      if (p == 0)      setRamp(pr.ch[c], 6 * 60, 6 * 60 + 45, 23 * 60 + 15, 24 * 60 - 1, 100);  // 06:00-24:00
      else if (p == 1) setRamp(pr.ch[c], 8 * 60, 8 * 60 + 30, 19 * 60 + 30, 20 * 60, 100);        // 08:00-20:00
      else             setRamp(pr.ch[c], 6 * 60, 7 * 60, 23 * 60, 24 * 60 - 1, 40);                // gentle
    }
  }
}

// Level at minute t (0..1440). Points are sorted; the segment from the last
// point back to the first one wraps through midnight.
float scheduleLevelAt(const ChannelSchedule& s, float t, bool smooth) {
  if (s.n == 0) return 0;
  if (s.n == 1) return s.pts[0].level;
  t = fmodf(t, 1440.0f); if (t < 0) t += 1440.0f;
  const SchedPoint* a = nullptr; const SchedPoint* b = nullptr;
  float ta = 0, tb = 0;
  for (uint8_t i = 0; i + 1 < s.n; i++) {
    if (t >= s.pts[i].minute && t < s.pts[i + 1].minute) {
      a = &s.pts[i]; b = &s.pts[i + 1]; ta = a->minute; tb = b->minute; break;
    }
  }
  if (!a) {  // wrap segment: last point -> first point of the next day
    a = &s.pts[s.n - 1]; b = &s.pts[0];
    if (t >= a->minute) { ta = a->minute; tb = b->minute + 1440.0f; }
    else                { ta = a->minute - 1440.0f; tb = b->minute; }
  }
  float span = tb - ta;
  if (span <= 0) return b->level;
  float f = constrain((t - ta) / span, 0.0f, 1.0f);
  if (smooth) f = 0.5f - 0.5f * cosf(f * (float)PI);
  return a->level + (b->level - a->level) * f;
}

static void profileToJson(JsonObject j, const Profile& pr) {
  j["name"] = pr.name; j["smooth"] = pr.smooth;
  JsonArray chs = j["channels"].to<JsonArray>();
  for (uint8_t c = 0; c < MAX_CHANNELS; c++) {
    JsonArray pts = chs.add<JsonArray>();
    for (uint8_t i = 0; i < pr.ch[c].n; i++) {
      JsonArray pt = pts.add<JsonArray>();
      pt.add(pr.ch[c].pts[i].minute); pt.add(roundf(pr.ch[c].pts[i].level * 10.0f) / 10.0f);   // short JSON in NVS
    }
  }
}

static void profileFromJson(JsonObjectConst j, Profile& pr) {
  memset(&pr, 0, sizeof(pr));
  strlcpy(pr.name, j["name"] | "Profile", sizeof(pr.name));
  pr.smooth = j["smooth"] | true;
  uint8_t c = 0;
  for (JsonArrayConst pts : j["channels"].as<JsonArrayConst>()) {
    if (c >= MAX_CHANNELS) break;
    ChannelSchedule& s = pr.ch[c];
    s.n = 0;
    for (JsonArrayConst pt : pts) {
      if (s.n >= MAX_POINTS) break;
      s.pts[s.n].minute = constrain((int)(pt[0] | 0), 0, 1439);
      s.pts[s.n].level = constrain((float)(pt[1] | 0.0f), 0.0f, 100.0f);
      s.n++;
    }
    sortPoints(s);
    c++;
  }
}

void profilesToJson(JsonObject o) {
  o["active"] = profiles.active;
  JsonArray arr = o["profiles"].to<JsonArray>();
  for (uint8_t p = 0; p < profiles.count; p++) profileToJson(arr.add<JsonObject>(), profiles.p[p]);
}

void profilesFromJson(JsonObjectConst o) {
  JsonArrayConst arr = o["profiles"];
  if (!arr.isNull()) {
    uint8_t p = 0;
    for (JsonObjectConst j : arr) {
      if (p >= MAX_PROFILES) break;
      profileFromJson(j, profiles.p[p]);
      p++;
    }
    if (p == 0) { log_w("empty profile list, using the default profiles"); profilesDefaults(); return; }
    profiles.count = p;
  }
  profiles.active = constrain((int)(o["active"] | (int)profiles.active), 0, max(0, profiles.count - 1));
}

static bool loadFromNvs() {
  Preferences p;
  if (!p.begin(NVS_NS, false)) return false;    // read-write: see nvsGetJson()
  uint8_t n = p.getUChar("n", 0), a = p.getUChar("a", 0);
  p.end();
  if (n == 0 || n > MAX_PROFILES) return false;
  uint8_t got = 0;
  for (uint8_t i = 0; i < n; i++) {
    char key[12]; snprintf(key, sizeof(key), "p%u", (unsigned)i);
    JsonDocument doc;
    if (!nvsGetJson(NVS_NS, key, doc)) { log_e("profile %u missing in NVS", i); continue; }
    profileFromJson(doc.as<JsonObjectConst>(), profiles.p[got++]);
  }
  if (got == 0) return false;
  profiles.count = got;
  profiles.active = a < got ? a : 0;
  return true;
}

bool profilesLoad() {
  profilesDefaults();
  if (loadFromNvs()) return true;
  profilesDefaults();
  // one-time migration from older firmware, which kept the schedules on LittleFS
  File f = LittleFS.open(LEGACY_PATH, "r");
  if (!f) return false;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) { log_e("profiles parse error: %s", err.c_str()); profilesDefaults(); return false; }
  profilesFromJson(doc.as<JsonObjectConst>());
  if (profiles.count == 0) profilesDefaults();
  if (profilesSave()) { LittleFS.remove(LEGACY_PATH); log_w("schedules moved from LittleFS to NVS"); }
  return true;
}

bool profilesSave() {
  bool ok = true;
  for (uint8_t i = 0; i < profiles.count; i++) {
    char key[12]; snprintf(key, sizeof(key), "p%u", (unsigned)i);
    JsonDocument doc;
    profileToJson(doc.to<JsonObject>(), profiles.p[i]);
    ok &= nvsPutJson(NVS_NS, key, doc);
  }
  // A failed write leaves the old copy of that key in place. Keep the old count and active
  // index too, so the stored set never points at a profile that was not written.
  if (!ok) { log_e("schedules not fully saved, NVS may be full"); return false; }
  Preferences p;
  if (!p.begin(NVS_NS, false)) return false;
  for (uint8_t i = profiles.count; i < MAX_PROFILES; i++) {
    char key[12]; snprintf(key, sizeof(key), "p%u", (unsigned)i);
    if (p.isKey(key)) p.remove(key);
  }
  // count and active last, so an interrupted save never points at a profile not written yet
  ok &= p.putUChar("n", profiles.count) == 1;
  ok &= p.putUChar("a", profiles.active) == 1;
  p.end();
  return ok;
}

void profilesErase() {
  Preferences p;
  if (p.begin(NVS_NS, false)) { p.clear(); p.end(); }
  LittleFS.remove(LEGACY_PATH);
}
