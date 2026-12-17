# Dancing Robot — Firmware ESP32 pour bras robotique 5 DOF

## 1. Objectif du projet

Développe intégralement le firmware d'un petit bras robotique dansant à 5 degrés de liberté, entièrement piloté par un ESP32.

Le robot doit détecter automatiquement lorsqu'une musique est jouée sur mon compte Spotify, indépendamment de l'appareil utilisé pour la lecture, puis générer des mouvements de danse procéduraux synchronisés avec les caractéristiques de la musique.

L'effecteur terminal est une matrice LED RGB adressable individuellement, permettant d'afficher des expressions faciales et des animations musicales.

Le robot doit être autonome en matière de calcul. Après sa configuration initiale, aucun ordinateur, serveur externe, Raspberry Pi ou système ROS 2 ne doit être nécessaire à son fonctionnement.

Je veux une architecture propre, modulaire, maintenable et évolutive. Il ne s'agit pas d'un simple prototype Arduino monolithique.

## 2. Matériel utilisé

- ESP32, idéalement ESP32-S3.
- PCA9685 pour la commande PWM des servomoteurs.
- 3 servomoteurs MG996R.
- 2 servomoteurs SG90.
- Matrice LED RGB adressable WS2812B, supposée 8 × 8 pour la première version.
- Microphone I2S INMP441 pour l'analyse musicale.
- Batterie Li-ion avec alimentation régulée externe.
- Interrupteur physique ON/OFF.

Configuration articulaire :


| Articulation | Fonction                              | Servomoteur | Canal PCA9685 |
| ------------ | ------------------------------------- | ----------- | ------------- |
| J1           | Rotation de la base (yaw)             | MG996R      | 0             |
| J2           | Épaule (pitch)                        | MG996R      | 1             |
| J3           | Coude (pitch)                         | MG996R      | 2             |
| J4           | Inclinaison du poignet (pitch)        | SG90        | 3             |
| J5           | Rotation axiale du panneau LED (roll) | SG90        | 4             |


Tous les canaux, GPIO, paramètres matériels et limites articulaires doivent être configurables.

Ne suppose pas que les limites mécaniques réelles correspondent aux limites théoriques des servomoteurs.

## 3. Environnement de développement

Utilise :

- PlatformIO.
- C++.
- Framework Arduino pour ESP32.
- FreeRTOS pour la gestion des tâches concurrentes.
- Preferences/NVS pour la configuration persistante.
- LittleFS pour les ressources de l'interface web.
- ArduinoJson pour la sérialisation JSON.
- Une bibliothèque fiable pour le PCA9685.
- Une bibliothèque compatible avec les périphériques matériels de l'ESP32 pour les WS2812B.
- Une bibliothèque FFT adaptée aux ressources de l'ESP32.

Vérifie la compatibilité des dépendances et des API avec la carte et la version du framework retenues. Fige les versions des dépendances.

Si le dépôt est vide, initialise intégralement le projet. Sinon, inspecte sa structure avant de modifier quoi que ce soit.

## 4. Architecture logicielle

Organise le projet autour de modules indépendants, par exemple :

```
dancing_robot/
├── platformio.ini
├── README.md
├── include/
│   ├── config/
│   ├── core/
│   ├── hardware/
│   ├── network/
│   ├── spotify/
│   ├── audio/
│   ├── motion/
│   ├── display/
│   └── web/
├── src/
│   ├── main.cpp
│   ├── config/
│   ├── core/
│   ├── hardware/
│   ├── network/
│   ├── spotify/
│   ├── audio/
│   ├── motion/
│   ├── display/
│   └── web/
├── data/
│   ├── index.html
│   ├── app.js
│   └── style.css
├── tools/
│   └── spotify_auth/
├── test/
├── docs/
└── .gitignore
```

Modules principaux :

- `WiFiManager`
- `SpotifyClient`
- `SpotifyAuthManager`
- `AudioAnalyzer`
- `BeatTracker`
- `DanceEngine`
- `ChoreographyManager`
- `ServoController`
- `JointSafetyManager`
- `LedMatrixController`
- `AnimationEngine`
- `RobotStateMachine`
- `ConfigurationManager`
- `WebInterface`
- `SystemMonitor`

