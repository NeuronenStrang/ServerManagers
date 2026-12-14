// Oberflaeche und Animationen des Rizz Bots.
// Plattformunabhaengig (nur LovyanGFX), damit es auch am PC gerendert werden kann.
#pragma once

#include <cmath>
#include <string>
#include <vector>
#include "lines.h"

namespace rizz {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t C_BG     = rgb(14, 8, 26);
constexpr uint16_t C_PANEL  = rgb(38, 22, 60);
constexpr uint16_t C_BOT    = rgb(150, 92, 255);
constexpr uint16_t C_BOT_DK = rgb(92, 52, 176);
constexpr uint16_t C_SCREEN = rgb(22, 12, 40);
constexpr uint16_t C_EYE    = rgb(90, 240, 255);
constexpr uint16_t C_PINK   = rgb(255, 78, 170);
constexpr uint16_t C_TEXT   = rgb(245, 240, 255);
constexpr uint16_t C_DIM    = rgb(150, 128, 186);
constexpr uint16_t C_BUBBLE = rgb(252, 248, 255);
constexpr uint16_t C_INK    = rgb(36, 22, 54);
constexpr uint16_t C_RED    = rgb(255, 70, 80);
constexpr uint16_t C_ORANGE = rgb(255, 140, 40);
constexpr uint16_t C_YELLOW = rgb(255, 210, 40);
constexpr uint16_t C_GREEN  = rgb(60, 230, 120);

inline uint16_t blend(uint16_t a, uint16_t b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return uint16_t(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) |
                  (int)(ab + (bb - ab) * t));
}

// Farbe entlang der Skala: rot -> gelb -> gruen -> pink
inline uint16_t meterColor(float t) {
  if (t < 0.33f) return blend(C_RED, C_YELLOW, t / 0.33f);
  if (t < 0.66f) return blend(C_YELLOW, C_GREEN, (t - 0.33f) / 0.33f);
  return blend(C_GREEN, C_PINK, (t - 0.66f) / 0.34f);
}

enum Phase { IDLE, THINKING, TALKING, RATING, DONE };

constexpr uint32_t THINK_MS = 900;
constexpr uint32_t CHARS_PER_SEC = 32;
constexpr uint32_t RATING_MS = 1400;

struct State {
  int category = 0;
  int lastLine = -1;
  const char* line = nullptr;
  std::vector<std::string> wrapped;
  const lgfx::IFont* font = nullptr;
  int lineHeight = 18;
  int totalChars = 0;
  Phase phase = IDLE;
  uint32_t phaseStart = 0;
  int meter = 0;          // Ziel-Rizz 0..100
  uint32_t said = 0;      // Anzahl Sprueche
  int best = 0;
};

// ---- UTF-8 Helfer -------------------------------------------------------------
inline int utf8Len(const std::string& s) {
  int n = 0;
  for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
  return n;
}
inline size_t utf8Cut(const std::string& s, int chars) {
  size_t i = 0;
  while (i < s.size() && chars > 0) {
    i++;
    while (i < s.size() && ((unsigned char)s[i] & 0xC0) == 0x80) i++;
    chars--;
  }
  return i;
}

inline void wrapText(LGFX_Sprite& g, const char* text, int maxW, std::vector<std::string>& out) {
  out.clear();
  std::string cur, word;
  auto flushWord = [&]() {
    if (word.empty()) return;
    std::string test = cur.empty() ? word : cur + " " + word;
    if (!cur.empty() && g.textWidth(test.c_str()) > maxW) {
      out.push_back(cur);
      cur = word;
    } else {
      cur = test;
    }
    word.clear();
  };
  for (const char* p = text; *p; p++) {
    if (*p == ' ') flushWord();
    else word += *p;
  }
  flushWord();
  if (!cur.empty()) out.push_back(cur);
}

// ---- Logik --------------------------------------------------------------------
inline void newLine(State& s, uint32_t now, uint32_t rnd) {
  const RizzCategory& c = CATEGORIES[s.category];
  int idx = rnd % c.count;
  if (c.count > 1 && idx == s.lastLine) idx = (idx + 1) % c.count;
  s.lastLine = idx;
  s.line = c.lines[idx];
  s.wrapped.clear();
  s.meter = 8 + (rnd >> 12) % 93;   // 8..100
  s.phase = THINKING;
  s.phaseStart = now;
  s.said++;
}

inline void nextCategory(State& s) {
  s.category = (s.category + 1) % NUM_CATEGORIES;
}

