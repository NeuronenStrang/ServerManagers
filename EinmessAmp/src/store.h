// Dauerhafter Speicher (NVS): Einstellungen, Kalibrierkurven, Profile.
#pragma once
#include "dsp.h"

namespace store {
constexpr int PROFILES = 4;   // mehr passt neben den WLAN-Daten nicht sicher in den NVS

struct Settings {
  int32_t volumeDb = -40;
  int32_t eqOn = 1;
  int32_t profile = -1;
  int32_t target = 1;
  int32_t flipped = 0;
  char wifiPass[12] = "";
};
// Messung platzsparend abgelegt, damit das Klangziel später ohne neue Messung wechselbar ist
struct PackedResponse { int16_t level[dsp::GRID]; int8_t snr[dsp::GRID]; };
struct Profile {
  char name[25];
  int32_t target;
  int32_t hasRoom;
  dsp::EqSet eq[2];
  PackedResponse measured[2];
};
enum class CurveId { MicCal, RefMicCal, Reference };

bool begin();
void load(Settings& s);
bool save(const Settings& s);
bool loadProfile(int slot, Profile& p);
bool saveProfile(int slot, const Profile& p);
bool removeProfile(int slot);
bool loadCurve(CurveId id, dsp::Curve& c);
bool saveCurve(CurveId id, const dsp::Curve& c);
bool removeCurve(CurveId id);
void pack(const dsp::Response& r, PackedResponse& p);
void unpack(const PackedResponse& p, dsp::Response& r);
}  // namespace store
