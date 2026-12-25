// Ablauf: Startseite, Menüs, Einmessen, Mikrofonabgleich.
#define LGFX_USE_V1
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <algorithm>
#include <cmath>
#include <esp_heap_caps.h>
#include "audio.h"
#include "config.h"
#include "net.h"
#include "state.h"
#include "store.h"
#include "ui.h"

State state;
static SemaphoreHandle_t stateLock = xSemaphoreCreateRecursiveMutex();
static QueueHandle_t commands = xQueueCreate(12, sizeof(Command));
Lock::Lock() { xSemaphoreTakeRecursive(stateLock, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGiveRecursive(stateLock); }
bool sendCommand(const Command& c) { return xQueueSend(commands, &c, 0) == pdTRUE; }

namespace {
// ---------------------------------------------------------------- Anzeige und Tasten
class Display : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel_;
  lgfx::Bus_Parallel8 bus_;
 public:
  Display() {
    auto b = bus_.config();
    b.freq_write = 16000000;
    b.pin_wr = 8; b.pin_rd = 9; b.pin_rs = 7;
    b.pin_d0 = 39; b.pin_d1 = 40; b.pin_d2 = 41; b.pin_d3 = 42;
    b.pin_d4 = 45; b.pin_d5 = 46; b.pin_d6 = 47; b.pin_d7 = 48;
    bus_.config(b);
    panel_.setBus(&bus_);
    auto p = panel_.config();
    p.pin_cs = 6; p.pin_rst = 5; p.pin_busy = -1;
    p.panel_width = 170; p.panel_height = 320;
    p.offset_x = 35; p.offset_y = 0;
    p.invert = true; p.rgb_order = false; p.readable = false; p.dlen_16bit = false; p.bus_shared = false;
    panel_.config(p);
    setPanel(&panel_);
  }
};
Display lcd;
ui::Canvas canvas(&lcd);
void show() { canvas.pushSprite(0, 0); }

// Hält fest, was gerade angezeigt wird, damit die App dieselbe Seite zeigen kann
void publish(Screen::Kind kind, const char* title = "", const char* text = "", const char* left = nullptr,
             const char* right = nullptr, bool warning = false, float progress = 0,
             const char* const* items = nullptr, int count = 0, int selected = 0) {
  static Screen n;
  n.kind = kind;
  strlcpy(n.title, title, sizeof n.title);
  strlcpy(n.text, text, sizeof n.text);
  strlcpy(n.left, left ? left : "", sizeof n.left);
  strlcpy(n.right, right ? right : "", sizeof n.right);
  n.warning = warning;
  n.count = std::min(count, 6);
  for (int i = 0; i < n.count; i++) strlcpy(n.items[i], items[i], sizeof n.items[i]);
  Lock lock;
  Screen& s = state.screen;
  bool same = s.kind == n.kind && !strcmp(s.title, n.title) && !strcmp(s.text, n.text) && s.count == n.count &&
              !strcmp(s.left, n.left) && !strcmp(s.right, n.right);
  for (int i = 0; same && i < n.count; i++) same = !strcmp(s.items[i], n.items[i]);
  n.seq = s.seq + (same ? 0 : 1);
  n.progress = progress;
  n.selected = selected;
  s = n;
}

enum class Key { None, Boot, BootLong, Key, KeyLong, Select };
struct Button {
  int pin;
  bool down = false, longSent = false;
  uint32_t since = 0, changed = 0;
  // 0 nichts, 1 kurz, 2 lang (lang wird schon beim Halten gemeldet)
  int poll() {
    bool d = digitalRead(pin) == LOW;
    uint32_t now = millis();
    if (d != down && now - changed > 25) {
      down = d;
      changed = now;
      if (d) { since = now; longSent = false; }
      else if (!longSent) return 1;
    }
    if (down && !longSent && now - since > 600) { longSent = true; return 2; }
    return 0;
  }
} btnBoot{PIN_BTN_BOOT}, btnKey{PIN_BTN_KEY};

int selectedItem = 0;
Key remoteCommand();   // Aufträge der App, siehe unten

Key poll() {
  Key r = remoteCommand();
  if (r != Key::None) return r;
  int b = btnBoot.poll(), k = btnKey.poll();
  if (k) return k == 1 ? Key::Key : Key::KeyLong;
  if (b) return b == 1 ? Key::Boot : Key::BootLong;
  return Key::None;
}
Key waitKey() {
  for (;;) {
    Key k = poll();
    if (k != Key::None) return k;
    delay(5);
  }
}
// true = KEY, false = BOOT
bool ask(const char* title, const char* text, const char* left, const char* right, bool warn = false) {
  publish(Screen::Message, title, text, left, right, warn);
  ui::message(canvas, title, text, left, right, warn);
  show();
  for (;;) {
    Key k = waitKey();
    if (k == Key::Key) return true;
    if (k == Key::Boot || k == Key::BootLong || k == Key::KeyLong) return false;
  }
}
void info(const char* title, const char* text, bool warn = false) { ask(title, text, nullptr, "ok", warn); }
int choose(const char* title, const char* const* items, int n, int sel = 0) {
  for (;;) {
    publish(Screen::Menu, title, "", nullptr, nullptr, false, 0, items, n, sel);
    ui::menu(canvas, title, items, n, sel);
    show();
    switch (waitKey()) {
      case Key::Boot: sel = (sel + 1) % n; break;
      case Key::BootLong: sel = (sel + n - 1) % n; break;
      case Key::Key: return sel;
      case Key::Select: if (selectedItem < n) return selectedItem; break;
      default: return -1;
    }
  }
}

// ---------------------------------------------------------------- Zustand
store::Settings& settings = state.settings;
store::Profile& profile = state.profile;
bool &hasProfile = state.hasProfile, &demo = state.demo, &haveMicCal = state.haveMicCal;
bool idle = false;           // true nur auf der Startseite
int startRequest = -1;       // von der App gewünschter Ablauf
uint32_t volumeChanged = 0, toneChanged = 0;
dsp::Curve micCal;
dsp::Workspace work;
float *sweep, *pilot, *capture;
const char* const TARGETS[] = {"Neutral", "Wohnzimmer", "Warm"};

void saveSettings() { if (!store::save(settings)) info("Fehler", "Einstellungen konnten nicht\ngespeichert werden.", true); }
void applySound() {
  bool on = settings.eqOn && hasProfile;
  audio::setSound(on ? &profile.eq[0] : nullptr, on ? &profile.eq[1] : nullptr,
                  hasProfile ? profile.tone : settings.tone, hasProfile ? profile.lowHz : 45);
  audio::setVolume(settings.volumeDb);
}
void saveTone() {             // verzögert, damit Schieben am Regler den Flash schont
  if (!toneChanged) return;
  toneChanged = 0;
  if (!hasProfile) store::save(settings);
  else if (!demo) store::saveProfile(settings.profile, profile);
}
void loadActive() {
  saveTone();
  static store::Profile p;
  static dsp::Curve c;
  Lock lock;
  // Im Demo-Modus lebt das simulierte Profil nur im Arbeitsspeicher
  if (!(demo && hasProfile)) hasProfile = settings.profile >= 0 && store::loadProfile(settings.profile, profile);
  haveMicCal = store::loadCurve(store::CurveId::MicCal, micCal);
  state.haveRefMic = store::loadCurve(store::CurveId::RefMicCal, c);
  state.haveReference = store::loadCurve(store::CurveId::Reference, c);
  for (int i = 0; i < store::PROFILES; i++) {
    state.used[i] = store::loadProfile(i, p);
    if (state.used[i]) memcpy(state.names[i], p.name, sizeof p.name);
  }
  state.rev++;
  applySound();
}

// ---------------------------------------------------------------- Messen
bool drawProgress(const char* title, const char* text, float f) {
  static uint32_t last = 0;
  if (f == 0 || millis() - last > 80) {
    last = millis();
    publish(Screen::Progress, title, text, "Abbruch", nullptr, false, f);
    ui::progress(canvas, title, text, f, demo);
    show();
  }
  return poll() == Key::None;
}

struct PilotLevels { float signal, noise, peak; };
PilotLevels pilotLevels() {
  // Nur 200..4000 Hz bewerten, damit Rumpeln und Rauschen nicht stören
  dsp::Biquad hp = dsp::highpass(200, 0.7f), lp = dsp::lowpass(4000, 0.7f);
  dsp::BiquadState a, b;
  float s = 0, n = 0, peak = 0;
  // Aufbau der Aufnahme: Ton, dann 0,5 s Nachlauf; dessen letztes Viertel ist Raumrauschen
  const int total = dsp::PILOT_N + 24000, noiseFrom = total - 6000;
  int ns = 0;
  for (int i = 0; i < total; i++) {
    peak = std::max(peak, fabsf(capture[i]));
    float v = dsp::process(lp, b, dsp::process(hp, a, capture[i]));
    if (i >= noiseFrom) n += v * v;
    else if (i >= 2000 && i < dsp::PILOT_N) { s += v * v; ns++; }
  }
  return {10 * log10f(s / ns + 1e-14f), 10 * log10f(n / 6000 + 1e-14f), peak};
}

// Ein Kanal: einpegeln, Messton, auswerten. false = abgebrochen oder Fehler (schon gemeldet)
bool measure(const char* title, int channel, Input input, const dsp::Curve* cal, float windowMs,
             int simVariant, dsp::Response& out) {
  const char* side = channel == 0 ? "Linke Box" : "Rechte Box";
  char text[96];
  float level = MEASURE_START_DB;
  auto run = [&](const float* sig, int n, float amp, int nCap, const char* what) {
    snprintf(text, sizeof text, "%s\n%s", side, what);
    auto r = audio::playRecord(sig, n, amp, channel, input, capture, nCap,
                               [&](float f) { return drawProgress(title, text, f); });
    if (r == audio::Result::DeviceError) info("Fehler", "Der Audiocodec antwortet nicht.\nBitte Verkabelung prüfen.", true);
    return r == audio::Result::Ok;
  };

  if (demo) {
    snprintf(text, sizeof text, "%s\nDemo: simulierter Raum", side);
    for (int i = 0; i <= 40; i++) {
      if (!drawProgress(title, text, i / 40.0f)) return false;
      delay(40);
    }
    level = -20;
    dsp::simulate(sweep, powf(10, level / 20), capture, simVariant, 1e-5f);
  } else {
    PilotLevels p;
    for (;;) {
      if (!run(pilot, dsp::PILOT_N, powf(10, level / 20), dsp::PILOT_N + 24000, "Lautstärke wird eingestellt …")) return false;
      p = pilotLevels();
      if (p.peak > 0.3f || p.signal - p.noise > 35 || level >= MEASURE_MAX_DB) break;
      level = std::min(level + 6.0f, (float)MEASURE_MAX_DB);
    }
    if (p.signal - p.noise < 10) {
      info("Kein Messton gehört", "Ist das Mikrofon eingesteckt und die\nBox am richtigen Kanal? Verstärker an?", true);
      return false;
    }
    for (int attempt = 0;; attempt++) {
      if (!run(sweep, dsp::SWEEP_N, powf(10, level / 20), dsp::CAPTURE_N, "Messton läuft …")) return false;
      float peak = 0;
      for (int i = 0; i < dsp::CAPTURE_N; i++) peak = std::max(peak, fabsf(capture[i]));
      if (peak < 0.95f) break;
      if (attempt == 3) { info("Mikrofon übersteuert", "Bitte Mikrofon etwas weiter weg\nstellen und neu messen.", true); return false; }
      level -= 6;
    }
  }
  snprintf(text, sizeof text, "%s\nAuswertung …", side);
  publish(Screen::Progress, title, text, nullptr, nullptr, false, 1);
  ui::progress(canvas, title, text, 1, demo);
  show();
  if (!dsp::analyse(work, sweep, capture, powf(10, level / 20), windowMs, out) ||
      dsp::meanDb(out.snr, 300, 3000) < 15) {
    info("Messung zu verrauscht", "Bitte für Ruhe sorgen und\nnoch einmal messen.", true);
    return false;
  }
  if (cal) dsp::subtract(out.level, *cal);
  return true;
}
// Wiederholt nach Fehlern, bis der Nutzer aufgibt
bool measureRetry(const char* title, int ch, Input in, const dsp::Curve* cal, float win, int sim, dsp::Response& out) {
  while (!measure(title, ch, in, cal, win, sim, out))
    if (!ask("Messung beendet", "Diese Messung wiederholen?", "nein", "ja")) return false;
  return true;
}

void computeEq(const dsp::Response (&m)[2], bool room, dsp::Target t, dsp::EqSet (&eq)[2], dsp::FitInfo (&fi)[2]) {
  for (int c = 0; c < 2; c++) fi[c] = dsp::fitEq(m[c], t, eq[c]);
  // Nahmessungen haben nie exakt gleichen Abstand, daher Balance nur vom Hörplatz
  if (room) dsp::applyBalance(eq[0], eq[1], m[0], m[1]);
}

bool showResult(const char* title, const dsp::Response& m, const dsp::EqSet& eq, const dsp::FitInfo& fi, dsp::Target t) {
  static dsp::Curve before, after, target;
  dsp::eqResponse(eq, after);
  for (int i = 0; i < dsp::GRID; i++) {
    after.db[i] += m.level.db[i];
    target.db[i] = fi.refDb + dsp::targetDb(t, dsp::gridFreq(i));
  }
  dsp::smooth(m.level, before, 1.0f / 6);
  dsp::smooth(after, after, 1.0f / 6);
  publish(Screen::Graph, title, "", "verwerfen", "weiter");
  ui::graph(canvas, title, before, after, target, "verwerfen", "weiter");
  show();
  return waitKey() == Key::Key;
}

int chooseSlot(const char* title, bool onlyUsed) {
  static char names[store::PROFILES][40];
  const char* items[store::PROFILES];
  int slots[store::PROFILES], n = 0;
  static store::Profile p;
  for (int i = 0; i < store::PROFILES; i++) {
    bool used = store::loadProfile(i, p);
    if (!used && onlyUsed) continue;
    snprintf(names[n], sizeof names[n], "%d  %s", i + 1, used ? p.name : "(frei)");
    items[n] = names[n];
    slots[n++] = i;
  }
  if (!n) { info("Profile", "Noch keine Profile gespeichert.\nBitte zuerst einmessen."); return -1; }
  int s = choose(title, items, n);
  return s < 0 ? -1 : slots[s];
}

void calibrateRoom() {
  static const char* const modes[] = {"Komplett (Boxen + Hörplatz)", "Nur nah an den Boxen", "Nur am Hörplatz"};
  int mode = choose("Einmessen", modes, 3);
  if (mode < 0) return;
  if (!haveMicCal && !demo &&
      !ask("Mikrofon nicht kalibriert", "Der Bass stimmt meist trotzdem,\ndie Höhen können falsch werden.", "zurück", "trotzdem", true)) return;

  static dsp::Response nearResp[2], room[2], one, result[2];
  const dsp::Curve* cal = haveMicCal && !demo ? &micCal : nullptr;
  bool useNear = mode != 2, useRoom = mode != 1;
  if (useNear) {
    static const char* const text[] = {"Mikrofon 30–50 cm vor die LINKE Box,\nauf Höhe des Hochtöners.\nDer Messton beginnt leise.",
                                       "Jetzt genauso vor die RECHTE Box,\ngleicher Abstand."};
    for (int c = 0; c < 2; c++) {
      if (!ask(c ? "Rechte Box, nah" : "Linke Box, nah", text[c], "abbrechen", "messen")) return;
      if (!measureRetry("Nahmessung", c, Input::Mic, cal, 150, c, nearResp[c])) return;
    }
  }
  if (useRoom) {
    int n = 0;
    while (n < 5) {
      if (n == 0) {
        if (!ask("Hörplatz", "Mikrofon dorthin, wo dein Kopf ist.\nBeide Boxen werden gemessen.", "abbrechen", "messen")) return;
      } else {
        char t[120];
        snprintf(t, sizeof t, "%d Position%s gemessen.\n%s", n, n > 1 ? "en" : "",
                 n < 3 ? "Besser 3 oder mehr: Mikrofon etwa\n20–30 cm versetzen." : "Das reicht. Mehr ist möglich.");
        if (!ask("Weitere Position?", t, "fertig", "messen")) break;
      }
      static dsp::Response pos[2];
      bool ok = true;
      for (int c = 0; c < 2 && ok; c++) ok = measureRetry("Hörplatz", c, Input::Mic, cal, 400, 2 * n + c, pos[c]);
      if (!ok) { if (n == 0) return; continue; }
      for (int c = 0; c < 2; c++) dsp::averagePower(room[c], pos[c], n);
      n++;
    }
  }
  for (int c = 0; c < 2; c++) {
    if (useNear) dsp::combine(nearResp[c], useRoom ? &room[c] : nullptr, result[c]);
    else result[c] = room[c];
  }
  audio::endMeasurement();
  publish(Screen::Progress, "Einmessen", "Korrektur wird berechnet …", nullptr, nullptr, false, 1);
  ui::progress(canvas, "Einmessen", "Korrektur wird berechnet …", 1, demo);
  show();
  static dsp::EqSet eq[2];
  dsp::FitInfo fi[2];
  auto target = (dsp::Target)settings.target;
  computeEq(result, useRoom, target, eq, fi);
  auto fill = [&](store::Profile& p) {
    p.target = settings.target;
    p.hasRoom = useRoom;
    p.lowHz = std::max(fi[0].lowHz, fi[1].lowHz);
    for (int c = 0; c < 2; c++) { p.eq[c] = eq[c]; store::pack(result[c], p.measured[c]); }
  };
  {
    Lock lock;
    memset(&state.preview, 0, sizeof state.preview);
    state.preview.tone = hasProfile ? profile.tone : settings.tone;
    fill(state.preview);
    state.hasPreview = true;
  }
  if (!showResult("Links", result[0], eq[0], fi[0], target) || !showResult("Rechts", result[1], eq[1], fi[1], target)) return;
  if (demo) {
    {
      Lock lock;
      if (!hasProfile) { memset(&profile, 0, sizeof profile); profile.tone = settings.tone; }
      strcpy(profile.name, "Demo");
      fill(profile);
      hasProfile = true;
      settings.eqOn = 1;
      state.rev++;
      applySound();
    }
    info("Demo fertig", "Das waren simulierte Boxen, deshalb\ngilt das Ergebnis nur bis zum Ausschalten.");
    return;
  }

  int slot = chooseSlot("Speichern unter", false);
  if (slot < 0) return;
  static store::Profile p;
  if (!store::loadProfile(slot, p)) {
    memset(&p, 0, sizeof p);
    snprintf(p.name, sizeof p.name, "Profil %d", slot + 1);
    p.tone = hasProfile ? profile.tone : settings.tone;   // Klangregler übernehmen
  }
  fill(p);
  if (!store::saveProfile(slot, p)) { info("Fehler", "Speichern hat nicht geklappt.", true); return; }
  settings.profile = slot;
  settings.eqOn = 1;
  saveSettings();
  loadActive();
  info("Fertig", "Korrektur ist aktiv. BOOT halten\nschaltet sie zum Vergleich aus und an.");
}

// ---------------------------------------------------------------- Mikrofon
void calibrateMic() {
  static const char* const items[] = {"1. Referenz über AUX messen", "2. Klinkenmikrofon abgleichen", "Hilfe", "Kalibrierung löschen"};
  static dsp::Curve ref, refCal;
  static dsp::Response r;
  for (int sel = 0;;) {
    sel = choose("Mikrofon kalibrieren", items, 4, sel);
    if (sel < 0) return;
    if (demo && sel < 2) { info("Demo", "Dafür muss der Audiocodec\nangeschlossen sein."); continue; }
    if (sel == 0) {
      if (!store::loadCurve(store::CurveId::RefMicCal, refCal)) {
        info("Datei fehlt", "Bitte zuerst die Kalibrierdatei des\nReferenzmikrofons hochladen:\nin der App unter Mikrofon.", true);
        continue;
      }
      if (!ask("Referenz messen", "Sonarworks 30–50 cm vor die LINKE Box.\nDirektsignal des Interfaces an AUX links.\nStelle genau markieren!", "zurück", "messen")) continue;
      bool ok = measureRetry("Referenz", 0, Input::Aux, &refCal, 150, 0, r);
      audio::endMeasurement();
      if (!ok) continue;
      dsp::normaliseAt1k(r.level);
      if (store::saveCurve(store::CurveId::Reference, r.level)) { info("Referenz gespeichert", "Weiter mit Schritt 2, an exakt\nderselben Stelle."); sel = 1; }
      else info("Fehler", "Speichern hat nicht geklappt.", true);
    } else if (sel == 1) {
      if (!store::loadCurve(store::CurveId::Reference, ref)) { info("Referenz fehlt", "Bitte zuerst Schritt 1, oder eine\nReferenzmessung per App hochladen.", true); continue; }
      if (!ask("Klinkenmikrofon", "Mikrofonspitze an exakt dieselbe Stelle\nvor der LINKEN Box.", "zurück", "messen")) continue;
      bool ok = measureRetry("Abgleich", 0, Input::Mic, nullptr, 150, 0, r);
      audio::endMeasurement();
      if (!ok) continue;
      static dsp::Curve cal;
      if (!dsp::deriveMicCal(r, ref, nullptr, cal)) {
        info("Abgleich unplausibel", "Die Messungen passen nicht zusammen.\nGleiche Stelle, gleiche Box, Ruhe?", true);
        continue;
      }
      if (store::saveCurve(store::CurveId::MicCal, cal)) { loadActive(); info("Mikrofon kalibriert", "Gilt für genau dieses Mikrofon."); return; }
      info("Fehler", "Speichern hat nicht geklappt.", true);
    } else if (sel == 2) {
      info("So geht's", "Erst misst das Sonarworks, dann das\nKlinkenmikrofon an derselben Stelle.\nDie Differenz ist die Kalibrierung.");
    } else if (haveMicCal && ask("Löschen?", "Kalibrierung des Klinkenmikrofons\nwirklich löschen?", "nein", "ja", true)) {
      store::removeCurve(store::CurveId::MicCal);
      loadActive();
    }
  }
}

// ---------------------------------------------------------------- Übrige Menüpunkte
void useProfile(int slot) {
  saveTone();
  if (demo) hasProfile = false;
  settings.profile = slot;
  settings.eqOn = 1;
  saveSettings();
  loadActive();
}
void deleteProfile(int slot) {
  saveTone();
  store::removeProfile(slot);
  if (settings.profile == slot) { settings.profile = -1; saveSettings(); }
  loadActive();
}
void renameProfile(int slot, const char* name) {
  saveTone();
  static store::Profile p;
  if (!store::loadProfile(slot, p)) return;
  memset(p.name, 0, sizeof p.name);
  strlcpy(p.name, name, sizeof p.name);
  store::saveProfile(slot, p);
  loadActive();
}
void profiles() {
  static const char* const items[] = {"Benutzen", "Löschen"};
  int slot = chooseSlot("Profile", true);
  if (slot < 0) return;
  int a = choose("Profil", items, 2);
  if (a == 0) useProfile(slot);
  else if (a == 1 && ask("Löschen?", "Dieses Profil wirklich löschen?", "nein", "ja", true)) deleteProfile(slot);
}

void applyTarget(int t) {
  settings.target = t;
  saveSettings();
  if (!hasProfile || profile.target == t) return;
  ui::message(canvas, "Klangziel", "Korrektur wird neu berechnet …", nullptr, nullptr);
  show();
  static dsp::Response m[2];
  static dsp::EqSet eq[2];
  dsp::FitInfo fi[2];
  for (int c = 0; c < 2; c++) store::unpack(profile.measured[c], m[c]);
  computeEq(m, profile.hasRoom, (dsp::Target)t, eq, fi);
  {
    Lock lock;
    profile.eq[0] = eq[0];
    profile.eq[1] = eq[1];
    profile.lowHz = std::max(fi[0].lowHz, fi[1].lowHz);
    profile.target = t;
    state.rev++;
  }
  if (!demo && !store::saveProfile(settings.profile, profile)) info("Fehler", "Speichern hat nicht geklappt.", true);
  applySound();
}
void chooseTarget() {
  static const char* const items[] = {"Neutral (ganz gerade)", "Wohnzimmer (leicht bassig)", "Warm (mehr Bass, weniger Höhen)"};
  int t = choose("Klangziel", items, 3, settings.target);
  if (t >= 0) applyTarget(t);
}

void connectPage() {
  uint32_t drawn = 0;
  for (;;) {
    if (!drawn || millis() - drawn > 1000) {
      drawn = millis() | 1;
      net::Status n = net::status();
      bool own = !strcmp(n.mode, "ap");
      String st = own ? String("Mit Kamera scannen") : !strcmp(n.mode, "home") ? "http://" + n.ip : String("Verbindet …");
      publish(Screen::Message, "App verbinden", "Am Gerät wird der Code angezeigt.", nullptr, "fertig");
      ui::connect(canvas, n.ssid.c_str(), settings.wifiPass, st.c_str(), own);
      show();
    }
    Key k = poll();
    if (k != Key::None && k != Key::Select) return;
    delay(5);
  }
}
void wifiMenu() {
  for (int sel = 0;;) {
    const char* items[] = {"App verbinden", settings.wifiOn ? "WLAN ausschalten" : "WLAN einschalten", "Heim-WLAN vergessen"};
    sel = choose("App / WLAN", items, 3, sel);
    if (sel < 0) return;
    if (sel == 0) {
      if (!settings.wifiOn) { settings.wifiOn = 1; saveSettings(); net::setEnabled(true); }
      connectPage();
    } else if (sel == 1) {
      settings.wifiOn = !settings.wifiOn;
      saveSettings();
      net::setEnabled(settings.wifiOn);
    } else if (ask("Heim-WLAN vergessen?", "Das Gerät macht danach wieder\nsein eigenes WLAN auf.", "nein", "ja", true)) net::forgetHome();
  }
}

void mainMenu() {
  for (int sel = 0;;) {
    char target[40];
    snprintf(target, sizeof target, "Klangziel: %s", TARGETS[settings.target]);
    const char* items[] = {"Einmessen", "Profile", target, "Mikrofon kalibrieren", "App / WLAN", "Anzeige drehen"};
    sel = choose("Menü", items, 6, sel);
    switch (sel) {
      case 0: calibrateRoom(); state.hasPreview = false; audio::endMeasurement(); return;
      case 1: profiles(); break;
      case 2: chooseTarget(); break;
      case 3: calibrateMic(); break;
      case 4: wifiMenu(); break;
      case 5:
        settings.flipped = !settings.flipped;
        lcd.setRotation(settings.flipped ? 1 : 3);
        saveSettings();
        break;
      default: return;
    }
  }
}

Key remoteCommand() {
  Command c;
  if (xQueueReceive(commands, &c, 0) != pdTRUE) return Key::None;
  switch (c.type) {
    case Command::Key:
    case Command::Select: {
      if (c.seq != state.screen.seq || state.screen.kind == Screen::Home) return Key::None;   // galt einer alten Seite
      if (c.type == Command::Key) return c.value == 0 ? Key::Boot : c.value == 1 ? Key::Key : Key::KeyLong;
      if (state.screen.kind != Screen::Menu) return Key::None;
      selectedItem = c.value;
      return Key::Select;
    }
    case Command::Volume:
      settings.volumeDb = c.value;
      audio::setVolume(c.value);
      volumeChanged = millis() | 1;
      break;
    case Command::EqOn: settings.eqOn = c.value; applySound(); saveSettings(); break;
    case Command::Tone: {
      Lock lock;
      (hasProfile ? profile.tone : settings.tone) = c.tone;
      state.rev++;
      toneChanged = millis() | 1;
      applySound();
      break;
    }
    case Command::Mute: audio::mute(c.value); break;
    default:
      if (!idle) break;                   // nur auf der Startseite erlaubt
      if (c.type == Command::UseProfile) { if (state.used[c.value]) useProfile(c.value); }
      else if (c.type == Command::Target) applyTarget(c.value);
      else if (c.type == Command::Rename) renameProfile(c.value, c.text);
      else if (c.type == Command::Delete) deleteProfile(c.value);
      else if (c.type == Command::Start) startRequest = c.value;
      else if (c.type == Command::Reload) loadActive();
      else if (c.type == Command::DeviceName) { { Lock lock; strlcpy(settings.name, c.text, sizeof settings.name); } saveSettings(); }
  }
  return Key::None;
}

// Nicht ps_malloc: das liefert bei der LilyGo-Board-Definition des Arduino-Cores immer nullptr
template <class T> T* psram(size_t n) { return static_cast<T*>(heap_caps_malloc(n * sizeof(T), MALLOC_CAP_SPIRAM)); }
[[noreturn]] void halt(const char* text) {
  ui::message(canvas, "Start fehlgeschlagen", text, nullptr, nullptr, true);
  show();
  for (;;) delay(1000);
}
}  // namespace

