// Handy-Seite über eigenes WLAN: Kalibrierdateien laden, Profile benennen, Messung herunterladen.
#pragma once
namespace web {
bool begin(const char* ssid, const char* pass);
void handle();
bool changed();   // true, wenn seit dem letzten Aufruf etwas gespeichert wurde
void end();
}
