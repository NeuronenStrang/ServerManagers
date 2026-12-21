# Spotify-Player für LilyGO T-Display-S3

Zeigt an, was gerade auf Spotify läuft: Albumcover, Titel, Künstler, Album,
Gerät, Fortschritt und eine Equalizer-Animation. Mit den zwei Tasten steuerst
du die Wiedergabe. Kein Umbau nötig.

![Vorschau](preview.png)

> **Voraussetzung:** Spotify **Premium**. Seit Februar 2026 funktionieren
> selbst angelegte Spotify-Apps nur, wenn der Besitzer Premium hat.

## Tasten

| Aktion | Taste |
|---|---|
| Vorheriger Titel | links kurz |
| Nächster Titel | rechts kurz |
| Zurückspulen | links halten (wird schneller, je länger du hältst) |
| Vorspulen | rechts halten |
| Play / Pause | beide kurz zusammen |
| Helligkeit | beide 2 Sekunden halten |
| Alles zurücksetzen | rechte Taste beim Einschalten 3 Sekunden halten |

Nach 5 Minuten ohne Musik wird das Display dunkel. Ein Tastendruck oder
Musik weckt es wieder.

## 1. Flashen (im Browser, Chrome oder Edge)

1. `firmware/SpotifyPlayer-T-Display-S3.zip` entpacken
2. https://espressif.github.io/esptool-js/ öffnen
3. Board per USB-C anschließen, *Connect* klicken und den Port auswählen
4. Flash Address `0x0`, Datei `SpotifyPlayer-merged.bin`, *Program*
5. Nach „Leaving…“ einmal die RST-Taste an der Seite drücken

Wird das Board nicht gefunden: BOOT (linke Taste) gedrückt halten, kurz RST
drücken, BOOT loslassen, nochmal *Connect*.

### Update einspielen, ohne die Einstellungen zu verlieren

Die ZIP enthält auch `SpotifyPlayer-update-0x10000.bin`. Diese Datei mit
Flash Address **`0x10000`** flashen. Dann bleiben WLAN und Spotify-Login
erhalten. (Die `merged`-Datei an `0x0` setzt alles zurück.)

## 2. WLAN einrichten

1. Das Display zeigt einen QR-Code. Scanne ihn mit dem Handy oder verbinde
   dich von Hand mit dem WLAN **Spotify-Display**.
2. Die Einrichtungsseite öffnet sich (sonst im Browser `192.168.4.1` eingeben).
3. Dein WLAN auswählen, Passwort eingeben, speichern. Nur 2,4 GHz!
4. Das Display startet neu und verbindet sich.

## 3. Spotify verbinden (am besten am PC)

Das Display zeigt eine Adresse wie `http://192.168.178.57`. Öffne sie im
Browser (Handy oder PC im selben WLAN). Die Seite führt dich durch:

1. Auf https://developer.spotify.com/dashboard mit deinem Spotify-Konto
   anmelden und **Create app** klicken.
2. Name/Beschreibung egal. Bei **Redirect URI** genau
   `http://127.0.0.1:8888/callback` eintragen und **Add** klicken.
   Bei „Which API/SDKs“ **Web API** ankreuzen, **Save**.
3. Unter **Settings** die **Client ID** kopieren und auf der Seite des
   Displays einfügen.
4. **Mit Spotify anmelden** klicken und bestätigen.
5. Danach kommt eine **Fehlerseite** („Seite nicht erreichbar“). Das ist
   richtig so. Die **komplette Adresse** aus der Adresszeile kopieren
   (beginnt mit `http://127.0.0.1:8888/callback?code=`) und auf der Seite des
   Displays einfügen, **Verbinden**.

Fertig. Starte Musik in Spotify, dann erscheint sie auf dem Display. Die
Anmeldung bleibt gespeichert.

## Probleme

| Meldung | Lösung |
|---|---|
| „Kein aktives Spotify-Gerät“ | In Spotify auf Handy/PC einmal Play drücken |
| „Nicht erlaubt (Premium nötig?)“ | Steuern geht nur mit Premium |
| Anmeldung fehlgeschlagen | Redirect URI in der Spotify-App genau prüfen, dann nochmal „Mit Spotify anmelden“ |
| „Keine Verbindung zu Spotify“ | Die Meldung enthält den genauen Fehler und den freien Speicher, bitte melden |
| Display findet WLAN nicht | Es öffnet nach 25 s wieder das Einrichtungs-WLAN |

## Hinweise

- Der Equalizer ist eine Animation im Takt (Spotify gibt keine Audiodaten
  heraus). Ein echter Equalizer ginge später mit einem PC-Programm oder
  einem Mikrofon-Modul.
- Die Spotify-Zugangsdaten bleiben nur auf dem Board gespeichert.
- Bild steht auf dem Kopf? In `app.cpp` `SCREEN_ROTATION` auf `3` setzen
  und neu bauen.
