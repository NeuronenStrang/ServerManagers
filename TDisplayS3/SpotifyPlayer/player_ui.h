// Oberflaeche des Spotify-Players. Nur LovyanGFX, damit es auch am PC
// gerendert werden kann (Vorschau).
#pragma once

#include <cmath>
#include <cstdio>
#include <string>

namespace ui {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t C_BG    = rgb(10, 10, 14);
constexpr uint16_t C_PANEL = rgb(32, 32, 40);
constexpr uint16_t C_TEXT  = rgb(245, 245, 250);
constexpr uint16_t C_DIM   = rgb(150, 150, 165);
constexpr uint16_t C_DIMMER= rgb(95, 95, 110);
constexpr uint16_t C_GREEN = rgb(30, 215, 96);
constexpr uint16_t C_RED   = rgb(255, 80, 90);

inline uint16_t blend(uint16_t a, uint16_t b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return uint16_t(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) |
                  (int)(ab + (bb - ab) * t));
}

enum class Screen { Boot, SetupAP, SetupAuth, Connecting, Player, Message };

constexpr int EQ_BARS = 15;

struct State {
  Screen screen = Screen::Boot;

  // Player
  bool hasTrack = false;
  bool playing = false;
  bool isEpisode = false;
  std::string trackId, title, artist, album, device;
  uint32_t durationMs = 0;
  uint32_t progressMs = 0;   // Stand beim letzten Abruf
  uint32_t fetchedAt = 0;    // millis() beim letzten Abruf
  int volume = -1;

  LGFX_Sprite* cover = nullptr;   // 150x150
  uint16_t accent = C_GREEN;

  int32_t seekPreviewMs = -1;     // >=0 waehrend man spult
  std::string toast;
  uint32_t toastUntil = 0;

  // Setup / Meldungen
  std::string line1, line2, line3, qr;

  // Equalizer-Animation
  float eq[EQ_BARS] = {0};
  float peak[EQ_BARS] = {0};
};

inline uint32_t currentProgress(const State& s, uint32_t now) {
  uint32_t p = s.progressMs;
  if (s.playing) p += now - s.fetchedAt;
  if (s.durationMs && p > s.durationMs) p = s.durationMs;
  return p;
}

