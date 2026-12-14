// ============================================================================
//  Game Server Status Monitor fuer LilyGO T-Display-S3
//
//  Fragt per Steam-Query (A2S) deine Dedicated Server ab (ARK, Conan Exiles,
//  Atlas, ...) und zeigt Spielerzahl, Karte, Ping, Verlauf und die Liste der
//  Spieler, die gerade online sind.
//
//  Tasten:
//    linke Taste  (BOOT/GPIO0)   kurz: naechster Server   lang: Helligkeit
//    rechte Taste (KEY/GPIO14)   kurz: Uebersicht/Spieler lang: Display aus/an
// ============================================================================

#include <Arduino.h>
#include <WiFi.h>
#include <vector>
#include "board.h"
#include "settings.h"
#include "a2s.h"

static LGFX_TDisplayS3 lcd;
static LGFX_Sprite spr(&lcd);

// ---- Farben -----------------------------------------------------------------
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
constexpr uint16_t C_BG      = rgb(6, 8, 16);
constexpr uint16_t C_PANEL   = rgb(18, 22, 36);
constexpr uint16_t C_TRACK   = rgb(38, 44, 64);
constexpr uint16_t C_TEXT    = rgb(235, 240, 250);
constexpr uint16_t C_DIM     = rgb(120, 130, 158);
constexpr uint16_t C_ACCENT  = rgb(0, 200, 255);
constexpr uint16_t C_ACC_DK  = rgb(0, 52, 80);
constexpr uint16_t C_GREEN   = rgb(40, 225, 120);
constexpr uint16_t C_YELLOW  = rgb(255, 200, 0);
constexpr uint16_t C_RED     = rgb(255, 64, 80);

static uint16_t blend(uint16_t a, uint16_t b, float t) {
  if (t <= 0) return a;
  if (t >= 1) return b;
  int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (br - ar) * t, g = ag + (bg - ag) * t, bl = ab + (bb - ab) * t;
  return uint16_t((r << 11) | (g << 5) | bl);
}

static uint16_t heat(float t) {
  return t < 0.5f ? blend(C_GREEN, C_YELLOW, t * 2) : blend(C_YELLOW, C_RED, (t - 0.5f) * 2);
}

// ---- Zustand ----------------------------------------------------------------
constexpr int NUM_SERVERS = sizeof(SERVERS) / sizeof(SERVERS[0]);
constexpr int HIST_LEN = 176;
constexpr uint8_t OFFLINE_MARK = 255;

struct ServerState {
  bool queried = false;
  bool online = false;
  A2SInfo info;
  std::vector<A2SPlayer> players;
  uint8_t hist[HIST_LEN] = {0};
  int histCount = 0, histHead = 0;
  uint8_t peak = 0;
  uint32_t lastOk = 0;
};

static ServerState state[NUM_SERVERS];
static SemaphoreHandle_t stateMutex;

static int curServer = 0;
static int view = 0;              // 0 = Uebersicht, 1 = Spielerliste
static float gaugeAnim = 0;
static bool screenOff = false;
static uint8_t brightnessIdx = 0;
static const uint8_t BRIGHTNESS[] = {255, 120, 40};

// ---- Text-Helfer ------------------------------------------------------------
// UTF-8 -> ASCII (Umlaute werden umschrieben, alles andere wird zu '?')
static String asciiOnly(const String& in) {
  String out;
  out.reserve(in.length());
  const char* s = in.c_str();
  for (size_t i = 0; s[i];) {
    uint8_t c = s[i];
    if (c < 0x80) { out += (char)c; i++; continue; }
    if (c == 0xC3 && s[i + 1]) {
      const char* rep = nullptr;
      switch ((uint8_t)s[i + 1]) {
        case 0xA4: rep = "ae"; break; case 0xB6: rep = "oe"; break;
        case 0xBC: rep = "ue"; break; case 0x84: rep = "Ae"; break;
        case 0x96: rep = "Oe"; break; case 0x9C: rep = "Ue"; break;
        case 0x9F: rep = "ss"; break;
      }
      if (rep) { out += rep; i += 2; continue; }
    }
    out += '?';
    i++;
    while (s[i] && ((uint8_t)s[i] & 0xC0) == 0x80) i++;   // skip continuation bytes
  }
  return out;
}