Les classes doivent avoir des responsabilités clairement définies et ne pas dépendre inutilement les unes des autres.

Le moteur de danse doit être indépendant du matériel afin de pouvoir être testé sur ordinateur sans ESP32 ni servomoteurs.

## 5. Connexion Wi-Fi

Implémente un système de configuration Wi-Fi autonome.

Au premier démarrage, ou si aucun réseau connu n'est accessible :

1. L'ESP32 démarre un point d'accès Wi-Fi nommé `DancingRobot-Setup`.
2. Un portail de configuration permet de sélectionner un réseau et de saisir son mot de passe.
3. Les identifiants sont enregistrés dans la mémoire persistante.
4. L'ESP32 se connecte au réseau sélectionné.
5. Le point d'accès de configuration est désactivé après connexion.

Prévoir également :

- Reconnexion automatique après perte de connexion.
- Stockage de plusieurs réseaux connus.
- Possibilité de changer de réseau depuis l'interface web.
- Retour au mode configuration après plusieurs tentatives infructueuses.
- Configuration protégée contre les accès non autorisés.
- mDNS avec un nom d'hôte `dancingrobot.local`.
- Affichage de l'adresse IP et de l'état de connexion dans les logs série.
- Synchronisation de l'heure par NTP pour la validation TLS.

La connexion Wi-Fi ne doit jamais bloquer la commande des servomoteurs ou les animations LED.

## 6. Intégration de l'API Spotify

### Objectif

Détecter l'état de lecture de mon compte Spotify, peu importe si la musique est lancée depuis :

- Mon téléphone.
- Mon ordinateur.
- Une tablette.
- Un appareil Spotify Connect.
- Un appareil situé sur un autre réseau.

Utilise l'endpoint officiel :

```
GET https://api.spotify.com/v1/me/player
```

Récupère au minimum :

- `is_playing`
- `progress_ms`
- Identifiant du morceau.
- Nom du morceau.
- Nom des artistes.
- Durée du morceau.
- Nom et type de l'appareil actif.
- Type de contenu actuellement joué.

Créer une structure `PlaybackState` contenant ces informations ainsi qu'un timestamp de dernière mise à jour valide.

### Authentification

Implémente OAuth 2.0 Authorization Code avec PKCE.

Utilise le scope minimal :

```
user-read-playback-state
```

Ne demande pas de permissions de modification de la lecture si elles ne sont pas nécessaires.

Prévois un petit outil Python local pour effectuer la première autorisation Spotify depuis un navigateur, avec une URI de redirection loopback conforme aux exigences actuelles de Spotify.

Cet outil doit permettre de provisionner de manière contrôlée l'ESP32 avec les informations nécessaires.

Après cette configuration initiale, l'ESP32 doit pouvoir fonctionner seul.

Implémente :

- Stockage persistant du refresh token.
- Renouvellement automatique de l'access token.
- Gestion de la rotation éventuelle du refresh token.
- Validation des certificats HTTPS.
- Gestion de l'expiration des tokens.
- Gestion des erreurs d'autorisation.
- Possibilité de réinitialiser l'association Spotify.

Ne stocke aucun secret dans le dépôt Git, ne les affiche jamais dans les logs ou dans l'interface web, et protège leur provisionnement.

### Interrogation de l'API

Commence avec une fréquence d'interrogation configurable d'environ une requête toutes les 2 secondes.

Gère correctement :

- HTTP 200 : état de lecture disponible.
- HTTP 204 : absence d'état de lecture.
- HTTP 401 : renouvellement du token.
- HTTP 403 : permissions ou restrictions d'accès.
- HTTP 429 : respect du header `Retry-After`.
- Erreurs réseau et erreurs serveur : backoff exponentiel.

Ne considère jamais une ancienne valeur `is_playing = true` comme valide indéfiniment. Après expiration d'un délai configurable sans état valide, le robot doit revenir progressivement au repos.

Vérifie les restrictions actuelles de Spotify Web API et documente les prérequis, notamment Spotify Premium, le mode développement et les éventuelles restrictions d'inscription.

Ne dépends pas des endpoints Audio Features ou Audio Analysis, dont l'accès est restreint.