inline std::string fmtTime(uint32_t ms) {
  char buf[16];
  uint32_t s = ms / 1000;
  if (s >= 3600) snprintf(buf, sizeof(buf), "%u:%02u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60));
  else snprintf(buf, sizeof(buf), "%u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  return buf;
}

// Laufschrift, wenn der Text zu breit ist
inline void marquee(LGFX_Sprite& g, const std::string& txt, int x, int y, int w, int h,
                    uint16_t col, const lgfx::IFont* font, uint32_t now) {
  g.setFont(font);
  g.setTextColor(col);
  g.setTextDatum(textdatum_t::top_left);
  int tw = g.textWidth(txt.c_str());
  g.setClipRect(x, y, w, h);
  if (tw <= w) {
    g.drawString(txt.c_str(), x, y);
  } else {
    const int gap = 40, pause = 80;
    int period = tw + gap;
    int pos = (now / 28) % (period + pause);
    int off = pos < pause ? 0 : pos - pause;
    g.drawString(txt.c_str(), x - off, y);
    g.drawString(txt.c_str(), x - off + period, y);
  }
  g.clearClipRect();
}

// ---- Equalizer -----------------------------------------------------------------
// Spotify liefert keine Audiodaten, daher eine musikalisch wirkende Animation:
// Bass reagiert auf einen Beat, Hoehen flirren, alles faellt bei Pause zusammen.
inline void updateEq(State& s, uint32_t now) {
  float t = now / 1000.0f;
  float beatPhase = fmodf(t * 2.0f, 1.0f);                 // 120 BPM
  float beat = expf(-beatPhase * 6.0f);
  float offBeat = expf(-fmodf(t * 4.0f + 0.5f, 1.0f) * 9.0f);
  bool active = s.screen == Screen::Player && s.hasTrack && s.playing;
  for (int i = 0; i < EQ_BARS; i++) {
    float f = i / (float)(EQ_BARS - 1);
    float target = 0;
    if (active) {
      float n = 0.5f + 0.25f * sinf(t * (2.1f + i * 0.73f) + i * 1.9f) +
                0.25f * sinf(t * (5.3f + i * 1.31f) + i * 0.7f);
      target = (1 - f) * (0.35f + 0.65f * beat) * (0.6f + 0.4f * n) +
               f * (0.25f + 0.5f * n + 0.3f * offBeat);
      target *= 1.05f - 0.3f * f * f;
      if (target > 1) target = 1;
    }
    float& v = s.eq[i];
    v += (target - v) * (target > v ? 0.55f : 0.14f);
    if (v > s.peak[i]) s.peak[i] = v;
    else s.peak[i] -= 0.012f;
    if (s.peak[i] < 0) s.peak[i] = 0;
  }
}

inline void drawEq(LGFX_Sprite& g, const State& s, int x, int y, int w, int h) {
  const int pitch = w / EQ_BARS, bw = pitch - 2;
  for (int i = 0; i < EQ_BARS; i++) {
    int bx = x + i * pitch;
    int bh = (int)(s.eq[i] * h);
    // Segmente wie bei einem echten Pegelmesser
    for (int yy = 0; yy < bh; yy += 4) {
      float f = yy / (float)h;
      uint16_t c = blend(blend(s.accent, C_TEXT, 0.15f), C_TEXT, f * 0.7f);
      g.fillRect(bx, y + h - yy - 3, bw, 3, c);
    }
    if (bh == 0) g.fillRect(bx, y + h - 1, bw, 1, C_PANEL);
    int py = y + h - (int)(s.peak[i] * h) - 2;
    if (s.peak[i] > 0.05f) g.fillRect(bx, py, bw, 1, C_TEXT);
  }
}

// ---- Icons ---------------------------------------------------------------------
inline void iconPlay(LGFX_Sprite& g, int x, int y, int s, uint16_t c) {
  g.fillTriangle(x, y, x, y + s, x + s * 0.85f, y + s / 2, c);
}
inline void iconPause(LGFX_Sprite& g, int x, int y, int s, uint16_t c) {
  int w = s / 3;
  g.fillRect(x, y, w, s, c);
  g.fillRect(x + s - w, y, w, s, c);
}
inline void iconNote(LGFX_Sprite& g, int x, int y, uint16_t c) {   // Notensymbol ~40px
  g.fillEllipse(x + 8, y + 34, 9, 7, c);
  g.fillEllipse(x + 32, y + 28, 9, 7, c);
  g.fillRect(x + 15, y + 4, 3, 30, c);
  g.fillRect(x + 39, y - 2, 3, 30, c);
  for (int i = 0; i < 6; i++) g.drawLine(x + 15, y + 4 + i, x + 41, y - 2 + i, c);
}
inline void iconSpeaker(LGFX_Sprite& g, int x, int y, uint16_t c) {   // 9x8
  g.fillRect(x, y + 2, 3, 4, c);
  g.fillTriangle(x + 2, y + 4, x + 6, y, x + 6, y + 8, c);
  g.drawFastVLine(x + 8, y + 2, 5, c);
}

// ---- Bildschirme -------------------------------------------------------------------
inline uint16_t bgColor(const State& s, int y) {
  return blend(blend(C_BG, s.accent, 0.22f), C_BG, y / 170.0f);
}

inline void drawCover(LGFX_Sprite& g, const State& s, int x, int y) {
  const int S = 150;
  if (s.cover) {
    s.cover->pushSprite(&g, x, y);
  } else {
    g.fillRect(x, y, S, S, C_PANEL);
    iconNote(g, x + 52, y + 50, C_DIMMER);
  }
  // abgerundete Ecken
  const int R = 9;
  for (int dy = 0; dy < R; dy++)
    for (int dx = 0; dx < R; dx++) {
      float ddx = R - dx - 0.5f, ddy = R - dy - 0.5f;
      if (ddx * ddx + ddy * ddy <= R * R) continue;
      g.drawPixel(x + dx, y + dy, bgColor(s, y + dy));
      g.drawPixel(x + S - 1 - dx, y + dy, bgColor(s, y + dy));
      g.drawPixel(x + dx, y + S - 1 - dy, bgColor(s, y + S - 1 - dy));
      g.drawPixel(x + S - 1 - dx, y + S - 1 - dy, bgColor(s, y + S - 1 - dy));
    }
}

inline void drawPlayer(LGFX_Sprite& g, State& s, uint32_t now) {
  // Hintergrund leicht in der Farbe des Covers
  for (int yy = 0; yy < 170; yy += 2) g.fillRect(0, yy, 320, 2, bgColor(s, yy));

  drawCover(g, s, 10, 10);

  const int x = 172, w = 140;

  if (!s.hasTrack) {
    g.setTextDatum(textdatum_t::top_left);
    g.setFont(&fonts::efontJA_16);
    g.setTextColor(C_TEXT);
    g.drawString("Gerade läuft", x, 40);
    g.drawString("nichts", x, 58);
    g.setFont(&fonts::efontJA_12);
    g.setTextColor(C_DIM);
    g.drawString("Starte Spotify auf", x, 92);
    g.drawString("Handy oder PC.", x, 106);
    updateEq(s, now);
    return;
  }

  // Geraet + Status
  g.setFont(&fonts::efontJA_10);
  g.setTextDatum(textdatum_t::top_left);
  uint16_t stc = s.playing ? s.accent : C_DIM;
  if (s.playing) iconPlay(g, x, 11, 7, blend(stc, C_TEXT, 0.3f));
  else iconPause(g, x, 11, 7, C_DIM);
  iconSpeaker(g, x + 12, 10, C_DIM);
  marquee(g, s.device, x + 24, 9, w - 24, 12, C_DIM, &fonts::efontJA_10, now);

  marquee(g, s.title, x, 25, w, 18, C_TEXT, &fonts::efontJA_16, now);
  marquee(g, s.artist, x, 45, w, 16, C_DIM, &fonts::efontJA_14, now);
  marquee(g, s.album, x, 62, w, 14, C_DIMMER, &fonts::efontJA_12, now);

  updateEq(s, now);
  drawEq(g, s, x, 82, w + 2, 44);

  // Fortschritt
  uint32_t prog = s.seekPreviewMs >= 0 ? (uint32_t)s.seekPreviewMs : currentProgress(s, now);
  float f = s.durationMs ? prog / (float)s.durationMs : 0;
  const int py = 138;
  g.fillRoundRect(x, py, w, 4, 2, C_PANEL);
  g.fillRoundRect(x, py, (int)(w * f) + 1, 4, 2, s.seekPreviewMs >= 0 ? C_TEXT : s.accent);
  g.fillSmoothCircle(x + (int)(w * f), py + 2, s.seekPreviewMs >= 0 ? 5 : 4, C_TEXT);

  g.setFont(&fonts::Font0);
  g.setTextColor(C_DIM);
  g.setTextDatum(textdatum_t::top_left);
  g.drawString(fmtTime(prog).c_str(), x, py + 10);
  g.setTextDatum(textdatum_t::top_right);
  g.drawString(fmtTime(s.durationMs).c_str(), x + w, py + 10);

  if (s.seekPreviewMs >= 0) {   // grosse Zeitanzeige beim Spulen
    std::string t = fmtTime(prog);
    g.setFont(&fonts::Font4);
    int tw = g.textWidth(t.c_str()) + 20;
    g.fillRoundRect(85 - tw / 2, 68, tw, 34, 10, blend(C_BG, C_PANEL, 0.5f));
    g.setTextColor(C_TEXT);
    g.setTextDatum(textdatum_t::middle_center);
    g.drawString(t.c_str(), 85, 86);
  }
}

inline void drawToast(LGFX_Sprite& g, const State& s, uint32_t now) {
  if (s.toast.empty() || (int32_t)(s.toastUntil - now) <= 0) return;
  g.setFont(&fonts::efontJA_12);
  int tw = g.textWidth(s.toast.c_str()) + 20;
  int cx = s.screen == Screen::Player ? 242 : 160;
  if (cx + tw / 2 > 316) cx = 316 - tw / 2;
  g.fillRoundRect(cx - tw / 2, 96, tw, 22, 11, C_TEXT);
  g.setTextColor(C_BG);
  g.setTextDatum(textdatum_t::middle_center);
  g.drawString(s.toast.c_str(), cx, 107);
}

// Einrichtungs-Bildschirm: QR-Code links, Text rechts
inline void drawSetup(LGFX_Sprite& g, const State& s, uint32_t now) {
  g.fillRoundRect(10, 10, 150, 150, 10, C_TEXT);
  if (!s.qr.empty()) g.qrcode(s.qr.c_str(), 17, 17, 136, 5);

  const int x = 172;
  g.setTextDatum(textdatum_t::top_left);
  g.setFont(&fonts::efontJA_16);
  g.setTextColor(C_GREEN);
  g.drawString(s.screen == Screen::SetupAP ? "Einrichtung" : "Spotify-Login", x, 12);
  g.setFont(&fonts::efontJA_12);
  g.setTextColor(C_TEXT);
  int y = 40;
  for (const std::string* l : {&s.line1, &s.line2, &s.line3}) {
    if (l->empty()) continue;
    // einfacher Umbruch an '\n'
    size_t start = 0;
    while (start <= l->size()) {
      size_t end = l->find('\n', start);
      std::string part = l->substr(start, end == std::string::npos ? std::string::npos : end - start);
      g.drawString(part.c_str(), x, y);
      y += 15;
      if (end == std::string::npos) break;
      start = end + 1;
    }
    y += 6;
    g.setTextColor(C_DIM);
  }
  // Puls-Punkt
  float p = (sinf(now / 300.0f) + 1) * 0.5f;
  g.fillSmoothCircle(304, 18, 4, blend(C_BG, C_GREEN, 0.4f + 0.6f * p));
}

inline void drawMessage(LGFX_Sprite& g, const State& s, uint32_t now) {
  float a = now / 4.0f;
  for (int i = 0; i < 3; i++) {
    float a0 = fmodf(a * (1 + i * 0.4f) + i * 120, 360);
    g.fillArc(160, 62, 30 - i * 8, 33 - i * 8, a0, a0 + 100, blend(C_GREEN, C_TEXT, i / 3.0f));
  }
  g.setTextDatum(textdatum_t::middle_center);
  g.setFont(&fonts::efontJA_16);
  g.setTextColor(C_TEXT);
  g.drawString(s.line1.c_str(), 160, 118);
  g.setFont(&fonts::efontJA_12);
  g.setTextColor(C_DIM);
  g.drawString(s.line2.c_str(), 160, 142);
}

inline void draw(LGFX_Sprite& g, State& s, uint32_t now) {
  g.fillScreen(C_BG);
  switch (s.screen) {
    case Screen::Player: drawPlayer(g, s, now); break;
    case Screen::SetupAP:
    case Screen::SetupAuth: drawSetup(g, s, now); break;
    default: drawMessage(g, s, now); break;
  }
  drawToast(g, s, now);
}

}  // namespace ui
