#pragma once

#include "config/types.hpp"
#include "core/state_machine.hpp"
#include "music/profile.hpp"

#include <cstdint>

namespace dancing {

struct Rgb {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

enum class MatrixAnimation : uint8_t {
    Off = 0,
    Startup,
    Wifi,
    Spotify,
    Happy,
    Sleep,
    Blink,
    Error,
    Heart,
    Note,
    Equalizer,
    Pulse,
    Rest,
};

Rgb hsvToRgb(float hueDeg, float saturation, float value);
Rgb styleColor(DanceStyle style, float value);
float styleHue(DanceStyle style);
// Rapproche une teinte de sa cible par le plus court arc, d'au plus `maxStep` degrés.
float approachHue(float current, float target, float maxStep);

void clearFrame(Rgb* pixels, int count);
void paintIndices(Rgb* pixels, int count, const uint8_t* indices, int indexCount, Rgb color);
void scaleBrightness(Rgb* pixels, int count, uint8_t percent);
float estimatedCurrentMa(const Rgb* pixels, int count);
void limitCurrent(Rgb* pixels, int count, float maxMa);
void blendFrames(const Rgb* from, const Rgb* to, int count, float t, Rgb* out);

// `phase` va de 0 à 1 pour les animations temporelles. `bands` a 8 valeurs
// entre 0 et 1 pour l'égaliseur. Les pixels sont logiques, avant mapping.
// `equalizerHue` négatif prend la teinte du style ; sinon l'égaliseur utilise cette teinte.
void renderLogical(MatrixAnimation animation, float phase, DanceStyle style, const float bands[8],
                   Rgb* pixels, int count, float equalizerHue = -1.0f);
// Teinte partagée avec l'horloge musicale. `musical` faux laisse l'image intacte.
void tintMusical(Rgb* pixels, int count, float beatPhase, float valence, float energy, bool musical);
// Visage et couleur propres au genre. Le battement ne fait varier que la luminosité.
void renderGenreFace(GenreFamily genre, float beatPhase, Rgb* pixels, int count);
MatrixAnimation animationForState(RobotState state, float seconds);

const uint8_t* happyFaceIndices(int& count);
const uint8_t* sleepingFaceIndices(int& count);
const uint8_t* blinkingFaceIndices(int& count);

}  // namespace dancing
