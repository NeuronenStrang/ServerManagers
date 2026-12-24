// Spotify Web API Client: Login per PKCE (ohne Client Secret), Token-Erneuerung,
// Player-Status abfragen, Steuerbefehle und Albumcover laden.
#pragma once

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_random.h>
#include <esp_heap_caps.h>
#include <mbedtls/sha256.h>
#include <vector>
#include "root_cas.h"

static const char* SPOTIFY_REDIRECT_URI = "http://127.0.0.1:8888/callback";
static const char* SPOTIFY_SCOPES =
    "user-read-playback-state user-modify-playback-state user-read-currently-playing "
    "user-library-read user-library-modify";

struct PlayerInfo {
  bool hasTrack = false;
  bool playing = false;
  bool isEpisode = false;
  String id, title, artist, album, device, coverUrl;
  uint32_t durationMs = 0, progressMs = 0;
  int volume = -1;
  bool supportsVolume = true;
  bool shuffle = false;
  int repeat = 0;   // 0 aus, 1 Playlist/Album, 2 Song
  int coverWidth = 0;
  String coverUrlAlt;
  String uri() const { return String(isEpisode ? "spotify:episode:" : "spotify:track:") + id; }
};

struct DeviceInfo {
  String id, name, type;
  bool active = false;
};

struct QueueItem {
  String title, artist;
};

// Sammelt eine HTTP-Antwort in einem wachsenden PSRAM-Puffer.
struct PsramSink : public Stream {
  uint8_t* buf = nullptr;
  size_t len = 0, cap = 0;
  bool failed = false;
  static constexpr size_t LIMIT = 900 * 1024;
  explicit PsramSink(int expected) { if (expected > 0 && (size_t)expected <= LIMIT) reserve(expected); }
  bool reserve(size_t want) {
    if (want <= cap) return true;
    if (want > LIMIT) return false;
    size_t c = cap ? cap : 64 * 1024;
    while (c < want) c *= 2;
    if (c > LIMIT) c = LIMIT;
    uint8_t* nb = (uint8_t*)ps_realloc(buf, c);
    if (!nb) return false;
    buf = nb;
    cap = c;
    return true;
  }
  size_t write(const uint8_t* data, size_t n) override {
    if (failed || !reserve(len + n)) { failed = true; return 0; }
    memcpy(buf + len, data, n);
    len += n;
    return n;
  }
  size_t write(uint8_t b) override { return write(&b, 1); }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};

class SpotifyClient {
public:
  // Ergebnis-Codes fuer Befehle
  static constexpr int OK = 0, NO_DEVICE = 1, PREMIUM = 2, NET_ERROR = 3, AUTH = 4;

  void begin(Preferences* prefs) {
    _prefs = prefs;
    _clientId = prefs->getString("cid", "");
    _refreshToken = prefs->getString("rt", "");
    _verifier = prefs->getString("ver", "");
    _scope = prefs->getString("scope", "");
    _api.setCACert(SPOTIFY_ROOT_CAS);
    _acc.setCACert(SPOTIFY_ROOT_CAS);
    _img.setInsecure();   // Albumcover sind oeffentlich, hier wird nichts Geheimes uebertragen
    _api.setHandshakeTimeout(15);
    _acc.setHandshakeTimeout(15);
    _img.setHandshakeTimeout(15);
  }

  // true, wenn ein Zertifikat nicht geprueft werden konnte und ohne Pruefung verbunden wird
  bool unverified() const { return _unverified; }

  const String& clientId() const { return _clientId; }
  bool hasClientId() const { return _clientId.length() > 0; }
  bool loggedIn() const { return _refreshToken.length() > 0; }
  const String& lastError() const { return _lastError; }
  // true, wenn der Login aelter ist als die Like-Funktion (dann einmal neu anmelden)
  bool missingLibraryScope() const { return loggedIn() && _scope.length() && _scope.indexOf("user-library-modify") < 0; }

  void setClientId(const String& id) {
    _clientId = id;
    _clientId.trim();
    _prefs->putString("cid", _clientId);
    logout();
  }