static String fitText(String txt, int maxW) {
  if (spr.textWidth(txt) <= maxW) return txt;
  while (txt.length() > 1 && spr.textWidth(txt + "..") > maxW) txt.remove(txt.length() - 1);
  return txt + "..";
}

// Laufschrift, wenn der Text nicht in die Breite passt
static void marquee(const String& txt, int x, int y, int w, int h, uint16_t col, const lgfx::IFont* font) {
  spr.setFont(font);
  spr.setTextColor(col);
  spr.setTextDatum(textdatum_t::top_left);
  int tw = spr.textWidth(txt);
  if (tw <= w) { spr.drawString(txt, x, y); return; }
  const int gap = 48, pause = 70;
  int period = tw + gap;
  int pos = (millis() / 25) % (period + pause);
  int off = pos < pause ? 0 : pos - pause;
  spr.setClipRect(x, y, w, h);
  spr.drawString(txt, x - off, y);
  spr.drawString(txt, x - off + period, y);
  spr.clearClipRect();
}

static String formatDuration(float secs) {
  uint32_t s = secs > 0 ? (uint32_t)secs : 0;
  char buf[16];
  if (s < 3600) snprintf(buf, sizeof(buf), "%um", (unsigned)(s / 60));
  else snprintf(buf, sizeof(buf), "%uh %02um", (unsigned)(s / 3600), (unsigned)((s / 60) % 60));
  return buf;
}

// ---- Server-Abfrage (laeuft auf Core 0) -------------------------------------
static void pollTask(void*) {
  A2SClient a2s;
  a2s.begin();
  for (;;) {
    uint32_t cycleStart = millis();
    for (int i = 0; i < NUM_SERVERS; i++) {
      if (WiFi.status() != WL_CONNECTED) break;

      IPAddress ip;
      bool resolved = ip.fromString(SERVERS[i].host) || WiFi.hostByName(SERVERS[i].host, ip);
      A2SInfo info;
      std::vector<A2SPlayer> players;
      bool ok = resolved && a2s.queryInfo(ip, SERVERS[i].queryPort, info, QUERY_TIMEOUT_MS);
      bool playersOk = ok && info.players > 0 &&
                       a2s.queryPlayers(ip, SERVERS[i].queryPort, players, QUERY_TIMEOUT_MS);

      xSemaphoreTake(stateMutex, portMAX_DELAY);
      ServerState& s = state[i];
      s.queried = true;
      s.online = ok;
      if (ok) {
        s.info = info;
        s.info.name = asciiOnly(info.name);
        s.info.map = asciiOnly(info.map);
        s.lastOk = millis();
        if (info.players > s.peak) s.peak = info.players;
        if (playersOk || info.players == 0) {
          for (auto& p : players) p.name = asciiOnly(p.name);
          s.players = std::move(players);
        }
      }
      s.hist[s.histHead] = ok ? info.players : OFFLINE_MARK;
      s.histHead = (s.histHead + 1) % HIST_LEN;
      if (s.histCount < HIST_LEN) s.histCount++;
      xSemaphoreGive(stateMutex);
    }
    uint32_t elapsed = millis() - cycleStart;
    vTaskDelay(pdMS_TO_TICKS(elapsed < POLL_INTERVAL_MS ? POLL_INTERVAL_MS - elapsed : 100));
  }
}

// ---- Zeichnen ---------------------------------------------------------------
static void arcSeg(int cx, int cy, int r0, int r1, float a0, float a1, uint16_t col) {
  if (a1 <= 360) spr.fillArc(cx, cy, r0, r1, a0, a1, col);
  else if (a0 >= 360) spr.fillArc(cx, cy, r0, r1, a0 - 360, a1 - 360, col);
  else {
    spr.fillArc(cx, cy, r0, r1, a0, 360, col);
    spr.fillArc(cx, cy, r0, r1, 0, a1 - 360, col);
  }
}

static void drawWifi(int x, int y) {
  int rssi = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : -100;
  int bars = rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : rssi > -88 ? 1 : 0;
  for (int i = 0; i < 4; i++) {
    int h = 3 + i * 3;
    spr.fillRect(x + i * 4, y + 12 - h, 3, h, i < bars ? C_TEXT : C_TRACK);
  }
}

