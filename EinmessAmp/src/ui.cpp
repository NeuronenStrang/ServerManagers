#include "ui.h"
#include "fonts.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace ui {
namespace {
constexpr uint32_t BG = 0x0E1216u, PANEL = 0x1C242Bu, TEXT = 0xF1F4F6u, DIM = 0x9BA8B2u,
                   ACCENT = 0x3FC1A5u, WARN = 0xF2A33Au, LINE = 0x2E3942u;

void font(Canvas& c, const uint8_t* f, uint32_t color, uint32_t bg = BG) {
  // loadFont legt Tabellen im Heap an, deshalb nur bei Wechsel neu laden
  static const uint8_t* current = nullptr;
  static Canvas* owner = nullptr;
  if (current != f || owner != &c) { c.loadFont(f); current = f; owner = &c; }
  c.setTextColor(color, bg);
}
void text(Canvas& c, const char* s, int x, int y, lgfx::textdatum_t d) {
  c.setTextDatum(d);
  c.drawString(s, x, y);
}
void header(Canvas& c, const char* title, uint32_t color = TEXT) {
  c.fillScreen(BG);
  font(c, font_medium, color);
  text(c, title, 10, 8, lgfx::top_left);
}
void footer(Canvas& c, const char* left, const char* right) {
  if (!left && !right) return;
  c.fillRect(0, H - 24, W, 24, PANEL);
  font(c, font_small, TEXT, PANEL);
  char b[64];
  if (left) { snprintf(b, sizeof b, "BOOT: %s", left); text(c, b, 10, H - 12, lgfx::middle_left); }
  if (right) { snprintf(b, sizeof b, "KEY: %s", right); text(c, b, W - 10, H - 12, lgfx::middle_right); }
}
void lines(Canvas& c, const char* s, int x, int y, int step) {
  char b[80];
  while (*s) {
    size_t n = strcspn(s, "\n"), k = std::min(n, sizeof b - 1);
    memcpy(b, s, k); b[k] = 0;
    text(c, b, x, y, lgfx::top_left);
    y += step; s += n;
    if (*s) s++;
  }
}
void meter(Canvas& c, int y, float v) {
  float db = v > 1e-3f ? 20 * log10f(v) : -60;
  int w = (int)(std::min(std::max((db + 60) / 60, 0.0f), 1.0f) * (W - 20));
  c.fillRoundRect(10, y, W - 20, 5, 2, PANEL);
  if (w > 3) c.fillRoundRect(10, y, w, 5, 2, db > -1 ? WARN : ACCENT);
}
}  // namespace

void home(Canvas& c, const Home& h) {
  c.fillScreen(BG);
  font(c, font_small, DIM);
  text(c, "Lautstärke", 10, 10, lgfx::top_left);
  if (h.demo) {
    c.fillRoundRect(W - 76, 6, 66, 22, 4, WARN);
    font(c, font_small, BG, WARN);
    text(c, "DEMO", W - 43, 17, lgfx::middle_center);
  } else if (!h.micCal) {
    text(c, "Mikro nicht kalibriert", W - 10, 10, lgfx::top_right);
  }
  char b[48];
  snprintf(b, sizeof b, "%d", h.volumeDb);
  font(c, font_big, TEXT);
  text(c, b, 8, 32, lgfx::top_left);
  int x = 8 + c.textWidth(b) + 8;
  font(c, font_medium, DIM);
  text(c, "dB", x, 61, lgfx::top_left);

  uint32_t col = h.eqOn && h.hasProfile ? ACCENT : DIM;
  font(c, font_small, col);
  text(c, !h.hasProfile ? "Nicht eingemessen" : h.eqOn ? "Korrektur an" : "Korrektur aus", W - 10, 48, lgfx::top_right);
  if (h.hasProfile) {
    font(c, font_medium, TEXT);
    text(c, h.profile, W - 10, 68, lgfx::top_right);
  }
  meter(c, 102, h.levelL);
  meter(c, 111, h.levelR);
  c.fillRect(0, H - 44, W, 44, PANEL);
  font(c, font_small, TEXT, PANEL);
  text(c, "BOOT: leiser", 10, H - 33, lgfx::middle_left);
  text(c, "KEY: lauter", W - 10, H - 33, lgfx::middle_right);
  font(c, font_small, DIM, PANEL);
  text(c, "halten: Korrektur", 10, H - 12, lgfx::middle_left);
  text(c, "halten: Menü", W - 10, H - 12, lgfx::middle_right);
}

