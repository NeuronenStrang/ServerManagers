// Spotify-Player fuer LilyGO T-Display-S3
//
// Tasten im Player:
//   links kurz     vorheriger Titel       links halten    zurueckspulen
//   rechts kurz    naechster Titel        rechts halten   vorspulen
//   beide kurz     Play / Pause           beide halten    Menue
// Im Menue:
//   links kurz     naechster Eintrag      rechts kurz     auswaehlen / aendern
//   links halten   zurueck                beide kurz      Menue schliessen
// Rechte Taste beim Einschalten 3 s halten: alle Einstellungen loeschen.

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <time.h>
#include <Update.h>
#include "board.h"
#include "player_ui.h"
#include "spotify.h"
#include "web_pages.h"

static const char* FW_VERSION = "2.1";
static const char* AP_NAME = "Spotify-Display";
static const char* TIMEZONE = "CET-1CEST,M3.5.0,M10.5.0/3";   // Deutschland

static LGFX_TDisplayS3 lcd;
static Backlight backlight;
static LGFX_Sprite spr(&lcd);
static Preferences prefs;
static SpotifyClient spotify;
static WebServer server(80);
static DNSServer dns;

static ui::State st;
static SemaphoreHandle_t uiMutex;
#define UI_LOCK()   xSemaphoreTake(uiMutex, portMAX_DELAY)
#define UI_UNLOCK() xSemaphoreGive(uiMutex)

enum CmdType : uint8_t {
  CMD_PLAYPAUSE, CMD_PAUSE, CMD_NEXT, CMD_PREV, CMD_SEEK, CMD_VOLUME, CMD_SHUFFLE,
  CMD_REPEAT, CMD_LIKE, CMD_DEVICES, CMD_TRANSFER, CMD_QUEUE
};
struct Cmd { CmdType type; int32_t arg; };
static QueueHandle_t cmdQueue;

static SemaphoreHandle_t webMutex;
static String pendingCode, pendingClientId, webStatus;
static bool pendingLogout = false;

static bool apMode = false;
static volatile bool otaActive = false;
static uint32_t otaAllowedUntil = 0;   // Update per WLAN nur kurz nach Freigabe im Menue
static String ipText;
static std::vector<DeviceInfo> devices;   // geschuetzt durch uiMutex

// ---- Einstellungen ---------------------------------------------------------------------
struct Settings {
  uint8_t design = ui::D_CLASSIC, viz = 0, bright = 0, standby = 1, rotate = 0;
} cfg;
static const uint8_t BRIGHT_LEVELS[] = {16, 12, 8, 4, 1};   // Stufen des LED-Treibers (1..16)
static const char* BRIGHT_NAMES[] = {"100 %", "75 %", "50 %", "25 %", "5 %"};
static const int BRIGHT_COUNT = 5;
static uint8_t brightTarget = 0;   // gewuenschte Stufe, wird sanft angefahren
static const int STANDBY_MIN[] = {2, 5, 15, 0};
static const char* STANDBY_NAMES[] = {"nach 2 min", "nach 5 min", "nach 15 min", "nie"};
static const int SLEEP_STEPS[] = {0, 15, 30, 45, 60, 90};
static const char* DESIGN_NAMES[] = {"Klassisch", "Ambient", "Vinyl", "Uhr"};
static const char* REPEAT_NAMES[] = {"aus", "Playlist", "Song"};

static void loadSettings() {
  cfg.design = prefs.getUChar("design", ui::D_CLASSIC) % ui::D_COUNT;
  cfg.viz = prefs.getUChar("viz", 0);
  cfg.bright = prefs.getUChar("bright", 0) % BRIGHT_COUNT;
  cfg.standby = prefs.getUChar("standby", 1) % 4;
  cfg.rotate = prefs.getUChar("rot", 0) % 2;
}
static void saveSettings() {
  prefs.putUChar("design", cfg.design);
  prefs.putUChar("viz", cfg.viz);
  prefs.putUChar("bright", cfg.bright);
  prefs.putUChar("standby", cfg.standby);
  prefs.putUChar("rot", cfg.rotate);
}

// Zeitpunkte, an denen der Nutzer etwas geaendert hat: so lange ueberschreibt
// der naechste Abruf die sofort angezeigte Aenderung nicht.
static volatile uint32_t volTouched = 0, modeTouched = 0, likeTouched = 0;
static uint32_t sleepEnd = 0;   // 0 = aus

static void frame();

static void toast(const char* msg, uint32_t ms = 2200) {
  st.toast = msg;
  st.toastUntil = millis() + ms;
}
static bool recently(uint32_t t, uint32_t ms) { return t && millis() - t < ms; }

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
  float k = 235.0f / max(r, max(g, b));
  return ui::rgb(min(255.0f, r * k), min(255.0f, g * k), min(255.0f, b * k));
}

