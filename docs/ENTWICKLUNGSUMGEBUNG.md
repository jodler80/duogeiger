# Entwicklungsumgebung einrichten

Was ein Rechner braucht, um DuoGeiger zu bauen, zu testen und zu flashen. Geprüft auf Linux (Ubuntu), gilt sinngemäß
für Windows und macOS. Stand: Dezember 2026.

## 1. Software

| Zweck | Software | getestet mit | Hinweis |
|---|---|---|---|
| Quelltext | Git | 2.53 | nach dem Klonen: `git config core.autocrlf input` (Repo nutzt LF-Zeilenenden) |
| GitHub-Zugang (nur zum Pushen) | GitHub CLI `gh` | 2.100 | `gh auth login --web` und `gh auth setup-git`, siehe Abschnitt 4 |
| Firmware bauen und flashen | PlatformIO Core (CLI oder VS-Code-Erweiterung) | 6.2.0 | bringt Toolchain, esptool und espota selbst mit |
| PlatformIO-Laufzeit | Python 3 | 3.14 | PlatformIO am besten in einer eigenen venv installieren: `python3 -m venv pio-venv && pio-venv/bin/pip install platformio` |
| Tests auf dem PC | C++17-Compiler (`g++`), `make` | g++ 15.2, make 4.4 | `make -C test/host` |
| Serielle Konsole (optional) | `pio device monitor` oder `screen` | – | 115200 Baud |

### ESP32-Plattform und Bibliotheken

PlatformIO lädt Plattform und Bibliotheken beim ersten Build selbst herunter (einige hundert MB, Internet nötig).

- **Plattform:** `platformio-example.ini` legt **`espressif32@6.11.0`** fest (Arduino-Core 2.0.17), damit wurde die
  Firmware erprobt. `espressif32@5.3.0` funktioniert ebenfalls.
- **Bibliotheken:** in `platformio-example.ini` mit den erprobten Versionen eingetragen (`^` erlaubt kompatible
  Aktualisierungen). Ein frischer Klon baut damit ohne Nacharbeit (geprüft 05.12.2026):

  | Bibliothek | erprobte Version |
  |---|---|
  | IotWebConf | 3.2.1 |
  | PubSubClient | 2.8 |
  | UniversalTelegramBot | 1.3.0 (zieht ArduinoJson 7.4.3) |
  | NimBLE-Arduino | 2.5.0 |
  | U8g2 | 2.36.18 |
  | Adafruit BME280 / Unified Sensor / BusIO | 2.3.0 / 1.1.15 / 1.17.4 |

  Baut es später nicht mehr, ist meist eine neuere Bibliotheksversion schuld – dann in der eigenen `platformio.ini`
  die Version exakt festschreiben, z. B. `h2zero/NimBLE-Arduino@2.5.0` (ohne `^`).

## 2. Dateien, die nicht im Git liegen

Beide Dateien sind in `.gitignore` und müssen auf jedem Rechner angelegt (oder vom alten Rechner kopiert) werden:

| Datei | anlegen aus | anpassen |
|---|---|---|
| `platformio.ini` | `platformio-example.ini` | `upload_port`/`monitor_port` (Linux z. B. `/dev/ttyUSB0`, Windows `COMx`), ggf. Plattformversion; für Updates übers WLAN den Abschnitt `[env:geiger_ota]` mit IP/Hostname und Admin-Passwort |
| `duogeiger/userdefines.h` | `duogeiger/userdefines-example.h` | **Röhrentyp** (`TUBE_TYPE`) und weitere Voreinstellungen. Beim Umzug lieber die alte Datei mitnehmen. |

Die Einstellungen des Geräts selbst (WLAN, MQTT, NTP, feste IP …) liegen **im Gerät** (NVS) und ziehen nicht mit um.

## 3. Hardwarezugriff (USB)

- Das Heltec-Board hat einen **CP210x**-USB-Seriell-Wandler. Linux: Treiber ist im Kernel (`cp210x`), das Gerät
  erscheint als `/dev/ttyUSB0`. Windows: Silicon-Labs-Treiber installieren, Gerät erscheint als `COMx`.
- Linux: Der Benutzer muss in der Gruppe **`dialout`** sein (`sudo usermod -aG dialout $USER`, danach neu anmelden).
- Es kann immer nur **ein** Programm den Port belegen: vor dem Flashen `screen`/Monitor schließen
  (Linux: `fuser /dev/ttyUSB0` zeigt, wer ihn hält).
- Flashen: `pio run -e geiger -t upload`. Nur 115200 Baud ist zuverlässig (siehe README).

## 4. GitHub-Zugang (nur für Push)

Lesen und Klonen geht ohne Anmeldung (öffentliches Repo). Zum Pushen:

```bash
gh auth login --hostname github.com --git-protocol https --web
gh auth setup-git
```

Alternativ ein *fine-grained personal access token* mit Zugriff nur auf dieses Repo und der Berechtigung
**Contents: Read and write** (https://github.com/settings/personal-access-tokens/new). Tokens nie ins Repo legen.

## 5. Netzwerk (optional)

Für Diagnose und Updates übers WLAN muss der Entwicklungsrechner das Gerät erreichen:

| Dienst | Port | wofür |
|---|---|---|
| Weboberfläche | TCP 80 | `/status`, `/diag`, `/config`, `/firmware` |
| ArduinoOTA (espota) | UDP/TCP 3232 | `pio run -e geiger_ota -t upload`; das Gerät verbindet sich dabei **zurück** zum PC |
| MQTT-Broker | TCP 1883 | Topics mitlesen, z. B. `mosquitto_sub -h <broker> -t '<prefix>/#' -v` |

## 6. Prüfen, ob alles läuft

```bash
git clone https://github.com/jodler80/duogeiger.git && cd duogeiger
git config core.autocrlf input
cp platformio-example.ini platformio.ini              # Port anpassen
cp duogeiger/userdefines-example.h duogeiger/userdefines.h   # Röhrentyp anpassen
make -C test/host                                     # erwartet: "26 tests, 0 failed checks"
pio run -e geiger                                     # erwartet: [SUCCESS]
```