static void drawBattery(int x, int y) {
  static float mv = 0;
  float now = analogReadMilliVolts(PIN_BAT_VOLT) * 2.0f;
  mv = mv == 0 ? now : mv * 0.95f + now * 0.05f;

  spr.drawRoundRect(x, y, 20, 12, 2, C_DIM);
  spr.fillRect(x + 20, y + 4, 2, 4, C_DIM);
  if (mv > 4500) {   // am USB, kein Akku / ladend
    spr.fillTriangle(x + 11, y + 1, x + 6, y + 7, x + 10, y + 7, C_YELLOW);
    spr.fillTriangle(x + 9, y + 5, x + 14, y + 5, x + 9, y + 11, C_YELLOW);
    return;
  }
  float pct = constrain((mv - 3300.0f) / 900.0f, 0.0f, 1.0f);
  spr.fillRect(x + 2, y + 2, (int)(16 * pct + 0.5f), 8, heat(1.0f - pct));
}

static void drawHeader(const ServerState& s, const ServerConfig& cfg) {
  spr.fillRect(0, 0, 320, 22, C_PANEL);

  uint16_t dot = !s.queried ? C_YELLOW : s.online ? C_GREEN : C_RED;
  float pulse = (sinf(millis() / 280.0f) + 1) * 0.5f;
  spr.fillSmoothCircle(11, 11, 7, blend(C_PANEL, dot, 0.15f + 0.35f * pulse));
  spr.fillSmoothCircle(11, 11, 4, dot);

  spr.setFont(&fonts::FreeSansBold9pt7b);
  spr.setTextColor(C_TEXT);
  spr.setTextDatum(textdatum_t::middle_left);
  spr.drawString(fitText(cfg.label, 200), 24, 11);

  if (view == 1) {
    spr.setFont(&fonts::Font0);
    spr.setTextColor(C_ACCENT);
    spr.setTextDatum(textdatum_t::middle_right);
    spr.drawString("SPIELER", 262, 11);
  }
  drawWifi(270, 5);
  drawBattery(292, 5);
}

static void drawGauge(int cx, int cy, int r0, int r1, float frac, bool online) {
  const float A0 = 135, SWEEP = 270;
  // Skalenstriche
  for (int i = 0; i <= 10; i++) {
    float a = (A0 + SWEEP * i / 10) * DEG_TO_RAD;
    spr.drawLine(cx + cosf(a) * (r1 + 3), cy + sinf(a) * (r1 + 3),
                 cx + cosf(a) * (r1 + 6), cy + sinf(a) * (r1 + 6), C_TRACK);
  }
  arcSeg(cx, cy, r0, r1, A0, A0 + SWEEP, C_TRACK);
  if (!online) return;

  float end = SWEEP * frac;
  for (float a = 0; a < end; a += 4) {
    float a1 = min(a + 4.5f, end);
    arcSeg(cx, cy, r0, r1, A0 + a, A0 + a1, heat(a / SWEEP));
  }
  if (frac > 0.005f) {
    float a = (A0 + end) * DEG_TO_RAD;
    float rm = (r0 + r1) * 0.5f;
    uint16_t c = heat(frac);
    spr.fillSmoothCircle(cx + cosf(a) * rm, cy + sinf(a) * rm, 7, blend(C_BG, c, 0.45f));
    spr.fillSmoothCircle(cx + cosf(a) * rm, cy + sinf(a) * rm, 4, C_TEXT);
  }
}