  void logout() {
    _refreshToken = "";
    _accessToken = "";
    _scope = "";
    _prefs->remove("rt");
    _prefs->remove("scope");
  }

  // Erzeugt den Anmelde-Link (PKCE). Der Verifier wird gespeichert, damit ein
  // Neustart zwischen Login und Code-Eingabe nichts kaputt macht.
  String makeAuthUrl() {
    if (_verifier.length() < 43) {
      _verifier = randomString(64);
      _prefs->putString("ver", _verifier);
    }
    uint8_t hash[32];
    mbedtls_sha256((const unsigned char*)_verifier.c_str(), _verifier.length(), hash, 0);
    String url = "https://accounts.spotify.com/authorize?response_type=code";
    url += "&client_id=" + urlEncode(_clientId);
    url += "&redirect_uri=" + urlEncode(SPOTIFY_REDIRECT_URI);
    url += "&scope=" + urlEncode(SPOTIFY_SCOPES);
    url += "&code_challenge_method=S256&code_challenge=" + base64url(hash, 32);
    return url;
  }

  // Nimmt die komplette Adresse nach dem Login (oder nur den Code) entgegen.
  bool exchangeCode(String input) {
    input.trim();
    String code = input;
    int i = input.indexOf("code=");
    if (i >= 0) {
      code = input.substring(i + 5);
      int amp = code.indexOf('&');
      if (amp >= 0) code = code.substring(0, amp);
    }
    if (input.indexOf("error=") >= 0) {
      _lastError = "Spotify hat die Anmeldung abgelehnt (" + input.substring(input.indexOf("error=") + 6) + ")";
      return false;
    }
    if (code.length() < 20) {
      _lastError = "In der eingefügten Adresse wurde kein Code gefunden.";
      return false;
    }
    String body = "grant_type=authorization_code&code=" + urlEncode(code) +
                  "&redirect_uri=" + urlEncode(SPOTIFY_REDIRECT_URI) +
                  "&client_id=" + urlEncode(_clientId) +
                  "&code_verifier=" + urlEncode(_verifier);
    bool ok = tokenRequest(body);
    if (ok) {
      _verifier = "";           // fuer den naechsten Login einen neuen erzeugen
      _prefs->remove("ver");
    }
    return ok;
  }

  // Liest den aktuellen Player-Zustand. Rueckgabe: HTTP-Code (200, 204, ...) oder <0.
  int getPlayer(PlayerInfo& out) {
    if (!ensureToken()) return 401;
    HTTPClient http;
    prepare(http, _api, "https://api.spotify.com/v1/me/player?market=from_token&additional_types=episode");
    int code = http.GET();
    if (code <= 0) {
      http.end();
      if (!handleTlsError(_api)) return code;
      prepare(http, _api, "https://api.spotify.com/v1/me/player?market=from_token&additional_types=episode");
      code = http.GET();
    }
    if (code == 200) {
      String body = http.getString();
      http.end();
      if (!parsePlayer(body, out)) return -2;
    } else {
      if (code == 429) _retryAfter = http.header("Retry-After").toInt();
      http.end();
      if (code == 401) _accessToken = "";
      if (code == 204) out = PlayerInfo();
    }
    return code;
  }

  int retryAfterSeconds() const { return _retryAfter > 0 ? _retryAfter : 10; }

  // method: "PUT"/"POST", path z.B. "/me/player/next"
  int command(const char* method, const String& path, const String& body = String()) {
    if (!ensureToken()) return AUTH;
    int code = -1;
    for (int attempt = 0; attempt < 2; attempt++) {
      HTTPClient http;
      prepare(http, _api, "https://api.spotify.com/v1" + path);
      if (body.length()) {
        http.addHeader("Content-Type", "application/json");
        code = http.sendRequest(method, body);
      } else {
        http.addHeader("Content-Length", "0");
        code = http.sendRequest(method, (uint8_t*)nullptr, 0);
      }
      http.end();
      if (code > 0 || !handleTlsError(_api)) break;
    }
    _lastCode = code;
    if (code >= 200 && code < 300) return OK;
    if (code == 401) { _accessToken = ""; return AUTH; }
    if (code == 403) return PREMIUM;
    if (code == 404) return NO_DEVICE;
    return NET_ERROR;
  }

