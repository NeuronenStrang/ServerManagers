// Oberflaeche des Spotify-Players: 4 Designs, Menue, Listen und Overlays.
// Nur LovyanGFX, damit es auch am PC gerendert werden kann (Vorschau).
#pragma once

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace ui {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t C_BG     = rgb(10, 10, 14);
constexpr uint16_t C_PANEL  = rgb(32, 32, 40);
constexpr uint16_t C_TEXT   = rgb(245, 245, 250);
constexpr uint16_t C_DIM    = rgb(150, 150, 165);
constexpr uint16_t C_DIMMER = rgb(95, 95, 110);
constexpr uint16_t C_GREEN  = rgb(30, 215, 96);
constexpr uint16_t C_RED    = rgb(255, 80, 90);
constexpr uint16_t C_PINK   = rgb(255, 70, 120);
constexpr uint16_t C_KEY    = rgb(255, 0, 255);   // transparente Farbe fuer Sprites

inline uint16_t blend(uint16_t a, uint16_t b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return uint16_t(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) |
                  (int)(ab + (bb - ab) * t));
}

enum class Screen { Boot, SetupAP, SetupAuth, Connecting, Player, Message };
enum Design { D_CLASSIC = 0, D_AMBIENT, D_VINYL, D_CLOCK, D_COUNT };
enum class Overlay { None, Menu, Volume, List, Info };

constexpr int EQ_BARS = 15;

struct State {
  Screen screen = Screen::Boot;
  int design = D_CLASSIC;
  bool showViz = false;
  bool standby = false;

  // Player
  bool hasTrack = false;
  bool playing = false;
  bool isEpisode = false;
  std::string trackId, title, artist, album, device;
  uint32_t durationMs = 0;
  uint32_t progressMs = 0;
  uint32_t fetchedAt = 0;
  int volume = -1;
  bool supportsVolume = true;
  bool shuffle = false;
  int repeat = 0;                 // 0 aus, 1 Playlist, 2 Song
  int liked = -1;                 // -1 unbekannt
  std::string nextTitle, nextArtist;

  LGFX_Sprite* cover = nullptr;   // 150x150
  uint16_t accent = C_GREEN;

  // aus dem Cover abgeleitete Grafiken (werden bei Bedarf erzeugt)
  LGFX_Sprite* backdrop = nullptr;  // 320x170, unscharf
  LGFX_Sprite* disc = nullptr;      // 140x140 Schallplatte
  const LGFX_Sprite* derivedFrom = nullptr;
  float discAngle = 0;
  float armPos = 0;                 // 0 = Ruhe, 1 = auf der Platte
  uint32_t lastFrame = 0;

  int32_t seekPreviewMs = -1;
  std::string toast;
  uint32_t toastUntil = 0;

  // Uhr
  int hh = -1, mm = 0, wday = 0, mday = 1, mon = 0;
  int sleepMinutesLeft = -1;

  // Overlays / Menue
  Overlay overlay = Overlay::None;
  std::vector<std::pair<std::string, std::string>> menuRows;
  int menuIndex = 0;
  std::string listTitle;
  std::vector<std::string> listItems;
  int listIndex = 0;
  int listActive = -1;
  bool listLoading = false;
  std::string listHint;
  uint32_t volumeUntil = 0;

