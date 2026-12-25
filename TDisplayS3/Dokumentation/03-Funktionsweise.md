# 3. Funktionsweise

## Das Gesamtbild

```
 ┌──────────────┐   WLAN    ┌────────────┐  Internet  ┌──────────────────┐
 │  T-Display   │◄─────────►│   Router   │◄──────────►│  Spotify Web API │
 │  -S3 (ESP32) │           └────────────┘            │  api.spotify.com │
 └──────┬───────┘                                     └────────┬─────────┘
        │ zeigt an / steuert                                   │ steuert
        ▼                                                      ▼
   Display + Tasten                               Handy / PC / Lautsprecher,
                                                  auf dem Spotify spielt
```

Das Display fragt etwa jede Sekunde bei Spotify nach, was gerade läuft.
Drückst du eine Taste, schickt es den passenden Befehl an Spotify. Spotify
gibt ihn an das Gerät weiter, auf dem die Musik tatsächlich spielt.

## Hardware

| Bauteil | Details |
|---|---|
| Chip | ESP32-S3, 2 Kerne, 240 MHz, WLAN und Bluetooth LE |
| Speicher | 16 MB Flash, 8 MB PSRAM (Arbeitsspeicher für Bilder) |
| Display | 1,9", 170 × 320 Pixel, Treiber ST7789, 8-Bit-Parallelbus |
| Beleuchtung | LED-Treiber AW9364 an GPIO 38, 16 Stufen per Impulszählung |
| Tasten | links GPIO 0 (auch BOOT), rechts GPIO 14, Reset an der Seite |
| Strom | GPIO 15 muss eingeschaltet werden, damit das Display Strom bekommt |

## Software-Bausteine

Geschrieben in C++ mit dem **Arduino-Framework für ESP32** (Version 3.0.7).

| Bibliothek | Wofür |
|---|---|
| LovyanGFX 1.2.7 | schnelle Grafik, Schriften, JPEG-Anzeige |
| ArduinoJson 7 | Antworten von Spotify auslesen |
| WebServer, DNSServer | Einrichtungs- und Steuerungsseite im Browser |
| Preferences | Einstellungen und Anmeldung dauerhaft speichern |
| Update | Firmware-Update per WLAN |

## Aufbau des Codes (`SpotifyPlayer/`)

| Datei | Inhalt |
|---|---|
| `SpotifyPlayer.ino` | Einstiegspunkt, ruft nur `app.cpp` auf |
| `app.cpp` | Hauptprogramm: Start, WLAN, Tasten, Menü, Hintergrund-Task für Spotify, Webserver, Update |
| `spotify.h` | Spotify-Anmeldung (PKCE), Token erneuern, alle Befehle, Cover-Download |
| `player_ui.h` | alles, was gezeichnet wird: 4 Designs, Menü, Listen, Lautstärke, Meldungen |
| `board.h` | Display-Treiber und Helligkeitssteuerung für den T-Display-S3 |
| `web_pages.h` | HTML-Seiten für Einrichtung, Spotify-Login und Update |
| `root_cas.h` | Stammzertifikate für die sichere Verbindung zu Spotify |

## Ablauf im Programm

**Zwei Kerne arbeiten parallel:**

- **Kern 1 (Oberfläche):** Zeichnet etwa 30 Bilder pro Sekunde in einen
  Zwischenspeicher im PSRAM und schiebt ihn aufs Display. Liest die Tasten.
  So läuft die Anzeige immer flüssig, auch wenn das Internet langsam ist.
- **Kern 0 (Netzwerk):** Fragt Spotify ab, lädt Cover, führt Befehle aus.
  Ergebnisse gibt er an die Oberfläche weiter.

**Start:**
1. Helligkeit aus, Display einschalten, erstes Bild zeichnen, dann sanft
   einblenden.
2. Gespeicherte Einstellungen laden.
3. Ist kein WLAN gespeichert: eigenes WLAN „Spotify-Display“ öffnen und
   QR-Code zeigen (Einrichtungsmodus).
4. Sonst mit dem WLAN verbinden, Uhrzeit aus dem Internet holen.
5. Ist kein Spotify-Login gespeichert: Adresse der Einrichtungsseite zeigen.
6. Sonst normal starten.

## Die Spotify-Anmeldung (PKCE)

1. Das Display erzeugt einen zufälligen Geheimwert und daraus einen
   Prüfwert.
2. Im Browser meldest du dich bei Spotify an. Spotify leitet danach auf
   `http://127.0.0.1:8888/callback?code=…` weiter. Diese Seite gibt es
   nicht, deshalb die „Fehlerseite“. Wichtig ist nur der `code` in der
   Adresse.
3. Du kopierst die Adresse in die Seite des Displays. Das Display tauscht den
   Code zusammen mit dem Geheimwert gegen einen Zugangsschlüssel.
4. Der Schlüssel läuft nach einer Stunde ab und wird automatisch erneuert.
   Der Erneuerungsschlüssel liegt nur im Speicher des Boards.

## Cover

1. Spotify liefert mehrere Cover-Größen. Das Display nimmt eine passende
   (meist 300 × 300) und lädt sie in den PSRAM.
2. Prüfung: Fängt die Datei mit der JPEG-Startmarkierung an und endet sie mit
   der Endmarkierung? Ist es kein „progressives“ JPEG (das kann der Decoder
   nicht)?
3. Das Bild wird auf 150 × 150 Pixel skaliert und gespeichert.
4. Bei einem Fehler: bis zu 4 Versuche, dabei auch die andere Größe. Bis
   dahin bleibt das alte Cover stehen.

## Speicheraufteilung (Flash)

| Adresse | Inhalt |
|---|---|
| `0x0` | Bootloader |
| `0x8000` | Partitionstabelle |
| `0x9000` | NVS: Einstellungen, WLAN, Spotify-Login |
| `0xe000` | otadata: welche App-Hälfte gestartet wird |
| `0x10000` | App-Platz 1 (3 MB) |
| `0x310000` | App-Platz 2 (3 MB), für Updates per WLAN |
| danach | Dateisystem (ungenutzt) |

Bei einem Update per WLAN wird die neue Version in den jeweils freien Platz
geschrieben und danach umgeschaltet. Darum braucht man beim Flashen per Kabel
an `0x10000` auch die Datei für `0xe000`, damit sicher wieder Platz 1
gestartet wird.

## Sicherheit und Datenschutz

- WLAN-Passwort und Spotify-Schlüssel liegen **nur** auf dem Board, nicht im
  Code und nicht auf GitHub.
- Es gibt kein geheimes App-Passwort (Client Secret), nur die öffentliche
  Client ID.
- Update per WLAN ist nur 10 Minuten nach Freigabe am Gerät selbst möglich.
- „Alles zurücksetzen“ (rechte Taste beim Start 3 s halten) löscht alle
  gespeicherten Daten.

## Selbst bauen

Mit PlatformIO:

```bash
cd TDisplayS3
pio run -e spotify -t upload
```

Oder mit der Arduino IDE / arduino-cli und diesen Einstellungen:
Board **ESP32S3 Dev Module**, PSRAM **OPI PSRAM**, Flash Size **16MB**,
Partition Scheme **16M Flash (3MB APP/9.9MB FATFS)**, USB CDC On Boot
**Enabled**. Bibliotheken: LovyanGFX 1.2.7 und ArduinoJson 7.