// Liest Breite/Hoehe aus dem JPEG-Header; progressive JPEGs kann der Decoder nicht.
static bool jpegInfo(const uint8_t* b, size_t len, int& w, int& h, bool& progressive) {
  size_t i = 2;
  while (i + 9 < len) {
    if (b[i] != 0xFF) { i++; continue; }
    uint8_t m = b[i + 1];
    if (m == 0xFF) { i++; continue; }
    if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) { i += 2; continue; }
    size_t seg = (b[i + 2] << 8) | b[i + 3];
    if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
      h = (b[i + 5] << 8) | b[i + 6];
      w = (b[i + 7] << 8) | b[i + 8];
      progressive = m == 0xC2 || m == 0xC6 || m == 0xCA || m == 0xCE;
      return w > 0 && h > 0;
    }
    i += 2 + seg;
  }
  return false;
}

// Laedt ein Cover und dekodiert es auf 150x150. Rueckgabe false = nochmal versuchen.
static bool decodeCover(const String& url, LGFX_Sprite*& out) {
  uint8_t* buf;
  size_t len;
  out = nullptr;
  if (!url.length() || !spotify.download(url, buf, len)) return false;
  int w = 0, h = 0;
  bool progressive = false;
  bool ok = jpegInfo(buf, len, w, h, progressive) && !progressive;
  if (ok) {
    LGFX_Sprite* sp = ui::newSprite(150, 150);
    ok = sp != nullptr;
    if (ok) {
      sp->fillScreen(TFT_BLACK);
      float scale = 150.0f / min(w, h);   // fuellt das Quadrat, nicht quadratische Bilder werden mittig beschnitten
      ok = sp->drawJpg(buf, len, 0, 0, 150, 150, 0, 0, scale, scale, datum_t::middle_center);
      if (ok) out = sp;
      else ui::freeSprite(sp);
    }
  }
  free(buf);
  return ok;
}

static void setCover(LGFX_Sprite* sp) {
  uint16_t accent = sp ? accentFromCover(sp) : ui::C_GREEN;
  UI_LOCK();
  LGFX_Sprite* old = st.cover;
  st.cover = sp;
  st.accent = accent;
  st.derivedFrom = nullptr;          // Hintergrund/Platte neu erzeugen
  ui::freeSprite(st.backdrop);
  ui::freeSprite(st.disc);
  UI_UNLOCK();
  ui::freeSprite(old);
}

// true = Cover ist fertig (geladen oder es gibt keins)
static bool loadCover(const String& url, const String& alt) {
  LGFX_Sprite* sp = nullptr;
  if (!url.length()) { setCover(nullptr); return true; }
  if (decodeCover(url, sp) || (alt.length() && decodeCover(alt, sp))) {
    setCover(sp);
    return true;
  }
  return false;
}

// ---- Netzwerk-Task (Core 0) ------------------------------------------------------------
static void showAuthScreen() {
  UI_LOCK();
  st.screen = ui::Screen::SetupAuth;
  st.qr = "http://" + std::string(ipText.c_str()) + "/";
  st.line1 = "Öffne am Handy oder PC:";
  st.line2 = std::string("http://") + ipText.c_str();
  st.line3 = "oder QR-Code scannen.\nDort Spotify verbinden.";
  UI_UNLOCK();
}

static void resultToast(int res, const char* okMsg = nullptr) {
  UI_LOCK();
  if (res == SpotifyClient::OK) { if (okMsg) toast(okMsg, 1500); }
  else if (res == SpotifyClient::PREMIUM) toast("Nicht erlaubt (Premium nötig?)", 3000);
  else if (res == SpotifyClient::NO_DEVICE) toast("Kein aktives Spotify-Gerät", 3000);
  else toast("Verbindungsproblem");
  UI_UNLOCK();
}

static void refreshQueue(bool toList) {
  std::vector<QueueItem> q;
  bool ok = spotify.getQueue(q, toList ? 20 : 1);
  UI_LOCK();
  if (ok && !q.empty()) {
    st.nextTitle = q[0].title.c_str();
    st.nextArtist = q[0].artist.c_str();
  } else if (ok) {
    st.nextTitle.clear();
    st.nextArtist.clear();
  }
  if (toList && st.overlay == ui::Overlay::List) {
    st.listItems.clear();
    for (auto& it : q) st.listItems.push_back(std::string(it.title.c_str()) + "  ·  " + it.artist.c_str());
    st.listIndex = 0;
    st.listLoading = false;
    if (!ok) st.listItems.push_back("Warteschlange nicht verfügbar");
  }
  UI_UNLOCK();
}