  int lastCode() const { return _lastCode; }

  int setVolume(int v) { return command("PUT", "/me/player/volume?volume_percent=" + String(constrain(v, 0, 100))); }
  int setShuffle(bool on) { return command("PUT", String("/me/player/shuffle?state=") + (on ? "true" : "false")); }
  int setRepeat(int mode) {
    static const char* M[] = {"off", "context", "track"};
    return command("PUT", String("/me/player/repeat?state=") + M[mode % 3]);
  }
  int transfer(const String& deviceId) {
    return command("PUT", "/me/player", "{\"device_ids\":[\"" + deviceId + "\"],\"play\":true}");
  }

  // Lieblingssongs (seit 2026: /me/library mit Spotify-URIs)
  int setLiked(const String& uri, bool like) {
    const char* m = like ? "PUT" : "DELETE";
    int r = command(m, "/me/library?uris=" + urlEncode(uri));
    if (r != OK && _lastCode == 400) r = command(m, "/me/library", "{\"uris\":[\"" + uri + "\"]}");
    return r;
  }

  // 1 = gespeichert, 0 = nicht gespeichert, -1 = unbekannt
  int isLiked(const String& uri) {
    String body;
    if (getJson("/me/library/contains?uris=" + urlEncode(uri), body) != 200) return -1;
    JsonDocument doc;
    if (deserializeJson(doc, body) || !doc.is<JsonArray>() || doc.size() == 0) return -1;
    return doc[0].as<bool>() ? 1 : 0;
  }

  bool getDevices(std::vector<DeviceInfo>& out) {
    String body;
    if (getJson("/me/player/devices", body) != 200) return false;
    JsonDocument doc;
    if (deserializeJson(doc, body)) return false;
    out.clear();
    for (JsonObject d : doc["devices"].as<JsonArray>()) {
      DeviceInfo di;
      di.id = d["id"] | "";
      di.name = d["name"] | "";
      di.type = d["type"] | "";
      di.active = d["is_active"] | false;
      if (di.id.length()) out.push_back(di);
    }
    return true;
  }

  bool getQueue(std::vector<QueueItem>& out, size_t maxItems = 20) {
    String body;
    if (getJson("/me/player/queue", body) != 200) return false;
    JsonDocument filter;
    filter["queue"][0]["name"] = true;
    filter["queue"][0]["artists"][0]["name"] = true;
    filter["queue"][0]["show"]["name"] = true;
    JsonDocument doc;
    if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return false;
    out.clear();
    for (JsonObject q : doc["queue"].as<JsonArray>()) {
      if (out.size() >= maxItems) break;
      QueueItem it;
      it.title = q["name"] | "";
      it.artist = q["artists"][0]["name"] | (q["show"]["name"] | "");
      out.push_back(it);
    }
    return true;
  }

  // Laedt ein Bild komplett in den Speicher (PSRAM). Aufrufer gibt mit free() frei.
  // Laedt ein Bild komplett in den PSRAM. writeToStream versteht auch
  // "chunked" Antworten; danach wird geprueft, ob das JPEG vollstaendig ist.
  bool download(const String& url, uint8_t*& buf, size_t& len) {
    buf = nullptr;
    len = 0;
    HTTPClient http;
    http.setReuse(true);
    http.setTimeout(8000);
    if (!http.begin(_img, url)) return false;
    int code = http.GET();
    if (code != 200) { http.end(); return false; }
    PsramSink sink(http.getSize());
    int n = http.writeToStream(&sink);
    http.end();
    if (n <= 0 || sink.failed || !sink.buf || sink.len < 64) { free(sink.buf); return false; }
    // Ein vollstaendiges JPEG beginnt mit FF D8 und endet mit FF D9
    bool complete = sink.buf[0] == 0xFF && sink.buf[1] == 0xD8;
    bool end = false;
    for (size_t i = sink.len - 2; complete && i + 16 > sink.len && i > 2; i--)
      if (sink.buf[i] == 0xFF && sink.buf[i + 1] == 0xD9) { end = true; break; }
    if (!complete || !end) { free(sink.buf); return false; }
    buf = sink.buf;
    len = sink.len;
    return true;
  }

private:
  // Merkt sich den TLS-Fehler. Bei einem Zertifikatsproblem wird auf eine
  // ungepruefte Verbindung umgeschaltet. Rueckgabe: true = nochmal versuchen.
  bool handleTlsError(NetworkClientSecure& c) {
    char buf[96] = {0};
    int err = c.lastError(buf, sizeof(buf));
    _tlsError = String(buf) + " (" + String(err) + ")";
    Serial.printf("TLS-Fehler: %s\n", _tlsError.c_str());
    if (err == -0x2700 /* MBEDTLS_ERR_X509_CERT_VERIFY_FAILED */) {
      c.setInsecure();
      _unverified = true;
      return true;
    }
    return err != 0;   // anderer TLS-Fehler: einmal neu versuchen
  }

