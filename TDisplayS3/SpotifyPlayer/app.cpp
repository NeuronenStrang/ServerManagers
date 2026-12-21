// Spotify-Player fuer LilyGO T-Display-S3
//
// Tasten (im Player):
//   links kurz   vorheriger Titel        links halten   zurueckspulen
//   rechts kurz  naechster Titel         rechts halten  vorspulen
//   beide kurz   Play / Pause            beide 2 s      Helligkeit
// Rechte Taste beim Einschalten halten: alle Einstellungen loeschen.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include "board.h"
#include "player_ui.h"
#include "spotify.h"
#include "web_pages.h"

#ifndef SCREEN_ROTATION
  #define SCREEN_ROTATION 1   // 3 = um 180 Grad gedreht
#endif

static const char* AP_NAME = "Spotify-Display";

static LGFX_TDisplayS3 lcd;
static LGFX_Sprite spr(&lcd);
static Preferences prefs;
static SpotifyClient spotify;
static WebServer server(80);
static DNSServer dns;

static ui::State st;
static SemaphoreHandle_t uiMutex;
#define UI_LOCK()   xSemaphoreTake(uiMutex, portMAX_DELAY)
#define UI_UNLOCK() xSemaphoreGive(uiMutex)

enum CmdType : uint8_t { CMD_PLAYPAUSE, CMD_NEXT, CMD_PREV, CMD_SEEK };
struct Cmd { CmdType type; int32_t arg; };
static QueueHandle_t cmdQueue;

// Auftraege aus dem Web-Interface an den Netzwerk-Task
static SemaphoreHandle_t webMutex;
static String pendingCode, pendingClientId, webStatus;
static bool pendingLogout = false;

static bool apMode = false;
static String ipText;
static uint8_t brightness = 255;
static const uint8_t BRIGHT_STEPS[] = {255, 140, 50};
static uint8_t brightIdx = 0;

static void toast(const char* msg, uint32_t ms = 2200) {
  st.toast = msg;
  st.toastUntil = millis() + ms;
}

// ---- Cover -------------------------------------------------------------------------
static uint16_t accentFromCover(LGFX_Sprite* c) {
  float r = 0, g = 0, b = 0, wsum = 0;
  for (int y = 5; y < 150; y += 10)
    for (int x = 5; x < 150; x += 10) {
      auto p = c->readPixelRGB(x, y);
      float mx = max(p.r, max(p.g, p.b)), mn = min(p.r, min(p.g, p.b));
      if (mx < 40) continue;
      float sat = (mx - mn) / mx;
      float w = sat * sat * mx;
      r += p.r * w; g += p.g * w; b += p.b * w; wsum += w;
    }
  if (wsum < 50) return ui::C_GREEN;
  r /= wsum; g /= wsum; b /= wsum;
  float mx = max(r, max(g, b));
  float k = 235.0f / mx;   // auf gut sichtbare Helligkeit ziehen
  return ui::rgb(min(255.0f, r * k), min(255.0f, g * k), min(255.0f, b * k));
}

static void loadCover(const String& url, int width) {
  uint8_t* buf;
  size_t len;
  LGFX_Sprite* sp = nullptr;
  uint16_t accent = ui::C_GREEN;
  if (url.length() && spotify.download(url, buf, len)) {
    sp = new LGFX_Sprite();
    sp->setPsram(true);
    sp->setColorDepth(16);
    if (sp->createSprite(150, 150)) {
      sp->fillScreen(TFT_BLACK);
      float scale = 150.0f / (width > 0 ? width : 300);
      sp->drawJpg(buf, len, 0, 0, 150, 150, 0, 0, scale, scale);
      accent = accentFromCover(sp);
    } else {
      delete sp;
      sp = nullptr;
    }
    free(buf);
  }
  UI_LOCK();
  LGFX_Sprite* old = st.cover;
  st.cover = sp;
  st.accent = accent;
  UI_UNLOCK();
  if (old) { old->deleteSprite(); delete old; }
}

