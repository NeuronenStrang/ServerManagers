# Einmess-Verstärker

Firmware für LilyGo **T-Display S3** (nicht die AMOLED- oder Long-Version) mit Audiocodec **ES8388**.
Boxen anschließen, Mikrofon einstecken, einmessen, fertig.

**Stand:** Rechenkern am PC und auf einem emulierten ESP32-S3 getestet. Display, Codec, Mikrofoneingang
und WLAN-Seite sind noch **nicht auf echter Hardware** geprüft.

Ohne Codec startet das Gerät im **Demo-Modus** mit simulierten Boxen. So lässt sich alles
ausprobieren, bevor etwas verdrahtet ist.

## Aufspielen (ohne Programmierumgebung)

1. In Chrome oder Edge am Computer <https://espressif.github.io/esptool-js/> öffnen, LilyGo per USB-C-Datenkabel anstecken.
2. „Connect“, Gerät auswählen. Wird es nicht gefunden: BOOT halten, RST kurz drücken, BOOT loslassen.
3. Flash Address `0x0`, Datei `EinmessAmp-komplett.bin`, „Program“.
4. Danach RST drücken.

Die Komplett-Datei löscht gespeicherte Profile. Für spätere Updates `EinmessAmp-update.bin` an Adresse
`0x10000` schreiben, dann bleiben sie erhalten.

**Selbst kompilieren:** Arduino IDE, Boardpaket „esp32“ von Espressif (getestet mit 3.3.13), Board
„LilyGo T-Display-S3“, Bibliothek „LovyanGFX“ (getestet mit 1.3.2), dann `EinmessAmp.ino` öffnen.

## Verdrahtung

Vor dem Verdrahten alles stromlos machen. Pins lassen sich in `src/config.h` ändern.

| ES8388-Modul | T-Display S3 |
|---|---|
| SDA / SCL | 18 / 17 |
| MCLK | 1 |
| BCLK (SCLK) | 11 |
| LRCK (WS) | 12 |
| Daten zum Codec (DIN, DSDIN) | 13 |
| Daten vom Codec (DOUT, ASDOUT) | 10 |
| GND | GND |
| Versorgung | 3V3 oder 5V, je nach Modul |

| Codec-Seite | Anschluss |
|---|---|
| LIN2 / RIN2 | Musik (AUX) links / rechts |
| LIN1 | Mikrofon, siehe unten |
| LOUT / ROUT | **analoger** Eingang der Endstufe, z. B. TPA3116 |

Diese Version braucht eine Endstufe mit analogem Eingang. Digitale wie die TAS5805M werden noch nicht unterstützt.

**Mikrofon (Elektret, 4-polige Klinke, CTIA):** Der Schaft ist das Mikrofon, der Ring daneben GND.
Es braucht eine kleine Versorgung (manche Module haben sie schon eingebaut):

```
3V3 ──[1 kΩ]──┬──[2,2 kΩ]──┬── Mikrofon (Schaft)
              │            │
           10 µF         1 µF
              │            │
             GND          LIN1
```

Das Sonarworks **nie** direkt an den Codec anschließen: Es braucht 48 V Phantomspeisung, also immer über ein Interface.

## Bedienung

| Taste | kurz | halten |
|---|---|---|
| BOOT (GPIO 0) | leiser / nächster Punkt | Korrektur an/aus / voriger Punkt |
| KEY (GPIO 14) | lauter / auswählen | Menü / zurück |

Während einer Messung bricht jede Taste sofort ab.

**Erster Test mit echten Boxen:** Endstufe zuerst weit herunterdrehen. Der Messton beginnt leise und
steigt in Stufen bis höchstens −12 dB unter Vollaussteuerung. Hört das Mikrofon nichts, wird diese Stufe erreicht.

## Mikrofon mit dem Sonarworks abgleichen

1. Menü → **Handy / WLAN**, verbinden, <http://192.168.4.1> öffnen und die Kalibrierdatei zur Seriennummer des Sonarworks hochladen.
2. Sonarworks an ein Interface mit 48 V, dessen Direktausgang (Direct Monitoring, alle Effekte aus) an **AUX links**.
3. Menü → **Mikrofon kalibrieren** → *Referenz über AUX messen*.
4. Klinkenmikrofon mit der Spitze an **exakt dieselbe Stelle** → *Klinkenmikrofon abgleichen*.

Statt Schritt 2 und 3 geht auch eine Messung am PC mit REW: als Text exportieren und als „Fertige Referenzmessung“ hochladen.

## So wird gerechnet

- Ein 2,7 s langer Messton von 15 Hz bis 22 kHz ergibt den Frequenzgang jeder Box.
- Bass (unter ca. 300 Hz) kommt vom Hörplatz, Mitten und Höhen kommen aus der Nahmessung.
- Bis zu 10 Filter je Kanal, höchstens etwa +4 dB Anhebung und −12 dB Absenkung. Schmale Raumlöcher und
  Tiefbass, den die Box nicht kann, werden nicht angehoben.
- Die Messung bleibt im Profil. Das Klangziel lässt sich daher ohne neue Messung wechseln.

## Tests am PC

```bash
g++ -O2 -std=c++17 test/test_dsp.cpp src/dsp.cpp -o /tmp/test_dsp && /tmp/test_dsp
```

`test/render_ui.cpp` zeichnet alle Bildschirmseiten in Bilddateien. Dafür LovyanGFX mit `-DLGFX_LINUX_FB` für Linux
übersetzen, dazulinken und den Zielordner als Argument angeben.
