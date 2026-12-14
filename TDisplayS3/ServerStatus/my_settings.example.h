// Kopiere diese Datei nach "my_settings.h" und trage deine Daten ein.
// my_settings.h wird von git ignoriert, dein WLAN-Passwort bleibt also lokal.
#pragma once

#define WIFI_SSID "MeinWLAN"
#define WIFI_PASS "geheim"

// { Anzeigename, IP oder Hostname, Steam Query Port }
static const ServerConfig SERVERS[] = {
  { "ARK Island",   "192.168.1.50", 27015 },
  { "ARK Valguero", "192.168.1.50", 27017 },
};

// Optional:
// #define POLL_INTERVAL_MS 10000   // Abfrage-Intervall pro Durchlauf
// #define SCREEN_ROTATION  3       // Bild um 180 Grad drehen
// #define SERVER_CYCLE_MS  15000   // automatisch durch die Server blaettern
