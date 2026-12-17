#pragma once

#include "config/types.hpp"

namespace dancing {

struct DancePatch {
    bool setBpm = false;
    float bpm = 0.0f;
    bool setEnergy = false;
    float energy = 0.0f;
    bool setPhaseDeg = false;
    float phaseDeg = 0.0f;
    bool setWristDeg = false;
    float wristDeg = 0.0f;
    bool setStyle = false;
    DanceStyle style = DanceStyle::Groove;
    bool setMode = false;
    DanceMode mode = DanceMode::Reference;
    bool setFace = false;
    FaceMode face = FaceMode::Face;
    bool setBrightness = false;
    uint8_t brightness = 25;
    bool setSpotifyAuto = false;
    bool spotifyAuto = true;
};

struct JointPatch {
    bool setMinPulse = false;
    uint16_t minPulse = 0;
    bool setMaxPulse = false;
    uint16_t maxPulse = 0;
    bool setNeutralPulse = false;
    uint16_t neutralPulse = 0;
    bool setVelocity = false;
    float velocity = 0.0f;
    bool setAcceleration = false;
    float acceleration = 0.0f;
    bool setInverted = false;
    bool inverted = false;
};

bool danceStyleFromName(const char* name, DanceStyle& out);
bool danceModeFromName(const char* name, DanceMode& out);
bool faceModeFromName(const char* name, FaceMode& out);
const char* danceStyleName(DanceStyle style);
const char* danceModeName(DanceMode mode);
const char* faceModeName(FaceMode mode);

// N'écrit la configuration que si toutes les valeurs demandées sont valides.
bool applyDancePatch(AppConfig& config, const DancePatch& patch);
bool applyJointPatch(AppConfig& config, uint8_t joint, const JointPatch& patch);

// La pose simulée a rejoint le repos du cahier.
bool poseNearIdle(const float pose[kJointCount], float energy);

}  // namespace dancing
