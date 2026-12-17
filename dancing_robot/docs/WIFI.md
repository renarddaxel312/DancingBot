# Wi-Fi et interface

Carte : ESP32 classique, `/dev/ttyUSB0`, environnement `esp32`.

## Premier démarrage

Sans réseau enregistré, l’ESP ouvre le point d’accès `DancingRobot-Setup`. Le mot de passe d’interface est généré au premier boot, stocké en NVS secrète, et imprimé une fois sur la série (115200). `webpass` en génère un nouveau.

Rejoindre l’AP, ouvrir `http://192.168.4.1`, enregistrer jusqu’à quatre SSID. Après connexion : mDNS `dancingrobot.local`, NTP pour TLS Spotify.

Cinq échecs de suite ramènent le portail. Le réseau tourne sur le cœur 0 ; les servos restent sur le cœur 1.

## Flash des pages

```bash
cd dancing_robot
pio run -e esp32 -t uploadfs
pio run -e esp32 -t upload
```

`uploadfs` seulement si `data/` a changé. Le firmware seul ne met pas à jour le HTML/JS.

## Interface

Pages dans `data/` (LittleFS). Session cookie `HttpOnly`, POST avec en-tête `X-Dancing-Robot`. Le tableau demande le mot de passe. Télémétrie WebSocket ~5 Hz. Le schéma du bras montre les consignes, pas une mesure.

Faits utiles : morceau Spotify, genre, calcul `profile` / `reference`, audio PC, alpha tête, journal « Réponses des API ».

## Spotify et charge Wi-Fi

Le client Spotify partage la radio avec le serveur web. Un poll trop serré ou une chaîne TLS (Recco / MusicBrainz) peut faire timeouter `http://…/`. Le firmware attend qu’aucune requête web ne soit ouverte avant un HTTPS, et garde un plancher de pause entre deux polls (plus long à l’arrêt).