static void handleCommand(const Cmd& c, String& lastUri) {
  switch (c.type) {
    case CMD_PLAYPAUSE: {
      UI_LOCK();
      bool wasPlaying = st.playing;
      st.progressMs = ui::currentProgress(st, millis());
      st.fetchedAt = millis();
      st.playing = !wasPlaying;
      UI_UNLOCK();
      resultToast(spotify.command("PUT", wasPlaying ? "/me/player/pause" : "/me/player/play"));
      break;
    }
    case CMD_PAUSE: spotify.command("PUT", "/me/player/pause"); break;
    case CMD_NEXT: resultToast(spotify.command("POST", "/me/player/next")); break;
    case CMD_PREV: resultToast(spotify.command("POST", "/me/player/previous")); break;
    case CMD_SEEK: resultToast(spotify.command("PUT", "/me/player/seek?position_ms=" + String(c.arg))); break;
    case CMD_VOLUME: resultToast(spotify.setVolume(c.arg)); break;
    case CMD_SHUFFLE: resultToast(spotify.setShuffle(c.arg), c.arg ? "Zufall an" : "Zufall aus"); break;
    case CMD_REPEAT: resultToast(spotify.setRepeat(c.arg)); break;
    case CMD_LIKE: {
      if (spotify.missingLibraryScope()) {
        UI_LOCK();
        st.liked = -1;
        toast("Für Likes einmal neu anmelden (Webseite)", 3500);
        UI_UNLOCK();
        break;
      }
      int r = spotify.setLiked(lastUri, c.arg);
      UI_LOCK();
      if (r == SpotifyClient::OK) toast(c.arg ? "Zu Lieblingssongs hinzugefügt" : "Aus Lieblingssongs entfernt", 1800);
      else { st.liked = c.arg ? 0 : 1; toast("Like nicht möglich", 2500); }
      UI_UNLOCK();
      break;
    }
    case CMD_DEVICES: {
      std::vector<DeviceInfo> d;
      bool ok = spotify.getDevices(d);
      UI_LOCK();
      devices = d;
      if (st.overlay == ui::Overlay::List) {
        st.listItems.clear();
        st.listActive = -1;
        for (size_t i = 0; i < d.size(); i++) {
          st.listItems.push_back(std::string(d[i].name.c_str()) + "  (" + d[i].type.c_str() + ")");
          if (d[i].active) st.listActive = i;
        }
        st.listIndex = st.listActive > 0 ? st.listActive : 0;
        st.listLoading = false;
        if (!ok) st.listItems.push_back("Geräte nicht abrufbar");
      }
      UI_UNLOCK();
      break;
    }
    case CMD_TRANSFER: {
      UI_LOCK();
      String id = c.arg >= 0 && c.arg < (int)devices.size() ? devices[c.arg].id : String();
      String name = c.arg >= 0 && c.arg < (int)devices.size() ? devices[c.arg].name : String();
      UI_UNLOCK();
      if (id.length()) resultToast(spotify.transfer(id), ("Spielt jetzt auf " + name).c_str());
      break;
    }
    case CMD_QUEUE: refreshQueue(true); break;
  }
}