void appSetup() {
  Serial.begin(115200);
  pinMode(PIN_LCD_POWER, OUTPUT);
  digitalWrite(PIN_LCD_POWER, HIGH);
  pinMode(PIN_LCD_LIGHT, OUTPUT);
  digitalWrite(PIN_LCD_LIGHT, LOW);
  pinMode(PIN_BTN_BOOT, INPUT_PULLUP);
  pinMode(PIN_BTN_KEY, INPUT_PULLUP);
  Serial.println("Einmess-Verstaerker startet");

  bool storeOk = store::begin();
  store::load(settings);
  settings.volumeDb = std::min(settings.volumeDb, (int32_t)VOLUME_BOOT_MAX);
  lcd.init();
  lcd.setRotation(settings.flipped ? 1 : 3);
  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(ui::W, ui::H)) {
    Serial.println("Kein PSRAM? In der Arduino-IDE 'OPI PSRAM' einstellen.");
    lcd.fillScreen(TFT_RED);
    digitalWrite(PIN_LCD_LIGHT, HIGH);
    for (;;) delay(1000);
  }
  ui::message(canvas, "Einmess-Verstärker", "Startet …", nullptr, nullptr);
  show();
  digitalWrite(PIN_LCD_LIGHT, HIGH);
  if (!storeOk) halt("Speicher nicht lesbar.");

  work.fft = psram<dsp::Complex>(dsp::FFT_N);
  work.twiddle = psram<dsp::Complex>(dsp::FFT_N / 2);
  sweep = psram<float>(dsp::SWEEP_N);
  pilot = psram<float>(dsp::PILOT_N);
  capture = psram<float>(dsp::CAPTURE_N);
  if (!work.fft || !work.twiddle || !sweep || !pilot || !capture) halt("Zu wenig Speicher (PSRAM).");
  dsp::initWorkspace(work);
  dsp::makeSweep(sweep, dsp::SWEEP_N, 15, 22000);
  dsp::makeSweep(pilot, dsp::PILOT_N, 300, 3000);

  demo = !audio::begin();
  Serial.println(demo ? "Kein ES8388 gefunden: Demo-Modus" : "ES8388 bereit");
  loadActive();
  uint64_t mac = ESP.getEfuseMac();         // Byte 4 und 5 sind die letzten beiden der Hardware-Adresse
  snprintf(state.id, sizeof state.id, "%02X%02X", (unsigned)(mac >> 32) & 0xFF, (unsigned)(mac >> 40) & 0xFF);
  net::setEnabled(settings.wifiOn);
  net::begin();
}