static void drawGraph(const ServerState& s, int x, int y, int w, int h) {
  spr.fillRoundRect(x, y, w, h, 6, C_PANEL);
  spr.setFont(&fonts::Font0);
  spr.setTextColor(C_DIM);
  spr.setTextDatum(textdatum_t::top_left);
  uint32_t minutes = (uint32_t)HIST_LEN * POLL_INTERVAL_MS / 60000;
  spr.drawString(String("VERLAUF ") + minutes + " MIN", x + 6, y + 4);

  if (s.histCount < 2) {
    spr.setTextDatum(textdatum_t::middle_center);
    spr.drawString("sammle Daten...", x + w / 2, y + h / 2 + 5);
    return;
  }

  int scale = 4;
  for (int i = 0; i < s.histCount; i++)
    if (s.hist[i] != OFFLINE_MARK && s.hist[i] > scale) scale = s.hist[i];
  spr.setTextDatum(textdatum_t::top_right);
  spr.drawString(String("max ") + scale, x + w - 6, y + 4);

  int gx = x + 4, gw = w - 8, gy = y + 15, gh = h - 19;
  for (int xx = gx; xx < gx + gw; xx += 4) spr.drawPixel(xx, gy + gh / 2, C_TRACK);

  float step = (float)(gw - 1) / (HIST_LEN - 1);
  int px0 = -1, py0 = -1;
  for (int i = 0; i < s.histCount; i++) {
    int idx = (s.histHead - s.histCount + i + HIST_LEN) % HIST_LEN;
    uint8_t v = s.hist[idx];
    int px = gx + gw - 1 - (int)((s.histCount - 1 - i) * step);
    if (v == OFFLINE_MARK) {
      spr.drawFastVLine(px, gy + gh - 3, 3, C_RED);
      px0 = -1;
      continue;
    }
    int py = gy + gh - 1 - (v * (gh - 1)) / scale;
    spr.drawFastVLine(px, py, gy + gh - py, C_ACC_DK);
    if (px0 >= 0) spr.drawLine(px0, py0, px, py, C_ACCENT);
    px0 = px; py0 = py;
  }
  if (px0 >= 0) {
    spr.fillSmoothCircle(px0, py0, 3, C_TEXT);
  }
}

static void drawServerDots(int cx, int y) {
  if (NUM_SERVERS < 2) return;
  for (int i = 0; i < NUM_SERVERS; i++) {
    int x = cx + (int)((i - (NUM_SERVERS - 1) / 2.0f) * 11);
    uint16_t c = !state[i].queried ? C_TRACK : state[i].online ? C_GREEN : C_RED;
    if (i == curServer) {
      spr.fillSmoothCircle(x, y, 4, C_TEXT);
      spr.fillSmoothCircle(x, y, 2, c);
    } else {
      spr.fillSmoothCircle(x, y, 2, blend(C_BG, c, 0.6f));
    }
  }
}

static void drawLabelValue(int x, int y, const char* label, const String& value, uint16_t col, int maxW) {
  spr.setFont(&fonts::Font0);
  spr.setTextColor(C_DIM);
  spr.setTextDatum(textdatum_t::top_left);
  spr.drawString(label, x, y);
  spr.setFont(&fonts::Font2);
  spr.setTextColor(col);
  spr.drawString(fitText(value, maxW), x, y + 10);
}

static void drawDashboard(const ServerState& s) {
  // --- Gauge links
  const int cx = 64, cy = 102;
  float target = (s.online && s.info.maxPlayers) ? (float)s.info.players / s.info.maxPlayers : 0;
  gaugeAnim += (target - gaugeAnim) * 0.12f;
  drawGauge(cx, cy, 44, 53, gaugeAnim, s.online);

  spr.setTextDatum(textdatum_t::middle_center);
  if (!s.queried) {
    float a = millis() / 3.0f;
    arcSeg(cx, cy, 20, 24, fmodf(a, 360), fmodf(a, 360) + 90, C_ACCENT);
  } else if (s.online) {
    String num(s.info.players);
    spr.setFont(num.length() <= 2 ? &fonts::Font7 : &fonts::Font4);
    spr.setTextColor(C_TEXT);
    spr.drawString(num, cx, cy - 6);
    spr.setFont(&fonts::Font2);
    spr.setTextColor(C_DIM);
    spr.drawString(String("von ") + s.info.maxPlayers, cx, cy + 28);
  } else {
    spr.setFont(&fonts::Font4);
    spr.setTextColor(C_RED);
    spr.drawString("OFFLINE", cx, cy - 2);
  }
  spr.setFont(&fonts::Font0);
  spr.setTextColor(C_DIM);
  spr.drawString("SPIELER", cx, cy + 50);

  // --- Infos rechts
  const int x0 = 136;
  spr.setFont(&fonts::Font0);
  spr.setTextColor(C_DIM);
  spr.setTextDatum(textdatum_t::top_left);
  spr.drawString(s.online ? "KARTE" : "STATUS", x0, 28);

  if (s.online || s.lastOk) {
    if (s.online) {
      marquee(s.info.map, x0, 38, 178, 20, C_TEXT, &fonts::FreeSansBold9pt7b);
    } else {
      uint32_t mins = (millis() - s.lastOk) / 60000;
      marquee(String("zuletzt online vor ") + mins + " min", x0, 40, 178, 16, C_RED, &fonts::Font2);
    }
  } else if (s.queried) {
    marquee("keine Antwort", x0, 40, 178, 16, C_RED, &fonts::Font2);
  } else {
    marquee("frage ab...", x0, 40, 178, 16, C_DIM, &fonts::Font2);
  }

  uint16_t pingCol = !s.online ? C_DIM : s.info.pingMs < 40 ? C_GREEN : s.info.pingMs < 120 ? C_YELLOW : C_RED;
  drawLabelValue(x0, 62, "PING", s.online ? String(s.info.pingMs) + " ms" : String("--"), pingCol, 56);
  drawLabelValue(x0 + 60, 62, "PEAK", String(s.peak), C_TEXT, 50);
  drawLabelValue(x0 + 112, 62, "VERSION", s.info.version.length() ? s.info.version : String("--"), C_TEXT, 66);

  drawGraph(s, x0, 92, 178, 66);
  drawServerDots(x0 + 89, 165);
}