  // Setup / Meldungen
  std::string line1, line2, line3, qr;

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

// ---- Icons ---------------------------------------------------------------------------
inline void iconPlay(LGFX_Sprite& g, int x, int y, int s, uint16_t c) {
  g.fillTriangle(x, y, x, y + s, x + s * 0.85f, y + s / 2, c);
}
inline void iconPause(LGFX_Sprite& g, int x, int y, int s, uint16_t c) {
  int w = s / 3;
  g.fillRect(x, y, w, s, c);
  g.fillRect(x + s - w, y, w, s, c);
}
inline void iconNote(LGFX_Sprite& g, int x, int y, uint16_t c) {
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
inline void iconHeart(LGFX_Sprite& g, int x, int y, bool filled, uint16_t c) {   // ~10x9
  if (filled) {
    g.fillCircle(x + 2, y + 2, 2, c);
    g.fillCircle(x + 7, y + 2, 2, c);
    g.fillTriangle(x - 0, y + 3, x + 9, y + 3, x + 4, y + 8, c);
  } else {
    g.drawCircle(x + 2, y + 2, 2, c);
    g.drawCircle(x + 7, y + 2, 2, c);
    g.drawLine(x, y + 3, x + 4, y + 8, c);
    g.drawLine(x + 9, y + 3, x + 5, y + 8, c);
    g.fillRect(x + 3, y + 1, 4, 2, C_BG);
  }
}
inline void iconShuffle(LGFX_Sprite& g, int x, int y, uint16_t c) {   // 11x9
  g.drawLine(x, y + 1, x + 4, y + 1, c);
  g.drawLine(x + 4, y + 1, x + 7, y + 7, c);
  g.drawLine(x + 7, y + 7, x + 10, y + 7, c);
  g.drawLine(x, y + 7, x + 4, y + 7, c);
  g.drawLine(x + 4, y + 7, x + 7, y + 1, c);
  g.drawLine(x + 7, y + 1, x + 10, y + 1, c);
  g.fillTriangle(x + 10, y - 1, x + 10, y + 3, x + 12, y + 1, c);
  g.fillTriangle(x + 10, y + 5, x + 10, y + 9, x + 12, y + 7, c);
}
inline void iconRepeat(LGFX_Sprite& g, int x, int y, bool one, uint16_t c) {   // 12x9
  g.drawRoundRect(x, y + 1, 11, 7, 2, c);
  g.fillRect(x + 4, y, 3, 3, C_BG);
  g.fillTriangle(x + 4, y - 1, x + 4, y + 3, x + 7, y + 1, c);
  if (one) {
    g.setFont(&fonts::Font0);
    g.setTextColor(c);
    g.setTextDatum(textdatum_t::middle_center);
    g.drawString("1", x + 6, y + 5);
  }
}
inline void iconMoon(LGFX_Sprite& g, int x, int y, uint16_t c, uint16_t bg) {   // 9x9
  g.fillCircle(x + 4, y + 4, 4, c);
  g.fillCircle(x + 6, y + 3, 3, bg);
}

// Uhrzeit + Symbole (Like, Shuffle, Wiederholen, Sleep-Timer)
inline void drawStatus(LGFX_Sprite& g, const State& s, int x, int y, int w, uint16_t bg) {
  g.setFont(&fonts::Font0);
  g.setTextDatum(textdatum_t::top_left);
  g.setTextColor(C_DIM);
  if (s.hh >= 0) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d:%02d", s.hh, s.mm);
    g.drawString(buf, x, y + 1);
  }
  int ix = x + w;
  if (s.sleepMinutesLeft >= 0) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%d'", s.sleepMinutesLeft);
    g.setTextDatum(textdatum_t::top_right);
    g.drawString(buf, ix, y + 1);
    ix -= g.textWidth(buf) + 11;
    iconMoon(g, ix, y, C_DIM, bg);
    ix -= 5;
  }
  if (s.repeat > 0) { ix -= 13; iconRepeat(g, ix, y, s.repeat == 2, s.accent); }
  if (s.shuffle) { ix -= 15; iconShuffle(g, ix, y, s.accent); }
  if (s.liked >= 0 && s.hasTrack) { ix -= 13; iconHeart(g, ix, y, s.liked == 1, s.liked ? C_PINK : C_DIM); }
}

