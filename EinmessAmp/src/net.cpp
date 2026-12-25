#include "net.h"
#include <ESPmDNS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <atomic>
#include "api.h"
#include "state.h"
#include "webui.h"

namespace net {
namespace {
WebServer server(80);
enum class Mode { Off, Ap, Connecting, Home };
std::atomic<Mode> mode{Mode::Off};
std::atomic<bool> enabled{true}, restart{true};
bool apOn = false, serverOn = false, mdnsOn = false, updateOk = false;
const char* updateError = nullptr;
uint32_t since = 0, apOffAt = 0, lostAt = 0;
std::atomic<const char*> lastError{""};
String homeSsid, homePass;        // nur unter Lock ändern

// Schutz gegen Durchprobieren des Codes
int wrong = 0;
uint32_t lockedAt = 0;

bool authorised(int& code) {
  if (wrong >= 10) {
    if (millis() - lockedAt < 30000) { code = 429; return false; }
    wrong = 5;
  }
  String given = server.header("X-Code");
  bool ok;
  { Lock lock; ok = state.settings.wifiPass[0] && given == state.settings.wifiPass; }
  if (ok) { wrong = 0; return true; }
  if (given.length() && ++wrong >= 10) lockedAt = millis();
  code = 401;
  return false;
}
void sendJson(int code, const String& s) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", s);
}
void sendJson(const api::Reply& r) { sendJson(r.code, r.json); }
void denied(int code) { sendJson(api::error(code, code == 429 ? "Zu viele falsche Codes. Bitte 30 Sekunden warten." : "Der Code stimmt nicht.")); }

void onRequest() {
  int code;
  if (!server.uri().startsWith("/api/")) return server.send(404, "text/plain", "Nicht gefunden");
  if (!authorised(code)) return denied(code);
  api::Request r;
  r.method = server.method() == HTTP_GET ? "GET" : server.method() == HTTP_POST ? "POST" : "";
  r.path = server.uri();
  r.has = [](const char* n) { return server.hasArg(n); };
  r.arg = [](const char* n) { return server.arg(n); };
  sendJson(api::handle(r));
}

void mute(bool on) {
  Command c = {};
  c.type = Command::Mute;
  c.value = on;
  sendCommand(c);
}

void onUpdateData() {
  HTTPUpload& u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    int code;
    updateOk = false;
    updateError = nullptr;
    if (!authorised(code)) { updateError = "code"; return; }
    bool idle;
    { Lock lock; idle = state.screen.kind == Screen::Home; }
    if (!idle) { updateError = "Am Gerät ist gerade ein Menü oder eine Messung offen."; return; }
    String md5 = server.arg("md5");
    mute(true);        // beim Schreiben des Flash-Speichers setzt der Ton aus
    delay(150);
    if (md5.length() != 32 || !Update.begin(UPDATE_SIZE_UNKNOWN) || !Update.setMD5(md5.c_str())) updateError = "Update konnte nicht beginnen.";
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (!updateError && Update.write(u.buf, u.currentSize) != u.currentSize) updateError = "Schreiben fehlgeschlagen.";
  } else if (u.status == UPLOAD_FILE_END) {
    if (!updateError && !Update.end(true)) updateError = "Die Datei ist beschädigt oder passt nicht zum Gerät.";
    updateOk = !updateError;
  } else {
    updateError = "Übertragung abgebrochen.";
  }
  if (updateError && Update.isRunning()) Update.abort();
}
void onUpdateDone() {
  int code;
  if (!authorised(code)) return denied(code);
  if (!updateOk) {
    mute(false);
    return sendJson(api::error(400, updateError ? updateError : "Keine Datei erhalten."));
  }
  sendJson(200, "{\"ok\":true}");
  delay(500);
  ESP.restart();
}

void startServer() {
  if (serverOn) return;
  static const char* keep[] = {"X-Code"};
  server.collectHeaders(keep, 1);
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, "text/html; charset=utf-8", (const char*)webui, sizeof webui);
  });
  server.on("/api/info", HTTP_GET, [] { sendJson(200, api::info()); });
  server.on("/api/update", HTTP_POST, onUpdateDone, onUpdateData);
  server.onNotFound(onRequest);
  server.begin();
  serverOn = true;
}
void startAp() {
  if (apOn) return;
  WiFi.softAP(apName().c_str(), state.settings.wifiPass, 1, 0, 4);
  apOn = true;
}
void startMdns() {
  if (mdnsOn) return;
  if (!MDNS.begin((String("einmess-") + state.id).c_str())) return;
  MDNS.addService("einmess", "tcp", 80);
  MDNS.addServiceTxt("einmess", "tcp", "id", (const char*)state.id);
  mdnsOn = true;
}
void connectHome() {
  String s, p;
  { Lock lock; s = homeSsid; p = homePass; }
  WiFi.disconnect();
  WiFi.begin(s.c_str(), p.length() ? p.c_str() : nullptr);
  mode = Mode::Connecting;
  since = millis();
}