static void drawPlayers(const ServerState& s) {
  spr.setTextDatum(textdatum_t::top_left);
  spr.setFont(&fonts::Font0);
  spr.setTextColor(C_DIM);

  if (!s.online) {
    spr.setFont(&fonts::Font4);
    spr.setTextColor(C_RED);
    spr.setTextDatum(textdatum_t::middle_center);
    spr.drawString("Server offline", 160, 95);
    drawServerDots(160, 165);
    return;
  }

  int n = s.players.size();
  spr.drawString(String(s.info.players) + " / " + s.info.maxPlayers + " ONLINE", 8, 28);

  if (n == 0) {
    spr.setFont(&fonts::Font4);
    spr.setTextColor(C_DIM);
    spr.setTextDatum(textdatum_t::middle_center);
    spr.drawString(s.info.players ? "Namen unbekannt" : "Niemand online", 160, 95);
    drawServerDots(160, 165);
    return;
  }

  const int rowH = 17, top = 42, perCol = 7, perPage = perCol * 2, colW = 156;
  int pages = (n + perPage - 1) / perPage;
  int page = pages > 1 ? (millis() / 5000) % pages : 0;
  if (pages > 1) {
    spr.setTextDatum(textdatum_t::top_right);
    spr.drawString(String("Seite ") + (page + 1) + "/" + pages, 312, 28);
  }

  float longest = 1;
  for (auto& p : s.players) longest = max(longest, p.seconds);

  for (int k = 0; k < perPage; k++) {
    int i = page * perPage + k;
    if (i >= n) break;
    const A2SPlayer& p = s.players[i];
    int x = 6 + (k / perCol) * (colW + 2);
    int y = top + (k % perCol) * rowH;

    spr.fillRoundRect(x, y, colW, rowH - 2, 4, C_PANEL);
    // Balken = Spielzeit relativ zum laengsten Spieler
    int bw = (int)((colW - 4) * (p.seconds / longest));
    spr.fillRoundRect(x + 2, y + rowH - 5, max(bw, 2), 2, 1, blend(C_ACC_DK, C_ACCENT, p.seconds / longest));

    spr.setFont(&fonts::Font2);
    spr.setTextColor(C_TEXT);
    spr.setTextDatum(textdatum_t::middle_left);
    spr.drawString(fitText(p.name, colW - 52), x + 5, y + 6);
    spr.setTextColor(C_DIM);
    spr.setTextDatum(textdatum_t::middle_right);
    spr.drawString(formatDuration(p.seconds), x + colW - 5, y + 6);
  }
  drawServerDots(160, 165);
}

static void drawFrame() {
  spr.fillScreen(C_BG);
  xSemaphoreTake(stateMutex, portMAX_DELAY);
  const ServerState& s = state[curServer];
  drawHeader(s, SERVERS[curServer]);
  if (view == 0) drawDashboard(s);
  else drawPlayers(s);
  xSemaphoreGive(stateMutex);

  if (WiFi.status() != WL_CONNECTED) {
    spr.fillRoundRect(60, 70, 200, 30, 8, C_RED);
    spr.setFont(&fonts::Font2);
    spr.setTextColor(C_TEXT);
    spr.setTextDatum(textdatum_t::middle_center);
    spr.drawString("WLAN getrennt...", 160, 85);
  }
  spr.pushSprite(0, 0);
}

