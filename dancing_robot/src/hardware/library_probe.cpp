// Force la compilation des bibliothèques figées, sans les initialiser.
// Aucun begin(), aucun show(), aucune écriture I2C ou RMT.

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PCA9685.h>
#include <arduinoFFT.h>
#include <Adafruit_NeoPixel.h>

namespace dancing {

static void libraryAbiProbe() {
    JsonDocument doc;
    doc["phase"] = 1;

    PCA9685 pca(0x40);
    (void)pca.getAddress();

    float real[8] = {};
    float imag[8] = {};
    ArduinoFFT<float> fft(real, imag, 8, 16000.0f);
    (void)fft;

    // NEO_KHZ800 passe par le contrôleur RMT de l'ESP32. Le constructeur
    // n'est pas exécuté : cette fonction n'est pas appelée.
    Adafruit_NeoPixel pixels(0, 4, NEO_GRB + NEO_KHZ800);
    (void)pixels.numPixels();
}

void (*const unusedLibraryProbe)() __attribute__((used)) = &libraryAbiProbe;

}  // namespace dancing