// ---- Netzwerk-Task (Core 0) ------------------------------------------------------
static void showAuthScreen() {
  UI_LOCK();
  st.screen = ui::Screen::SetupAuth;
  st.qr = "http://" + std::string(ipText.c_str()) + "/";
  st.line1 = "Öffne am Handy oder PC:";
  st.line2 = std::string("http://") + ipText.c_str();
  st.line3 = "oder QR-Code scannen.\nDort Spotify verbinden.";
  UI_UNLOCK();
}

static void handleCommand(const Cmd& c) {
  int res = SpotifyClient::OK;
  switch (c.type) {
    case CMD_PLAYPAUSE: {
      UI_LOCK();
      bool wasPlaying = st.playing;
      st.progressMs = ui::currentProgress(st, millis());
      st.fetchedAt = millis();
      st.playing = !wasPlaying;   // sofort anzeigen
      UI_UNLOCK();
      res = spotify.command("PUT", wasPlaying ? "/me/player/pause" : "/me/player/play");
      break;
    }
    case CMD_NEXT: res = spotify.command("POST", "/me/player/next"); break;
    case CMD_PREV: res = spotify.command("POST", "/me/player/previous"); break;
    case CMD_SEEK: res = spotify.command("PUT", "/me/player/seek?position_ms=" + String(c.arg)); break;
  }
  UI_LOCK();
  if (res == SpotifyClient::PREMIUM) toast("Nicht erlaubt (Premium nötig?)", 3000);
  else if (res == SpotifyClient::NO_DEVICE) toast("Kein aktives Spotify-Gerät", 3000);
  else if (res == SpotifyClient::NET_ERROR) toast("Verbindungsproblem");
  UI_UNLOCK();
}

