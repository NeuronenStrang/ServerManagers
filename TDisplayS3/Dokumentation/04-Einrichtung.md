# 4. Einrichtung: von der leeren Platine zum fertigen Gerät

Dauer: etwa 20 Minuten, plus Druckzeit für das Gehäuse.

## Übersicht

1. Firmware aufspielen
2. WLAN einrichten (am Handy)
3. Spotify-App anlegen und verbinden (am PC)
4. Gehäuse drucken und Platine einsetzen

---

## Schritt 1: Firmware aufspielen

Die fertigen Dateien liegen in `SpotifyPlayer/firmware/`:

| Datei | Wofür |
|---|---|
| `SpotifyPlayer-T-Display-S3.zip` | Erstinstallation und normale Updates |
| `SpotifyPlayer-Reparatur.zip` | wenn das Board nicht mehr startet, Einstellungen bleiben erhalten |

Die ZIP entpacken. Dann einen der beiden Wege wählen.

### Weg A: Im Browser (ohne Installation)

Funktioniert in **Chrome oder Edge**.

1. Board per USB-C an den PC anschließen.
2. https://espressif.github.io/esptool-js/ öffnen, auf **Connect** klicken
   und das Board auswählen (meist „USB JTAG/serial debug unit“).
3. **Erase Flash** klicken und warten. Das löscht alles.
4. Eine Zeile eintragen:

   | Flash Address | Datei |
   |---|---|
   | `0x0` | `SpotifyPlayer-merged.bin` |

   ⚠️ Genau hinsehen, ob die Adresse stimmt.
5. **Program** klicken und warten, bis „Hash of data verified“ erscheint.
6. Die **RST**-Taste an der Seite drücken.

### Weg B: Mit esptool am PC (zuverlässiger)

1. Von https://github.com/espressif/esptool/releases die Datei
   `esptool-v…-windows-amd64.zip` herunterladen und entpacken.
2. Board anschließen. Im Geräte-Manager unter „Anschlüsse (COM & LPT)“
   nachsehen, welche COM-Nummer es hat (z. B. `COM6`).
3. In PowerShell im Ordner mit den Dateien:

   ```powershell
   .\esptool.exe --chip esp32s3 --port COM6 erase-flash
   .\esptool.exe --chip esp32s3 --port COM6 write-flash 0x0 SpotifyPlayer-merged.bin
   ```

4. Nach „Hash of data verified“ startet das Board neu.

### Wird das Board nicht gefunden?

Linke Taste (**BOOT**) gedrückt halten, kurz **RST** drücken, BOOT loslassen.
Dann nochmal verbinden. Außerdem prüfen, ob das USB-Kabel Daten überträgt.

---

## Schritt 2: WLAN einrichten (am Handy)

1. Auf dem Display erscheint ein **QR-Code**. Mit der Handykamera scannen.
   Alternativ von Hand mit dem WLAN **„Spotify-Display“** verbinden.
2. Die Einrichtungsseite öffnet sich. Falls nicht: im Browser `192.168.4.1`
   eingeben.
3. Dein WLAN aus der Liste wählen, Passwort eingeben, **Speichern**.
   ⚠️ Nur 2,4-GHz-Netze funktionieren.
4. Das Display startet neu, verbindet sich und zeigt eine Adresse wie
   `http://192.168.1.38`.

---

## Schritt 3: Spotify verbinden (am PC)

### 3a. Spotify-App anlegen (einmalig)

1. https://developer.spotify.com/dashboard öffnen und mit dem
   **Spotify-Premium-Konto** anmelden.
2. **Create app** klicken.
3. Ausfüllen:
   - **App name / description:** beliebig, z. B. „display“
   - **Redirect URI:** genau `http://127.0.0.1:8888/callback`, dann **Add**
   - **Which API/SDKs:** **Web API** ankreuzen
4. Bedingungen akzeptieren, **Save**.
5. In der App unter **Settings** die **Client ID** kopieren.

### 3b. Display mit Spotify verbinden

1. Die Adresse vom Display (z. B. `http://192.168.1.38`) im Browser öffnen.
   PC und Display müssen im selben WLAN sein.
2. **Client ID** einfügen und speichern.
3. **Mit Spotify anmelden** klicken und die Berechtigungen bestätigen.
4. Es erscheint eine **Fehlerseite** („Seite nicht erreichbar“).
   **Das ist richtig so.**
5. Die **komplette Adresse** aus der Adresszeile kopieren. Sie beginnt mit
   `http://127.0.0.1:8888/callback?code=`.
6. Auf der Seite des Displays einfügen und **Verbinden** klicken.

### 3c. Testen

In Spotify auf Handy oder PC einen Song starten. Nach ein bis zwei Sekunden
erscheint er mit Cover auf dem Display.

---

## Schritt 4: Gehäuse

Die Dateien liegen in `Gehaeuse/`.

### Drucken

1. `T-Display-S3-Gehaeuse_X1C.3mf` in **Bambu Studio** öffnen. Beide Teile
   liegen schon richtig auf der Platte.
2. Material **PLA**, Profil **0,20 mm Standard**. Wände (3) und Füllung (30 %)
   sind in der Datei eingestellt.
3. **Kein Stützmaterial, kein Brim.** Das Vorderteil liegt mit der
   Sichtseite nach unten.
4. Für andere Drucker gibt es `Vorderteil.stl` und `Deckel.stl`.

### Zusammenbauen

1. Die Schlitze um die drei Drucktasten kurz mit einem Cutter freischneiden,
   falls etwas zusammengeklebt ist.
2. Die Platine mit dem Display nach vorne ins Vorderteil legen. Der
   USB-C-Anschluss zeigt zur Öffnung.
3. Den Deckel aufsetzen und andrücken, bis er hörbar einklickt.
4. Öffnen: mit dem Fingernagel an der Kerbe ansetzen.

**Hinweis:** Das Gehäuse passt nur für die Platine **ohne Touch** und
**ohne angelötete Stiftleisten**. Ein Akku hat darin keinen Platz.

---

## Updates später einspielen

### Per WLAN (empfohlen, ab 2.1)

1. Am Display: **beide Tasten halten** → Menü → **Update per WLAN** →
   rechte Taste.
2. Am PC `http://<IP des Displays>/update` öffnen.
3. `SpotifyPlayer-update-0x10000.bin` wählen → **Installieren**.

### Per Kabel, ohne Einstellungen zu verlieren

| Flash Address | Datei |
|---|---|
| `0xe000` | `boot_app0-0xe000.bin` |
| `0x10000` | `SpotifyPlayer-update-0x10000.bin` |

Mit esptool in einem Befehl:

```powershell
.\esptool.exe --chip esp32s3 --port COM6 write-flash 0xe000 boot_app0-0xe000.bin 0x10000 SpotifyPlayer-update-0x10000.bin
```

### Board startet nicht mehr

`SpotifyPlayer-Reparatur.zip` entpacken. Die Adresse steht im Dateinamen:

```powershell
.\esptool.exe --chip esp32s3 --port COM6 write-flash 0x0 bootloader-0x0.bin 0x8000 partitions-0x8000.bin 0xe000 boot_app0-0xe000.bin 0x10000 SpotifyPlayer-update-0x10000.bin
```

Hilft das nicht, mit Schritt 1 komplett neu anfangen.