  int getJson(const String& path, String& body) {
    if (!ensureToken()) return 401;
    int code = -1;
    for (int attempt = 0; attempt < 2; attempt++) {
      HTTPClient http;
      prepare(http, _api, "https://api.spotify.com/v1" + path);
      code = http.GET();
      if (code == 200) body = http.getString();
      http.end();
      if (code > 0 || !handleTlsError(_api)) break;
    }
    if (code == 401) _accessToken = "";
    return code;
  }

  void prepare(HTTPClient& http, NetworkClientSecure& client, const String& url) {
    http.setReuse(true);
    http.setTimeout(6000);
    http.setConnectTimeout(6000);
    http.begin(client, url);
    http.addHeader("Authorization", "Bearer " + _accessToken);
    static const char* keys[] = {"Retry-After"};
    http.collectHeaders(keys, 1);
  }

  bool ensureToken() {
    if (!loggedIn()) return false;
    if (_accessToken.length() && (int32_t)(_tokenExpires - millis()) > 60000) return true;
    String body = "grant_type=refresh_token&refresh_token=" + urlEncode(_refreshToken) +
                  "&client_id=" + urlEncode(_clientId);
    return tokenRequest(body);
  }

  bool tokenRequest(const String& body) {
    int code = -1;
    String resp;
    for (int attempt = 0; attempt < 3; attempt++) {
      HTTPClient http;
      http.setTimeout(10000);
      http.setConnectTimeout(10000);
      http.begin(_acc, "https://accounts.spotify.com/api/token");
      http.addHeader("Content-Type", "application/x-www-form-urlencoded");
      code = http.POST(body);
      resp = code > 0 ? http.getString() : String();
      http.end();
      if (code > 0 || !handleTlsError(_acc)) break;
    }

    JsonDocument doc;
    if (code <= 0 || deserializeJson(doc, resp)) {
      _lastError = "Keine Verbindung zu Spotify (" + String(code) + ")";
      if (_tlsError.length()) _lastError += ": " + _tlsError;
      _lastError += " [RAM frei: " + String(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024) +
                    " KB, groesster Block: " + String(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024) + " KB]";
      return false;
    }
    if (code != 200) {
      String err = doc["error"] | "";
      String desc = doc["error_description"] | "";
      _lastError = "Spotify: " + err + (desc.length() ? " - " + desc : "");
      // Ungueltiger Login -> neu anmelden lassen
      if (err == "invalid_grant" || err == "invalid_client") logout();
      return false;
    }
    _accessToken = doc["access_token"] | "";
    _tokenExpires = millis() + (uint32_t)(doc["expires_in"] | 3600) * 1000;
    String sc = doc["scope"] | "";
    if (sc.length() && sc != _scope) { _scope = sc; _prefs->putString("scope", sc); }
    String rt = doc["refresh_token"] | "";
    if (rt.length() && rt != _refreshToken) {   // Spotify tauscht den Refresh-Token aus
      _refreshToken = rt;
      _prefs->putString("rt", rt);
    }
    _lastError = "";
    return _accessToken.length() > 0;
  }

