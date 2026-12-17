# Audio réactif (phase 6.5)

Couche facultative. Le robot danse, s'endort et allume ses LED comme avant si aucun PC n'envoie de flux valide. Le PC ne commande jamais un angle : il envoie des caractéristiques, et l'ESP32 décide du mouvement.

## Ce qui ne change pas

Sans paquet récent, ou si la confiance rythmique est trop basse, `alpha` reste à 0. Au démarrage il vaut 0. La base, l'épaule et le coude restent sur la danse procédurale. Le sommeil, la coupure des servos au repos, Spotify, ReccoBeats et MusicBrainz ne dépendent pas de ce flux.

Le poignet (tangage) et le panneau (roulis) suivent :

```
q_tête = q_procédural + alpha * q_audio
```

Les limites d'angle, de vitesse et d'accélération s'appliquent ensuite, dans le gestionnaire de sécurité déjà en place.

## Installer et lancer sur Ubuntu

Le script lit le moniteur de la sortie PipeWire (le son déjà joué par Spotify sur ce PC). Il n'ouvre pas le microphone.

```sh
cd dancing_robot/tools/audio_reactive
./run.sh --host 192.168.1.13
```

La première fois, le script crée un environnement virtuel et installe NumPy, sounddevice et soundfile. Paquets système utiles :

```sh
sudo apt install python3-venv portaudio19-dev libsndfile1
```

La sortie utilisée est celle déjà choisie dans le système. Pour en viser une autre :

```sh
./run.sh --list-devices
./run.sh --device surround --host 192.168.1.13
```

## Fichier ou URL

Quand Spotify n'est pas la source, passer un fichier que vous avez le droit de lire :

```sh
./run.sh --file ~/Musique/piste.wav --host 192.168.1.13 --play
```

`--url` accepte seulement un fichier audio direct en HTTP ou HTTPS. Les hôtes de streaming protégé (Spotify, YouTube, Deezer, Tidal, Apple Music, SoundCloud, Amazon, Qobuz) sont refusés. Il n'y a pas de contournement de DRM.

## Analyse

Le chemin temps réel est une FFT courte sur CPU (fenêtre 512 échantillons, environ 10 ms à 48 kHz), un flux spectral pour les attaques, et une autocorrélation de ce flux pour la période et la phase. Librosa travaille sur un morceau entier, ce qui ajouterait de la latence. Essentia streaming couvre les mêmes mesures, avec une installation native beaucoup plus lourde. Le script reste donc sur NumPy.

Chaque paquet UDP (52 octets, petit-boutiste, magie `DBAR`, version 1) contient : horodatage, numéro de séquence, phase et période, confiance, énergies basse / médium / aiguë, intensité, variation locale, attaque, et le délai estimé jusqu'au prochain battement quand la confiance le permet. Aucun angle. L'analyse tourne à chaque fenêtre audio et le PC envoie un paquet à chaque fenêtre, soit environ toutes les 11 ms, 90 par seconde et 7 ko/s. Le robot ne garde que le plus récent et jette le surplus.

Port par défaut : **4210**. Le pare-feu du PC doit laisser sortir l'UDP vers le robot.

## Comportement sur l'ESP32

La tâche réseau lit l'UDP sans bloquer et sans attendre le PC. Un paquet invalide, trop vieux, réordonné, ou de confiance inférieure au seuil (0,40) ne fait pas monter `alpha`.

La perte du flux ramène `alpha` vers 0 pendant la fenêtre de fraîcheur (300 ms par défaut) puis la descente (180 ms). La remontée dure 500 ms et ne dépasse pas 0,80. Le mouvement audio reste un accent : hochement du poignet sur les basses et les attaques, roulis du panneau sur les aigus, déphasé d'un quart de période.

La compensation par défaut est de 50 ms, plus 15 ms sur le panneau. Elle avance la phase pour tenir compte de la capture, du réseau et du servo. Elle ne prédit pas une attaque future. Le prochain battement n'est anticipé que si la confiance dépasse 0,55 et que le PC a envoyé un délai.

Pendant une danse, et seulement si le flux est fiable, l'intensité des animations suit le volume et un accent s'ajoute sur les battements et les attaques. Ces niveaux sont lissés : une LED déjà allumée change de luminosité, elle ne s'éteint pas à chaque mesure. L'égaliseur, quand il est affiché, prend la hauteur de ses colonnes dans les graves, médiums et aigus reçus, et une colonne ne bouge pas de plus d'une LED par image. Le visage, la couleur et le dessin restent ceux de l'animation en cours. Sans paquet, ou après `audio led off`, le rendu redevient exactement celui d'origine. Le sommeil et les écrans d'état ne sont pas modulés. `audio led off` n'arrête pas le mouvement de tête.

## Réglages série

```
audio
audio motion on|off
audio led on|off
audio latency -500..500
audio stale 80..2000
audio wrist -200..200
audio panel -200..200
audio port 1024..65535
```

`audio` affiche l'alpha courant (en centièmes), la fraîcheur, la séquence et l'âge du dernier paquet. La modulation des LED est active par défaut. `audio led off` la coupe sans toucher au mouvement de tête.

Le tableau de bord affiche « Audio PC » et « Alpha tête » après un envoi du système de fichiers (`pio run -e esp32 -t uploadfs`). Le firmware lui-même se met à jour par `pio run -e esp32 -t upload`.

## Vérifications utiles

- Démarrer le robot sans lancer le script : alpha 0, danse identique à avant.
- Lancer le script pendant une danse : le journal série dit `flux pc recu`, l'alpha monte sans à-coup.
- Arrêter le script : `flux pc perdu, alpha vers 0`, puis la tête redevient purement procédurale.
- Relancer le script : l'alpha remonte avec la confiance.
- `audio motion off` laisse passer les paquets mais n'ajoute aucun angle.
