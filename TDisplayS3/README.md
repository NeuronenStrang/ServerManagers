# Projekte für den LilyGO T-Display-S3

- **[Dokumentation](Dokumentation/README.md)**: Entwicklung, Funktionsweise und komplette Einrichtungsanleitung
- [Spotify-Player](SpotifyPlayer/README.md): zeigt und steuert, was auf Spotify läuft
- [Rizz Bot](RizzBot/README.md): Roboter mit Anmachsprüchen und Rizz-O-Meter
- Game Server Status Monitor (diese Seite)

## Game Server Status Monitor

Ein kleines Live-Dashboard für deine Dedicated Server (ARK, Conan Exiles, Atlas
und alles andere, was die Steam-Query beantwortet). Der T-Display-S3 fragt die
Server übers WLAN ab und zeigt an:

- **Übersicht**: animierter Ring mit Spielerzahl (Farbe von grün bis rot je nach
  Auslastung), Karte, Ping, Spieler-Peak, Server-Version und ein Verlaufsgraph
  der letzten ~30 Minuten (rote Striche = Server war offline)
- **Spielerliste**: wer gerade online ist und wie lange, mit Spielzeit-Balken;
  bei vielen Spielern wird automatisch weitergeblättert
- Statuspunkt in der Kopfzeile (pulsierend grün = online, rot = offline),
  WLAN-Empfang, Akkustand und Punkte für alle Server unten

## Tasten

| Taste | kurz drücken | lang drücken |
|---|---|---|
| links (BOOT, GPIO0) | nächster Server | Helligkeit (hell / mittel / dunkel) |
| rechts (KEY, GPIO14) | Übersicht ↔ Spielerliste | Display aus / an |

## Einrichten

1. `ServerStatus/my_settings.example.h` nach `ServerStatus/my_settings.h`
   kopieren und WLAN-Name, Passwort und deine Server eintragen
   (`my_settings.h` wird von git ignoriert).
2. Als Port den **Query-Port** angeben, nicht den Spiel-Port. Bei ARK ist das
   der `QueryPort` aus dem Server Manager (Standard 27015). Der Port muss per
   UDP erreichbar sein. Steht der Server im selben Netz, nimm die LAN-IP.

### Mit PlatformIO (empfohlen)

```bash
cd TDisplayS3
pio run -e serverstatus -t upload
pio device monitor
```

### Mit der Arduino IDE

- Boardpaket **esp32 by Espressif** (Version 3.x) installieren
- Bibliothek **LovyanGFX** installieren
- `ServerStatus/ServerStatus.ino` öffnen, dann unter *Werkzeuge*:
  - Board: **ESP32S3 Dev Module**
  - USB CDC On Boot: **Enabled**
  - Flash Size: **16MB**
  - Partition Scheme: **16M Flash (3MB APP/9.9MB FATFS)**
  - PSRAM: **OPI PSRAM**

Klappt der Upload nicht: BOOT-Taste gedrückt halten, kurz RST drücken,
BOOT loslassen, dann hochladen.

## Anpassen

In `my_settings.h` kannst du außerdem festlegen:

- `SCREEN_ROTATION 3`: Bild um 180° drehen (USB auf der anderen Seite)
- `SERVER_CYCLE_MS 15000`: automatisch alle 15 s zum nächsten Server
- `POLL_INTERVAL_MS`: wie oft abgefragt wird (Standard 10 s)

## Dateien

| Datei | Inhalt |
|---|---|
| `ServerStatus/app.cpp` | Oberfläche, Tasten, Abfrage-Task |
| `ServerStatus/a2s.h` | Steam-A2S-Query (Info + Spieler, Challenge, Split-Pakete) |
| `ServerStatus/board.h` | Pins und Display-Treiber des T-Display-S3 |
| `ServerStatus/settings.h` | Standardwerte |