void tick() {
  uint32_t now = millis();
  if (restart.exchange(false)) {
    if (!enabled) {
      MDNS.end();
      mdnsOn = apOn = false;
      WiFi.softAPdisconnect(true);
      WiFi.disconnect();
      WiFi.mode(WIFI_OFF);
      mode = Mode::Off;
      return;
    }
    bool home;
    { Lock lock; home = homeSsid.length(); }
    // Läuft das eigene WLAN schon, bleibt es beim Wechsel an: die App bekommt so das Ergebnis mit
    if (home) {
      WiFi.mode(apOn ? WIFI_AP_STA : WIFI_STA);
      connectHome();
    } else {
      WiFi.disconnect();
      WiFi.mode(WIFI_AP);
      apOn = false;
      startAp();
      mode = Mode::Ap;
    }
    WiFi.setSleep(false);
    startServer();
    startMdns();
    apOffAt = 0;
  }
  switch (mode) {
    case Mode::Connecting:
      if (WiFi.status() == WL_CONNECTED) {
        mode = Mode::Home;
        lastError = "";
        lostAt = 0;
        if (apOn) apOffAt = now + 60000;
      } else if (now - since > 20000) {
        lastError = "Heim-WLAN nicht erreichbar oder Passwort falsch.";
        WiFi.disconnect();
        WiFi.mode(WIFI_AP_STA);
        startAp();
        mode = Mode::Ap;
        since = now;
      }
      break;
    case Mode::Home:
      if (apOn && (int32_t)(now - apOffAt) > 0) { WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); apOn = false; }
      if (WiFi.status() == WL_CONNECTED) lostAt = 0;
      else if (!lostAt) lostAt = now | 1;
      else if (now - lostAt > 15000) connectHome();
      break;
    case Mode::Ap: {
      // Heimnetz später erneut versuchen, aber niemanden aus dem eigenen WLAN werfen
      bool home;
      { Lock lock; home = homeSsid.length(); }
      if (home && now - since > 60000) { if (WiFi.softAPgetStationNum() == 0) connectHome(); else since = now; }
      break;
    }
    default: break;
  }
}

// Testzugang über USB: ">GET /api/state" oder ">POST /api/set?volume=-30"
void serialTick() {
  static String line;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch != '\n') { if (line.length() < 2000) line += ch; continue; }
    line.trim();
    if (line.startsWith(">")) {
      int sp = line.indexOf(' '), q = line.indexOf('?');
      String query = q < 0 ? "" : "&" + line.substring(q + 1) + "&";
      api::Request r;
      r.method = line.substring(1, sp);
      r.path = line.substring(sp + 1, q < 0 ? line.length() : q);
      r.has = [&](const char* n) { return query.indexOf(String("&") + n + "=") >= 0; };
      r.arg = [&](const char* n) {
        String k = String("&") + n + "=";
        int a = query.indexOf(k);
        if (a < 0) return String();
        a += k.length();
        return WebServer::urlDecode(query.substring(a, query.indexOf('&', a)));
      };
      api::Reply p = r.path == "/api/info" ? api::Reply{200, api::info()} : api::handle(r);
      Serial.printf("<%d ", p.code);
      Serial.println(p.json);
    }
    line = "";
  }
}

void task(void*) {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  {
    Lock lock;
    // Erst nach dem Start des Funkteils liefert esp_random echten Zufall
    if (!state.settings.wifiPass[0]) {
      snprintf(state.settings.wifiPass, sizeof state.settings.wifiPass, "%08lu", (unsigned long)(esp_random() % 100000000UL));
      store::save(state.settings);
    }
    store::loadWifi(homeSsid, homePass);
  }
  for (;;) {
    tick();
    if (mode != Mode::Off) server.handleClient();
    serialTick();
    delay(3);
  }
}
}  // namespace

String apName() { return String("Einmess-") + state.id; }
void begin() { xTaskCreatePinnedToCore(task, "net", 16 * 1024, nullptr, 2, nullptr, 0); }
void setEnabled(bool on) { enabled = on; restart = true; }
void joinHome(const String& s, const String& p) {
  { Lock lock; homeSsid = s; homePass = p; }
  store::saveWifi(s, p);
  lastError = "";
  mode = Mode::Connecting;
  since = millis();
  restart = true;
}
void forgetHome() {
  { Lock lock; homeSsid = homePass = ""; }
  store::saveWifi("", "");
  lastError = "";
  restart = true;
}
Status status() {
  Mode m = mode;
  static const char* const names[] = {"off", "ap", "connecting", "home"};
  Status s{names[(int)m], "", "", lastError};
  if (m == Mode::Ap) { s.ssid = apName(); s.ip = WiFi.softAPIP().toString(); }
  else if (m != Mode::Off) { Lock lock; s.ssid = homeSsid; s.ip = m == Mode::Home ? WiFi.localIP().toString() : String(); }
  return s;
}
String scan() {
  if (mode == Mode::Off) return "{\"done\":true,\"networks\":[]}";
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return "{\"done\":false,\"networks\":[]}";
  if (n < 0) {
    if (mode == Mode::Ap) WiFi.mode(WIFI_AP_STA);
    WiFi.scanNetworks(true);
    return "{\"done\":false,\"networks\":[]}";
  }
  String o = "{\"done\":true,\"networks\":[";
  for (int i = 0, k = 0; i < n && k < 20; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    s.replace("\\", "\\\\");
    s.replace("\"", "\\\"");
    if (k++) o += ',';
    o += "{\"ssid\":\"" + s + "\",\"rssi\":" + WiFi.RSSI(i) + ",\"open\":" + (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false") + "}";
  }
  WiFi.scanDelete();
  return o + "]}";
}
}  // namespace net
