# Danse de référence

Le moteur vit dans `include/motion/dance_engine.hpp`. Il n'inclut pas Arduino et n'écrit aucun registre. Les angles sont en radians, comptés depuis le bras tendu. Au démarrage d'une danse, le runtime ajoute l'écart de ces équations aux dernières impulsions déjà envoyées : le bras ne revient pas au bras tendu.

La base, l'épaule et le coude restent sur cette génération. Le poignet et le panneau peuvent recevoir en plus `alpha * q_audio` lorsque le PC envoie un flux audio fiable. Sans flux, alpha vaut 0 et la consigne est exactement l'écart procédural. Les limites articulaires, de vitesse et d'accélération s'appliquent après cette somme. Voir `docs/AUDIO_REACTIVE.md`.

## Entrées

| Paramètre | Défaut | Rôle |
| --- | --- | --- |
| BPM | 124 | Avance `theta` |
| Énergie cible | 0,65 | Amplitude, filtrée |
| Déphasage | π/2 | Coude et poignet |
| Amplitude de roulis | 80° | Panneau LED, axe 4 |
| Style | Groove | Forme d'onde et facteur |

Le point de test du cahier est différent : énergie 0,43 et déphasage 252°.

## Temps et énergie

```
theta += dt * bpm / 60 * 2π
énergie += (cible - énergie) * min(1, dt * 4)
```

Au repos la cible vaut 0. Un changement de BPM n'écrit pas `theta`. Une correction de battement ajoute `erreur * confiance * min(1, dt * 2)`.

## Styles

| Style | Facteur | Onde |
| --- | --- | --- |
| Groove | 1 | sin |
| Robot | 1,5 | tanh(3 sin) |
| Wave | 0,5 | sin |

## Axes

`a` est l'énergie filtrée, `t` la phase, `p` le déphasage, `f` le facteur.

```
q0 = a * 0,85 * onde(t * 0,5 * f)
q1 = 0,12 + a * 0,47 * onde(t * f)
q2 = 1,05 + a * 0,66 * onde(t * f + p)
q3 = -0,45 + a * 0,50 * onde(t * 0,5 + p + 1)
q4 = amplitude * a * onde(t * 0,5 * f + 1,4)
q  += (qCible - q) * min(1, dt * 7)
```

L'argument de `q3` ne contient pas `f`. Le filtre de pose ne remplace pas les limites de vitesse : elles restent dans `JointSafetyManager` avant l'écriture PCA9685.
