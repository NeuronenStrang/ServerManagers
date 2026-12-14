// ============================================================================
//  Einstellungen
//
//  Kopiere "my_settings.example.h" nach "my_settings.h" (wird von git
//  ignoriert) und trage dort WLAN und Server ein. So landet dein WLAN-Passwort
//  nie im Repository. Ohne my_settings.h werden die Beispielwerte unten benutzt.
// ============================================================================
#pragma once
#include <stdint.h>

struct ServerConfig {
  const char* label;      // kurzer Name fuer die Anzeige
  const char* host;       // IP oder Hostname des Servers
  uint16_t    queryPort;  // Steam Query Port (ARK: meist 27015)
};

#if __has_include("my_settings.h")
  #include "my_settings.h"
#else
  // ---- Beispielwerte (kopieren nach my_settings.h und anpassen) -------------
  #define WIFI_SSID "MeinWLAN"
  #define WIFI_PASS "geheim"

  static const ServerConfig SERVERS[] = {
    { "ARK Island",   "192.168.1.50", 27015 },
    { "ARK Valguero", "192.168.1.50", 27017 },
    { "Conan",        "192.168.1.51", 27015 },
  };
  // --------------------------------------------------------------------------
#endif

// Optionale Werte (koennen in my_settings.h ueberschrieben werden)
#ifndef POLL_INTERVAL_MS
  #define POLL_INTERVAL_MS 10000   // wie oft jeder Server abgefragt wird
#endif
#ifndef QUERY_TIMEOUT_MS
  #define QUERY_TIMEOUT_MS 1500
#endif
#ifndef SCREEN_ROTATION
  #define SCREEN_ROTATION 1        // 1 oder 3 (Querformat, USB links/rechts)
#endif
#ifndef SERVER_CYCLE_MS
  #define SERVER_CYCLE_MS 0        // >0: automatisch alle X ms zum naechsten Server
#endif
