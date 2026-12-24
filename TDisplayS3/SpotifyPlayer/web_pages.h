// HTML-Seiten fuer die Einrichtung im Browser
#pragma once
#include <Arduino.h>

static const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="de"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Spotify Display</title><style>
body{font-family:system-ui,sans-serif;background:#0b0b0f;color:#eee;margin:0;padding:20px;max-width:640px;margin:auto;line-height:1.5}
h1{color:#1ed760;font-size:1.5em;margin:.2em 0 .6em}h2{font-size:1.1em;margin:1.4em 0 .4em}
.card{background:#1b1b22;border-radius:14px;padding:16px 18px;margin:14px 0}
input,select{width:100%;box-sizing:border-box;padding:11px;border-radius:9px;border:1px solid #444;background:#0f0f14;color:#fff;font-size:1em;margin:4px 0 12px}
button,.btn{display:inline-block;background:#1ed760;color:#000;border:0;border-radius:99px;padding:11px 22px;font-weight:700;font-size:1em;text-decoration:none;cursor:pointer}
.sec{background:#333;color:#eee}.warn{color:#ffb35c}.ok{color:#1ed760}.err{color:#ff6b6b}
code{background:#000;padding:2px 6px;border-radius:5px;color:#1ed760;word-break:break-all}
ol{padding-left:1.2em}li{margin:.35em 0}small{color:#999}
</style></head><body>)HTML";

static const char PAGE_FOOT[] PROGMEM = "</body></html>";

static String htmlEscape(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '&') o += "&amp;";
    else if (c == '"') o += "&quot;";
    else o += c;
  }
  return o;
}

// Seite im Einrichtungs-WLAN: nur WLAN-Daten
static String pageWifi(const String& options, const String& note) {
  String p = FPSTR(PAGE_HEAD);
  p += "<h1>Spotify Display</h1>";
  if (note.length()) p += "<div class='card warn'>" + note + "</div>";
  p += R"HTML(<div class="card"><h2>1. WLAN verbinden</h2>
<form method="post" action="/wifi">
<label>Netzwerk</label><select name="ssid">)HTML";
  p += options;
  p += R"HTML(</select>
<label>…oder Name von Hand</label><input name="ssid2" placeholder="nur falls nicht in der Liste">
<label>Passwort</label><input name="pass" type="password">
<button>Speichern &amp; verbinden</button></form>
<p><small>Nur 2,4-GHz-WLANs werden unterstützt.</small></p></div>)HTML";
  p += FPSTR(PAGE_FOOT);
  return p;
}

static String pageSaved(const String& msg) {
  String p = FPSTR(PAGE_HEAD);
  p += "<h1>Spotify Display</h1><div class='card ok'>" + msg + "</div>";
  p += FPSTR(PAGE_FOOT);
  return p;
}

// Seite im Heimnetz: Spotify einrichten und anmelden
static String pageSpotify(const String& clientId, bool loggedIn, const String& authUrl,
                          const String& status, const String& ip) {
  String p = FPSTR(PAGE_HEAD);
  p += "<h1>Spotify Display</h1>";
  if (status.length()) p += "<div class='card'>" + status + "</div>";

  if (loggedIn) {
    p += "<div class='card'><p class='ok'><b>✔ Mit Spotify verbunden.</b></p>"
         "<p>Starte Musik in Spotify auf Handy oder PC, dann erscheint sie auf dem Display.</p>"
         "<form method='post' action='/logout'><button class='sec'>Abmelden</button></form></div>";
  } else {
    p += R"HTML(<div class="card"><h2>2. Spotify-App anlegen (einmalig)</h2><ol>
<li>Öffne <a class="ok" href="https://developer.spotify.com/dashboard" target="_blank">developer.spotify.com/dashboard</a> und melde dich mit deinem Spotify-Konto an.</li>
<li>Klicke <b>Create app</b>. Name und Beschreibung sind egal, z. B. „Display“.</li>
<li>Bei <b>Redirect URI</b> genau das eintragen und auf <b>Add</b> klicken:<br><code>http://127.0.0.1:8888/callback</code></li>
<li>Bei „Which API/SDKs“ <b>Web API</b> ankreuzen, Bedingungen akzeptieren, <b>Save</b>.</li>
<li>In der App unter <b>Settings</b> die <b>Client ID</b> kopieren und hier einfügen:</li></ol>
<form method="post" action="/clientid"><input name="cid" placeholder="Client ID" value=")HTML";
    p += htmlEscape(clientId);
    p += R"HTML("><button>Client ID speichern</button></form>
<p><small>Hinweis: Spotify verlangt für eigene Apps ein Premium-Konto beim Besitzer der App.</small></p></div>)HTML";

    if (clientId.length()) {
      p += R"HTML(<div class="card"><h2>3. Anmelden</h2><ol>
<li><a class="btn" href=")HTML";
      p += htmlEscape(authUrl);
      p += R"HTML(" target="_blank">Mit Spotify anmelden</a></li>
<li>Nach dem Bestätigen landest du auf einer <b>Fehlerseite</b> („Seite nicht erreichbar“). <b>Das ist richtig so!</b></li>
<li>Kopiere die <b>komplette Adresse</b> aus der Adresszeile dieser Fehlerseite (sie beginnt mit <code>http://127.0.0.1:8888/callback?code=</code>) und füge sie hier ein:</li></ol>
<form method="post" action="/code"><input name="code" placeholder="http://127.0.0.1:8888/callback?code=..." autocomplete="off">
<button>Verbinden</button></form></div>)HTML";
    }
  }

  p += "<div class='card'><h2>Sonstiges</h2><p><small>Adresse dieses Geräts: <code>http://" + ip +
       "</code></small></p><form method='post' action='/reset' onsubmit=\"return confirm('Alles löschen (WLAN + Spotify)?')\">"
       "<button class='sec'>Alles zurücksetzen</button></form></div>";
  p += FPSTR(PAGE_FOOT);
  return p;
}

// Update per WLAN: neue Firmware-Datei hochladen
inline String pageUpdate(bool allowed, const char* version) {
  String s = FPSTR(PAGE_HEAD);
  s += "<h1>Spotify Display</h1><div class='card'><h2>Update per WLAN</h2>";
  s += "<p>Installierte Version: <b>" + String(version) + "</b></p>";
  if (!allowed) {
    s += "<p class='warn'>Zuerst am Display freigeben: beide Tasten halten → Menü → "
         "„Update per WLAN“ → rechte Taste. Danach diese Seite neu laden.</p>";
  } else {
    s += "<p>Wähle die Datei <b>SpotifyPlayer-update-0x10000.bin</b> und klicke auf Installieren. "
         "WLAN und Spotify-Login bleiben erhalten.</p>"
         "<form method='POST' action='/update' enctype='multipart/form-data' "
         "onsubmit=\"this.querySelector('button').disabled=true;this.querySelector('button').innerText='Lädt hoch…'\">"
         "<input type='file' name='fw' accept='.bin' required><br><br>"
         "<button type='submit'>Installieren</button></form>";
  }
  s += "</div><p><a href='/'>Zurück</a></p>";
  s += FPSTR(PAGE_FOOT);
  return s;
}