// ---- Boot-Animation -----------------------------------------------------------
static void drawSplash(const char* line, float t) {
  spr.fillScreen(C_BG);
  int cx = 160, cy = 70;
  for (int i = 0; i < 3; i++) {
    float a = t * (120 + i * 60) + i * 120;
    arcSeg(cx, cy, 30 - i * 9, 34 - i * 9, fmodf(a, 360), fmodf(a, 360) + 100 + i * 40,
           blend(C_ACCENT, C_GREEN, i / 2.0f));
  }
  spr.setTextDatum(textdatum_t::middle_center);
  spr.setFont(&fonts::FreeSansBold12pt7b);
  spr.setTextColor(C_TEXT);
  spr.drawString("SERVER STATUS", cx, 126);
  spr.setFont(&fonts::Font2);
  spr.setTextColor(C_DIM);
  spr.drawString(line, cx, 152);
  spr.pushSprite(0, 0);
}

// ---- Tasten -------------------------------------------------------------------
struct Button {
  uint8_t pin;
  bool last = false;
  bool longFired = false;
  uint32_t downAt = 0;
};
static Button btnLeft{PIN_BUTTON_1}, btnRight{PIN_BUTTON_2};

// 0 = nichts, 1 = kurz, 2 = lang
static int readButton(Button& b) {
  bool down = digitalRead(b.pin) == LOW;
  uint32_t now = millis();
  int ev = 0;
  if (down && !b.last) { b.downAt = now; b.longFired = false; }
  if (down && !b.longFired && now - b.downAt > 700) { b.longFired = true; ev = 2; }
  if (!down && b.last && !b.longFired && now - b.downAt > 30) ev = 1;
  b.last = down;
  return ev;
}

static void nextServer() {
  curServer = (curServer + 1) % NUM_SERVERS;
  gaugeAnim = 0;   // Gauge faehrt neu hoch
}

// ---- Setup / Loop -------------------------------------------------------------
void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  pinMode(PIN_BUTTON_1, INPUT_PULLUP);
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);
  Serial.begin(115200);

  lcd.init();
  lcd.setRotation(SCREEN_ROTATION);
  lcd.setBrightness(BRIGHTNESS[brightnessIdx]);

  spr.setColorDepth(16);
  spr.setPsram(true);
  if (!spr.createSprite(lcd.width(), lcd.height())) {
    spr.setPsram(false);
    spr.createSprite(lcd.width(), lcd.height());
  }

  stateMutex = xSemaphoreCreateMutex();

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  String msg = String("Verbinde mit ") + WIFI_SSID + " ...";
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    drawSplash(msg.c_str(), (millis() - t0) / 1000.0f);
    delay(16);
  }
  String done = WiFi.status() == WL_CONNECTED ? "IP " + WiFi.localIP().toString()
                                              : String("WLAN nicht gefunden - versuche weiter");
  uint32_t t1 = millis();
  while (millis() - t1 < 1200) {
    drawSplash(done.c_str(), (millis() - t0) / 1000.0f);
    delay(16);
  }

  xTaskCreatePinnedToCore(pollTask, "a2s", 8192, nullptr, 1, nullptr, 0);
}

void loop() {
  static uint32_t lastFrame = 0, lastCycle = 0;

  int l = readButton(btnLeft), r = readButton(btnRight);
  if (l == 1) { nextServer(); lastCycle = millis(); }
  if (l == 2) {
    brightnessIdx = (brightnessIdx + 1) % sizeof(BRIGHTNESS);
    if (!screenOff) lcd.setBrightness(BRIGHTNESS[brightnessIdx]);
  }
  if (r == 1) view = (view + 1) % 2;
  if (r == 2) {
    screenOff = !screenOff;
    lcd.setBrightness(screenOff ? 0 : BRIGHTNESS[brightnessIdx]);
  }

  if (SERVER_CYCLE_MS > 0 && NUM_SERVERS > 1 && millis() - lastCycle > SERVER_CYCLE_MS) {
    lastCycle = millis();
    nextServer();
  }

  if (screenOff) { delay(20); return; }
  if (millis() - lastFrame < 30) { delay(1); return; }
  lastFrame = millis();
  drawFrame();
}