// ---- Equalizer-Animation (optional) ---------------------------------------------------
inline void updateEq(State& s, uint32_t now) {
  float t = now / 1000.0f;
  float beat = expf(-fmodf(t * 2.0f, 1.0f) * 6.0f);
  float offBeat = expf(-fmodf(t * 4.0f + 0.5f, 1.0f) * 9.0f);
  bool active = s.screen == Screen::Player && s.hasTrack && s.playing;
  for (int i = 0; i < EQ_BARS; i++) {
    float f = i / (float)(EQ_BARS - 1);
    float target = 0;
    if (active) {
      float n = 0.5f + 0.25f * sinf(t * (2.1f + i * 0.73f) + i * 1.9f) +
                0.25f * sinf(t * (5.3f + i * 1.31f) + i * 0.7f);
      target = (1 - f) * (0.35f + 0.65f * beat) * (0.6f + 0.4f * n) + f * (0.25f + 0.5f * n + 0.3f * offBeat);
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
    for (int yy = 0; yy < bh; yy += 4)
      g.fillRect(bx, y + h - yy - 3, bw, 3, blend(blend(s.accent, C_TEXT, 0.15f), C_TEXT, yy / (float)h * 0.7f));
    if (s.peak[i] > 0.05f) g.fillRect(bx, y + h - (int)(s.peak[i] * h) - 2, bw, 1, C_TEXT);
  }
}

// ---- abgeleitete Grafiken ----------------------------------------------------------------
inline LGFX_Sprite* newSprite(int w, int h) {
  auto* sp = new LGFX_Sprite();
  sp->setPsram(true);
  sp->setColorDepth(16);
  if (!sp->createSprite(w, h)) { delete sp; return nullptr; }
  return sp;
}
inline void freeSprite(LGFX_Sprite*& sp) {
  if (sp) { sp->deleteSprite(); delete sp; sp = nullptr; }
}

// Unscharfer, abgedunkelter Hintergrund aus dem Cover (klein abtasten, weich hochskalieren)
inline void buildBackdrop(State& s) {
  freeSprite(s.backdrop);
  if (!s.cover) return;
  s.backdrop = newSprite(320, 170);
  if (!s.backdrop) return;
  const int GW = 17, GH = 10;
  float gr[GH][GW], gg[GH][GW], gb[GH][GW];
  const float cropY = (150 - 150 * 170.0f / 320) / 2, cropH = 150 * 170.0f / 320;
  for (int j = 0; j < GH; j++)
    for (int i = 0; i < GW; i++) {
      float r = 0, gsum = 0, b = 0; int n = 0;
      for (int dy = 0; dy < 3; dy++)
        for (int dx = 0; dx < 3; dx++) {
          int px = (int)((i + dx / 3.0f) * 150 / GW);
          int py = (int)(cropY + (j + dy / 3.0f) * cropH / GH);
          auto c = s.cover->readPixelRGB(px, py);
          r += c.r; gsum += c.g; b += c.b; n++;
        }
      gr[j][i] = r / n; gg[j][i] = gsum / n; gb[j][i] = b / n;
    }
  for (int y = 0; y < 170; y++) {
    float fy = y * (GH - 1) / 169.0f; int j = (int)fy; float ty = fy - j; if (j >= GH - 1) { j = GH - 2; ty = 1; }
    float dark = 0.42f - 0.12f * (y / 170.0f);
    for (int x = 0; x < 320; x++) {
      float fx = x * (GW - 1) / 319.0f; int i = (int)fx; float tx = fx - i; if (i >= GW - 1) { i = GW - 2; tx = 1; }
      auto bil = [&](float (&a)[GH][GW]) {
        return (a[j][i] * (1 - tx) + a[j][i + 1] * tx) * (1 - ty) + (a[j + 1][i] * (1 - tx) + a[j + 1][i + 1] * tx) * ty;
      };
      s.backdrop->drawPixel(x, y, rgb(bil(gr) * dark, bil(gg) * dark, bil(gb) * dark));
    }
  }
}

// Schallplatte mit dem Cover als rundem Etikett
inline void buildDisc(State& s) {
  freeSprite(s.disc);
  s.disc = newSprite(140, 140);
  if (!s.disc) return;
  LGFX_Sprite& d = *s.disc;
  d.fillScreen(C_KEY);
  d.fillCircle(70, 70, 69, rgb(18, 18, 20));
  for (int r = 30; r < 68; r += 3) d.drawCircle(70, 70, r, rgb(30, 30, 34));
  // Glanzlicht
  d.fillArc(70, 70, 40, 66, 300, 330, rgb(48, 48, 54));
  d.fillArc(70, 70, 40, 66, 120, 150, rgb(40, 40, 46));
  const int R = 28;
  for (int y = -R; y <= R; y++)
    for (int x = -R; x <= R; x++) {
      if (x * x + y * y > R * R) continue;
      uint16_t c = s.accent;
      if (s.cover) {
        auto p = s.cover->readPixelRGB(75 + x * 75 / R, 75 + y * 75 / R);
        c = rgb(p.r, p.g, p.b);
      }
      d.drawPixel(70 + x, 70 + y, c);
    }
  d.fillCircle(70, 70, 3, rgb(10, 10, 12));
}

inline void ensureDerived(State& s) {
  if (s.derivedFrom == s.cover && (s.backdrop || !s.cover) && s.disc) return;
  s.derivedFrom = s.cover;
  buildBackdrop(s);
  buildDisc(s);
}

// ---- Bausteine -------------------------------------------------------------------------
inline uint16_t bgColor(const State& s, int y) {
  return blend(blend(C_BG, s.accent, 0.22f), C_BG, y / 170.0f);
}

inline void drawCoverAt(LGFX_Sprite& g, const State& s, int x, int y, int size, bool roundBg) {
  if (s.cover) {
    if (size == 150) s.cover->pushSprite(&g, x, y);
    else {
      float z = size / 150.0f;
      s.cover->pushRotateZoom(&g, x + size / 2.0f, y + size / 2.0f, 0, z, z);
    }
  } else {
    g.fillRect(x, y, size, size, C_PANEL);
    iconNote(g, x + size / 2 - 24, y + size / 2 - 20, C_DIMMER);
  }
  if (!roundBg) return;
  const int R = size >= 120 ? 9 : 6;
  for (int dy = 0; dy < R; dy++)
    for (int dx = 0; dx < R; dx++) {
      float ddx = R - dx - 0.5f, ddy = R - dy - 0.5f;
      if (ddx * ddx + ddy * ddy <= R * R) continue;
      g.drawPixel(x + dx, y + dy, bgColor(s, y + dy));
      g.drawPixel(x + size - 1 - dx, y + dy, bgColor(s, y + dy));
      g.drawPixel(x + dx, y + size - 1 - dy, bgColor(s, y + size - 1 - dy));
      g.drawPixel(x + size - 1 - dx, y + size - 1 - dy, bgColor(s, y + size - 1 - dy));
    }
}

inline void drawProgress(LGFX_Sprite& g, const State& s, int x, int y, int w, uint32_t now, bool times) {
  uint32_t prog = s.seekPreviewMs >= 0 ? (uint32_t)s.seekPreviewMs : currentProgress(s, now);
  float f = s.durationMs ? prog / (float)s.durationMs : 0;
  g.fillRoundRect(x, y, w, 4, 2, blend(C_PANEL, C_BG, 0.2f));
  g.fillRoundRect(x, y, (int)(w * f) + 1, 4, 2, s.seekPreviewMs >= 0 ? C_TEXT : s.accent);
  g.fillSmoothCircle(x + (int)(w * f), y + 2, s.seekPreviewMs >= 0 ? 5 : 4, C_TEXT);
  if (!times) return;
  g.setFont(&fonts::Font0);
  g.setTextColor(C_DIM);
  g.setTextDatum(textdatum_t::top_left);
  g.drawString(fmtTime(prog).c_str(), x, y + 10);
  g.setTextDatum(textdatum_t::top_right);
  g.drawString(fmtTime(s.durationMs).c_str(), x + w, y + 10);
}

inline void drawSeekBubble(LGFX_Sprite& g, const State& s, int cx, int cy) {
  if (s.seekPreviewMs < 0) return;
  std::string t = fmtTime(s.seekPreviewMs);
  g.setFont(&fonts::Font4);
  int tw = g.textWidth(t.c_str()) + 20;
  g.fillRoundRect(cx - tw / 2, cy - 17, tw, 34, 10, blend(C_BG, C_PANEL, 0.5f));
  g.setTextColor(C_TEXT);
  g.setTextDatum(textdatum_t::middle_center);
  g.drawString(t.c_str(), cx, cy + 1);
}

inline void drawDeviceLine(LGFX_Sprite& g, const State& s, int x, int y, int w, uint32_t now) {
  if (s.playing) iconPlay(g, x, y + 1, 7, blend(s.accent, C_TEXT, 0.3f));
  else iconPause(g, x, y + 1, 7, C_DIM);
  iconSpeaker(g, x + 12, y, C_DIM);
  marquee(g, s.device, x + 24, y - 1, w - 24, 12, C_DIM, &fonts::efontJA_10, now);
}

inline void drawNothing(LGFX_Sprite& g, int x) {
  g.setTextDatum(textdatum_t::top_left);
  g.setFont(&fonts::efontJA_16);
  g.setTextColor(C_TEXT);
  g.drawString("Gerade läuft", x, 40);
  g.drawString("nichts", x, 58);
  g.setFont(&fonts::efontJA_12);
  g.setTextColor(C_DIM);
  g.drawString("Starte Spotify auf", x, 92);
  g.drawString("Handy oder PC.", x, 106);
}

// ---- Design 1: Klassisch ------------------------------------------------------------------
inline void drawClassic(LGFX_Sprite& g, State& s, uint32_t now) {
  for (int yy = 0; yy < 170; yy += 2) g.fillRect(0, yy, 320, 2, bgColor(s, yy));
  drawCoverAt(g, s, 10, 10, 150, true);
  const int x = 172, w = 140;
  drawStatus(g, s, x, 7, w, bgColor(s, 7));
  if (!s.hasTrack) { drawNothing(g, x); return; }

  marquee(g, s.title, x, 22, w, 18, C_TEXT, &fonts::efontJA_16, now);
  marquee(g, s.artist, x, 41, w, 16, C_DIM, &fonts::efontJA_14, now);
  drawDeviceLine(g, s, x, 60, w, now);

  if (s.showViz) {
    drawEq(g, s, x, 78, w + 2, 50);
  } else if (!s.nextTitle.empty()) {
    g.setFont(&fonts::efontJA_10);
    g.setTextColor(s.accent);
    g.setTextDatum(textdatum_t::top_left);
    g.drawString("Als Nächstes", x, 84);
    marquee(g, s.nextTitle, x, 98, w, 14, C_TEXT, &fonts::efontJA_12, now);
    marquee(g, s.nextArtist, x, 113, w, 12, C_DIM, &fonts::efontJA_10, now);
  } else if (!s.album.empty()) {
    marquee(g, s.album, x, 100, w, 14, C_DIMMER, &fonts::efontJA_12, now);
  }
  drawProgress(g, s, x, 138, w, now, true);
  drawSeekBubble(g, s, 85, 85);
}

// ---- Design 2: Ambient (unscharfes Cover als Hintergrund) ---------------------------------
inline void drawAmbient(LGFX_Sprite& g, State& s, uint32_t now) {
  ensureDerived(s);
  if (s.backdrop) s.backdrop->pushSprite(&g, 0, 0);
  else for (int yy = 0; yy < 170; yy += 2) g.fillRect(0, yy, 320, 2, bgColor(s, yy));

  // Schatten + Cover
  g.fillRoundRect(14, 16, 118, 118, 8, rgb(0, 0, 0));
  drawCoverAt(g, s, 10, 12, 118, false);

  const int x = 142, w = 170;
  drawStatus(g, s, x, 8, w, C_BG);
  if (!s.hasTrack) { drawNothing(g, x); return; }

  marquee(g, s.title, x, 30, w, 20, C_TEXT, &fonts::efontJA_16, now);
  marquee(g, s.artist, x, 58, w, 18, blend(C_TEXT, s.accent, 0.35f), &fonts::efontJA_16, now);
  marquee(g, s.album, x, 79, w, 14, C_DIM, &fonts::efontJA_12, now);
  drawDeviceLine(g, s, x, 104, w, now);
  if (!s.nextTitle.empty()) {
    std::string n = "Danach: " + s.nextTitle;
    marquee(g, n, x, 118, w, 12, C_DIMMER, &fonts::efontJA_10, now);
  }

  drawProgress(g, s, 10, 146, 300, now, false);
  g.setFont(&fonts::Font0);
  g.setTextColor(C_DIM);
  uint32_t prog = s.seekPreviewMs >= 0 ? (uint32_t)s.seekPreviewMs : currentProgress(s, now);
  g.setTextDatum(textdatum_t::top_left);
  g.drawString(fmtTime(prog).c_str(), 10, 156);
  g.setTextDatum(textdatum_t::top_right);
  g.drawString(fmtTime(s.durationMs).c_str(), 310, 156);
  drawSeekBubble(g, s, 69, 71);
}

// ---- Design 3: Vinyl ---------------------------------------------------------------------
inline void drawVinyl(LGFX_Sprite& g, State& s, uint32_t now) {
  ensureDerived(s);
  for (int yy = 0; yy < 170; yy += 2) g.fillRect(0, yy, 320, 2, bgColor(s, yy));
  float dt = s.lastFrame ? (now - s.lastFrame) / 1000.0f : 0;
  if (dt > 0.2f) dt = 0.2f;
  s.lastFrame = now;
  bool spin = s.hasTrack && s.playing;
  if (spin) s.discAngle = fmodf(s.discAngle + dt * 200.0f, 360);   // 33 1/3 U/min
  s.armPos += ((spin ? 1.0f : 0.0f) - s.armPos) * 0.08f;

  const int cx = 78, cy = 86;
  g.fillCircle(cx + 3, cy + 4, 70, rgb(0, 0, 0));
  if (s.disc) s.disc->pushRotateZoom(&g, cx, cy, s.discAngle, 1, 1, C_KEY);

  // Tonarm
  float a = (2 + 18 * s.armPos) * 3.14159f / 180;   // Winkel des Arms
  int px = 150, py = 18;
  int ex = px + (int)(sinf(a) * -95), ey = py + (int)(cosf(a) * 95);
  g.fillCircle(px, py, 7, rgb(70, 70, 78));
  g.fillCircle(px, py, 3, rgb(140, 140, 150));
  for (int o = -1; o <= 1; o++) g.drawLine(px + o, py, ex + o, ey, rgb(170, 170, 180));
  g.fillRoundRect(ex - 4, ey - 3, 9, 12, 2, rgb(200, 200, 210));

  const int x = 166, w = 146;
  drawStatus(g, s, x, 7, w, bgColor(s, 7));
  if (!s.hasTrack) { drawNothing(g, x); return; }
  marquee(g, s.title, x, 24, w, 18, C_TEXT, &fonts::efontJA_16, now);
  marquee(g, s.artist, x, 44, w, 16, C_DIM, &fonts::efontJA_14, now);
  marquee(g, s.album, x, 62, w, 14, C_DIMMER, &fonts::efontJA_12, now);
  drawDeviceLine(g, s, x, 86, w, now);
  if (!s.nextTitle.empty()) {
    std::string n = "Danach: " + s.nextTitle;
    marquee(g, n, x, 104, w, 12, C_DIMMER, &fonts::efontJA_10, now);
  }
  drawProgress(g, s, x, 138, w, now, true);
  drawSeekBubble(g, s, cx, cy);
}

// ---- Design 4: Uhr ---------------------------------------------------------------------
inline void drawClock(LGFX_Sprite& g, State& s, uint32_t now) {
  static const char* WD[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char* MO[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli",
                             "August", "September", "Oktober", "November", "Dezember"};
  for (int yy = 0; yy < 170; yy += 2) g.fillRect(0, yy, 320, 2, bgColor(s, yy));
  bool music = s.hasTrack && !s.standby;
  int cx = music ? 100 : 160;

  char buf[32];
  if (s.hh >= 0) snprintf(buf, sizeof(buf), "%02d:%02d", s.hh, s.mm);
  else snprintf(buf, sizeof(buf), "--:--");
  g.setFont(&fonts::Font7);
  g.setTextSize(music ? 1.15f : 1.5f);
  g.setTextColor(s.standby ? C_DIM : C_TEXT);
  g.setTextDatum(textdatum_t::middle_center);
  g.drawString(buf, cx, music ? 58 : 66);
  g.setTextSize(1);
  // blinkender Doppelpunkt-Ersatz: kleiner Sekundenpunkt
  if ((now / 500) % 2) g.fillCircle(cx, music ? 96 : 116, 2, s.accent);

  if (s.hh >= 0) {
    snprintf(buf, sizeof(buf), "%s, %d. %s", WD[s.wday % 7], s.mday, MO[s.mon % 12]);
    g.setFont(&fonts::efontJA_14);
    g.setTextColor(C_DIM);
    g.drawString(buf, cx, music ? 110 : 136);
  }
  if (s.sleepMinutesLeft >= 0) {
    snprintf(buf, sizeof(buf), "Sleep-Timer: %d min", s.sleepMinutesLeft);
    g.setFont(&fonts::efontJA_10);
    g.drawString(buf, cx, music ? 128 : 156);
  }
  if (!music) return;

  drawCoverAt(g, s, 214, 10, 96, true);
  marquee(g, s.title, 214, 112, 96, 14, C_TEXT, &fonts::efontJA_12, now);
  marquee(g, s.artist, 214, 128, 96, 12, C_DIM, &fonts::efontJA_10, now);
  if (s.liked == 1) iconHeart(g, 300, 145, true, C_PINK);
  if (s.playing) iconPlay(g, 214, 146, 7, s.accent);
  else iconPause(g, 214, 146, 7, C_DIM);
  drawProgress(g, s, 10, 162, 300, now, false);
  drawSeekBubble(g, s, 262, 58);
}

// ---- Overlays -----------------------------------------------------------------------------
inline void panel(LGFX_Sprite& g, int x, int y, int w, int h) {
  g.fillRoundRect(x, y, w, h, 12, rgb(16, 16, 22));
  g.drawRoundRect(x, y, w, h, 12, rgb(50, 50, 62));
}

inline void drawMenu(LGFX_Sprite& g, const State& s) {
  panel(g, 6, 4, 308, 162);
  g.setFont(&fonts::efontJA_14);
  g.setTextColor(s.accent);
  g.setTextDatum(textdatum_t::top_left);
  g.drawString("Menü", 18, 10);
  g.setFont(&fonts::Font0);
  g.setTextColor(C_DIMMER);
  g.setTextDatum(textdatum_t::top_right);
  char buf[16];
  snprintf(buf, sizeof(buf), "%d/%d", s.menuIndex + 1, (int)s.menuRows.size());
  g.drawString(buf, 302, 13);

  const int rowH = 20, rows = 6, top = 30;
  int first = s.menuIndex - rows / 2;
  if (first > (int)s.menuRows.size() - rows) first = s.menuRows.size() - rows;
  if (first < 0) first = 0;
  for (int r = 0; r < rows && first + r < (int)s.menuRows.size(); r++) {
    int i = first + r;
    int y = top + r * rowH;
    bool sel = i == s.menuIndex;
    if (sel) g.fillRoundRect(12, y, 296, rowH - 2, 7, blend(C_BG, s.accent, 0.35f));
    g.setFont(&fonts::efontJA_12);
    g.setTextColor(sel ? C_TEXT : C_DIM);
    g.setTextDatum(textdatum_t::middle_left);
    g.drawString(s.menuRows[i].first.c_str(), 22, y + rowH / 2 - 1);
    g.setTextColor(sel ? C_TEXT : C_DIMMER);
    g.setTextDatum(textdatum_t::middle_right);
    g.drawString(s.menuRows[i].second.c_str(), 298, y + rowH / 2 - 1);
  }
  // Scrollbalken
  if ((int)s.menuRows.size() > rows) {
    int h = 6 * rowH * rows / s.menuRows.size();
    int y = top + (6 * rowH - h) * first / (s.menuRows.size() - rows);
    g.fillRoundRect(309, y, 2, h, 1, C_DIMMER);
  }
  g.setFont(&fonts::efontJA_10);
  g.setTextColor(C_DIMMER);
  g.setTextDatum(textdatum_t::bottom_center);
  g.drawString("links: weiter · rechts: OK · links halten: zurück", 160, 163);
}

inline void drawList(LGFX_Sprite& g, const State& s, uint32_t now) {
  panel(g, 6, 4, 308, 162);
  g.setFont(&fonts::efontJA_14);
  g.setTextColor(s.accent);
  g.setTextDatum(textdatum_t::top_left);
  g.drawString(s.listTitle.c_str(), 18, 10);
  if (s.listLoading) {
    float a = fmodf(now / 3.0f, 360);
    g.fillArc(160, 88, 14, 17, a, a + 100, s.accent);
    return;
  }
  if (s.listItems.empty()) {
    g.setFont(&fonts::efontJA_12);
    g.setTextColor(C_DIM);
    g.setTextDatum(textdatum_t::middle_center);
    g.drawString("Nichts gefunden", 160, 88);
  }
  const int rowH = 20, rows = 6, top = 30;
  int first = s.listIndex - rows / 2;
  if (first > (int)s.listItems.size() - rows) first = s.listItems.size() - rows;
  if (first < 0) first = 0;
  for (int r = 0; r < rows && first + r < (int)s.listItems.size(); r++) {
    int i = first + r;
    int y = top + r * rowH;
    bool sel = i == s.listIndex;
    if (sel) g.fillRoundRect(12, y, 296, rowH - 2, 7, blend(C_BG, s.accent, 0.35f));
    if (i == s.listActive) g.fillCircle(20, y + rowH / 2 - 1, 3, C_GREEN);
    if (sel) marquee(g, s.listItems[i], 28, y + 3, 272, 14, C_TEXT, &fonts::efontJA_12, now);
    else {
      g.setClipRect(28, y, 272, rowH);
      g.setFont(&fonts::efontJA_12);
      g.setTextColor(C_DIM);
      g.setTextDatum(textdatum_t::top_left);
      g.drawString(s.listItems[i].c_str(), 28, y + 3);
      g.clearClipRect();
    }
  }
  g.setFont(&fonts::efontJA_10);
  g.setTextColor(C_DIMMER);
  g.setTextDatum(textdatum_t::bottom_center);
  g.drawString(s.listHint.c_str(), 160, 163);
}

inline void drawVolume(LGFX_Sprite& g, const State& s) {
  panel(g, 60, 50, 200, 70);
  g.setFont(&fonts::efontJA_14);
  g.setTextColor(C_TEXT);
  g.setTextDatum(textdatum_t::top_left);
  iconSpeaker(g, 74, 62, C_TEXT);
  g.drawString("Lautstärke", 90, 58);
  char buf[8];
  snprintf(buf, sizeof(buf), "%d%%", s.volume < 0 ? 0 : s.volume);
  g.setTextDatum(textdatum_t::top_right);
  g.drawString(buf, 246, 58);
  int w = 172 * (s.volume < 0 ? 0 : s.volume) / 100;
  g.fillRoundRect(74, 84, 172, 10, 5, C_PANEL);
  g.fillRoundRect(74, 84, w + 1, 10, 5, s.accent);
  g.setFont(&fonts::efontJA_10);
  g.setTextColor(C_DIMMER);
  g.setTextDatum(textdatum_t::top_center);
  g.drawString(s.supportsVolume ? "links: leiser · rechts: lauter" : "Gerät erlaubt keine Lautstärke", 160, 100);
}

inline void drawToast(LGFX_Sprite& g, const State& s, uint32_t now) {
  if (s.toast.empty() || (int32_t)(s.toastUntil - now) <= 0) return;
  g.setFont(&fonts::efontJA_12);
  int tw = g.textWidth(s.toast.c_str()) + 20;
  int cx = 160;
  g.fillRoundRect(cx - tw / 2, 132, tw, 22, 11, C_TEXT);
  g.setTextColor(C_BG);
  g.setTextDatum(textdatum_t::middle_center);
  g.drawString(s.toast.c_str(), cx, 143);
}

// ---- Einrichtung / Meldungen ---------------------------------------------------------------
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
    size_t start = 0;
    while (start <= l->size()) {
      size_t end = l->find('\n', start);
      g.drawString(l->substr(start, end == std::string::npos ? std::string::npos : end - start).c_str(), x, y);
      y += 15;
      if (end == std::string::npos) break;
      start = end + 1;
    }
    y += 6;
    g.setTextColor(C_DIM);
  }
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
    case Screen::Player:
      updateEq(s, now);
      if (s.standby) { drawClock(g, s, now); break; }
      switch (s.design) {
        case D_AMBIENT: drawAmbient(g, s, now); break;
        case D_VINYL: drawVinyl(g, s, now); break;
        case D_CLOCK: drawClock(g, s, now); break;
        default: drawClassic(g, s, now); break;
      }
      switch (s.overlay) {
        case Overlay::Menu: drawMenu(g, s); break;
        case Overlay::List:
        case Overlay::Info: drawList(g, s, now); break;
        case Overlay::Volume: drawVolume(g, s); break;
        default: break;
      }
      break;
    case Screen::SetupAP:
    case Screen::SetupAuth: drawSetup(g, s, now); break;
    default: drawMessage(g, s, now); break;
  }
  drawToast(g, s, now);
}

}  // namespace ui