void appLoop() {
  static uint32_t lastDraw = 0, drawnRev = 0;
  static int drawnVolume = 1, drawnEq = -1;
  static bool redraw = true;
  idle = true;
  Key k = poll();
  idle = false;
  if (startRequest >= 0) {
    int what = startRequest;
    startRequest = -1;
    if (what == 0) calibrateRoom(); else calibrateMic();
    state.hasPreview = false;
    audio::endMeasurement();
    redraw = true;
    return;
  }
  // Änderungen aus der App sofort anzeigen
  if (drawnRev != state.rev || drawnVolume != settings.volumeDb || drawnEq != settings.eqOn) redraw = true;
  switch (k) {
    case Key::Boot:
    case Key::Key:
      settings.volumeDb = std::min(std::max(settings.volumeDb + (k == Key::Key ? 2 : -2), (int32_t)VOLUME_MIN), (int32_t)VOLUME_MAX);
      audio::setVolume(settings.volumeDb);
      volumeChanged = millis() | 1;
      redraw = true;
      break;
    case Key::BootLong:
      if (hasProfile) { settings.eqOn = !settings.eqOn; applySound(); saveSettings(); redraw = true; }
      break;
    case Key::KeyLong:
      mainMenu();
      redraw = true;
      break;
    default: break;
  }
  // Lautstärke erst speichern, wenn sie eine Weile gleich blieb (schont den Flash)
  if (volumeChanged && millis() - volumeChanged > 5000) { volumeChanged = 0; saveSettings(); }
  if (toneChanged && millis() - toneChanged > 2000) saveTone();
  if (redraw) publish(Screen::Home);
  if (redraw || (!demo && millis() - lastDraw > 80)) {
    static float l = 0, r = 0;
    float a = 0, b = 0;
    audio::levels(a, b);
    l = std::max(a, l * 0.8f);
    r = std::max(b, r * 0.8f);
    ui::home(canvas, {(int)settings.volumeDb, settings.eqOn != 0, hasProfile, demo, haveMicCal, profile.name, l, r});
    show();
    lastDraw = millis();
    redraw = false;
    drawnRev = state.rev;
    drawnVolume = settings.volumeDb;
    drawnEq = settings.eqOn;
  }
  delay(5);
}
