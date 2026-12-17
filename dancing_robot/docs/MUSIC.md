# Phase 6 — Musique sans microphone

Le robot reste à cinq axes. Aucun sixième axe n'est défini mécaniquement. Il n'y a pas de microphone et pas d'analyse audio locale. Les équations de référence de la danse ne changent pas tant que le mode reste `reference`.

## Architecture

```text
Spotify (lecture) ──► MusicClock ──► phase estimée
        │                 │
        │                 ▼
        │            DanceEngine ──► JointSafetyManager ──► servos
        │                 ▲
        ▼                 │
ReccoBeats + MusicBrainz ──► MusicProfile ──► MotionCue
        │
        ▼
   ProfileCache (RAM + LittleFS /music-cache.bin)
        │
        └──────────────► matrice LED (même phase)
```

Les requêtes HTTP restent dans la tâche Spotify, sur le cœur 0. Les tâches servo, danse et LED, sur le cœur 1, ne lisent que des copies du profil et de l'horloge.

## API et endpoints

| Service | Endpoint | Auth |
| --- | --- | --- |
| Spotify | `GET https://api.spotify.com/v1/me/player` | Bearer, jeton déjà provisionné |
| ReccoBeats | `GET https://api.reccobeats.com/v1/audio-features?ids={spotifyId}` | aucune clé dans la documentation publique (décembre 2026). Identifiant Spotify accepté sur cet endpoint de lot, pas sur `/v1/track/:id` |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/isrc/{ISRC}?fmt=json` | aucune clé |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/recording?fmt=json&limit=1&query=recording:"…" AND artist:"…" AND release:"…"` | aucune clé, si l'ISRC manque |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/recording/{mbid}?inc=genres+tags+artist-credits&fmt=json` | aucune clé |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/release?recording={mbid}&limit=1&fmt=json` | aucune clé, seulement pour obtenir l'identifiant d'un album |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/release/{mbid}?inc=genres+tags+artists&fmt=json` | aucune clé, si le morceau n'a ni genre ni tag |
| MusicBrainz | `GET https://musicbrainz.org/ws/2/artist/{mbid}?inc=genres+tags&fmt=json` | aucune clé, si l'album n'en a pas non plus |

MusicBrainz ne demande pas de clé pour les métadonnées publiques. Le client envoie `User-Agent: DancingRobot/1.0 ( dancingrobot.local )` et attend au moins une seconde entre deux requêtes. Un HTTP 429 ou 503 est réessayé après `Retry-After`, au plus trois fois et dans les cinq secondes, pendant la recherche de ce titre. Un échec TLS (`-1`) passe à l'étape suivante. Dès qu'un genre connu est décodé, le profil est publié pour le visage LED, sans attendre la fin de la chaîne ni ReccoBeats.

Spotify fournit l'ISRC dans `item.external_ids.isrc`. Spotify `audio-features` et `audio-analysis` ne sont pas appelés.

Champs ReccoBeats lus lorsqu'ils sont présents : `tempo`, `energy`, `danceability`, `valence`, `acousticness`, `instrumentalness`, `liveness`, `speechiness`, `loudness`, `key`, `mode`. Un champ absent reste invalide.

## Music Profile

`MusicProfile` porte l'identifiant Spotify, le titre, l'artiste, l'album, la durée, les caractéristiques ci-dessus, le genre principal, deux genres secondaires et jusqu'à quatre tags. `genreOrigin` dit si ces tags viennent du morceau, de l'album ou de l'artiste.

`featureSource` et `genreSource` valent `Measured`, `Simulated`, `Unavailable` ou `None`. Une simulation n'est pas une mesure. Le moteur ne remplace pas un champ manquant par une valeur présentée comme mesurée : il retombe alors sur le BPM et l'énergie manuels. Un genre resté inconnu utilise le biais générique de `GenreFamily::Unknown`.

Familles : house, techno, hip-hop, pop, rock, metal, jazz, funk, classique, ambient, inconnu. La table est dans `src/music/genres.cpp`, pas dans `DanceEngine`. Le genre ne fait que biaiser le style, le masque d'axes, la fluidité et la subdivision. L'énergie, le tempo et la graine du morceau restent propres à chaque titre.

## Horloge

`beat_period_ms = 60000 / bpm`. Entre deux réponses Spotify, la position avance avec `millis()`. Un écart supérieur à 1,5 s est traité comme un saut (changement de morceau ou seek). Un écart plus petit est corrigé d'un quart à chaque échantillon. La pause gèle la position.

Ce battement est une estimation. Il n'existe pas de grille de battements. `beat MS` sur la série enregistre `beatOffsetMs` de −2000 à 2000. La confiance de la correction de phase est volontairement basse (0,25).