Documentation officielle :

- [https://developer.spotify.com/documentation/web-api/reference/get-information-about-the-users-current-playback](https://developer.spotify.com/documentation/web-api/reference/get-information-about-the-users-current-playback)
- [https://developer.spotify.com/documentation/web-api/tutorials/code-pkce-flow](https://developer.spotify.com/documentation/web-api/tutorials/code-pkce-flow)
- [https://developer.spotify.com/documentation/web-api/concepts/rate-limits](https://developer.spotify.com/documentation/web-api/concepts/rate-limits)
- [https://developer.spotify.com/documentation/web-api/concepts/quota-modes](https://developer.spotify.com/documentation/web-api/concepts/quota-modes)

## 7. Machine à états

Implémente une machine à états explicite :

```
BOOT
WIFI_SETUP
CONNECTING_WIFI
SPOTIFY_SETUP
IDLE
DANCING
RETURNING_TO_IDLE
CALIBRATION
MANUAL_CONTROL
FAULT
```

Comportements attendus :

- Au démarrage, aucun mouvement intempestif.
- Tant que les servomoteurs ne sont pas calibrés et armés, aucune commande de mouvement.
- Si Spotify indique qu'un morceau musical est en cours de lecture, transition de `IDLE` vers `DANCING`.
- En cas de pause ou de fin de lecture, transition progressive vers `IDLE`.
- Lors d'un changement de morceau, adaptation progressive de la chorégraphie.
- En cas de perte du Wi-Fi ou d'état Spotify expiré, retour sécurisé au repos.
- Le mode calibration suspend les commandes automatiques.
- Le mode manuel permet de tester les articulations et le moteur de danse sans Spotify.
- Toute erreur critique doit empêcher la poursuite incontrôlée des mouvements.

Spotify doit être le déclencheur du mode danse. La détection sonore ne doit pas constituer une condition obligatoire supplémentaire.

Le microphone sert à adapter la chorégraphie et non à décider si le robot est autorisé à danser.

## 8. Analyse audio en temps réel

Utilise le microphone INMP441 via I2S.

Paramètres initiaux :

- Fréquence d'échantillonnage : 16 kHz.
- FFT : 512 ou 1 024 échantillons.
- Fenêtre de Hann.
- Acquisition DMA lorsque disponible.
- Recouvrement des fenêtres FFT si nécessaire.

Extraire :

- Énergie RMS.
- Énergie des basses.
- Énergie des médiums.
- Énergie des aigus.
- Spectral flux.
- Détection des onsets.
- Détection des beats.
- Estimation du BPM.
- Niveau de confiance de l'estimation du BPM.
- Historique temporel de ces caractéristiques.

Créer une structure :

```
struct AudioFeatures {
    float rms;
    float bass;
    float mid;
    float treble;
    float energy;
    float bpm;
    float beatConfidence;
    float beatPhase;
    bool beatDetected;
    bool musicDetected;
    uint64_t timestamp;
};
```

Les énergies doivent être normalisées entre 0 et 1 à l'aide d'une normalisation adaptative.

Prévoir :

- Suppression de la composante continue.
- Estimation du bruit ambiant.
- Noise gate.
- Détection adaptative des onsets.
- Lissage temporel.
- Rejet des estimations de tempo aberrantes.
- Gestion des ambiguïtés de BPM double ou moitié.
- Limitation de l'influence du bruit généré par les servomoteurs.

Le BPM ne doit pas être calculé naïvement à partir du maximum fréquentiel de la FFT.

Utilise une méthode temporelle appropriée basée sur les onsets, l'autocorrélation ou une méthode équivalente.

Lorsque l'estimation du BPM est indisponible ou peu fiable, utilise progressivement le dernier tempo fiable, puis un tempo de secours configurable de 124 BPM.

La danse doit rester fluide même lorsque l'utilisateur écoute Spotify avec des écouteurs ou lorsque le microphone ne dispose pas d'un signal exploitable.

## 9. Moteur de danse procédurale — exigence centrale

C'est la partie la plus importante du projet.

Je ne veux pas de simples séquences de positions articulaires préenregistrées.

Je veux reproduire le comportement d'une simulation existante dans laquelle les cinq articulations oscillent continuellement selon des fonctions périodiques, avec des amplitudes, fréquences et déphasages différents.

Le résultat doit être fluide, expressif, organique et synchronisé avec le rythme musical.

### Phase musicale continue

Définir une phase musicale globale `theta` :

```
theta += dt * bpm / 60.0f * TWO_PI;
```

La phase doit être continue.

Ne calcule pas directement une phase du type `2 * PI * bpm * elapsedTime / 60`, car une variation du BPM provoquerait des discontinuités.

Si le beat tracker détecte un beat avec une confiance suffisante, corrige progressivement la phase vers celle du beat musical, par exemple avec une boucle de synchronisation de phase simplifiée.

Ne réinitialise pas brutalement la phase à chaque beat.

### Paramètres de la simulation de référence

```
float bpm = 124.0f;
float energy = 0.65f;
float phaseOffset = PI / 2.0f;
float wristRollAmplitude = radians(80.0f);
```

L'énergie doit être filtrée pour permettre des transitions progressives :

```
filteredEnergy +=
    (targetEnergy - filteredEnergy)
    * min(1.0f, dt * 4.0f);
```

En mode repos, `targetEnergy = 0`.

### Styles de danse

Reproduis exactement les trois styles de la simulation :

**GROOVE**

```
factor = 1.0f;
wave(x) = sin(x);
```

**ROBOT**

```
factor = 1.5f;
wave(x) = tanh(3.0f * sin(x));
```

Ce style génère des mouvements plus marqués, mais doit rester limité en vitesse et en accélération pour protéger les servomoteurs.

**WAVE**

```
factor = 0.5f;
wave(x) = sin(x);
```

Ce style produit des mouvements plus lents et ondulatoires.

### Génération des cinq consignes articulaires

Utilise les équations suivantes, directement issues de la simulation de référence :

```
float a = filteredEnergy;
float t = theta;
float p = phaseOffset;
float f = styleFactor;

qTarget[0] = a * 0.85f *
             wave(t * 0.5f * f);

qTarget[1] = 0.12f +
             a * 0.47f *
             wave(t * f);

qTarget[2] = 1.05f +
             a * 0.66f *
             wave(t * f + p);

qTarget[3] = -0.45f +
             a * 0.50f *
             wave(t * 0.5f + p + 1.0f);

qTarget[4] = wristRollAmplitude *
             a *
             wave(t * 0.5f * f + 1.4f);
```

Toutes les valeurs sont exprimées en radians.

Les cinq articulations sont commandées simultanément.

Le cinquième degré de liberté doit réellement correspondre à la rotation axiale du panneau LED, et non à une seconde inclinaison du poignet.

Conserve également le filtre de suivi des consignes utilisé dans la simulation :

```
for (int i = 0; i < 5; i++) {
    q[i] += (qTarget[i] - q[i])
          * min(1.0f, dt * 7.0f);
}
```

Ce filtre ne remplace pas les limites de vitesse et d'accélération.

### Position de repos de référence

```
qIdle = {
    0.0f,
    0.12f,
    1.05f,
    -0.45f,
    0.0f
};
```

Cette position est une convention virtuelle issue de la simulation.

Elle ne doit jamais être envoyée directement aux servomoteurs avant calibration.

### Fidélité à la simulation

Prévoir deux modes du moteur de danse :

- `REFERENCE` : reproduction fidèle des équations ci-dessus.
- `ADAPTIVE` : extension de ces équations à partir des caractéristiques audio réelles.

Le mode `REFERENCE` doit permettre de reproduire exactement la simulation avec un BPM, une énergie et un déphasage fixés manuellement, indépendamment du microphone et de Spotify.

Les limites de sécurité restent actives dans les deux modes.

Le mode `ADAPTIVE` doit être le mode de fonctionnement automatique final.

## 10. Adaptation musicale et génération de chorégraphies

Dans le mode `ADAPTIVE`, enrichis progressivement les équations de référence sans supprimer leur comportement fondamental.

Utilise :


| Caractéristique musicale | Influence                   |
| ------------------------ | --------------------------- |
| BPM                      | Vitesse globale             |
| Énergie RMS              | Amplitude globale           |
| Basses                   | Épaule et coude             |
| Médiums                  | Rotation de la base         |
| Aigus                    | Mouvements du poignet       |
| Beat                     | Synchronisation de la phase |
| Onset                    | Accents ponctuels           |
| Variation d'énergie      | Transition entre styles     |


Prévoir des primitives procédurales supplémentaires, par exemple :

- Head nod.
- Side-to-side groove.
- Body wave.
- Wrist twist.
- Beat accent.
- Slow sway.
- Robot dance.

Ces primitives doivent rester paramétriques et être composées de mouvements continus.

Créer un `ChoreographyManager` capable de sélectionner et mélanger les primitives en fonction des caractéristiques musicales.

Les changements doivent intervenir de préférence aux frontières de groupes de 4 ou 8 beats, avec des transitions progressives.

Utilise un générateur pseudo-aléatoire déterministe initialisé à partir de l'identifiant Spotify du morceau.

Ainsi, un morceau donné pourra avoir une identité chorégraphique particulière, tout en réagissant dynamiquement à l'audio.

Évite :

- Les changements aléatoires de position à chaque itération.
- Les mouvements répétitifs sans variation.
- Les changements brutaux de style.
- Les ruptures de phase.
- Les mouvements trop rapides pour les servomoteurs.

La cohérence musicale et la fluidité sont prioritaires par rapport à la complexité algorithmique.

## 11. Commande des servomoteurs via PCA9685

Utilise le PCA9685 en I2C, adresse par défaut `0x40`, avec une fréquence PWM de 50 Hz.

Créer une configuration indépendante pour chaque articulation :

```
struct JointConfig {
    uint8_t channel;

    float virtualNeutral;
    float physicalNeutral;

    float minAngle;
    float maxAngle;

    uint16_t minPulseUs;
    uint16_t maxPulseUs;
    uint16_t neutralPulseUs;

    float maxVelocity;
    float maxAcceleration;

    float gearRatio;

    bool inverted;
    bool calibrated;
    bool enabled;
};
```

Implémente :

- Conversion des angles virtuels vers les angles physiques.
- Conversion angle vers largeur d'impulsion PWM.
- Compensation de l'orientation de montage des servomoteurs.
- Calibration individuelle.
- Offsets mécaniques.
- Limites articulaires.
- Saturation des consignes.
- Limitation de vitesse.
- Limitation d'accélération.
- Interpolation progressive.
- Armement et désarmement indépendants des articulations.
- Arrêt sécurisé.

Ne considère pas les valeurs 0° et 180° comme des positions mécaniquement accessibles par défaut.

Ne considère pas non plus les positions commandées comme des positions mesurées : les SG90 et MG996R utilisés ne fournissent pas de retour de position exploitable au contrôleur.

Prévoir un gestionnaire unique des accès I2C.

Les autres modules ne doivent jamais écrire directement sur le PCA9685.

Si possible, utilise la broche OE du PCA9685 avec un état matériel par défaut désactivé au démarrage.

Prévois un démarrage et un réarmement sécurisés : un servo sans retour de position peut avoir bougé pendant son désarmement.

## 12. Sécurité mécanique

Créer un `JointSafetyManager` exécuté entre le moteur de danse et le contrôleur des servomoteurs.

Pipeline :

```
DanceEngine
    ↓
Consignes articulaires virtuelles
    ↓
Transformation et calibration
    ↓
Limites articulaires
    ↓
Validation des configurations
    ↓
Limitation vitesse et accélération
    ↓
ServoController
    ↓
PCA9685
```

Prévoir des limites de configuration combinées pour éviter certaines positions dangereuses, notamment entre l'épaule, le coude et le poignet.

Les dimensions mécaniques définitives du robot ne sont pas encore connues. N'invente donc pas de modèle de collision validé.

Prévois une architecture permettant d'ajouter ultérieurement un modèle cinématique et une détection de collision.

Par défaut, le robot doit rester désarmé tant que la calibration des cinq axes et la validation de la zone de mouvement n'ont pas été réalisées.

La rotation du panneau LED doit être limitée pour éviter la torsion de ses câbles.

Ne suppose pas que ±90° soit physiquement réalisable sur le SG90.

## 13. Matrice LED

Créer un moteur d'affichage indépendant de la commande articulaire.

La matrice doit permettre le contrôle individuel de chaque pixel RGB.

Dimensions initiales : 8 × 8, configurables.

Prévoir :

- Mapping XY vers index physique.
- Support du câblage serpentin.
- Rotation logique de l'affichage.
- Inversion horizontale et verticale.
- Limitation de luminosité.
- Limitation estimée du courant.
- Transitions fluides entre animations.

### Animation faciale de référence

Reproduis le visage de la simulation avec les pixels suivants :

```
const uint8_t happyFace[] = {
    9, 14, 17, 22,
    41, 46, 50, 51, 52, 53
};
```

Visage endormi :

```
const uint8_t sleepingFace[] = {
    17, 18, 19, 21, 22, 23, 43, 44
};
```

Clignement des yeux :

```
const uint8_t blinkingFace[] = {
    17, 18, 21, 22,
    41, 46, 50, 51, 52, 53
};
```

Les indices correspondent à un espace logique de 64 pixels. La conversion vers le câblage réel doit être prise en charge par le mapping de la matrice.

### Couleurs de référence

- Groove : teinte évoluant autour de 190° dans l'espace HSV.
- Robot : teinte orange autour de 35°.
- Wave : teinte violette autour de 280°.

La luminosité peut osciller légèrement en fonction de la phase musicale.

Prévoir également les animations suivantes :

- Visage heureux.
- Visage endormi.
- Clignement des yeux.
- Égaliseur spectral à 8 bandes.
- Pulsation synchronisée sur les beats.
- Cœur animé.
- Note musicale.
- Animation de démarrage.
- Recherche Wi-Fi.
- Connexion Spotify.
- Indication d'erreur.

Dans le mode égaliseur, les colonnes doivent représenter les bandes fréquentielles réelles lorsque le microphone est disponible.

Prévoir un mode de démonstration utilisant des valeurs synthétiques pour les tests.

La rotation physique du panneau est réalisée par J5. Il ne faut pas la compenser automatiquement par une rotation numérique du visage, sauf si une option spécifique est activée.

Limite initialement la luminosité maximale à 25 %.

## 14. Interface web embarquée

Je veux pouvoir accéder à une interface web depuis mon ordinateur ou mon téléphone via :

```
http://dancingrobot.local
```

L'interface doit être simple, responsive et hébergée entièrement sur l'ESP32.

Aucune dépendance à un CDN ou à un serveur externe.

### Dashboard

Afficher :

- État du robot.
- État Wi-Fi.
- Adresse IP.
- État Spotify.
- Morceau actuellement joué.
- Artiste.
- Appareil de lecture.
- Progression du morceau.
- BPM estimé.
- Confiance du beat tracker.
- Énergie musicale.
- Spectre audio.
- Consignes des cinq articulations.
- État des servomoteurs.
- Mémoire disponible.
- Uptime.
- Fréquence réelle des boucles de contrôle.

### Contrôle de la danse

Reproduis les réglages de la simulation :

- Tempo manuel : 40 à 180 BPM.
- Énergie : 0 à 100 %.
- Déphasage : 0 à 360°.
- Amplitude virtuelle de rotation du panneau : 0 à 90°.
- Style : Groove, Robot ou Wave.
- Affichage : Visage, Égaliseur ou Repos.
- Mode : Reference ou Adaptive.
- Luminosité maximale de la matrice.

Ajouter :

- Mode automatique Spotify.
- Mode danse manuelle.
- Bouton de retour au repos.
- Bouton d'arrêt des mouvements.
- Armement explicite des servomoteurs.
- Réinitialisation des paramètres.

Les modes manuels doivent être clairement distingués du mode automatique Spotify.

### Prévisualisation du robot

Intègre une visualisation cinématique interactive en 3D du bras 5 DOF, similaire à la simulation de référence.

La visualisation doit comporter :

- Une base rotative.
- Deux segments articulés.
- Un poignet inclinable.
- Une rotation axiale de la matrice LED.
- Un panneau représentant réellement les 64 pixels RGB.
- Une caméra orientable.

La visualisation doit utiliser les consignes articulaires réellement envoyées après application des limites de sécurité.

Ne présente jamais cette visualisation comme une mesure de la position réelle du robot.

Prévoir également un mode simulation sans activation des servomoteurs.

### Page de calibration

Créer une page dédiée permettant :

- De sélectionner une articulation.
- De visualiser et modifier sa largeur d'impulsion PWM.
- D'effectuer de petits déplacements incrémentaux.
- De définir le neutre.
- De définir le minimum et le maximum mécaniques.
- D'inverser le sens.
- De configurer la vitesse et l'accélération maximales.
- De sauvegarder la configuration.
- De tester une articulation individuellement.

Les autres articulations doivent rester immobiles durant le test d'un axe.

Toutes les limites de sécurité doivent rester actives.

### Communication

Utilise WebSocket ou une approche équivalente pour la remontée des données en temps réel, et une API REST pour les opérations de configuration.

Limite la fréquence de télémétrie afin de ne pas perturber les tâches de contrôle.

Protège les commandes manuelles et les opérations de configuration contre les accès non autorisés sur le réseau local.

## 15. Organisation FreeRTOS

Sépare les tâches suivantes :


| Tâche                | Fréquence cible               |
| -------------------- | ----------------------------- |
| ServoControlTask     | 50 Hz                         |
| DanceEngineTask      | 100 Hz                        |
| AudioAcquisitionTask | Acquisition continue à 16 kHz |
| AudioAnalysisTask    | Selon les fenêtres FFT        |
| LedMatrixTask        | 25 à 30 Hz                    |
| SpotifyTask          | 0,5 Hz                        |
| NetworkTask          | Événementielle                |
| WebServerTask        | Événementielle                |
| SystemMonitorTask    | 1 Hz                          |


Ces fréquences sont des objectifs initiaux à valider sur le matériel.

Utilise :

- Queues FreeRTOS.
- Event groups.
- Mutex lorsque nécessaire.
- Structures de données partagées avec synchronisation appropriée.
- `vTaskDelayUntil()` pour les tâches périodiques.
- Un temps monotone pour les calculs de trajectoires.

Aucune requête HTTP, opération de stockage ou opération Wi-Fi ne doit bloquer les tâches de mouvement.

Évite les allocations dynamiques répétées dans les boucles temps réel.

Surveille les temps d'exécution, les dépassements de période, les stack high-water marks et la mémoire restante.

Choisis les priorités et les affinités CPU en fonction de la carte réellement utilisée.

## 16. Configuration persistante

Toutes les configurations suivantes doivent pouvoir être sauvegardées :

- Réseaux Wi-Fi.
- Configuration Spotify.
- Calibration des cinq articulations.
- GPIO.
- Canaux PCA9685.
- Dimensions et orientation de la matrice.
- Luminosité maximale.
- Paramètres d'analyse audio.
- Limites de vitesse et d'accélération.
- Paramètres de danse.
- Préférences utilisateur.

Versionne le format de configuration et prévois une validation des données au chargement.

Ne sauvegarde pas continuellement les variables temps réel en mémoire flash.

Les secrets doivent être séparés des configurations exportables.

## 17. Tests et validation

Créer des tests unitaires exécutables sur ordinateur pour les modules indépendants du matériel.

### Moteur de danse

Vérifier :

- Reproduction numérique des équations de référence.
- Continuité de phase lors des variations de BPM.
- Continuité des transitions entre styles.
- Retour progressif au repos.
- Respect des limites articulaires.
- Respect des limites de vitesse.
- Respect des limites d'accélération.
- Absence de NaN ou de valeurs infinies.
- Comportement avec différents pas de temps.
- Génération déterministe pour un même identifiant de morceau.

Créer notamment des tests de référence à 124 BPM, 43 % d'énergie, 252° de déphasage et 80° d'amplitude virtuelle du poignet, dans chacun des trois styles.

### Spotify

Créer un client simulé permettant de reproduire :

- Début de lecture.
- Pause.
- Reprise.
- Changement de morceau.
- Absence de lecture.
- Expiration du token.
- Erreur 429.
- Perte du réseau.
- Réponse JSON invalide.
- Expiration d'un état de lecture.

### Analyse audio

Tester avec des signaux synthétiques :

- Beats réguliers à 60, 90, 120, 124 et 160 BPM.
- Variations de tempo.
- Bruit.
- Silence.
- Signaux contenant différentes bandes fréquentielles.

Mesurer les erreurs d'estimation du BPM et les délais de convergence.

### Validation matérielle

Prévoir des tests indépendants pour :

- Scan I2C.
- PCA9685.
- Chaque servomoteur.
- Matrice LED.
- Microphone I2S.
- Connexion Wi-Fi.
- Authentification Spotify.
- Interface web.
- Exécution simultanée de tous les modules.

Ne déclenche aucun mouvement réel des servomoteurs sans validation explicite de ma part.

## 18. Plan d'implémentation

Procède par phases avec validation intermédiaire.

### Phase 1 — Socle logiciel

- Initialisation PlatformIO.
- Architecture des modules.
- Configuration persistante.
- Logs.
- Machine à états.
- Compilation du projet.

### Phase 2 — Matériel et calibration

- PCA9685.
- Commande sécurisée des cinq servomoteurs.
- Calibration individuelle.
- Matrice LED.
- Tests matériels indépendants.

### Phase 3 — Moteur de danse

- Implémentation exacte des équations de référence.
- Trois styles de danse.
- Gestion du cinquième axe.
- Transitions fluides.
- Tests unitaires.
- Mode simulation sans mouvement réel.

### Phase 4 — Réseau et interface web

- Configuration Wi-Fi.
- Reconnexion.
- mDNS.
- Dashboard.
- Calibration web.
- Visualisation 3D.
- Réglages manuels de la danse.

### Phase 5 — Spotify

- Authentification OAuth PKCE.
- Outil de provisionnement.
- Renouvellement des tokens.
- Détection de lecture.
- Gestion des erreurs.
- Intégration dans la machine à états.

### Phase 6 — Analyse audio

- Acquisition I2S.
- FFT.
- Analyse spectrale.
- Détection des beats.
- Estimation du BPM.
- Calcul de l'énergie musicale.

### Phase 7 — Danse adaptative

- Synchronisation avec les beats.
- Modulation des articulations.
- Génération de chorégraphies.
- Transitions entre primitives.
- Animations LED synchronisées.
- Adaptation aux changements de morceaux.

### Phase 8 — Intégration et optimisation

- Mesures CPU et mémoire.
- Mesures de jitter.
- Validation des fréquences.
- Tests de robustesse.
- Gestion des déconnexions.
- Optimisation de la consommation.
- Documentation finale.

## 19. Livrables attendus

Je veux obtenir :

1. Un projet PlatformIO complet et compilable.
2. Une architecture documentée.
3. Un README expliquant l'installation, la compilation et le flash.
4. Un guide de câblage détaillé et adapté à la carte retenue.
5. Un guide de calibration des servomoteurs.
6. Un guide de configuration Spotify Developer.
7. Un guide de configuration Wi-Fi.
8. Une interface web fonctionnelle.
9. Une suite de tests automatisés.
10. Un guide de validation matérielle phase par phase.
11. Un fichier de suivi des phases et des fonctionnalités réellement implémentées.
12. Une documentation mathématique du moteur de danse.

Ne présente aucune fonctionnalité comme validée sur matériel si elle n'a pas réellement été testée.

N'utilise pas de mocks comme implémentation finale des modules matériels ou réseau.

## 20. Consignes de travail

Commence par analyser l'environnement et le dépôt existant.

Présente ensuite le plan technique, les dépendances retenues, les choix d'architecture et les éventuelles limitations matérielles.

Implémente la phase 1, compile-la et exécute les tests disponibles.

Ne lance pas toutes les phases simultanément. Je veux pouvoir valider progressivement chaque partie du système et éviter de devoir déboguer l'intégralité de la stack en même temps.

La priorité absolue du projet est la qualité du comportement du robot : des mouvements fluides, expressifs, cohérents avec la musique et fidèles à la simulation procédurale de référence.

Ne remplace pas les équations fournies par des chorégraphies arbitraires.

Le résultat final doit être un petit robot dansant autonome, configurable depuis une interface web, déclenché automatiquement par Spotify et capable d'adapter ses mouvements et ses expressions LED à la musique.