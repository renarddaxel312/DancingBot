#pragma once

#include "config/types.hpp"

namespace dancing {

constexpr float kTwoPi = 6.283185307179586f;

// Paramètres du mode REFERENCE. Le mode adaptatif n'est pas calculé ici.
struct DanceParameters {
    float bpm = kReferenceBpm;
    float targetEnergy = kReferenceEnergy;
    float phaseOffset = kReferencePhaseOffset;
    float wristRollAmplitude = kReferenceWristRollAmplitude;
    DanceStyle style = DanceStyle::Groove;
};

float styleFactor(DanceStyle style);
float danceWave(DanceStyle style, float x);

// Équations de la simulation, sans filtre. `filteredEnergy` est l'amplitude `a`.
void evaluateReferenceTargets(float theta, float filteredEnergy, const DanceParameters& params,
                              float qTarget[kJointCount]);

// Graine déterministe pour une future chorégraphie. Le mode REFERENCE ne l'utilise pas.
uint32_t trackChoreographySeed(const char* trackId);

// Consigne déjà agrégée. Le moteur ne parle à aucune API.
// subdivisionBeats vaut 0,5, 1, 2 ou 4 battements par geste.
struct MotionCue {
    bool active = false;
    bool bpmFromMusic = false;
    bool energyFromMusic = false;
    bool acousticnessKnown = false;
    float bpm = 0.0f;
    float energy = 0.0f;
    float acousticness = 0.0f;
    float valence = 0.5f;
    float danceability = 0.5f;
    float subdivisionBeats = 1.0f;
    float fluidity = 0.5f;
    uint8_t jointMask = 0x1Fu;
    uint16_t transitionBeats = 16;
    uint32_t seed = 1;
    uint32_t beatIndex = 0;
    float minAngle[kJointCount]{};
    float maxAngle[kJointCount]{};
    float maxVelocity[kJointCount]{};
};

// Période de geste la plus proche de `preferred`, sans dépasser la vitesse max.
float chooseSubdivision(float bpm, float amplitude, float maxVelocity, float preferred);

// Avance `theta` par intégration, filtre l'énergie et suit les consignes.
// Aucune écriture matérielle.
class DanceEngine {
public:
    void reset(const DanceParameters& params);
    // Reprend la pose filtrée sur les dernières consignes, sans remettre theta à zéro.
    void resumeFrom(const float pose[kJointCount]);
    void setParameters(const DanceParameters& params);
    void setBpm(float bpm);
    void setTargetEnergy(float energy);
    void setStyle(DanceStyle style);
    void setPhaseOffset(float radians);
    void setWristRollAmplitude(float radians);
    void setMotionCue(const MotionCue* cue);

    // Rapproche la phase d'un beat sans l'y coller.
    void correctPhase(float beatPhaseError, float confidence, float dtSeconds);

    void step(float dtSeconds);

    float theta() const { return theta_; }
    float filteredEnergy() const { return filteredEnergy_; }
    const float* pose() const { return q_; }
    const float* target() const { return qTarget_; }
    const DanceParameters& parameters() const { return params_; }

private:
    DanceParameters params_{};
    MotionCue cue_{};
    float theta_ = 0.0f;
    float filteredEnergy_ = 0.0f;
    float q_[kJointCount]{};
    float qTarget_[kJointCount]{};
};

}  // namespace dancing
