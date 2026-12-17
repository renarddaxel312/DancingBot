# Calibration série

Procédure du firmware de la phase 2. Elle n'a pas été exécutée sur une carte : aucun servo n'a bougé, aucune impulsion n'a été mesurée à l'oscilloscope.

Le port est 115200. `help` rappelle les commandes. Au démarrage, OE est haut et tous les canaux du PCA9685 sont éteints. La matrice s'allume selon l'état, au plus à 25 % de luminosité. Ce n'est pas un mouvement d'axe.

## Origine

Le bras complètement tendu est l'angle virtuel 0. Pour la base, l'épaule et le panneau, l'image électrique de départ non calibrée reste 1500 µs (90°). Pour le coude MG996R, le droit (virtuel 0) correspond à **20° servo ≈ 722 µs** sur la plage 500–2500 µs. Le poignet utilise aussi 500–2500 µs.

La pose de danse `{ 0, 0.12, 1.05, -0.45, 0 }` rad est un écart depuis ce bras tendu. Elle n'est pas envoyée pendant la calibration.

## Bouger un seul axe

```
cal 2
arm
jog 20
jog -10
origin
```

`cal N` choisit l'axe 0 à 4 et entre en calibration. `arm` autorise la sortie de cet axe seulement. `jog` ajoute des microsecondes à l'impulsion en cours, dans la fenêtre min/max, puis le filtre de vitesse et d'accélération rejoint la cible. `origin` ramène la cible au bras tendu. `disarm` ou `exit` coupent les sorties.

Un servo coupé peut avoir été entraîné par la mécanique. Le premier `arm` le ramène à l'impulsion d'origine d'un coup : il n'y a pas de capteur de position.

## Enregistrer

À la pose bras tendu, après avoir attendu la fin du mouvement :

```
setorigin
```

L'impulsion alors commandée devient l'image de 90°, et la consigne virtuelle revient à 0 sans changer cette impulsion. `min` et `max` enregistrent les butées, qui doivent rester à plus de 50 µs du neutre, entre 400 et 2800 µs.

```
invert
done
save
```

`invert` retourne le sens si un `jog` positif plie l'axe au lieu de l'ouvrir. `done` marque l'axe calibré en RAM. `save` écrit la configuration publique. Les secrets ne sont pas dans ce blob.

`zone ok` pose le drapeau « zone acceptée ». Il ne mesure rien. Sans ce drapeau, et sans les cinq `done`, la danse ne peut pas armer les cinq axes. La danse elle-même n'est pas encore calculée.

## Sans mouvement

`i2c` balaye le bus. `pca` dit si le circuit à 0x40 répond. `status` rappelle l'état et l'axe choisi. `led face`, `led sleep`, `led heart`, `led note`, `led eq`, `led error`, `led wifi` et `led off` ne touchent pas les servos. `led auto` rend la main à l'animation d'état. `sim` calcule deux secondes de danse de référence et affiche les cinq angles en milliradians. Elle n'écrit aucune consigne servo.
