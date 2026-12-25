# Dokumentation: Spotify-Player auf dem LilyGO T-Display-S3

Diese Dokumentation erklärt das Projekt so, dass man es auch ohne
Vorwissen nachbauen, einrichten und verstehen kann.

| Kapitel | Inhalt |
|---|---|
| [1. Überblick](01-Ueberblick.md) | Was das Gerät ist, was es kann, wofür man es nutzt |
| [2. Entwicklung](02-Entwicklung.md) | Wie das Projekt Schritt für Schritt entstanden ist, welche Probleme es gab und wie sie gelöst wurden |
| [3. Funktionsweise](03-Funktionsweise.md) | Wie Hardware und Software zusammenarbeiten, Aufbau des Codes |
| [4. Einrichtung](04-Einrichtung.md) | Komplette Anleitung von der leeren Platine bis zum fertigen Gerät im Gehäuse |
| [5. Bedienung und Fehlerhilfe](05-Bedienung-und-Fehlerhilfe.md) | Tasten, Menü, häufige Probleme |

## In einem Satz

Ein kleines Display für den Schreibtisch, das per WLAN mit Spotify verbunden
ist, den laufenden Song mit Cover zeigt und sich mit zwei Tasten komplett
steuern lässt.

![Vorschau](../SpotifyPlayer/preview.png)

## Wo was liegt

```
TDisplayS3/
├── Dokumentation/        ← diese Anleitung
├── SpotifyPlayer/        ← Quellcode des Spotify-Players
│   └── firmware/         ← fertige Dateien zum Flashen
├── Gehaeuse/             ← 3D-Druckdateien (3MF für Bambu, STL)
├── RizzBot/              ← Nebenprojekt: Spaß-Roboter
├── ServerStatus/         ← Nebenprojekt: Game-Server-Monitor
└── platformio.ini        ← Build-Einstellungen für PlatformIO
```

Stand: Firmware **2.1**, Dezember 2026.
