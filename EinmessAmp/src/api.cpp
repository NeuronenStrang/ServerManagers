#include "api.h"
#include <cmath>
#include <memory>
#include "audio.h"
#include "config.h"
#include "net.h"
#include "state.h"

namespace api {
namespace {
String quote(const char* s) {
  String o = "\"";
  for (; *s; s++) {
    uint8_t c = *s;
    if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
    else if (c == '\n') o += "\\n";
    else if (c < 0x20) o += ' ';
    else o += (char)c;
  }
  return o + "\"";
}
const char* yes(bool b) { return b ? "true" : "false"; }
void curve(String& o, const dsp::Curve& c) {
  char b[12];
  o += '[';
  for (int i = 0; i < dsp::GRID; i++) {
    snprintf(b, sizeof b, i ? ",%.1f" : "%.1f", std::isfinite(c.db[i]) ? c.db[i] : 0.0f);
    o += b;
  }
  o += ']';
}
Reply ok() { return {200, "{\"ok\":true}"}; }
Reply send(const Command& c) { return sendCommand(c) ? ok() : error(503, "Gerät ist gerade beschäftigt."); }

// Ganzzahl im erlaubten Bereich, sonst false
bool number(const Request& r, const char* name, int lo, int hi, int32_t& out) {
  String s = r.arg(name);
  char* e;
  long v = strtol(s.c_str(), &e, 10);
  if (!s.length() || *e || v < lo || v > hi) return false;
  out = v;
  return true;
}
bool gain(const Request& r, const char* name, float& out) {
  String s = r.arg(name);
  char* e;
  float v = strtof(s.c_str(), &e);
  if (!s.length() || *e || !(fabsf(v) <= dsp::TONE_MAX_DB)) return false;
  out = v;
  return true;
}
bool nameArg(const Request& r, char (&out)[25]) {
  String n = r.arg("name");
  n.trim();
  size_t len = std::min((size_t)n.length(), sizeof out - 1);
  while (len < n.length() && len > 0 && ((uint8_t)n[len] & 0xC0) == 0x80) len--;   // keine halben Umlaute
  memset(out, 0, sizeof out);
  memcpy(out, n.c_str(), len);
  return len > 0;
}
const char* const CURVES[] = {"mic", "refmic", "ref"};
bool curveId(const Request& r, store::CurveId& id) {
  String s = r.arg("id");
  for (int i = 0; i < 3; i++) if (s == CURVES[i]) { id = (store::CurveId)i; return true; }
  return false;
}

Reply getState() {
  String o;
  o.reserve(1600);
  float l, r;
  audio::levels(l, r, 1);
  net::Status n = net::status();
  Lock lock;
  const State& s = state;
  const dsp::Tone& t = s.hasProfile ? s.profile.tone : s.settings.tone;
  char b[220];
  snprintf(b, sizeof b, "{\"volume\":%d,\"volumeMin\":%d,\"volumeMax\":%d,\"eqOn\":%s,\"demo\":%s,\"hasProfile\":%s,\"profile\":%d,\"target\":%d,"
           "\"tone\":[%.1f,%.1f,%.1f],\"levels\":[%.3f,%.3f],\"rev\":%lu,",
           (int)s.settings.volumeDb, VOLUME_MIN, VOLUME_MAX, yes(s.settings.eqOn), yes(s.demo), yes(s.hasProfile),
           (int)s.settings.profile, (int)s.settings.target, t.bass, t.mid, t.treble, l, r, (unsigned long)s.rev);
  o += b;
  o += "\"name\":" + quote(s.settings.name) + ",\"version\":\"" FW_VERSION "\",\"curves\":{\"mic\":" + yes(s.haveMicCal) +
       ",\"refmic\":" + yes(s.haveRefMic) + ",\"ref\":" + yes(s.haveReference) + "},\"profiles\":[";
  bool first = true;
  for (int i = 0; i < store::PROFILES; i++) {
    if (!s.used[i]) continue;
    if (!first) o += ',';
    first = false;
    o += "{\"slot\":" + String(i) + ",\"name\":" + quote(s.names[i]) + "}";
  }
  static const char* const kinds[] = {"home", "menu", "message", "progress", "graph"};
  const Screen& c = s.screen;
  o += String("],\"screen\":{\"seq\":") + c.seq + ",\"kind\":\"" + kinds[c.kind] + "\",\"title\":" + quote(c.title) + ",\"text\":" + quote(c.text) +
       ",\"left\":" + quote(c.left) + ",\"right\":" + quote(c.right) + ",\"warning\":" + yes(c.warning) + ",\"progress\":" + String(c.progress, 2) +
       ",\"selected\":" + c.selected + ",\"items\":[";
  for (int i = 0; i < c.count; i++) { if (i) o += ','; o += quote(c.items[i]); }
  o += String("]},\"wifi\":{\"mode\":\"") + n.mode + "\",\"ssid\":" + quote(n.ssid.c_str()) + ",\"ip\":\"" + n.ip + "\",\"error\":" + quote(n.error) + "}}";
  return {200, o};
}

Reply getCurves(const Request& r) {
  int32_t slot = -1;
  if (r.has("slot") && !number(r, "slot", 0, store::PROFILES - 1, slot)) return error(400, "Ungültiges Profil.");
  std::unique_ptr<store::Profile> p(new store::Profile);
  if (slot >= 0) {
    if (!store::loadProfile(slot, *p)) return error(404, "Profil nicht gefunden.");
  } else {
    Lock lock;
    if (r.has("preview")) {
      if (!state.hasPreview) return error(404, "Keine Vorschau vorhanden.");
      *p = state.preview;
    } else if (!state.hasProfile) return error(404, "Noch keine Messung vorhanden.");
    else *p = state.profile;
  }
  std::unique_ptr<dsp::Curve> c(new dsp::Curve);
  String o;
  o.reserve(11000);
  o = "{\"name\":" + quote(p->name) + ",\"target\":" + p->target + ",\"lowHz\":" + String(p->lowHz, 0) + ",\"measured\":[";
  float ref[2];
  for (int ch = 0; ch < 2; ch++) {
    for (int i = 0; i < dsp::GRID; i++) c->db[i] = p->measured[ch].level[i] / 100.0f - dsp::targetDb((dsp::Target)p->target, dsp::gridFreq(i));
    ref[ch] = dsp::meanDb(*c, 300, 3000);
    for (int i = 0; i < dsp::GRID; i++) c->db[i] = p->measured[ch].level[i] / 100.0f - ref[ch];   // 0 dB = Bezugspegel
    dsp::smooth(*c, *c, 1.0f / 6);
    if (ch) o += ',';
    curve(o, *c);
  }
  o += "],\"eq\":[";
  for (int ch = 0; ch < 2; ch++) { dsp::eqResponse(p->eq[ch], *c); if (ch) o += ','; curve(o, *c); }
  o += "],\"tone\":";
  dsp::toneResponse(p->tone, p->lowHz, *c);
  curve(o, *c);
  o += ",\"targetCurve\":";
  for (int i = 0; i < dsp::GRID; i++) c->db[i] = dsp::targetDb((dsp::Target)p->target, dsp::gridFreq(i));
  curve(o, *c);
  o += ",\"filters\":[";
  for (int ch = 0; ch < 2; ch++) {
    o += ch ? ",[" : "[";
    for (int k = 0; k < p->eq[ch].count; k++) {
      const dsp::Peq& f = p->eq[ch].filter[k];
      char b[48];
      snprintf(b, sizeof b, "%s[%.0f,%.1f,%.2f]", k ? "," : "", f.f, f.gain, f.q);
      o += b;
    }
    o += ']';
  }
  char b[64];
  snprintf(b, sizeof b, "],\"trim\":[%.1f,%.1f],\"hasRoom\":%s}", p->eq[0].trimDb, p->eq[1].trimDb, yes(p->hasRoom));
  o += b;
  return {200, o};
}

Reply set(const Request& r) {
  Command c = {};
  bool any = false;
  auto push = [&](Command::Type t) { c.type = t; any = true; return sendCommand(c); };
  bool sent = true;
  if (r.has("volume")) { if (!number(r, "volume", VOLUME_MIN, VOLUME_MAX, c.value)) return error(400, "Ungültige Lautstärke."); sent &= push(Command::Volume); }
  if (r.has("eqOn")) { if (!number(r, "eqOn", 0, 1, c.value)) return error(400, "Ungültiger Wert."); sent &= push(Command::EqOn); }
  if (r.has("bass")) {
    if (!gain(r, "bass", c.tone.bass) || !gain(r, "mid", c.tone.mid) || !gain(r, "treble", c.tone.treble)) return error(400, "Ungültige Klangeinstellung.");
    sent &= push(Command::Tone);
  }
  bool idle;
  { Lock lock; idle = state.screen.kind == Screen::Home; }
  if (r.has("target") || r.has("profile") || r.has("name")) {
    if (!idle) return error(409, "Am Gerät ist gerade ein Menü oder eine Messung offen.");
    if (r.has("target")) { if (!number(r, "target", 0, 2, c.value)) return error(400, "Ungültiges Klangziel."); sent &= push(Command::Target); }
    if (r.has("profile")) { if (!number(r, "profile", 0, store::PROFILES - 1, c.value)) return error(400, "Ungültiges Profil."); sent &= push(Command::UseProfile); }
    if (r.has("name")) { if (!nameArg(r, c.text)) return error(400, "Bitte einen Namen eingeben."); sent &= push(Command::DeviceName); }
  }
  if (!any) return error(400, "Nichts zu ändern.");
  return sent ? ok() : error(503, "Gerät ist gerade beschäftigt.");
}
}  // namespace

Reply error(int code, const char* text) { return {code, "{\"error\":" + quote(text) + "}"}; }

String info() {
  Lock lock;
  return String("{\"app\":\"einmess\",\"api\":1,\"id\":\"") + state.id + "\",\"name\":" + quote(state.settings.name) + ",\"version\":\"" FW_VERSION "\"}";
}

Reply handle(const Request& r) {
  bool get = r.method == "GET", post = r.method == "POST";
  if (get && r.path == "/api/state") return getState();
  if (get && r.path == "/api/curves") return getCurves(r);
  if (get && r.path == "/api/wifi/scan") return {200, net::scan()};
  if (!post) return error(404, "Unbekannte Anfrage.");

  Command c = {};
  if (r.path == "/api/set") return set(r);
  if (r.path == "/api/key") {          // Taste der gespiegelten Seite: 0 links, 1 rechts, 2 zurück
    int32_t seq;
    if (!number(r, "key", 0, 2, c.value) || !number(r, "seq", 0, INT32_MAX, seq)) return error(400, "Ungültige Taste.");
    c.type = Command::Key;
    c.seq = seq;
    return send(c);
  }
  if (r.path == "/api/select") {
    int32_t seq;
    if (!number(r, "item", 0, 5, c.value) || !number(r, "seq", 0, INT32_MAX, seq)) return error(400, "Ungültige Auswahl.");
    c.type = Command::Select;
    c.seq = seq;
    return send(c);
  }
  if (r.path == "/api/wifi") {
    if (r.has("forget")) { net::forgetHome(); return ok(); }
    String ssid = r.arg("ssid"), pass = r.arg("pass");
    if (!ssid.length() || ssid.length() > 32 || pass.length() > 63 || (pass.length() && pass.length() < 8))
      return error(400, "WLAN-Name fehlt oder das Passwort ist zu kurz.");
    net::joinHome(ssid, pass);
    return ok();
  }

  {
    Lock lock;
    if (state.screen.kind != Screen::Home) return error(409, "Am Gerät ist gerade ein Menü oder eine Messung offen.");
  }
  if (r.path == "/api/start") {
    if (!number(r, "what", 0, 1, c.value)) return error(400, "Ungültiger Auftrag.");
    c.type = Command::Start;
    return send(c);
  }
  if (r.path == "/api/profile") {
    if (!number(r, "slot", 0, store::PROFILES - 1, c.value)) return error(400, "Ungültiges Profil.");
    if (r.has("delete")) c.type = Command::Delete;
    else if (nameArg(r, c.text)) c.type = Command::Rename;
    else return error(400, "Bitte einen Namen eingeben.");
    return send(c);
  }
  if (r.path == "/api/curve") {
    store::CurveId id;
    if (!curveId(r, id)) return error(400, "Unbekannte Datei-Art.");
    int points = 0;
    if (r.has("delete")) store::removeCurve(id);
    else {
      std::unique_ptr<dsp::Curve> v(new dsp::Curve);
      String text = r.arg("plain");
      points = dsp::parseCurve(text.c_str(), text.length(), *v);
      if (!points) return error(400, "Die Datei passt nicht. Erwartet wird Text mit Frequenz und dB je Zeile, Frequenzen aufsteigend.");
      dsp::normaliseAt1k(*v);
      if (!store::saveCurve(id, *v)) return error(500, "Speichern hat nicht geklappt.");
    }
    c.type = Command::Reload;
    sendCommand(c);
    return {200, "{\"ok\":true,\"points\":" + String(points) + "}"};
  }
  return error(404, "Unbekannte Anfrage.");
}
}  // namespace api
