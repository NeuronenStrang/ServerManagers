# 5. Bedienung und Fehlerhilfe

## Tasten

Links ist die Taste neben dem USB-Anschluss auf der BOOT-Seite, rechts die
andere. Mit „Bild drehen“ im Menü werden die Tasten mitgetauscht.

### Im Player

| Aktion | Taste |
|---|---|
| vorheriger / nächster Titel | links / rechts kurz |
| zurück- / vorspulen | links / rechts halten |
| Play / Pause | beide kurz zusammen |
| **Menü öffnen** | **beide ca. 1 Sekunde halten** |
| Alles zurücksetzen | rechte Taste beim Einschalten 3 Sekunden halten |

### Im Menü

| Aktion | Taste |
|---|---|
| nächster Eintrag | links kurz |
| auswählen / umschalten | rechts kurz |
| zurück | links halten |
| Menü schließen | beide kurz |

In der Lautstärke-Anzeige: links leiser, rechts lauter.

## Menüeinträge

| Eintrag | Was es macht |
|---|---|
| Lieblingssong | Song in „Lieblingssongs“ speichern oder entfernen (♥) |
| Lautstärke | Lautstärke des Spotify-Geräts |
| Gerät wechseln | Musik auf ein anderes Spotify-Gerät übertragen |
| Warteschlange | nächste Titel anzeigen |
| Zufallswiedergabe | an / aus |
| Wiederholen | aus / Playlist / Song |
| Sleep-Timer | 15, 30, 45, 60, 90 min, danach Pause |
| Design | Klassisch, Ambient, Vinyl, Uhr |
| Equalizer-Animation | Deko-Animation an / aus |
| Helligkeit | 100 / 75 / 50 / 25 / 5 % |
| Uhr bei Pause | nach 2, 5 oder 15 min ohne Musik, oder nie |
| Bild drehen | um 180°, Tasten tauschen mit |
| Update per WLAN | gibt 10 Minuten lang das Update frei |
| Info | Version, IP-Adresse, WLAN-Stärke, Speicher, Laufzeit |

Alle Einstellungen bleiben nach dem Ausschalten gespeichert.

## Häufige Probleme

| Problem | Lösung |
|---|---|
| „Kein aktives Spotify-Gerät“ | In Spotify auf Handy oder PC einmal Play drücken |
| „Nicht erlaubt (Premium nötig?)“ | Steuern geht nur mit Spotify Premium |
| Anmeldung fehlgeschlagen | Redirect URI in der Spotify-App genau prüfen (`http://127.0.0.1:8888/callback`), dann neu anmelden |
| „Keine Verbindung zu Spotify“ | Die Meldung nennt den genauen Fehler; WLAN und Internet prüfen |
| ♥ funktioniert nicht | Auf der Webseite des Displays abmelden und neu anmelden |
| Display findet WLAN nicht | Nach 25 s öffnet es wieder das Einrichtungs-WLAN; 2,4 GHz prüfen |
| WLAN fällt aus | Das Display verbindet sich selbst neu, nach 10 min ohne WLAN startet es neu |
| Display bleibt schwarz nach dem Flashen | RST drücken; sonst Reparatur-Paket oder komplett neu flashen ([Einrichtung](04-Einrichtung.md)) |
| Board wird am PC nicht erkannt | BOOT halten, RST drücken, BOOT loslassen; anderes USB-Kabel probieren |
| Bild steht auf dem Kopf | Menü → Bild drehen |
| IP-Adresse vergessen | Menü → Info |

## Komplett zurücksetzen

Rechte Taste gedrückt halten, RST drücken, rechte Taste 3 Sekunden weiter
halten. Danach sind WLAN, Spotify-Login und alle Einstellungen gelöscht und
das Gerät startet wie neu mit dem QR-Code.
