
#include <Arduino.h>
#include <Wire.h>
#include <PCA9685.h>

PCA9685 pca(0x40);

void setup() {
    Serial.begin(115200);
    delay(500);

    Wire.begin(21, 22, 100000);

    if (!pca.begin()) {
        Serial.println("ERREUR : PCA9685 non detecte");
        while (true) delay(1000);
    }

    Serial.println("PCA9685 detecte");

    if (pca.setFrequency(50) != PCA9685_OK) {
        Serial.println("ERREUR : configuration PWM");
        while (true) delay(1000);
    }

    delay(10);

    Serial.println("Initialisation terminee");
}

void loop() {
    Serial.println("Position 90 deg");
    Serial.printf("Retour PWM : %d\n",
                  pca.setPWM(0, 0, 307));
    delay(3000);

    Serial.println("Position 130 deg");
    Serial.printf("Retour PWM : %d\n",
                  pca.setPWM(0, 0, 353));
    delay(3000);
}
