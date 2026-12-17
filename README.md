# Dancing Robot

Firmware d’un bras à **5 axes** (base, épaule, coude, poignet, panneau LED). Carte branchée : **ESP32 classique**, environnement PlatformIO `esp32`, flash 4 Mio, port `/dev/ttyUSB0`. L’environnement `esp32s3` reste disponible pour une autre carte.

Phases en place : configuration, machine à états, PCA9685, calibration, matrice 8×8, danse de référence et procédurale, Wi-Fi / tableau de bord, Spotify, ReccoBeats + MusicBrainz, couche audio réactive PC → ESP (UDP).

Le cahier des charges racine est `../DancingBot.md`. Les détails sont dans `docs/`.

## Prérequis

- Python 3 et PlatformIO (`pip install platformio` ou venv du projet).
- Première compilation : réseau pour télécharger `espressif32` 8.0.0.
- Câblage classique : SDA GPIO 21, SCL GPIO 22, OE du PCA à la masse, data LED GPIO 17. Voir `docs/PINOUT.md`.

## Compiler et flasher

```bash
cd dancing_robot
pio run -e esp32
pio run -e esp32 -t uploadfs   # pages LittleFS (si data/ a changé)
pio run -e esp32 -t upload
```

Fermer le moniteur série avant un upload. L’application est à `0x10000`. Un reflash firmware ne touche pas LittleFS.

## Tests sur PC

```bash
pio test -e native
```

Suites : configuration, réseau, matrice, musique, audio réactif, Spotify, journaux, motion, machine à états, danse. Aucun matériel requis.

## Origine et coude

Bras tendu = origine virtuelle 0. Sur le coude (MG996R 500–2500 µs), le neutre droit est **20° servo ≈ 722 µs**, pas 90° / 1500 µs. Le poignet est aussi un MG996R (500–2500 µs). Pose de repos danse : `{ 0, 0.12, 1.05, −0.45, 0 }` rad depuis le bras tendu.

## Fonctionnement résumé

1. Boot : charge NVS, Wi-Fi ou portail `DancingRobot-Setup`, mDNS `dancingrobot.local`.
2. Spotify (cœur 0) lit `/me/player` ; un nouveau titre déclenche MusicBrainz (genre / visage) puis ReccoBeats (tempo / énergie).
3. Danse 100 Hz (cœur 1) : procédurale dès qu’un profil utile existe ; sinon référence. Au changement de titre, la dernière procédurale est tenue jusqu’au prochain profil.
4. Audio PC optionnel (UDP 4210, ~11 ms) : module le poignet, le panneau et l’intensité LED. Sans flux, `alpha = 0`. Voir `docs/AUDIO_REACTIVE.md`.
5. Idle : servos tenus ; après 60 s, trajet vers la pose de repos puis coupure. Pause Spotify → idle immédiat, PWM tenu.

## Documentation

| Fichier | Contenu |
| --- | --- |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Découpage, tâches, NVS |
| [docs/PHASES.md](docs/PHASES.md) | Suivi des phases |
| [docs/PINOUT.md](docs/PINOUT.md) | Brochage |
| [docs/CALIBRATION.md](docs/CALIBRATION.md) | Calibration série / web |
| [docs/DANCE.md](docs/DANCE.md) | Équations de référence |
| [docs/WIFI.md](docs/WIFI.md) | Portail et tableau |
| [docs/SPOTIFY.md](docs/SPOTIFY.md) | Provisionnement PKCE |
| [docs/MUSIC.md](docs/MUSIC.md) | ReccoBeats, MusicBrainz, cache |
| [docs/AUDIO_REACTIVE.md](docs/AUDIO_REACTIVE.md) | Flux PC PipeWire → UDP |

## Sécurité

Les articulations naissent non calibrées et désarmées. Pas de retour de position servo. Pas de modèle de collision. Les secrets (Wi-Fi, mot de passe web, refresh Spotify) sont en NVS séparée, jamais dans le dépôt ni dans les journaux.