void menu(Canvas& c, const char* title, const char* const* items, int count, int sel) {
  header(c, title);
  constexpr int ROWS = 5, RH = 22, Y0 = 34;
  int first = std::max(0, std::min(sel - ROWS / 2, count - ROWS));
  for (int r = 0; r < ROWS && first + r < count; r++) {
    int i = first + r, y = Y0 + r * RH;
    if (i == sel) c.fillRoundRect(6, y, W - 20, RH - 1, 4, ACCENT);
    font(c, font_small, i == sel ? BG : TEXT, i == sel ? ACCENT : BG);
    text(c, items[i], 14, y + RH / 2, lgfx::middle_left);
  }
  if (count > ROWS) {
    int h = ROWS * RH, bar = h * ROWS / count;
    c.fillRoundRect(W - 8, Y0, 4, h, 2, PANEL);
    c.fillRoundRect(W - 8, Y0 + (h - bar) * first / (count - ROWS), 4, bar, 2, DIM);
  }
  footer(c, "weiter", "ok  (halten: zurück)");
}

void message(Canvas& c, const char* title, const char* s, const char* left, const char* right, bool warning) {
  header(c, title, warning ? WARN : TEXT);
  font(c, font_small, TEXT);
  lines(c, s, 10, 40, 20);
  footer(c, left, right);
}

void progress(Canvas& c, const char* title, const char* s, float f, bool demo) {
  header(c, title);
  font(c, font_small, TEXT);
  lines(c, s, 10, 40, 20);
  c.fillRoundRect(10, 112, W - 20, 12, 5, PANEL);
  int w = (int)((W - 20) * std::min(std::max(f, 0.0f), 1.0f));
  if (w > 10) c.fillRoundRect(10, 112, w, 12, 5, ACCENT);
  footer(c, "Abbruch", demo ? "Abbruch (Demo)" : "Abbruch");
}

void graph(Canvas& c, const char* title, const dsp::Curve& before, const dsp::Curve& after,
           const dsp::Curve& target, const char* left, const char* right) {
  header(c, title);
  const int X = 40, Y = 32, GW = W - X - 8, GH = 98;
  float ref = dsp::meanDb(target, 300, 3000);
  auto py = [&](float db) {
    float v = std::min(std::max(db - ref, -15.0f), 15.0f);
    return Y + (int)lroundf((15 - v) / 30 * GH);
  };
  auto px = [&](int i) { return X + i * GW / (dsp::GRID - 1); };
  font(c, font_small, DIM);
  for (int db = -10; db <= 10; db += 10) {
    int y = py(ref + db);
    c.drawFastHLine(X, y, GW, LINE);
    char b[8];
    snprintf(b, sizeof b, db > 0 ? "+%d" : "%d", db);
    text(c, b, X - 5, y, lgfx::middle_right);
  }
  const struct { float f; const char* s; } ticks[] = {{100, "100"}, {1000, "1k"}, {10000, "10k"}};
  for (auto& t : ticks) {
    int x = px(dsp::gridIndex(t.f));
    c.drawFastVLine(x, Y, GH, LINE);
    text(c, t.s, x, Y + GH + 1, lgfx::top_center);
  }
  auto plot = [&](const dsp::Curve& v, uint32_t col, bool thick) {
    for (int i = 1; i < dsp::GRID; i++) {
      c.drawLine(px(i - 1), py(v.db[i - 1]), px(i), py(v.db[i]), col);
      if (thick) c.drawLine(px(i - 1), py(v.db[i - 1]) + 1, px(i), py(v.db[i]) + 1, col);
    }
  };
  for (int i = 0; i < dsp::GRID; i += 6)
    c.drawLine(px(i), py(target.db[i]), px(std::min(i + 3, dsp::GRID - 1)), py(target.db[std::min(i + 3, dsp::GRID - 1)]), DIM);
  plot(before, WARN, false);
  plot(after, ACCENT, true);
  font(c, font_small, ACCENT);
  text(c, "nachher", W - 8, 10, lgfx::top_right);
  int w = c.textWidth("nachher");
  font(c, font_small, WARN);
  text(c, "vorher", W - 18 - w, 10, lgfx::top_right);
  footer(c, left, right);
}

void connect(Canvas& c, const char* ssid, const char* code, const char* status, bool ownWifi) {
  header(c, "App verbinden");
  int x = 10;
  if (ownWifi) {
    char q[96];
    snprintf(q, sizeof q, "WIFI:T:WPA;S:%s;P:%s;;", ssid, code);
    c.fillRect(8, 36, 106, 106, 0xFFFFFFu);
    c.qrcode(q, 13, 41, 96, 4);
    x = 126;
  }
  font(c, font_small, DIM);
  text(c, "WLAN", x, 38, lgfx::top_left);
  text(c, ownWifi ? "Code und Passwort" : "Code", x, 78, lgfx::top_left);
  font(c, font_medium, TEXT);
  text(c, ssid, x, 54, lgfx::top_left);
  font(c, font_medium, ACCENT);
  text(c, code, x, 94, lgfx::top_left);
  font(c, font_small, DIM);
  text(c, status, x, 122, lgfx::top_left);
  footer(c, nullptr, "fertig");
}
}  // namespace ui