inline void update(State& s, uint32_t now) {
  uint32_t t = now - s.phaseStart;
  switch (s.phase) {
    case THINKING:
      if (t > THINK_MS) { s.phase = TALKING; s.phaseStart = now; }
      break;
    case TALKING:
      if (s.totalChars > 0 && t > (uint32_t)s.totalChars * 1000 / CHARS_PER_SEC + 350) {
        s.phase = RATING; s.phaseStart = now;
      }
      break;
    case RATING:
      if (t > RATING_MS) {
        s.phase = DONE; s.phaseStart = now;
        if (s.meter > s.best) s.best = s.meter;
      }
      break;
    default: break;
  }
}

inline const char* ratingLabel(int v, uint16_t& col) {
  if (v < 25) { col = C_RED;    return "L Rizz"; }
  if (v < 50) { col = C_ORANGE; return "Mid"; }
  if (v < 75) { col = C_YELLOW; return "Solide Rizz"; }
  if (v < 92) { col = C_GREEN;  return "W Rizz"; }
  col = C_PINK;
  return "UNSPOKEN RIZZ";
}

// ---- Zeichen-Bausteine --------------------------------------------------------
inline void heart(LGFX_Sprite& g, int x, int y, int r, uint16_t c) {
  g.fillCircle(x - r / 2, y, (r + 1) / 2, c);
  g.fillCircle(x + r / 2, y, (r + 1) / 2, c);
  g.fillTriangle(x - r - 1, y + 1, x + r + 1, y + 1, x, y + r + r / 2 + 1, c);
}

inline void sparkles(LGFX_Sprite& g, uint32_t now) {
  static const int16_t P[][2] = {{8, 40}, {96, 30}, {20, 150}, {90, 140}, {60, 24},
                                 {150, 164}, {300, 128}, {240, 164}, {4, 100}, {98, 104}};
  for (int i = 0; i < 10; i++) {
    float b = (sinf(now / 500.0f + i * 1.7f) + 1) * 0.5f;
    uint16_t c = blend(C_BG, C_DIM, b * 0.8f);
    int x = P[i][0], y = P[i][1];
    g.drawPixel(x, y, c);
    if (b > 0.7f) {
      g.drawPixel(x - 1, y, c); g.drawPixel(x + 1, y, c);
      g.drawPixel(x, y - 1, c); g.drawPixel(x, y + 1, c);
    }
  }
}

inline void drawBattery(LGFX_Sprite& g, int x, int y, int pct) {
  g.drawRoundRect(x, y, 18, 10, 2, C_DIM);
  g.fillRect(x + 18, y + 3, 2, 4, C_DIM);
  if (pct < 0) {   // USB
    g.fillTriangle(x + 10, y + 1, x + 5, y + 6, x + 9, y + 6, C_YELLOW);
    g.fillTriangle(x + 8, y + 4, x + 13, y + 4, x + 8, y + 9, C_YELLOW);
    return;
  }
  g.fillRect(x + 2, y + 2, 14 * pct / 100, 6, meterColor(pct / 100.0f));
}

inline void drawHeader(LGFX_Sprite& g, const State& s, int batteryPct) {
  g.setTextDatum(textdatum_t::middle_left);
  g.setFont(&fonts::FreeSansBold9pt7b);
  g.setTextColor(C_PINK);
  g.drawString("RIZZ", 8, 11);
  int w = g.textWidth("RIZZ ");
  g.setTextColor(C_TEXT);
  g.drawString("BOT", 8 + w, 11);

  // Kategorie-Chip
  g.setFont(&fonts::Font2);
  const char* name = CATEGORIES[s.category].name;
  int cw = g.textWidth(name) + 18;
  int cx = 290 - cw;
  g.fillRoundRect(cx, 3, cw, 17, 8, C_PANEL);
  g.setTextColor(C_TEXT);
  g.setTextDatum(textdatum_t::middle_center);
  g.drawString(name, cx + cw / 2, 12);

  drawBattery(g, 296, 6, batteryPct);
}