  static bool parsePlayer(const String& body, PlayerInfo& out) {
    JsonDocument filter;
    filter["is_playing"] = true;
    filter["progress_ms"] = true;
    filter["currently_playing_type"] = true;
    filter["device"]["name"] = true;
    filter["device"]["volume_percent"] = true;
    filter["device"]["supports_volume"] = true;
    filter["shuffle_state"] = true;
    filter["repeat_state"] = true;
    filter["item"]["id"] = true;
    filter["item"]["name"] = true;
    filter["item"]["duration_ms"] = true;
    filter["item"]["artists"][0]["name"] = true;
    filter["item"]["album"]["name"] = true;
    filter["item"]["album"]["images"][0]["url"] = true;
    filter["item"]["album"]["images"][0]["width"] = true;
    filter["item"]["show"]["name"] = true;
    filter["item"]["show"]["publisher"] = true;
    filter["item"]["images"][0]["url"] = true;
    filter["item"]["images"][0]["width"] = true;

    JsonDocument doc;
    if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return false;

    out = PlayerInfo();
    out.playing = doc["is_playing"] | false;
    out.progressMs = doc["progress_ms"] | 0;
    out.device = doc["device"]["name"] | "";
    out.volume = doc["device"]["volume_percent"] | -1;
    out.supportsVolume = doc["device"]["supports_volume"] | true;
    out.shuffle = doc["shuffle_state"] | false;
    String rep = doc["repeat_state"] | "off";
    out.repeat = rep == "track" ? 2 : rep == "context" ? 1 : 0;
    JsonObject item = doc["item"];
    if (item.isNull()) return true;   // z.B. Werbung oder unbekannter Inhalt

    out.hasTrack = true;
    out.id = item["id"] | "";
    out.title = item["name"] | "";
    out.durationMs = item["duration_ms"] | 0;
    out.isEpisode = String(doc["currently_playing_type"] | "") == "episode";

    JsonArray images;
    if (out.isEpisode) {
      out.artist = item["show"]["publisher"] | "";
      out.album = item["show"]["name"] | "";
      images = item["images"];
    } else {
      int n = 0;
      for (JsonObject a : item["artists"].as<JsonArray>()) {
        if (n++ == 2) { out.artist += ", ..."; break; }
        if (out.artist.length()) out.artist += ", ";
        out.artist += a["name"] | "";
      }
      out.album = item["album"]["name"] | "";
      images = item["album"]["images"];
    }
    // kleinstes Bild, das mindestens 150 px breit ist
    int best = 1 << 30;
    for (JsonObject img : images) {
      int w = img["width"] | 0;
      if (w >= 150 && w < best) { best = w; out.coverUrl = img["url"] | ""; out.coverWidth = w; }
    }
    if (out.coverUrl.isEmpty() && images.size()) {
      out.coverUrl = images[0]["url"] | "";
      out.coverWidth = images[0]["width"] | 0;
    }
    // Ersatz, falls sich das erste Bild nicht dekodieren laesst (andere Groesse)
    for (JsonObject img : images) {
      String u = img["url"] | "";
      if (u.length() && u != out.coverUrl) { out.coverUrlAlt = u; break; }
    }
    return true;
  }

  static String randomString(int n) {
    static const char cs[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    String s;
    for (int i = 0; i < n; i++) s += cs[esp_random() % (sizeof(cs) - 1)];
    return s;
  }

  static String base64url(const uint8_t* d, size_t n) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    String s;
    for (size_t i = 0; i < n; i += 3) {
      uint32_t v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
      s += t[(v >> 18) & 63];
      s += t[(v >> 12) & 63];
      if (i + 1 < n) s += t[(v >> 6) & 63];
      if (i + 2 < n) s += t[v & 63];
    }
    return s;
  }

public:
  static String urlEncode(const String& in) {
    String out;
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < in.length(); i++) {
      uint8_t c = in[i];
      if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
      else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
  }

private:
  Preferences* _prefs = nullptr;
  NetworkClientSecure _api, _img, _acc;
  String _clientId, _refreshToken, _accessToken, _verifier, _lastError;
  uint32_t _tokenExpires = 0;
  String _tlsError, _scope;
  int _lastCode = 0;
  bool _unverified = false;
  int _retryAfter = 0;
};
