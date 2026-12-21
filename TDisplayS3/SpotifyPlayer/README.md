# Spotify-Player für LilyGO T-Display-S3

Zeigt den laufenden Spotify-Titel mit Cover, Künstler, Fortschritt und dem
nächsten Titel der Warteschlange. Über ein Menü steuerst du alles mit nur zwei
Tasten: Lieblingssong speichern, Lautstärke, Gerät wechseln, Zufall,
Wiederholen, Sleep-Timer, 4 Designs und Einstellungen.

![Vorschau](preview.png)

## Tasten

**Im Player**

| Aktion | Taste |
|---|---|
| vorheriger / nächster Titel | links / rechts kurz |
| zurück- / vorspulen | links / rechts halten |
| Play / Pause | beide kurz zusammen |
| **Menü öffnen** | **beide ca. 1 Sekunde halten** |
| Alles zurücksetzen | rechte Taste beim Einschalten 3 Sekunden halten |

**Im Menü**

| Aktion | Taste |
|---|---|
| nächster Eintrag | links kurz |
| auswählen / umschalten | rechts kurz |
| zurück | links halten |
| Menü schließen | beide kurz |

In der Lautstärke-Anzeige: links leiser, rechts lauter (halten = schnell).

## Menü

| Eintrag | Was es macht |
|---|---|
| Lieblingssong | aktuellen Song in „Lieblingssongs“ speichern oder entfernen (♥) |
| Lautstärke | Lautstärke des Spotify-Geräts |
| Gerät wechseln | Liste deiner Spotify-Geräte, Musik dorthin übertragen |
| Warteschlange | die nächsten Titel anzeigen |
| Zufallswiedergabe | an / aus |
| Wiederholen | aus / Playlist / Song |
| Sleep-Timer | 15, 30, 45, 60, 90 min, danach wird pausiert |
| Design | Klassisch, Ambient (unscharfes Cover), Vinyl (drehende Platte), Uhr |
| Equalizer-Animation | Deko-Animation an/aus (kein echtes Signal, das liefert Spotify nicht) |
| Helligkeit | 100 / 60 / 35 / 15 % |
| Uhr bei Pause | nach 2, 5, 15 min ohne Musik Uhr anzeigen und abdunkeln, oder nie |
| Bild drehen | für Gehäuse oder Kabel auf der anderen Seite, Tasten tauschen mit |
| Info | IP-Adresse, WLAN-Stärke, Speicher, Laufzeit |

Die Einstellungen bleiben auch nach dem Ausschalten gespeichert. Die Uhrzeit
kommt automatisch aus dem Internet (deutsche Zeitzone).

**Lieblingssongs:** Wer vor Version 2.0 angemeldet war, muss sich einmal auf der
Webseite des Displays abmelden und neu anmelden, damit Spotify die Like-Funktion
erlaubt.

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