inline void drawBot(LGFX_Sprite& g, const State& s, uint32_t now) {
  const int cx = 52;
  const int cy = 86 + (int)roundf(sinf(now / 450.0f) * 2.0f);   // leichtes Schweben
  uint32_t t = now - s.phaseStart;
  bool done = s.phase == DONE;
  bool talking = s.phase == TALKING;

  // Antenne
  g.drawLine(cx, cy - 34, cx, cy - 46, C_BOT_DK);
  float glow = talking ? ((now / 120) % 2 ? 1.0f : 0.3f) : (sinf(now / 300.0f) + 1) * 0.5f;
  g.fillSmoothCircle(cx, cy - 49, 7, blend(C_BG, C_PINK, 0.25f + 0.3f * glow));
  g.fillSmoothCircle(cx, cy - 49, 4, blend(C_BOT, C_PINK, glow));

  // Ohren, Kopf, Gesicht
  g.fillRoundRect(cx - 46, cy - 12, 8, 22, 3, C_BOT_DK);
  g.fillRoundRect(cx + 38, cy - 12, 8, 22, 3, C_BOT_DK);
  g.fillRoundRect(cx - 40, cy - 34, 80, 64, 16, C_BOT);
  g.fillRoundRect(cx - 32, cy - 26, 64, 46, 12, C_SCREEN);

  // Koerper mit pochendem Herz
  g.fillRoundRect(cx - 8, cy + 30, 16, 6, 2, C_BOT_DK);
  g.fillRoundRect(cx - 24, cy + 35, 48, 24, 9, C_BOT_DK);
  float beat = fabsf(sinf(now / (done && s.meter >= 75 ? 120.0f : 260.0f)));
  heart(g, cx, cy + 44, 4 + (int)(beat * 2), C_PINK);

  // Augen
  const int ex = 14, ey = cy - 8;
  if (done && s.meter >= 75) {
    heart(g, cx - ex, ey - 2, 6, C_PINK);
    heart(g, cx + ex, ey - 2, 6, C_PINK);
  } else if (done && s.meter < 25) {
    for (int side = -1; side <= 1; side += 2) {   // X X
      int x = cx + side * ex;
      g.drawLine(x - 5, ey - 5, x + 5, ey + 5, C_RED);
      g.drawLine(x - 5, ey + 5, x + 5, ey - 5, C_RED);
      g.drawLine(x - 4, ey - 5, x + 6, ey + 5, C_RED);
      g.drawLine(x - 4, ey + 5, x + 6, ey - 5, C_RED);
    }
  } else if (done || s.phase == RATING) {
    for (int side = -1; side <= 1; side += 2)     // ^ ^
      g.fillArc(cx + side * ex, ey + 3, 5, 8, 200, 340, C_EYE);
  } else {
    int dx = 0, dy = 0, h = 12;
    if (s.phase == THINKING) {
      dx = (int)roundf(sinf(t / 140.0f) * 4);
      dy = -3;
    }
    if (s.phase == IDLE && (now % 3200) < 130) h = 2;   // blinzeln
    for (int side = -1; side <= 1; side += 2)
      g.fillRoundRect(cx + side * ex - 4 + dx, ey - h / 2 + dy, 8, h, 3, C_EYE);
  }

  // Wangen
  if (done && s.meter >= 50) {
    g.fillEllipse(cx - 24, cy + 6, 5, 3, blend(C_SCREEN, C_PINK, 0.6f));
    g.fillEllipse(cx + 24, cy + 6, 5, 3, blend(C_SCREEN, C_PINK, 0.6f));
  }

  // Mund
  const int my = cy + 9;
  if (talking) {
    int open = 2 + (int)(fabsf(sinf(now / 70.0f)) * 7);
    g.fillRoundRect(cx - 7, my - open / 2 + 2, 14, open, 3, C_EYE);
  } else if (s.phase == THINKING) {
    g.fillRect(cx - 6, my + 2, 12, 2, C_EYE);
  } else if (done && s.meter < 25) {
    g.fillArc(cx, my + 12, 7, 9, 215, 325, C_EYE);   // traurig
  } else {
    g.fillArc(cx, my - 2, 7, 9, 25, 155, C_EYE);     // laecheln
  }

  // Herzen steigen auf bei viel Rizz
  if (done && s.meter >= 75) {
    g.setClipRect(0, 24, 108, 146);
    for (int i = 0; i < 4; i++) {
      float p = fmodf(t / 1600.0f + i * 0.25f, 1.0f);
      int hx = cx - 30 + i * 20 + (int)(sinf((t / 300.0f) + i) * 5);
      int hy = cy - 30 - (int)(p * 60);
      heart(g, hx, hy, 3 + (i % 2), blend(C_PINK, C_BG, p));
    }
    g.clearClipRect();
  }

  // Statistik
  g.setFont(&fonts::Font0);
  g.setTextColor(C_DIM);
  g.setTextDatum(textdatum_t::top_center);
  char buf[32];
  snprintf(buf, sizeof(buf), "Rekord %d%%", s.best);
  g.drawString(buf, cx, 160);
}

