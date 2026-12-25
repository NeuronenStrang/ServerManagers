#include "store.h"
#include <Preferences.h>
#include <algorithm>
#include <cmath>

namespace store {
namespace {
Preferences prefs;
template <class T> bool get(const char* key, T& v) {
  return prefs.isKey(key) && prefs.getBytesLength(key) == sizeof(T) && prefs.getBytes(key, &v, sizeof(T)) == sizeof(T);
}
template <class T> bool put(const char* key, const T& v) { return prefs.putBytes(key, &v, sizeof(T)) == sizeof(T); }
const char* key(CurveId id) { return id == CurveId::MicCal ? "miccal" : id == CurveId::RefMicCal ? "refmic" : "refcurve"; }
struct SlotKey { char s[8]; SlotKey(int i) { snprintf(s, sizeof s, "prof%d", i); } };
bool valid(const dsp::Curve& c) {
  return std::all_of(c.db, c.db + dsp::GRID, [](float v) { return std::isfinite(v) && fabsf(v) < 400; });
}
}  // namespace

bool begin() { return prefs.begin("einmess", false); }
void load(Settings& s) {
  Settings t;
  if (!get("settings", t)) return;
  t.volumeDb = std::min(std::max(t.volumeDb, (int32_t)-60), (int32_t)0);
  t.target = std::min(std::max(t.target, (int32_t)0), (int32_t)2);
  if (t.profile < -1 || t.profile >= PROFILES) t.profile = -1;
  t.wifiPass[sizeof t.wifiPass - 1] = 0;
  s = t;
}
bool save(const Settings& s) { return put("settings", s); }

bool loadProfile(int slot, Profile& p) {
  if (!get(SlotKey(slot).s, p)) return false;
  p.name[sizeof p.name - 1] = 0;
  for (auto& e : p.eq) {
    if (e.count < 0 || e.count > dsp::MAX_FILTERS || !(e.trimDb <= 0 && e.trimDb > -40)) return false;
    for (int k = 0; k < e.count; k++) {
      const dsp::Peq& f = e.filter[k];
      if (!(f.f >= 10 && f.f <= 20000 && f.gain >= -20 && f.gain <= 10 && f.q >= 0.1f && f.q <= 20)) return false;
    }
  }
  return true;
}
bool saveProfile(int slot, const Profile& p) { return put(SlotKey(slot).s, p); }
bool removeProfile(int slot) { return prefs.remove(SlotKey(slot).s); }
bool loadCurve(CurveId id, dsp::Curve& c) { return get(key(id), c) && valid(c); }
bool saveCurve(CurveId id, const dsp::Curve& c) { return put(key(id), c); }
bool removeCurve(CurveId id) { return prefs.remove(key(id)); }

void pack(const dsp::Response& r, PackedResponse& p) {
  for (int i = 0; i < dsp::GRID; i++) {
    p.level[i] = (int16_t)lroundf(std::min(std::max(r.level.db[i], -300.0f), 300.0f) * 100);
    p.snr[i] = (int8_t)lroundf(std::min(std::max(r.snr.db[i], -100.0f), 100.0f));
  }
}
void unpack(const PackedResponse& p, dsp::Response& r) {
  for (int i = 0; i < dsp::GRID; i++) { r.level.db[i] = p.level[i] / 100.0f; r.snr.db[i] = p.snr[i]; }
}
}  // namespace store