## Cache

Huit profils en RAM, identifiés par l'identifiant Spotify. Le plus ancien est remplacé. Le fichier `/music-cache.bin` sur LittleFS survit au redémarrage. Son format est en version 2, avec la provenance du genre. MusicBrainz puis ReccoBeats ne sont appelés que lorsque Spotify indique un nouveau titre en lecture. Le même titre, une pause ou la reprise ne provoquent aucun appel. Un profil déjà complet en cache non plus. Spotify est interrogé avec un plancher d'attente entre deux réponses réussies (plus long à l'arrêt) pour laisser le tableau HTTP répondre.

## Danse et LED

Un profil mesuré ou simulé du morceau en cours produit une `MotionCue`, quel que soit le mode enregistré. MusicBrainz est interrogé d'abord : dès qu'un genre connu est décodé, le visage LED se met à jour sans attendre la fin de la chaîne ni ReccoBeats. ReccoBeats suit pour le tempo et l'énergie ; sa réponse relance la danse procédurale. Au changement de titre, la dernière danse procédurale continue jusqu'à ce qu'un profil utile arrive. Les équations de référence ne reprennent que s'il n'existe encore aucune danse procédurale, ou si le profil publié pour ce titre n'a ni caractéristique ni genre mesuré. Les gestes procéduraux partent ensuite de ces équations :

- le tempo mesuré règle la fréquence ;
- l'énergie, pondérée un peu par la loudness, règle l'amplitude ;
- la danceability élargit les déphasages ;
- l'acousticness ralentit le suivi ;
- une séquence change toutes les N battements (amplitude, phase, axes) ;
- si la vitesse demandée dépasse 85 % de la vitesse max de l'axe le plus lent du masque, la subdivision passe à 1, 2 puis 4 battements par geste.

Le coude ne recule pas au-delà de 20°. Les butées d'angle restent celles de la calibration. La matrice, GPIO 17, suit l'état du robot. Le réglage d'affichage du tableau ne la remplace pas. En danse, elle montre un visage et une couleur propres au genre du morceau. Un genre inconnu affiche l'égaliseur. Quand la danse revient aux équations de référence, le style est tiré au hasard parmi groove, robot et wave. L'égaliseur (genre inconnu) balaye le spectre en continu, du bleu au violet, au rose, au rouge, etc. La luminosité suit le battement. Une fois l'état idle atteint, le visage endormi reste figé sur ses pixels de référence. Pendant le retour vers cette pose, il respire et un Z se déplace lentement. La luminosité max du tableau n'est pas dépassée.

## Configuration

```text
beat 80             décalage en millisecondes
simprofile slow     jazz lent, aucun servo
simprofile fast     techno rapide
simprofile soft     ambient
simprofile loud     metal
simprofile empty    caractéristiques indisponibles
```

MusicBrainz et ReccoBeats n'ont pas de clé à saisir. Les secrets NVS restent au schéma 2. Un ancien blob de schéma 3, qui contenait une clé Last.fm, se charge encore : la clé est lue puis jetée, et n'est plus réécrite. L'export de configuration ne contient aucun secret.

Le mode danse `adaptive` du tableau active l'usage du profil. Le mode `reference` conserve les équations manuelles.

## Tests hôtes

`pio test -e native -f test_music` couvre l'analyse ReccoBeats, les URLs et les tags MusicBrainz, l'ordre ISRC puis album puis artiste, l'attente d'une seconde, l'horloge, le cache, le mode dégradé, le ralentissement mécanique et le fait que deux séquences ne restent pas sur la même consigne. Les tests de danse de référence restent séparés.

## Limites

- Cinq axes, pas six.
- Pas de grille de battements : la synchro reste approximative.
- Huit morceaux en cache.
- ReccoBeats peut ignorer un titre ; les champs restent alors invalides.
- MusicBrainz refuse plus d'une requête par seconde. La chaîne ISRC, morceau, album, artiste peut donc prendre plusieurs secondes, une seule fois par morceau absent du cache.
- Aucun modèle de collision chiffré n'a été ajouté : les limites déjà en place restent le garde-fou.
## Essai sur le robot

1. `pio run -e esp32 -t upload` (et `uploadfs` si le tableau a changé).
2. `simprofile empty`, puis `fast`, puis `soft` : aucun servo n'est commandé ; le journal confirme la simulation.
3. Lancer une lecture Spotify. Le premier morceau interroge MusicBrainz (genre / visage) puis ReccoBeats (tempo / énergie). Un titre déjà en cache ne relance pas les API.
4. `beat 100` puis `beat -100` pour observer le déphasage.
5. Couper le réseau : la danse suit l'horloge locale jusqu'au stale Spotify, puis le chemin de pause existant.