inline void drawBubble(LGFX_Sprite& g, State& s, uint32_t now) {
  const int bx = 112, by = 27, bw = 202, bh = 98;
  g.fillRoundRect(bx, by, bw, bh, 14, C_BUBBLE);
  g.fillTriangle(bx + 2, by + 42, bx + 2, by + 60, bx - 10, by + 56, C_BUBBLE);

  const int padX = 10, padY = 8;
  const int innerW = bw - 2 * padX, innerH = bh - 2 * padY;

  if (s.phase == IDLE || !s.line) {
    g.setFont(&fonts::efontJA_16);
    g.setTextColor(blend(C_INK, C_BUBBLE, 0.35f));
    g.setTextDatum(textdatum_t::middle_center);
    g.drawString("Rechter Knopf:", bx + bw / 2, by + bh / 2 - 10);
    g.drawString("Rizz aktivieren!", bx + bw / 2, by + bh / 2 + 10);
    return;
  }

  if (s.phase == THINKING) {
    for (int i = 0; i < 3; i++) {
      float b = sinf((now - s.phaseStart) / 130.0f - i * 0.9f);
      int y = by + bh / 2 - (b > 0 ? (int)(b * 8) : 0);
      g.fillSmoothCircle(bx + bw / 2 - 18 + i * 18, y, 5, blend(C_DIM, C_BOT, b));
    }
    return;
  }

  // Schriftgroesse waehlen, damit der Spruch in die Blase passt
  if (s.wrapped.empty()) {
    static const lgfx::IFont* FONTS[] = {&fonts::efontJA_16, &fonts::efontJA_14, &fonts::efontJA_12};
    static const int LH[] = {19, 16, 14};
    for (int i = 0; i < 3; i++) {
      g.setFont(FONTS[i]);
      wrapText(g, s.line, innerW, s.wrapped);
      s.font = FONTS[i];
      s.lineHeight = LH[i];
      if ((int)s.wrapped.size() * LH[i] <= innerH) break;
    }
    s.totalChars = 0;
    for (auto& l : s.wrapped) s.totalChars += utf8Len(l);
  }

  int visible = s.totalChars;
  if (s.phase == TALKING) visible = (int)((now - s.phaseStart) * CHARS_PER_SEC / 1000);

  g.setFont(s.font);
  g.setTextColor(C_INK);
  g.setTextDatum(textdatum_t::top_left);
  int textH = s.wrapped.size() * s.lineHeight;
  int y = by + padY + (innerH - textH) / 2;
  int cursorX = -1, cursorY = 0;
  for (auto& line : s.wrapped) {
    int n = utf8Len(line);
    if (visible <= 0) break;
    std::string part = visible >= n ? line : line.substr(0, utf8Cut(line, visible));
    g.drawString(part.c_str(), bx + padX, y);
    cursorX = bx + padX + g.textWidth(part.c_str()) + 1;
    cursorY = y;
    visible -= n;
    y += s.lineHeight;
  }
  if (s.phase == TALKING && cursorX >= 0 && (now / 250) % 2)
    g.fillRect(cursorX, cursorY + 2, 2, s.lineHeight - 5, C_BOT);
}

inline void drawMeter(LGFX_Sprite& g, const State& s, uint32_t now) {
  const int x = 112, y = 132, w = 202;
  float v = 0;
  if (s.phase == RATING) {
    float t = (now - s.phaseStart) / (float)RATING_MS;
    float ease = 1 - powf(1 - t, 3);
    v = s.meter * ease + sinf(now / 45.0f) * 14 * (1 - t);   // Slot-Machine-Zittern
  } else if (s.phase == DONE) {
    v = s.meter;
  }
  if (v < 0) v = 0;
  if (v > 100) v = 100;

  if (s.phase == RATING || s.phase == DONE) {
    uint16_t col;
    const char* label = ratingLabel((int)v, col);
    if (s.phase == DONE && s.meter >= 92 && (now / 200) % 2) col = C_TEXT;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d%%", (int)v);
    g.setFont(&fonts::Font2);
    g.setTextColor(C_TEXT);
    g.setTextDatum(textdatum_t::top_left);
    g.drawString(buf, x, y - 4);
    g.setTextColor(col);
    g.setTextDatum(textdatum_t::top_right);
    g.drawString(label, x + w, y - 4);
  } else {
    g.setFont(&fonts::Font0);
    g.setTextColor(C_DIM);
    g.setTextDatum(textdatum_t::top_left);
    g.drawString("RIZZ-O-METER", x, y);
  }

  const int barY = y + 14, barH = 14;
  g.fillRoundRect(x, barY, w, barH, 7, C_PANEL);
  int fw = (int)((w - 4) * v / 100.0f);
  for (int i = 0; i < fw; i++) {
    uint16_t c = meterColor(i / (float)(w - 4));
    g.drawFastVLine(x + 2 + i, barY + 2, barH - 4, c);
    g.drawPixel(x + 2 + i, barY + 3, blend(c, C_TEXT, 0.45f));   // Glanzkante
  }
  // Skalenstriche
  for (int i = 1; i < 4; i++) g.drawFastVLine(x + w * i / 4, barY + barH + 1, 2, C_DIM);
}

inline void draw(LGFX_Sprite& g, State& s, uint32_t now, int batteryPct) {
  g.fillScreen(C_BG);
  sparkles(g, now);
  drawHeader(g, s, batteryPct);
  drawBot(g, s, now);
  drawBubble(g, s, now);
  drawMeter(g, s, now);
}

}  // namespace rizz
