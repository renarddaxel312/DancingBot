#include "net/settings.hpp"

#include "config/configuration.hpp"
#include "motion/joint_math.hpp"

#include <cmath>
#include <cstring>

namespace dancing {
namespace {

constexpr float kPi = 3.141592653589793f;

float degToRad(float degrees) {
    return degrees * kPi / 180.0f;
}

}  // namespace

bool danceStyleFromName(const char* name, DanceStyle& out) {
    if (name == nullptr) {
        return false;
    }
    if (std::strcmp(name, "groove") == 0) {
        out = DanceStyle::Groove;
        return true;
    }
    if (std::strcmp(name, "robot") == 0) {
        out = DanceStyle::Robot;
        return true;
    }
    if (std::strcmp(name, "wave") == 0) {
        out = DanceStyle::Wave;
        return true;
    }
    return false;
}

bool danceModeFromName(const char* name, DanceMode& out) {
    if (name == nullptr) {
        return false;
    }
    if (std::strcmp(name, "reference") == 0) {
        out = DanceMode::Reference;
        return true;
    }
    if (std::strcmp(name, "adaptive") == 0) {
        out = DanceMode::Adaptive;
        return true;
    }
    return false;
}

bool faceModeFromName(const char* name, FaceMode& out) {
    if (name == nullptr) {
        return false;
    }
    if (std::strcmp(name, "face") == 0) {
        out = FaceMode::Face;
        return true;
    }
    if (std::strcmp(name, "equalizer") == 0) {
        out = FaceMode::Equalizer;
        return true;
    }
    if (std::strcmp(name, "off") == 0) {
        out = FaceMode::Off;
        return true;
    }
    return false;
}

const char* danceStyleName(DanceStyle style) {
    if (style == DanceStyle::Robot) {
        return "robot";
    }
    if (style == DanceStyle::Wave) {
        return "wave";
    }
    return "groove";
}

const char* danceModeName(DanceMode mode) {
    return mode == DanceMode::Adaptive ? "adaptive" : "reference";
}

const char* faceModeName(FaceMode mode) {
    if (mode == FaceMode::Equalizer) {
        return "equalizer";
    }
    if (mode == FaceMode::Off) {
        return "off";
    }
    return "face";
}

bool applyDancePatch(AppConfig& config, const DancePatch& patch) {
    AppConfig next = config;
    if (patch.setBpm) {
        next.dance.manualBpm = patch.bpm;
    }
    if (patch.setEnergy) {
        next.dance.manualEnergy = patch.energy;
    }
    if (patch.setPhaseDeg) {
        float degrees = patch.phaseDeg;
        if (degrees >= 360.0f && degrees < 360.1f) {
            degrees = 0.0f;
        }
        next.dance.phaseOffset = degToRad(degrees);
    }
    if (patch.setWristDeg) {
        next.dance.wristRollAmplitude = degToRad(patch.wristDeg);
    }
    if (patch.setStyle) {
        next.dance.style = patch.style;
    }
    if (patch.setMode) {
        next.dance.mode = patch.mode;
    }
    if (patch.setFace) {
        next.user.faceMode = patch.face;
    }
    if (patch.setBrightness) {
        next.matrix.maxBrightnessPercent = patch.brightness;
    }
    if (patch.setSpotifyAuto) {
        next.dance.spotifyAuto = patch.spotifyAuto;
    }
    if (validateConfig(next) != ConfigError::Ok) {
        return false;
    }
    config = next;
    return true;
}

bool applyJointPatch(AppConfig& config, uint8_t joint, const JointPatch& patch) {
    if (joint >= kJointCount) {
        return false;
    }
    const bool keepRest = config.rest.defined;
    const uint16_t restPulse =
        keepRest ? virtualToPulseUsWide(config.joints[joint], config.rest.joint[joint]) : 0;
    AppConfig next = config;
    JointConfig& item = next.joints[joint];
    if (patch.setMinPulse) {
        item.minPulseUs = patch.minPulse;
    }
    if (patch.setMaxPulse) {
        item.maxPulseUs = patch.maxPulse;
    }
    if (patch.setNeutralPulse) {
        item.neutralPulseUs = patch.neutralPulse;
    }
    if (patch.setVelocity) {
        item.maxVelocity = patch.velocity;
    }
    if (patch.setAcceleration) {
        item.maxAcceleration = patch.acceleration;
    }
    if (patch.setInverted) {
        item.inverted = patch.inverted;
    }
    if (keepRest) {
        next.rest.joint[joint] = pulseUsToVirtual(item, restPulse);
    }
    if (validateConfig(next) != ConfigError::Ok) {
        return false;
    }
    config = next;
    return true;
}

bool poseNearIdle(const float pose[kJointCount], float energy) {
    if (pose == nullptr || !std::isfinite(energy) || energy > 0.02f) {
        return false;
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!std::isfinite(pose[i]) || std::fabs(pose[i] - kIdlePose[i]) > 0.02f) {
            return false;
        }
    }
    return true;
}

}  // namespace dancing
