# Architecture

Le dépôt contient le cahier des charges (`DancingBot.md`), des STL mécaniques (`3D files/`), et le firmware sous `dancing_robot/`.

## Décisions figées

| Sujet | Choix | Raison |
| --- | --- | --- |
| Carte active | ESP32 classique, env. `esp32`, flash 4 Mio | Carte branchée. SDA 21, SCL 22, LED GPIO 17, OE PCA à la masse. |
| Cible alternative | `esp32s3` (DevKitC-1, 8 Mio) | Conservée, non utilisée sur la carte classique. |
| Framework | PlatformIO `espressif32` 8.0.0, Arduino-ESP32 3.3.x | Socle stable pour NeoPixel RMT et HTTPClient TLS. |
| Langage | C++17, FreeRTOS | Pas d’exceptions dans les boucles temps réel. |
| PCA9685 | `robtillaart/PCA9685` 0.7.4 | 50 Hz, adresse 0x40. |
| WS2812B | Adafruit NeoPixel 1.15.5 | Matrice 8×8, plafond luminosité 25 %. |
| JSON | ArduinoJson 7.x | Web + Spotify / Recco / MusicBrainz. |
| Persistance | NVS (`drobot_cfg` / `drobot_sec`) + LittleFS (`spiffs`) | Secrets séparés de l’export. |
| Tests | Unity, env. `native` | Sans Arduino ni Wi-Fi réel. |

## Découpage

Testable sur PC : `config/`, `core/`, `motion/`, `display/`, `music/`, `audio/reactive.cpp`, `spotify/player.cpp`.

Arduino / ESP seulement : `main.cpp`, NVS, horloge, moniteur, `hardware/`, `net/` (sauf parsers purs), `spotify/client.cpp`, `net/audio_link.cpp`.

Modules principaux :

- `ConfigurationManager` — schéma 1 public, secrets schéma 2.
- `StateMachine` — Spotify déclenche la danse ; pause → IDLE avec servos tenus.
- `JointSafetyManager` + `ServoController` — seuls chemins vers le PCA9685.
- `DanceEngine` — référence + procédural (`MotionCue`).
- `LedMatrix` / frames — visages de genre, égaliseur, sommeil figé en idle.
- Réseau — portail, station, mDNS, HTTP, WebSocket, poll UDP audio.
- Spotify + ReccoBeats + MusicBrainz — tâche cœur 0.
- Audio réactif — paquet `DBAR` 52 octets, alpha tête, modulation LED.

## Pipeline

```
Spotify / MusicProfile / MusicClock
        │
        ▼
DanceEngine (+ alpha * q_audio sur poignet & panneau)
        ▼
JointSafetyManager
        ▼
ServoController → PCA9685
```

`motionCommandsPermitted()` exige calibration, zone, armement, et un état DANCING / MANUAL / RETURNING_TO_IDLE. Idle tient le PWM sans désarmer tant que le park de repos n’a pas fini.

## Tâches

| Tâche | Cœur | Priorité | Cadence |
| --- | --- | --- | --- |
| Servo | 1 | 10 | 50 Hz |
| Danse | 1 | 6 | 100 Hz |
| LED | 1 | 4 | ~30 Hz |
| Réseau (Wi-Fi, web, UDP audio) | 0 | 2 | 20 ms |
| Spotify (+ fetch music) | 0 | 1 | ≥ 800 ms succès |
| Moniteur | 0 | 1 | 1 Hz |

Pas de tâche d’acquisition micro : l’audio vient du PC (phase 6.5).

## Configuration

En-tête public `DBOT`, secrets `DBSC`. Neutre coude droit ≈ 722 µs (20° sur 500–2500). Pose idle danse :

```
qIdle = { 0, 0.12, 1.05, -0.45, 0 }
```

La NVS n’est pas chiffrée : un lecteur de flash voit le refresh token.

## Limites assumées

- Pas de retour de position servo.
- Pas de modèle de collision.
- Quota Spotify développement : respecter `Retry-After` / `QUOTA_EXCEEDED`.
- TLS Spotify peut saturer le Wi-Fi si le poll est trop serré ; le client laisse de l’air au tableau HTTP.
