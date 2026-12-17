# Suivi des phases

État au 17 décembre 2026. Carte de travail : ESP32 classique (`esp32`), flash 4 Mio, `/dev/ttyUSB0`.

| Phase | Contenu | État |
| --- | --- | --- |
| 1 | Socle PlatformIO, configuration versionnée, journaux, machine à états | Fait |
| 2 | PCA9685, servos, calibration, matrice LED | Fait |
| 3 | Danse de référence et tests numériques | Fait |
| 4 | Wi-Fi, mDNS, interface web | Fait |
| 5 | Spotify OAuth PKCE, client HTTPS | Fait |
| 6 | Profil musical ReccoBeats + MusicBrainz, danse procédurale, LED par genre | Fait |
| 6.5 | Audio réactif PC → UDP (tête + modulation LED) | Fait |
| 7+ | Hors périmètre actuel | Non commencé |

## Points d’attention

- Pas de microphone sur le robot. Pas d’appel Spotify `audio-features` / `audio-analysis`.
- Cinq axes uniquement. Coude neutre droit à 20° / ~722 µs (MG996R).
- MusicBrainz avant ReccoBeats : le visage LED se met à jour dès qu’un genre connu est décodé.
- Poll Spotify : plancher ~800 ms en lecture, ~1500 ms à l’arrêt, pour laisser le tableau HTTP répondre.
- `esp32s3` et `servo_angle_test` restent dans le dépôt ; ne pas flasher `esp32s3` sur la carte classique.

## Tests

`pio test -e native` : suites config, net, matrix, music, audio, spotify, logger, motion, state_machine, dance.
