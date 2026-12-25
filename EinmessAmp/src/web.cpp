#include "web.h"
#include <WebServer.h>
#include <WiFi.h>
#include <cstring>
#include <esp_heap_caps.h>
#include "store.h"

namespace web {
namespace {
WebServer server(80);
bool dirty = false, routes = false;
constexpr size_t MAX_UPLOAD = 128 * 1024;
char* upload = nullptr;
size_t uploadLen = 0;
bool uploadBad = false;

String escape(const char* s) {
  String o;
  for (; *s; s++) {
    if (*s == '<') o += "&lt;"; else if (*s == '>') o += "&gt;"; else if (*s == '&') o += "&amp;";
    else if (*s == '"') o += "&quot;"; else o += *s;
  }
  return o;
}
const char HEAD[] = R"(<!DOCTYPE html><html lang="de"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Einmess-Verstärker</title><style>body{font:16px/1.5 system-ui,sans-serif;background:#0e1216;color:#f1f4f6;max-width:34rem;margin:auto;padding:1rem}
h1{font-size:1.4rem}h2{font-size:1.1rem;margin:1.8rem 0 .3rem}p{margin:.3rem 0;color:#b4bfc7}form{display:flex;gap:.5rem;flex-wrap:wrap;margin:.5rem 0}
input{flex:1;min-width:0;font:inherit;color:inherit;background:#1c242b;border:1px solid #46545f;border-radius:6px;padding:.5rem}
button{font:inherit;background:#3fc1a5;color:#0e1216;border:0;border-radius:6px;padding:.5rem .9rem}a{color:#3fc1a5}.ok{color:#3fc1a5}</style>)";

void page(const String& body, int code = 200) { server.send(code, "text/html; charset=utf-8", String(HEAD) + body); }
void reply(const String& msg, int code = 200) { page("<p>" + msg + "</p><p><a href=\"/\">Zurück</a></p>", code); }

String uploadForm(const char* id, const char* title, const char* text, store::CurveId cid) {
  dsp::Curve c;
  bool have = store::loadCurve(cid, c);
  String s = String("<h2>") + title + "</h2><p>" + text + "</p><p" + (have ? " class=ok>Gespeichert." : ">Noch nichts gespeichert.") + "</p>";
  s += String("<form method=post enctype=multipart/form-data action=\"/kurve?id=") + id +
       "\"><input type=file name=f aria-label=\"" + title + "\" required><button>Hochladen</button></form>";
  if (have) s += String("<form method=post action=\"/kurve/weg?id=") + id + "\"><button>Löschen</button></form>";
  return s;
}

bool curveId(store::CurveId& id) {
  String s = server.arg("id");
  if (s == "mic") id = store::CurveId::MicCal;
  else if (s == "refmic") id = store::CurveId::RefMicCal;
  else if (s == "ref") id = store::CurveId::Reference;
  else return false;
  return true;
}

void index() {
  String s = "<h1>Einmess-Verstärker</h1>";
  s += uploadForm("refmic", "Kalibrierdatei des Referenzmikrofons", "Die Textdatei zur Seriennummer deines Sonarworks-Mikrofons.", store::CurveId::RefMicCal);
  s += uploadForm("ref", "Fertige Referenzmessung", "Nur nötig, wenn du die Referenz am PC gemessen hast (z. B. REW, Export als Text, Kalibrierdatei dort schon eingerechnet).", store::CurveId::Reference);
  s += uploadForm("mic", "Kalibrierdatei des Klinkenmikrofons", "Falls es schon eine hat. Sonst entsteht sie am Gerät unter „Mikrofon kalibrieren“.", store::CurveId::MicCal);
  s += "<h2>Profile</h2>";
  auto* p = new store::Profile;
  bool any = false;
  for (int i = 0; i < store::PROFILES; i++) {
    if (!store::loadProfile(i, *p)) continue;
    any = true;
    s += "<form method=post action=\"/name?slot=" + String(i) + "\"><input name=name maxlength=20 aria-label=\"Name von Profil " +
         String(i + 1) + "\" value=\"" + escape(p->name) + "\"><button>Umbenennen</button></form><p><a href=\"/messung.csv?slot=" +
         String(i) + "\">Messung herunterladen (CSV)</a></p>";
  }
  delete p;
  if (!any) s += "<p>Noch keine Profile. Starte am Gerät „Einmessen“.</p>";
  page(s);
}

void onUpload() {
  HTTPUpload& u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    free(upload);
    upload = (char*)heap_caps_malloc(MAX_UPLOAD, MALLOC_CAP_SPIRAM);
    uploadLen = 0;
    uploadBad = !upload;
  } else if (u.status == UPLOAD_FILE_WRITE) {
    if (uploadBad || uploadLen + u.currentSize > MAX_UPLOAD) { uploadBad = true; return; }
    memcpy(upload + uploadLen, u.buf, u.currentSize);
    uploadLen += u.currentSize;
  } else if (u.status == UPLOAD_FILE_ABORTED) {
    uploadBad = true;
  }
}

void saveUpload() {
  store::CurveId id;
  dsp::Curve c;
  int points = 0;
  if (upload && !uploadBad) points = dsp::parseCurve(upload, uploadLen, c);
  free(upload);
  upload = nullptr;
  if (!curveId(id)) return reply("Unbekannte Datei-Art.", 400);
  if (!points) return reply("Die Datei passt nicht. Erwartet wird eine Textdatei mit Frequenz und dB je Zeile, Frequenzen aufsteigend.", 400);
  dsp::normaliseAt1k(c);
  if (!store::saveCurve(id, c)) return reply("Speichern fehlgeschlagen.", 500);
  dirty = true;
  reply(String(points) + " Messpunkte gespeichert.");
}

int slotArg(store::Profile& p) {
  String a = server.arg("slot");
  int s = a.length() == 1 ? a[0] - '0' : -1;
  return s >= 0 && s < store::PROFILES && store::loadProfile(s, p) ? s : -1;
}

void rename() {
  auto* p = new store::Profile;
  int slot = slotArg(*p);
  String n = server.arg("name");
  n.trim();
  // An Zeichengrenze kürzen, damit keine halben Umlaute gespeichert werden
  size_t len = std::min((size_t)n.length(), sizeof p->name - 1);
  while (len < n.length() && len > 0 && ((uint8_t)n[len] & 0xC0) == 0x80) len--;
  bool ok = slot >= 0 && len > 0;
  if (ok) {
    memset(p->name, 0, sizeof p->name);
    memcpy(p->name, n.c_str(), len);
    ok = store::saveProfile(slot, *p);
  }
  delete p;
  if (ok) dirty = true;
  reply(ok ? "Name gespeichert." : "Das hat nicht geklappt. Ist ein Name eingetragen?", ok ? 200 : 400);
}

void csv() {
  auto* p = new store::Profile;
  if (slotArg(*p) < 0) { delete p; return reply("Profil nicht gefunden.", 404); }
  dsp::Curve eq[2];
  for (int c = 0; c < 2; c++) dsp::eqResponse(p->eq[c], eq[c]);
  String s = "Frequenz_Hz,Links_dB,Rechts_dB,Korrektur_Links_dB,Korrektur_Rechts_dB\n";
  s.reserve(12000);
  char b[80];
  for (int i = 0; i < dsp::GRID; i++) {
    snprintf(b, sizeof b, "%.1f,%.2f,%.2f,%.2f,%.2f\n", dsp::gridFreq(i), p->measured[0].level[i] / 100.0f,
             p->measured[1].level[i] / 100.0f, eq[0].db[i], eq[1].db[i]);
    s += b;
  }
  delete p;
  server.sendHeader("Content-Disposition", "attachment; filename=messung.csv");
  server.send(200, "text/csv", s);
}
}  // namespace

bool begin(const char* ssid, const char* pass) {
  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_AP) || !WiFi.softAP(ssid, pass, 1, 0, 2)) return false;
  if (!routes) {
    server.on("/", HTTP_GET, index);
    server.on("/kurve", HTTP_POST, saveUpload, onUpload);
    server.on("/kurve/weg", HTTP_POST, [] {
      store::CurveId id;
      if (curveId(id) && store::removeCurve(id)) { dirty = true; reply("Gelöscht."); }
      else reply("Nicht gefunden.", 404);
    });
    server.on("/name", HTTP_POST, rename);
    server.on("/messung.csv", HTTP_GET, csv);
    server.onNotFound([] { reply("Seite nicht gefunden.", 404); });
    routes = true;
  }
  server.begin();
  return true;
}
void handle() { server.handleClient(); }
bool changed() { bool d = dirty; dirty = false; return d; }
void end() {
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
}
}  // namespace web
