# Spotify

Le firmware interroge `GET https://api.spotify.com/v1/me/player`. Scope : `user-read-playback-state`. Pas d’`audio-features` ni d’`audio-analysis` Spotify.

## Application développeur

1. Créer une app sur le [dashboard Spotify](https://developer.spotify.com/dashboard).
2. Mode développement ; Premium côté compte ; allowlist ≤ 5 utilisateurs.
3. Redirect exacte : `http://127.0.0.1:8888/callback` (`localhost` refusé).
4. Pas de client secret (PKCE).
5. Quota développement : un poll trop fréquent peut déclencher `QUOTA_EXCEEDED` (≥ 15 min d’attente).

## Associer le robot

Robot sur le Wi-Fi, NTP valide, firmware flashé. Depuis `dancing_robot/` :

```bash
python3 tools/spotify_provision.py --self-test
python3 tools/spotify_provision.py --client-id VOTRE_CLIENT_ID --host dancingrobot.local
```

Mot de passe d’interface demandé, ou variable `DANCING_ROBOT_PASSWORD` (jamais dans le dépôt ni en argument shell durable). L’outil ouvre le navigateur, reçoit le code, poste le refresh token via `POST /api/spotify`. Rien n’est écrit sur le disque du PC.

Retrait : bouton « Oublier Spotify » ou `spotify clear` en série.

## Comportement du client

Tâche `spotify`, cœur 0, priorité 1. Pas de mutex pendant le TLS.

- Track en lecture + auto coché → `PlaybackStarted` / danse.
- Pause explicite → IDLE immédiat, PWM tenu sur la dernière impulsion.
- Fin, épisode, pub → retour vers le repos.
- Changement de titre → `TrackChanged` (la danse procédurale précédente est tenue jusqu’au nouveau profil).
- 401 → refresh access token une fois.
- 403 → attente 1 min.
- 429 → `Retry-After` ; `QUOTA_EXCEEDED` ≥ 15 min.
- Corps tronqué pendant une lecture déjà annoncée → on garde l’état (pas de fausse pause).
- Plancher entre deux succès : **800 ms** en lecture, **1500 ms** à l’arrêt (évite de bloquer le tableau). Une valeur NVS 0 ou 2000 est ramenée à 400 au chargement, puis le plancher ci-dessus s’applique en tâche.
- Avant chaque HTTPS : attente si un client web est actif.

Le tableau n’affiche jamais les jetons. Les logs masquent `refresh_token`, `access_token`, `Bearer`.

## Références

- [Get Playback State](https://developer.spotify.com/documentation/web-api/reference/get-information-about-the-users-current-playback)
- [Authorization Code with PKCE](https://developer.spotify.com/documentation/web-api/tutorials/code-pkce-flow)
- [Rate limits](https://developer.spotify.com/documentation/web-api/concepts/rate-limits)
