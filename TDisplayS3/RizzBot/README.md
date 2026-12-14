# Rizz Bot für LilyGO T-Display-S3

Ein kleiner Roboter, der dir auf Knopfdruck einen Anmachspruch raushaut und
ihn danach auf dem **Rizz-O-Meter** bewertet: von *L Rizz* bis *UNSPOKEN RIZZ*.

![Vorschau](preview.png)

- 49 Sprüche in 5 Kategorien: Klassiker, Nerd, Gamer, Essen, Cringe
- Der Bot denkt nach, tippt den Spruch Buchstabe für Buchstabe und bewegt
  dabei den Mund
- Bei viel Rizz bekommt er Herzaugen und es steigen Herzen auf, bei
  L Rizz macht er X-Augen
- Rekordanzeige, Akkustand, braucht kein WLAN

## Tasten

| Taste | kurz drücken | lang drücken |
|---|---|---|
| rechts (KEY, GPIO14) | neuer Spruch | Display aus / an |
| links (BOOT, GPIO0) | nächste Kategorie | Helligkeit |

## Flashen

**Ohne Programmieren (im Browser, Chrome oder Edge):**
1. `firmware/RizzBot-T-Display-S3.zip` entpacken
2. https://espressif.github.io/esptool-js/ öffnen, Baudrate 921600, *Connect*
   und den T-Display-S3 auswählen
3. Flash Address `0x0`, Datei `RizzBot-merged.bin` wählen, *Program*
4. Danach einmal die RST-Taste drücken

Wird das Board nicht erkannt: BOOT gedrückt halten, kurz RST drücken, BOOT
loslassen und nochmal verbinden.

**Mit PlatformIO:** `cd TDisplayS3 && pio run -e rizzbot -t upload`

**Mit der Arduino IDE:** `RizzBot/RizzBot.ino` öffnen, Einstellungen wie im
[Haupt-README](../README.md#mit-der-arduino-ide) beschrieben.

## Eigene Sprüche

Einfach in `lines.h` neue Zeilen in eine Kategorie schreiben (oder eine neue
Kategorie anlegen). Lange Sprüche werden automatisch kleiner geschrieben.
Umlaute funktionieren.

Bild steht auf dem Kopf? In `app.cpp` `SCREEN_ROTATION` auf `3` setzen.