static void netTask(void*) {
  String lastTrack, lastUri, coverUrl, coverAlt;
  uint32_t nextPoll = 0, lastErrToast = 0, nextQueue = 0, coverRetryAt = 0;
  int coverTries = 0;   // 0 = nichts offen
  bool authShown = false;

  for (;;) {
    if (otaActive) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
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
      if (!authShown && WiFi.status() == WL_CONNECTED && !spotify.loggedIn()) { showAuthScreen(); authShown = true; }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }
    if (st.screen != ui::Screen::Player) {
      authShown = false;
      UI_LOCK();
      st.screen = ui::Screen::Player;
      UI_UNLOCK();
    }

    Cmd c;
    int32_t wait = (int32_t)(nextPoll - millis());
    if (xQueueReceive(cmdQueue, &c, pdMS_TO_TICKS(wait > 0 ? min<int32_t>(wait, 200) : 0)) == pdTRUE) {
      handleCommand(c, lastUri);
      if (c.type <= CMD_SEEK || c.type == CMD_TRANSFER) nextPoll = millis() + 400;
      continue;
    }
    if ((int32_t)(millis() - nextPoll) < 0) continue;

    PlayerInfo info;
    int res = spotify.getPlayer(info);
    uint32_t now = millis();

    if (res == 200 || res == 204) {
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
      st.supportsVolume = info.supportsVolume;
      if (!recently(volTouched, 2500) && st.overlay != ui::Overlay::Volume) st.volume = info.volume;
      if (!recently(modeTouched, 2500)) { st.shuffle = info.shuffle; st.repeat = info.repeat; }
      if (st.seekPreviewMs < 0) {
        st.progressMs = info.progressMs;
        st.fetchedAt = now;
      }
      if (newTrack) { st.liked = -1; st.nextTitle.clear(); st.nextArtist.clear(); }
      UI_UNLOCK();

      if (newTrack) {
        lastTrack = info.id;
        lastUri = info.uri();
        coverUrl = info.coverUrl;
        coverAlt = info.coverUrlAlt;
        coverTries = 1;
        coverRetryAt = 0;
        if (info.hasTrack) {
          int liked = spotify.missingLibraryScope() ? -1 : spotify.isLiked(lastUri);
          UI_LOCK();
          if (!recently(likeTouched, 2500)) st.liked = liked;
          UI_UNLOCK();
          nextQueue = 0;
        }
      }
      // Cover laden; schlaegt es fehl, spaeter nochmal (max. 4 Versuche)
      if (coverTries > 0 && (int32_t)(millis() - coverRetryAt) >= 0) {
        if (loadCover(coverUrl, coverAlt)) coverTries = 0;
        else if (coverTries >= 4) { setCover(nullptr); coverTries = 0; }
        else { coverTries++; coverRetryAt = millis() + 3000; }
      }
      // "Als Naechstes" ab und zu aktualisieren (Warteschlange kann sich aendern)
      if (info.hasTrack && (int32_t)(millis() - nextQueue) >= 0) {
        refreshQueue(false);
        nextQueue = millis() + 30000;
      }

      uint32_t interval = info.playing ? 1500 : 4000;
      if (info.playing && info.durationMs > info.progressMs && info.durationMs - info.progressMs < interval)
        interval = info.durationMs - info.progressMs + 300;
      nextPoll = millis() + interval;
    } else if (res == 429) {
      nextPoll = now + spotify.retryAfterSeconds() * 1000;
    } else if (res == 401 && !spotify.loggedIn()) {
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

// ---- Web-Interface ----------------------------------------------------------------------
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
  server.onNotFound([] {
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
    if (spotify.missingLibraryScope())
      status += "<br><span class='warn'><b>Neu:</b> Für die Like-Funktion bitte einmal unten auf "
                "„Abmelden“ klicken und neu anmelden.</span>";
    if (spotify.unverified())
      status += "<br><small class='warn'>Hinweis: Das Spotify-Zertifikat konnte nicht geprüft werden, "
                "die Verbindung läuft deshalb ohne Zertifikatsprüfung.</small>";
    status += "<br><small><a href='/update'>Firmware-Update per WLAN</a></small>";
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
    delay(400);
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
  // Update per WLAN: nur in den 10 Minuten nach Freigabe im Menue des Displays
  server.on("/update", HTTP_GET, [] {
    bool allowed = otaAllowedUntil && (int32_t)(otaAllowedUntil - millis()) > 0;
    server.send(200, "text/html; charset=utf-8", pageUpdate(allowed, FW_VERSION));
  });
  server.on("/update", HTTP_POST,
    [] {
      bool ok = !Update.hasError() && otaActive;
      bool allowed = otaAllowedUntil && (int32_t)(otaAllowedUntil - millis()) > 0;
      String msg = ok ? String("Update installiert! Das Display startet neu.")
                 : !allowed ? String("Nicht freigegeben: erst am Display im Menü „Update per WLAN“ wählen.")
                 : "Update fehlgeschlagen: " + htmlEscape(Update.errorString()) +
                   "<br>Das Display läuft mit der alten Version weiter.";
      server.send(200, "text/html; charset=utf-8", pageSaved(msg));
      if (ok) { delay(1500); ESP.restart(); }
      otaActive = false;
      UI_LOCK();
      st.screen = ui::Screen::Player;
      UI_UNLOCK();
    },
    [] {
      HTTPUpload& up = server.upload();
      bool allowed = otaAllowedUntil && (int32_t)(otaAllowedUntil - millis()) > 0;
      if (up.status == UPLOAD_FILE_START) {
        otaActive = false;
        if (!allowed) return;
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) return;
        otaActive = true;
        UI_LOCK();
        st.overlay = ui::Overlay::None;
        st.standby = false;
        st.screen = ui::Screen::Message;
        st.line1 = "Update wird installiert";
        st.line2 = "0 KB";
        UI_UNLOCK();
      } else if (up.status == UPLOAD_FILE_WRITE && otaActive) {
        if (Update.write(up.buf, up.currentSize) != up.currentSize) { Update.abort(); otaActive = false; return; }
        static uint32_t lastShow = 0;
        if (millis() - lastShow > 300) {
          lastShow = millis();
          char buf[32];
          snprintf(buf, sizeof(buf), "%u KB", (unsigned)(up.totalSize / 1024));
          UI_LOCK();
          st.line2 = buf;
          UI_UNLOCK();
          frame();
        }
      } else if (up.status == UPLOAD_FILE_END && otaActive) {
        if (!Update.end(true)) otaActive = false;
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        otaActive = false;
      }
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

// ---- Tasten -----------------------------------------------------------------------------
enum Ev { EV_L, EV_R, EV_BOTH, EV_BOTH_HOLD, EV_L_HOLD, EV_R_HOLD, EV_L_HOLD_END, EV_R_HOLD_END };

struct Btn {
  bool down = false, held = false;
  uint32_t downAt = 0;
};
static Btn btn[2];   // 0 = links, 1 = rechts (wie man das Display sieht)
static bool combo = false, comboFired = false;
static uint32_t comboAt = 0, lastInput = 0, lastRepeat = 0;

static void sendCmd(CmdType t, int32_t arg = 0) {
  Cmd c{t, arg};
  xQueueSend(cmdQueue, &c, 0);
}

// Liest die Tasten und liefert Ereignisse. Bei gedrehtem Bild sind links/rechts vertauscht.
static int pollButtons(Ev* evs) {
  int n = 0;
  uint32_t now = millis();
  bool raw[2] = {digitalRead(PIN_BUTTON_1) == LOW, digitalRead(PIN_BUTTON_2) == LOW};
  if (cfg.rotate) std::swap(raw[0], raw[1]);
  for (int i = 0; i < 2; i++) {
    Btn& b = btn[i];
    Btn& o = btn[1 - i];
    if (raw[i] && !b.down) {
      b.down = true; b.held = false; b.downAt = now;
      lastInput = now;
      if (o.down && !o.held) { combo = true; comboFired = false; comboAt = now; }
    } else if (!raw[i] && b.down) {
      b.down = false;
      lastInput = now;
      if (combo) {
        if (!o.down) {
          combo = false;
          if (!comboFired) evs[n++] = EV_BOTH;
        }
      } else if (b.held) {
        evs[n++] = i ? EV_R_HOLD_END : EV_L_HOLD_END;
      } else if (now - b.downAt > 30) {
        evs[n++] = i ? EV_R : EV_L;
      }
    }
  }
  if (combo && btn[0].down && btn[1].down && !comboFired && now - comboAt > 800) {
    comboFired = true;
    evs[n++] = EV_BOTH_HOLD;
  }
  for (int i = 0; i < 2; i++) {
    Btn& b = btn[i];
    if (b.down && !combo && !b.held && now - b.downAt > 500) {
      b.held = true;
      evs[n++] = i ? EV_R_HOLD : EV_L_HOLD;
    }
  }
  return n;
}

// ---- Menue ------------------------------------------------------------------------------
enum MenuItem {
  MI_LIKE, MI_VOLUME, MI_DEVICES, MI_QUEUE, MI_SHUFFLE, MI_REPEAT, MI_SLEEP, MI_DESIGN,
  MI_VIZ, MI_BRIGHT, MI_STANDBY, MI_ROTATE, MI_UPDATE, MI_INFO, MI_CLOSE, MI_COUNT
};
static enum { LIST_DEVICES, LIST_QUEUE } listKind;
static uint32_t menuTouched = 0, volSendAt = 0;

static void buildMenuRows() {   // unter UI_LOCK aufrufen
  auto& r = st.menuRows;
  r.clear();
  char buf[32];
  r.push_back({"Lieblingssong", st.liked == 1 ? "gespeichert" : st.liked == 0 ? "nein" : "–"});
  snprintf(buf, sizeof(buf), "%d %%", st.volume < 0 ? 0 : st.volume);
  r.push_back({"Lautstärke", st.volume < 0 ? "–" : buf});
  std::string dev = st.device.size() > 18 ? st.device.substr(0, 17) + "…" : st.device;
  r.push_back({"Gerät wechseln", dev.empty() ? "›" : dev});
  r.push_back({"Warteschlange", "›"});
  r.push_back({"Zufallswiedergabe", st.shuffle ? "an" : "aus"});
  r.push_back({"Wiederholen", REPEAT_NAMES[st.repeat % 3]});
  if (sleepEnd) snprintf(buf, sizeof(buf), "noch %d min", st.sleepMinutesLeft);
  else snprintf(buf, sizeof(buf), "aus");
  r.push_back({"Sleep-Timer", buf});
  r.push_back({"Design", DESIGN_NAMES[cfg.design]});
  r.push_back({"Equalizer-Animation", cfg.viz ? "an" : "aus"});
  r.push_back({"Helligkeit", BRIGHT_NAMES[cfg.bright]});
  r.push_back({"Uhr bei Pause", STANDBY_NAMES[cfg.standby]});
  r.push_back({"Bild drehen", cfg.rotate ? "gedreht" : "normal"});
  bool otaOn = otaAllowedUntil && (int32_t)(otaAllowedUntil - millis()) > 0;
  r.push_back({"Update per WLAN", otaOn ? "bereit" : "aus"});
  r.push_back({"Info", "›"});
  r.push_back({"Menü schließen", ""});
}

static void openList(int kind) {   // unter UI_LOCK
  listKind = kind == LIST_DEVICES ? LIST_DEVICES : LIST_QUEUE;
  st.overlay = ui::Overlay::List;
  st.listItems.clear();
  st.listIndex = 0;
  st.listActive = -1;
  st.listLoading = true;
  if (listKind == LIST_DEVICES) {
    st.listTitle = "Gerät wechseln";
    st.listHint = "links: weiter · rechts: abspielen · halten: zurück";
  } else {
    st.listTitle = "Als Nächstes";
    st.listHint = "links: weiter · links halten: zurück";
  }
}

static void openInfo() {   // unter UI_LOCK
  st.overlay = ui::Overlay::Info;
  st.listTitle = "Info";
  st.listHint = "beliebige Taste: zurück";
  st.listLoading = false;
  st.listActive = -1;
  st.listIndex = -1;
  st.listItems.clear();
  char buf[64];
  st.listItems.push_back(std::string("Adresse: http://") + ipText.c_str());
  snprintf(buf, sizeof(buf), "WLAN: %s (%d dBm)", WiFi.SSID().c_str(), (int)WiFi.RSSI());
  st.listItems.push_back(buf);
  snprintf(buf, sizeof(buf), "Speicher frei: %u KB intern, %u KB PSRAM",
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(ESP.getFreePsram() / 1024));
  st.listItems.push_back(buf);
  uint32_t up = millis() / 60000;
  snprintf(buf, sizeof(buf), "Laufzeit: %u h %02u min", (unsigned)(up / 60), (unsigned)(up % 60));
  st.listItems.push_back(buf);
  st.listItems.push_back(spotify.missingLibraryScope() ? "Likes: bitte neu anmelden" : "Spotify: verbunden");
  st.listItems.push_back(spotify.unverified() ? "Zertifikat: ungeprüft" : "Zertifikat: geprüft");
  st.listItems.push_back(std::string("Firmware: ") + FW_VERSION);
}

static void applyRotation() {
  lcd.setRotation(cfg.rotate ? 3 : 1);
}

static void activateMenuItem(int i) {   // unter UI_LOCK
  uint32_t now = millis();
  switch (i) {
    case MI_LIKE:
      if (!st.hasTrack) { toast("Gerade läuft nichts"); break; }
      st.liked = st.liked == 1 ? 0 : 1;
      likeTouched = now;
      sendCmd(CMD_LIKE, st.liked);
      break;
    case MI_VOLUME: st.overlay = ui::Overlay::Volume; st.volumeUntil = now + 3000; break;
    case MI_DEVICES: openList(LIST_DEVICES); sendCmd(CMD_DEVICES); break;
    case MI_QUEUE: openList(LIST_QUEUE); sendCmd(CMD_QUEUE); break;
    case MI_SHUFFLE:
      st.shuffle = !st.shuffle; modeTouched = now;
      sendCmd(CMD_SHUFFLE, st.shuffle);
      break;
    case MI_REPEAT:
      st.repeat = (st.repeat + 1) % 3; modeTouched = now;
      sendCmd(CMD_REPEAT, st.repeat);
      break;
    case MI_SLEEP: {
      int cur = sleepEnd ? (st.sleepMinutesLeft + 14) / 15 * 15 : 0;
      int next = 0;
      for (int k = 0; k < 6; k++) if (SLEEP_STEPS[k] > cur) { next = SLEEP_STEPS[k]; break; }
      sleepEnd = next ? now + next * 60000UL : 0;
      st.sleepMinutesLeft = next ? next : -1;
      break;
    }
    case MI_DESIGN: cfg.design = (cfg.design + 1) % ui::D_COUNT; st.design = cfg.design; saveSettings(); break;
    case MI_VIZ: cfg.viz = !cfg.viz; st.showViz = cfg.viz; saveSettings(); break;
    case MI_BRIGHT: cfg.bright = (cfg.bright + 1) % BRIGHT_COUNT; saveSettings(); break;
    case MI_STANDBY: cfg.standby = (cfg.standby + 1) % 4; saveSettings(); break;
    case MI_ROTATE: cfg.rotate = !cfg.rotate; saveSettings(); applyRotation(); break;
    case MI_UPDATE:
      otaAllowedUntil = now + 10 * 60000UL;
      toast((std::string("Update: http://") + ipText.c_str() + "/update").c_str(), 6000);
      break;
    case MI_INFO: openInfo(); break;
    case MI_CLOSE: st.overlay = ui::Overlay::None; break;
  }
  buildMenuRows();
}

static void changeVolume(int delta) {   // unter UI_LOCK
  if (!st.supportsVolume) return;
  int v = (st.volume < 0 ? 50 : st.volume) + delta;
  st.volume = constrain(v, 0, 100);
  st.volumeUntil = millis() + 2500;
  volTouched = millis();
  volSendAt = millis() + 250;
}

static void startSeek() {
  st.seekPreviewMs = ui::currentProgress(st, millis());
  lastRepeat = 0;
}

static void handleEvents() {
  Ev evs[6];
  int n = pollButtons(evs);
  uint32_t now = millis();
  UI_LOCK();
  for (int k = 0; k < n; k++) {
    Ev e = evs[k];
    if (st.standby) {   // erster Druck weckt nur auf
      st.standby = false;
      if (e == EV_L_HOLD || e == EV_R_HOLD) btn[e == EV_R_HOLD].held = false;
      continue;
    }
    menuTouched = now;
    switch (st.overlay) {
      case ui::Overlay::None:
        if (e == EV_L) { sendCmd(CMD_PREV); toast("« Zurück", 800); }
        else if (e == EV_R) { sendCmd(CMD_NEXT); toast("Weiter »", 800); }
        else if (e == EV_BOTH) sendCmd(CMD_PLAYPAUSE);
        else if (e == EV_BOTH_HOLD) { st.overlay = ui::Overlay::Menu; st.menuIndex = 0; buildMenuRows(); }
        else if (e == EV_L_HOLD || e == EV_R_HOLD) { if (st.hasTrack) startSeek(); }
        else if ((e == EV_L_HOLD_END || e == EV_R_HOLD_END) && st.seekPreviewMs >= 0) {
          int32_t target = st.seekPreviewMs;
          st.progressMs = target;
          st.fetchedAt = now;
          st.seekPreviewMs = -1;
          sendCmd(CMD_SEEK, target);
        }
        break;
      case ui::Overlay::Menu:
        if (e == EV_L) st.menuIndex = (st.menuIndex + 1) % MI_COUNT;
        else if (e == EV_R) activateMenuItem(st.menuIndex);
        else if (e == EV_L_HOLD || e == EV_BOTH || e == EV_BOTH_HOLD) st.overlay = ui::Overlay::None;
        break;
      case ui::Overlay::Volume:
        if (e == EV_L || e == EV_L_HOLD) changeVolume(-5);
        else if (e == EV_R || e == EV_R_HOLD) changeVolume(5);
        else if (e == EV_BOTH) { st.overlay = ui::Overlay::Menu; buildMenuRows(); }
        break;
      case ui::Overlay::List:
        if (e == EV_L && !st.listItems.empty()) st.listIndex = (st.listIndex + 1) % st.listItems.size();
        else if (e == EV_R && listKind == LIST_DEVICES && !st.listLoading && st.listIndex < (int)devices.size()) {
          sendCmd(CMD_TRANSFER, st.listIndex);
          st.overlay = ui::Overlay::None;
        } else if (e == EV_L_HOLD) { st.overlay = ui::Overlay::Menu; buildMenuRows(); }
        else if (e == EV_BOTH) st.overlay = ui::Overlay::None;
        break;
      case ui::Overlay::Info:
        if (e == EV_L || e == EV_R || e == EV_BOTH || e == EV_L_HOLD) { st.overlay = ui::Overlay::Menu; buildMenuRows(); }
        break;
    }
  }

  // gehaltene Tasten: spulen bzw. Lautstaerke
  for (int i = 0; i < 2; i++) {
    if (!btn[i].down || !btn[i].held) continue;
    if (st.overlay == ui::Overlay::None && st.seekPreviewMs >= 0 && now - lastRepeat > 180) {
      lastRepeat = now;
      int32_t step = (now - btn[i].downAt > 2500 ? 15000 : 5000) * (i == 0 ? -1 : 1);
      int32_t v = st.seekPreviewMs + step;
      if (v < 0) v = 0;
      if (st.durationMs && v > (int32_t)st.durationMs - 1000) v = st.durationMs - 1000;
      st.seekPreviewMs = v;
    } else if (st.overlay == ui::Overlay::Volume && now - lastRepeat > 150 && now - btn[i].downAt > 650) {
      lastRepeat = now;
      changeVolume(i == 0 ? -5 : 5);
    }
  }

  // Overlays automatisch schliessen
  if (st.overlay == ui::Overlay::Volume && (int32_t)(now - st.volumeUntil) > 0) st.overlay = ui::Overlay::None;
  if (st.overlay != ui::Overlay::None && st.overlay != ui::Overlay::Volume && now - menuTouched > 25000)
    st.overlay = ui::Overlay::None;
  UI_UNLOCK();

  if (volSendAt && (int32_t)(now - volSendAt) >= 0) {
    volSendAt = 0;
    sendCmd(CMD_VOLUME, st.volume);
  }
}

// ---- Uhr, Sleep-Timer, Standby ---------------------------------------------------------------
static uint32_t lastMusic = 0;

static void updateTimeAndStandby() {
  uint32_t now = millis();
  struct tm t;
  bool haveTime = getLocalTime(&t, 0) && t.tm_year > 120;

  UI_LOCK();
  if (haveTime) {
    st.hh = t.tm_hour; st.mm = t.tm_min; st.wday = t.tm_wday; st.mday = t.tm_mday; st.mon = t.tm_mon;
  }
  if (sleepEnd) {
    int32_t left = (int32_t)(sleepEnd - now);
    if (left <= 0) {
      sleepEnd = 0;
      st.sleepMinutesLeft = -1;
      sendCmd(CMD_PAUSE);
      st.playing = false;
      toast("Gute Nacht", 3000);
    } else {
      st.sleepMinutesLeft = (left + 59999) / 60000;
    }
  }
  bool music = st.hasTrack && st.playing;
  if (music || st.screen != ui::Screen::Player) lastMusic = now;
  int sbMin = STANDBY_MIN[cfg.standby];
  bool idle = sbMin > 0 && now - lastMusic > (uint32_t)sbMin * 60000 && now - lastInput > (uint32_t)sbMin * 60000 &&
              st.overlay == ui::Overlay::None;
  if (music) st.standby = false;
  else if (idle) st.standby = true;
  st.design = cfg.design;
  st.showViz = cfg.viz;
  UI_UNLOCK();

  uint8_t want = BRIGHT_LEVELS[cfg.bright];
  if (st.standby) want = min<uint8_t>(want, 2);
  brightTarget = want;
}

// ---- Setup / Loop -----------------------------------------------------------------------------
static void showMessage(const char* l1, const char* l2) {
  UI_LOCK();
  st.screen = ui::Screen::Message;
  st.line1 = l1;
  st.line2 = l2;
  UI_UNLOCK();
}

// Helligkeit sanft eine Stufe nach der anderen anfahren
static void updateBacklight() {
  static uint32_t lastStep = 0;
  uint8_t cur = backlight.level();
  if (cur == brightTarget || millis() - lastStep < 25) return;
  lastStep = millis();
  backlight.set(cur < brightTarget ? cur + 1 : cur - 1);
}

static void frame() {
  UI_LOCK();
  ui::draw(spr, st, millis());
  UI_UNLOCK();
  spr.pushSprite(0, 0);
  updateBacklight();
}

void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  pinMode(PIN_BUTTON_1, INPUT_PULLUP);
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);
  Serial.begin(115200);

  uiMutex = xSemaphoreCreateMutex();
  webMutex = xSemaphoreCreateMutex();
  cmdQueue = xQueueCreate(12, sizeof(Cmd));
  prefs.begin("spotify", false);
  loadSettings();

  backlight.begin();   // dunkel, bis das erste Bild steht
  lcd.init();
  applyRotation();
  spr.setColorDepth(16);
  spr.setPsram(true);
  if (!spr.createSprite(lcd.width(), lcd.height())) {
    spr.setPsram(false);
    spr.createSprite(lcd.width(), lcd.height());
  }

  showMessage("Spotify Display", FW_VERSION);
  frame();
  brightTarget = BRIGHT_LEVELS[cfg.bright];

  if (digitalRead(PIN_BUTTON_2) == LOW) {
    showMessage("Zurücksetzen?", "Taste 3 Sekunden halten");
    uint32_t t0 = millis();
    while (digitalRead(PIN_BUTTON_2) == LOW && millis() - t0 < 3000) { frame(); delay(16); }
    if (millis() - t0 >= 3000) {
      prefs.clear();
      loadSettings();
      applyRotation();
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
      configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");
      MDNS.begin("spotify-display");
      setupStaWeb();
      showMessage("Verbunden", ipText.c_str());
      xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 0);
    }
  }
  lastInput = lastMusic = millis();
}

// WLAN-Waechter: bei Verbindungsverlust neu verbinden, nach 10 min Neustart
static void wifiWatchdog() {
  static uint32_t lostSince = 0, lastTry = 0;
  if (apMode || otaActive) return;
  uint32_t now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    if (lostSince) {
      UI_LOCK();
      toast("WLAN wieder da", 1500);
      UI_UNLOCK();
    }
    lostSince = 0;
    return;
  }
  if (!lostSince) {
    lostSince = lastTry = now;
    UI_LOCK();
    toast("WLAN getrennt, verbinde neu…", 4000);
    UI_UNLOCK();
  }
  if (now - lastTry > 20000) { lastTry = now; WiFi.reconnect(); }
  if (now - lostSince > 10 * 60000UL) ESP.restart();
}

void loop() {
  static uint32_t lastFrame = 0;
  server.handleClient();
  if (apMode) dns.processNextRequest();

  if (st.screen == ui::Screen::Player) {
    handleEvents();
    updateTimeAndStandby();
    wifiWatchdog();
  }

  // im Standby reichen 10 Bilder pro Sekunde (spart Strom und Waerme)
  uint32_t interval = st.standby && st.overlay == ui::Overlay::None ? 100 : 30;
  if (millis() - lastFrame < interval) { delay(1); return; }
  lastFrame = millis();
  frame();
}
