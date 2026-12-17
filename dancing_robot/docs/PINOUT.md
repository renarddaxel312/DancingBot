# Brochage

Deux cibles. Les valeurs sont les défauts de `GpioConfig` pour chaque compilation. Sur la carte classique, SDA 21 et SCL 22 répondent sur le PCA9685, et le data de la matrice est sur le GPIO 17.

## ESP32 classique branché

Carte 38 broches, puce ESP32, port `/dev/ttyUSB0`. Environnement PlatformIO `esp32`, flash 4 Mio, partition `partitions_4MB.csv`. Les GPIO 6 à 11 sont la mémoire flash : le firmware les refuse.

| Signal | GPIO | Remarque |
| --- | --- | --- |
| I2C SDA | 21 | PCA9685, adresse 0x40 |
| I2C SCL | 22 | PCA9685 |
| PCA9685 OE | masse | Pas une broche de l'ESP. Actif à l'état bas, tenu à la masse. |
| WS2812B DIN | 17 | Câble data de la matrice sur cette carte. |
| INMP441 BCLK | 26 | Non branché. Le microphone n'est pas démarré. |
| INMP441 WS | 25 | Non branché. |
| INMP441 SD | 33 | Non branché. |

## ESP32-S3 — proposition, non flashée

Proposition pour un ESP32-S3-DevKitC-1, environnement `esp32s3`, flash 8 Mio. Aucun câble n'a été vérifié sur une carte S3.

| Signal | GPIO | Remarque |
| --- | --- | --- |
| I2C SDA | 8 | PCA9685 |
| I2C SCL | 9 | PCA9685, adresse 0x40 |
| PCA9685 OE | 10 | Actif à l'état bas. Prévoir un tirage vers le haut pour que les sorties PWM restent coupées pendant le reset. |
| WS2812B DIN | 4 | Niveau 5 V à adapter si la matrice est alimentée en 5 V. |
| INMP441 BCLK | 5 | 16 kHz |
| INMP441 WS | 6 | Canal gauche si L/R est à la masse |
| INMP441 SD | 7 | Entrée I2S |

| Articulation | Servo | Canal PCA9685 |
| --- | --- | --- |
| J1 base, lacet | MG996R | 0 |
| J2 épaule | MG996R | 1 |
| J3 coude | MG996R | 2 |
| J4 poignet, tangage | MG996R (500–2500 µs) | 3 |
| J5 roulis du panneau | MG996R / panneau | 4 |

Alimentation des servos : batterie Li-ion et régulateur externe, masse commune avec l'ESP32, 5 V des servos non pris sur le 3,3 V de la carte. L'interrupteur coupe l'alimentation. Ce firmware ne pilote pas cet interrupteur.

Sur l'image S3, la validation refuse les broches qui empêchent le boot ou qui n'existent pas : 0, 3, 22, 23, 24, 25, 45, 46. Les défauts S3 n'utilisent pas 19, 20 ni 26 à 37.

Sur l'image classique, la validation n'accepte que 4, 5, 13 à 19, 21 à 23, 25 à 27, 32 et 33. L'OE absent se note −1.

Ce tableau n'est pas un plan de fabrication. Le sens de montage des palonniers se règle avec `invert` pendant la calibration, décrite dans `CALIBRATION.md` et non exécutée sur le robot.
