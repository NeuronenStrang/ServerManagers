# 2. Entwicklung

So ist das Projekt entstanden: in mehreren Schritten, jeweils mit Test am
echten Gerät und Rückmeldung, was nicht passt.

## Ausgangslage

Vorhanden war eine LilyGO T-Display-S3 und die Idee, „etwas Cooles“ damit zu
machen. Bevor der Spotify-Player kam, entstanden zwei kleinere Projekte, die
ebenfalls in diesem Ordner liegen:

- **ServerStatus:** zeigt Spieler und Status von ARK-/Steam-Servern.
- **RizzBot:** ein animierter Roboter mit Anmachsprüchen und „Rizz-O-Meter“.

Dabei entstand die Grundlage, die alle Projekte teilen: der Display-Treiber
(`board.h`), die Tastenlogik und der Ablauf zum Bauen und Flashen.

## Schritt 1: Erster Spotify-Player (Version 1.0)

**Ziel:** Titel und Cover anzeigen, mit den zwei Tasten steuern.

**Entscheidungen:**
- **Anmeldung über PKCE.** Dabei braucht das Gerät kein geheimes Passwort
  der Spotify-App, nur die öffentliche Client ID. Das ist sicherer, weil
  nichts Geheimes im Code oder auf GitHub steht.
- **WLAN-Einrichtung über das Handy** statt im Code. So kann man eine fertige
  Datei zum Flashen weitergeben, die bei jedem funktioniert.
- **Flashen im Browser** mit esptool-js, damit man nichts installieren muss.

**Besonderheit Spotify 2026:** Spotify hat im Februar 2026 die Regeln für
Entwickler-Apps verschärft (Premium-Pflicht, höchstens 5 Nutzer, neue
Schnittstelle für Lieblingssongs). Der Code richtet sich nach diesen Regeln.

## Schritt 2: Verbindungsfehler bei der Anmeldung

**Problem:** Die Anmeldung schlug mit „Fehler -1“ fehl.

**Ursache:** Die verschlüsselte Verbindung (TLS) zu Spotify scheiterte an
der Prüfung der Zertifikate. Das eingebaute Zertifikatspaket kam mit den
Spotify-Servern nicht zurecht.

**Lösung:** Eine eigene, kleine Liste der passenden Stammzertifikate
(`root_cas.h`). Zusätzlich zeigt die Webseite seitdem bei Fehlern den genauen
Grund und den freien Speicher an, statt nur einer Zahl.

## Schritt 3: Version 2.0, Menü und Designs

**Wunsch:** Mehr echte Funktionen und verschiedene Designs, trotz nur zwei
Tasten. Außerdem kam die Erkenntnis, dass Spotify keine Audiodaten für einen
echten Equalizer liefert.

**Lösung für die Bedienung:** Jede Taste hat kurz und lang drücken, dazu
beide Tasten zusammen. So entstehen genug Aktionen für ein Menü:
beide halten öffnet das Menü, links blättert, rechts wählt aus.

**Neu:** Lieblingssongs, Lautstärke, Gerät wechseln, Warteschlange, Zufall,
Wiederholen, Sleep-Timer, 4 Designs, Uhr im Standby, gespeicherte
Einstellungen.

**Technische Hürde:** Eine größere Schrift für japanische Zeichen machte die
Firmware zu groß (107 % des Speichers). Sie wurde durch eine kleinere Variante
ersetzt.

## Schritt 4: Das Gehäuse

**Wunsch:** Ein Gehäuse ohne Schrauben und Kleber, das man nur zusammenklickt,
mit Zugang zu beiden Tasten und zum Reset-Knopf.

**Vorgehen:** Die Maße stammen aus dem offiziellen 3D-Modell der Platine von
LilyGO. Das Gehäuse besteht aus zwei Teilen:

- **Vorderteil** mit Display-Fenster, zwei federnden Drucktasten vorne,
  einer Drucktaste an der Seite für Reset und einer Öffnung für USB-C.
- **Deckel**, der über Rastleisten einklickt.

Die Passungen und Spaltmaße sind auf einen **Bambu Lab X1C mit PLA**
abgestimmt. Die Drucktasten waren in der ersten Simulation zu steif und
wurden dünner und breiter gemacht.

## Schritt 5: Version 2.1, Fehler aus dem Alltag

Nach einiger Nutzung fielen zwei Fehler auf:

### Helligkeit springt zufällig

**Symptom:** 100 % war plötzlich dunkel, 60 % hell.

**Ursache:** Die Hintergrundbeleuchtung des Displays hängt an einem
LED-Treiberchip (AW9364). Dieser Chip versteht **keine** normale
Helligkeitssteuerung per PWM, sondern zählt Impulse: Jeder kurze Impuls
schaltet eine von 16 Stufen weiter. Die Firmware hatte ihn mit PWM angesteuert,
dabei wurden zufällig viele Impulse gezählt.

**Lösung:** Eine eigene Ansteuerung, die genau die nötige Anzahl Impulse
schickt (so macht es auch LilyGOs eigener Beispielcode). Dazu ein sanfter
Übergang zwischen den Stufen.

### Cover nur halb zu sehen

**Symptom:** Beim Wechsel von Menü oder Design war das Cover manchmal nur zur
Hälfte gezeichnet.

**Ursache:** Der Bildserver von Spotify schickt Bilder manchmal in Stücken
(„chunked“). Der Download hat diese Stücke nicht richtig zusammengesetzt.

**Lösung:** Neuer Download, der Stücke richtig verarbeitet, prüft, ob das Bild
vollständig ist (Anfangs- und Endmarkierung einer JPEG-Datei), die echte
Bildgröße ausliest und bei Fehlern bis zu 4-mal neu versucht, auch mit einer
anderen Bildgröße.

### Außerdem neu in 2.1

- **Update per WLAN** (nur 10 Minuten nach Freigabe am Display, zur Sicherheit)
- **WLAN-Wächter:** verbindet sich nach Ausfällen selbst neu
- **Stromsparen im Standby:** weniger Bilder pro Sekunde, wenn nur die Uhr läuft
- **Sauberer Start** ohne Flackern

## Schritt 6: Flashen direkt vom PC

Beim Update per Kabel wurde einmal die falsche Adresse im Browser-Werkzeug
eingetragen. Daraufhin startete das Board nicht mehr. Kaputt ging dabei
nichts. Daraus entstanden:

- ein **Reparatur-Paket** (`firmware/SpotifyPlayer-Reparatur.zip`), in dem
  jede Datei ihre Adresse im Namen trägt,
- und das Flashen mit dem offiziellen Kommandozeilen-Werkzeug **esptool**
  direkt auf dem PC (siehe [Einrichtung](04-Einrichtung.md), Weg B), bei dem
  man keine Adressen von Hand eintragen muss.

## Ideen für später

- Echter Equalizer über ein kleines PC-Programm, das den Ton am PC mitliest
- Statusmonitor für einen Mimaki-Großformatdrucker (RasterLink)
- Eine Wand aus vielen Displays, die zusammen ein Bild zeigen oder jeweils
  eigene Inhalte haben