static void netTask(void*) {
  String lastTrack;
  uint32_t nextPoll = 0;
  uint32_t lastErrToast = 0;
  bool authShown = false;

  for (;;) {
    // Auftraege aus dem Browser
    xSemaphoreTake(webMutex, portMAX_DELAY);
    String code = pendingCode, cid = pendingClientId;
    bool doLogout = pendingLogout;
    pendingCode = ""; pendingClientId = ""; pendingLogout = false;
    xSemaphoreGive(webMutex);

    if (cid.length()) { spotify.setClientId(cid); authShown = false; }
    if (doLogout) { spotify.logout(); authShown = false; }
    if (code.length()) {
      bool ok = spotify.exchangeCode(code);
      xSemaphoreTake(webMutex, portMAX_DELAY);
      webStatus = ok ? "<span class='ok'><b>✔ Verbunden!</b> Schau aufs Display.</span>"
                     : "<span class='err'><b>Anmeldung fehlgeschlagen:</b> " + htmlEscape(spotify.lastError()) +
                           "<br>Klicke nochmal auf „Mit Spotify anmelden“ und füge die neue Adresse ein.</span>";
      xSemaphoreGive(webMutex);
      if (ok) { lastTrack = ""; nextPoll = 0; }
    }

    if (!spotify.loggedIn() || WiFi.status() != WL_CONNECTED) {
      if (!authShown && WiFi.status() == WL_CONNECTED) { showAuthScreen(); authShown = true; }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    if (authShown || st.screen != ui::Screen::Player) {
      authShown = false;
      UI_LOCK();
      st.screen = ui::Screen::Player;
      UI_UNLOCK();
    }

    Cmd c;
    int32_t wait = (int32_t)(nextPoll - millis());
    if (xQueueReceive(cmdQueue, &c, pdMS_TO_TICKS(wait > 0 ? min<int32_t>(wait, 200) : 0)) == pdTRUE) {
      handleCommand(c);
      nextPoll = millis() + 350;   // Spotify braucht einen Moment
      continue;
    }
    if ((int32_t)(millis() - nextPoll) < 0) continue;

    PlayerInfo info;
    int code2 = spotify.getPlayer(info);
    uint32_t now = millis();

    if (code2 == 200 || code2 == 204) {
      bool newTrack = info.id != lastTrack;
      UI_LOCK();
      st.hasTrack = info.hasTrack;
      st.playing = info.playing;
      st.isEpisode = info.isEpisode;
      st.trackId = info.id.c_str();
      st.title = info.title.c_str();
      st.artist = info.artist.c_str();
      st.album = info.album.c_str();
      st.device = info.device.c_str();
      st.durationMs = info.durationMs;
      st.volume = info.volume;
      if (st.seekPreviewMs < 0) {
        st.progressMs = info.progressMs;
        st.fetchedAt = now;
      }
      UI_UNLOCK();
      if (newTrack) {
        lastTrack = info.id;
        loadCover(info.coverUrl, info.coverWidth);
      }
      uint32_t interval = info.playing ? 1500 : 4000;
      // kurz vor Songende oefter nachsehen
      if (info.playing && info.durationMs > info.progressMs && info.durationMs - info.progressMs < interval)
        interval = info.durationMs - info.progressMs + 300;
      nextPoll = millis() + interval;
    } else if (code2 == 429) {
      nextPoll = now + spotify.retryAfterSeconds() * 1000;
    } else if (code2 == 401 && !spotify.loggedIn()) {
      xSemaphoreTake(webMutex, portMAX_DELAY);
      webStatus = "<span class='err'>Spotify-Login abgelaufen, bitte neu anmelden.</span>";
      xSemaphoreGive(webMutex);
      nextPoll = now + 1000;
    } else {
      if (now - lastErrToast > 15000) {
        UI_LOCK();
        toast("Spotify nicht erreichbar", 2500);
        UI_UNLOCK();
        lastErrToast = now;
      }
      nextPoll = now + 3000;
    }
  }
}

// ---- Web-Interface ---------------------------------------------------------------------
static String wifiOptions;

static void setupApWeb() {
  server.on("/", HTTP_GET, [] {
    String note;
    if (prefs.getString("ssid", "").length())
      note = "Das WLAN „" + htmlEscape(prefs.getString("ssid", "")) + "“ war nicht erreichbar. Bitte prüfen.";
    server.send(200, "text/html; charset=utf-8", pageWifi(wifiOptions, note));
  });
  server.on("/wifi", HTTP_POST, [] {
    String ssid = server.arg("ssid2").length() ? server.arg("ssid2") : server.arg("ssid");
    prefs.putString("ssid", ssid);
    prefs.putString("pass", server.arg("pass"));
    server.send(200, "text/html; charset=utf-8",
                pageSaved("Gespeichert! Das Display startet neu und verbindet sich mit „" + htmlEscape(ssid) +
                          "“.<br><br>Verbinde dein Handy wieder mit deinem normalen WLAN und folge dann den Anweisungen auf dem Display."));
    delay(1500);
    ESP.restart();
  });
  server.onNotFound([] {   // Captive Portal: alles auf die Startseite
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
}

static void setupStaWeb() {
  server.on("/", HTTP_GET, [] {
    xSemaphoreTake(webMutex, portMAX_DELAY);
    String status = webStatus;
    xSemaphoreGive(webMutex);
    if (spotify.unverified())
      status += "<br><small class='warn'>Hinweis: Das Spotify-Zertifikat konnte nicht geprüft werden, "
                "die Verbindung läuft deshalb ohne Zertifikatsprüfung.</small>";
    String authUrl = spotify.hasClientId() && !spotify.loggedIn() ? spotify.makeAuthUrl() : String();
    server.send(200, "text/html; charset=utf-8",
                pageSpotify(spotify.clientId(), spotify.loggedIn(), authUrl, status, ipText));
  });
  auto back = [] {
    server.sendHeader("Location", "/", true);
    server.send(303, "text/plain", "");
  };
  server.on("/clientid", HTTP_POST, [back] {
    xSemaphoreTake(webMutex, portMAX_DELAY);
    pendingClientId = server.arg("cid");
    webStatus = "Client ID gespeichert. Jetzt anmelden.";
    xSemaphoreGive(webMutex);
    delay(400);   // Netzwerk-Task uebernimmt die ID
    back();
  });
  server.on("/code", HTTP_POST, [] {
    xSemaphoreTake(webMutex, portMAX_DELAY);
    pendingCode = server.arg("code");
    webStatus = "Prüfe Anmeldung…";
    xSemaphoreGive(webMutex);
    server.send(200, "text/html; charset=utf-8",
                String(FPSTR(PAGE_HEAD)) + "<meta http-equiv='refresh' content='3;url=/'><h1>Spotify Display</h1>"
                "<div class='card'>Prüfe Anmeldung…</div>" + FPSTR(PAGE_FOOT));
  });
  server.on("/logout", HTTP_POST, [back] {
    xSemaphoreTake(webMutex, portMAX_DELAY);
    pendingLogout = true;
    webStatus = "Abgemeldet.";
    xSemaphoreGive(webMutex);
    delay(400);
    back();
  });
  server.on("/reset", HTTP_POST, [] {
    prefs.clear();
    server.send(200, "text/html; charset=utf-8", pageSaved("Alles gelöscht. Das Display startet neu."));
    delay(1500);
    ESP.restart();
  });
  server.begin();
}

static void startApMode() {
  apMode = true;
  WiFi.mode(WIFI_AP_STA);
  int n = WiFi.scanNetworks();
  wifiOptions = "";
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length() || wifiOptions.indexOf(">" + htmlEscape(s) + "<") >= 0) continue;
    wifiOptions += "<option>" + htmlEscape(s) + "</option>";
  }
  WiFi.softAP(AP_NAME);
  dns.start(53, "*", WiFi.softAPIP());
  setupApWeb();

  UI_LOCK();
  st.screen = ui::Screen::SetupAP;
  st.qr = std::string("WIFI:T:nopass;S:") + AP_NAME + ";;";
  st.line1 = std::string("1. Handy mit WLAN\n\"") + AP_NAME + "\"\nverbinden (QR-Code)";
  st.line2 = "2. Seite öffnet sich,\nsonst im Browser\n192.168.4.1 aufrufen";
  st.line3 = "";
  UI_UNLOCK();
}

// ---- Tasten -------------------------------------------------------------------------------
struct Btn {
  uint8_t pin;
  bool down = false;
  bool held = false;
  uint32_t downAt = 0;
};
static Btn bL{PIN_BUTTON_1}, bR{PIN_BUTTON_2};
static bool combo = false;
static uint32_t comboStart = 0, lastSeekStep = 0, lastInput = 0;

static void sendCmd(CmdType t, int32_t arg = 0) {
  Cmd c{t, arg};
  xQueueSend(cmdQueue, &c, 0);
}

static void handleButtons() {
  uint32_t now = millis();
  bool l = digitalRead(bL.pin) == LOW, r = digitalRead(bR.pin) == LOW;
  Btn* bs[2] = {&bL, &bR};
  bool states[2] = {l, r};

  for (int i = 0; i < 2; i++) {
    Btn& b = *bs[i];
    Btn& o = *bs[1 - i];
    bool d = states[i];
    if (d && !b.down) {   // gedrueckt
      b.down = true; b.held = false; b.downAt = now;
      lastInput = now;
      if (o.down && !o.held) { combo = true; comboStart = now; }
    } else if (!d && b.down) {   // losgelassen
      b.down = false;
      if (combo) {
        if (!o.down) {
          combo = false;
          if (now - comboStart > 1800) {
            brightIdx = (brightIdx + 1) % sizeof(BRIGHT_STEPS);
            brightness = BRIGHT_STEPS[brightIdx];
          } else {
            sendCmd(CMD_PLAYPAUSE);
          }
        }
      } else if (b.held) {
        UI_LOCK();
        int32_t target = st.seekPreviewMs;
        st.progressMs = target;
        st.fetchedAt = now;
        st.seekPreviewMs = -1;
        UI_UNLOCK();
        if (target >= 0) sendCmd(CMD_SEEK, target);
      } else if (now - b.downAt > 30) {
        sendCmd(i == 0 ? CMD_PREV : CMD_NEXT);
        UI_LOCK();
        toast(i == 0 ? "<< Zurück" : "Weiter >>", 900);
        UI_UNLOCK();
      }
    }
  }

  // Spulen: Taste gehalten
  for (int i = 0; i < 2; i++) {
    Btn& b = *bs[i];
    if (!b.down || combo) continue;
    if (!b.held && now - b.downAt > 450) {
      b.held = true;
      UI_LOCK();
      st.seekPreviewMs = ui::currentProgress(st, now);
      UI_UNLOCK();
      lastSeekStep = 0;
    }
    if (b.held && now - lastSeekStep > 180) {
      lastSeekStep = now;
      int32_t step = (now - b.downAt > 2500 ? 15000 : 5000) * (i == 0 ? -1 : 1);
      UI_LOCK();
      int32_t v = st.seekPreviewMs + step;
      if (v < 0) v = 0;
      if (st.durationMs && v > (int32_t)st.durationMs - 1000) v = st.durationMs - 1000;
      st.seekPreviewMs = v;
      UI_UNLOCK();
    }
  }
}

// ---- Setup / Loop ---------------------------------------------------------------------------
static void showMessage(const char* l1, const char* l2) {
  UI_LOCK();
  st.screen = ui::Screen::Message;
  st.line1 = l1;
  st.line2 = l2;
  UI_UNLOCK();
}

static void frame() {
  UI_LOCK();
  ui::draw(spr, st, millis());
  UI_UNLOCK();
  spr.pushSprite(0, 0);
}

void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  pinMode(PIN_BUTTON_1, INPUT_PULLUP);
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);
  Serial.begin(115200);

  lcd.init();
  lcd.setRotation(SCREEN_ROTATION);
  lcd.setBrightness(brightness);
  spr.setColorDepth(16);
  spr.setPsram(true);
  if (!spr.createSprite(lcd.width(), lcd.height())) {
    spr.setPsram(false);
    spr.createSprite(lcd.width(), lcd.height());
  }

  uiMutex = xSemaphoreCreateMutex();
  webMutex = xSemaphoreCreateMutex();
  cmdQueue = xQueueCreate(8, sizeof(Cmd));
  prefs.begin("spotify", false);

  // Rechte Taste beim Start gehalten -> alles zuruecksetzen
  if (digitalRead(PIN_BUTTON_2) == LOW) {
    showMessage("Zurücksetzen?", "Taste 3 Sekunden halten");
    uint32_t t0 = millis();
    while (digitalRead(PIN_BUTTON_2) == LOW && millis() - t0 < 3000) { frame(); delay(16); }
    if (millis() - t0 >= 3000) {
      prefs.clear();
      showMessage("Einstellungen gelöscht", "Taste loslassen");
      while (digitalRead(PIN_BUTTON_2) == LOW) { frame(); delay(16); }
    }
  }

  spotify.begin(&prefs);
  String ssid = prefs.getString("ssid", "");

  if (ssid.isEmpty()) {
    startApMode();
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid.c_str(), prefs.getString("pass", "").c_str());
    std::string l2 = ssid.c_str();
    showMessage("Verbinde mit WLAN", l2.c_str());
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 25000) { frame(); delay(16); }
    if (WiFi.status() != WL_CONNECTED) {
      startApMode();
    } else {
      WiFi.setSleep(false);
      ipText = WiFi.localIP().toString();
      MDNS.begin("spotify-display");
      setupStaWeb();
      showMessage("Verbunden", ipText.c_str());
      xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
    }
  }
  lastInput = millis();
}

void loop() {
  static uint32_t lastFrame = 0;
  static uint8_t shownBrightness = 0;
  server.handleClient();
  if (apMode) dns.processNextRequest();

  if (st.screen == ui::Screen::Player) handleButtons();

  // Nach 5 Minuten ohne Musik und ohne Tastendruck dunkler werden
  bool idle = (!st.hasTrack || !st.playing) && millis() - lastInput > 300000;
  uint8_t want = idle ? 12 : brightness;
  if (st.playing) lastInput = millis();
  if (want != shownBrightness) { lcd.setBrightness(want); shownBrightness = want; }

  if (millis() - lastFrame < 30) { delay(1); return; }
  lastFrame = millis();
  frame();
}
