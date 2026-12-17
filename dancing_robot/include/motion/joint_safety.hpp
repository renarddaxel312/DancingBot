#pragma once

#include "motion/joint_math.hpp"

namespace dancing {

// Modèle de collision futur. Le firmware n'en installe pas : les dimensions
// ne sont pas connues. Un rejet bloque toute la pose, sans la découper.
class PoseGuard {
public:
    virtual ~PoseGuard() = default;
    virtual bool allows(const float virtualRad[kJointCount]) const = 0;
};

struct JointOutput {
    float virtualRad = 0.0f;
    float servoRad = kArmOriginRad;
    uint16_t pulseUs = 1500;
    bool enabled = false;
};

struct SafetyOutput {
    JointOutput joints[kJointCount]{};
    bool poseRejected = false;
    bool invalidTarget = false;
};

// Limite la vitesse et l'accélération, sature les angles, puis convertit
// vers l'impulsion. Une articulation désactivée garde la dernière consigne
// envoyée. Elle ne revient à l'origine que sur holdOrigin().
class JointSafetyManager {
public:
    void reset(const JointConfig joints[kJointCount]);
    void setPoseGuard(const PoseGuard* guard) { guard_ = guard; }
    const JointConfig& joint(uint8_t index) const { return joints_[index]; }
    JointConfig& joint(uint8_t index) { return joints_[index]; }
    float command(uint8_t index) const { return command_[index]; }

    void holdOrigin();
    // Une seule articulation, sur son impulsion neutre, sans toucher aux autres.
    void commandToNeutral(uint8_t index);
    // Annule la vitesse résiduelle sans changer la dernière consigne.
    void freeze();
    // Place la consigne sur une pose connue, sans rampe. clampToDance laisse
    // passer une pose de repos hors des butées de calibration.
    void seed(const float pose[kJointCount], bool clampToDance = true);
    bool capture(uint8_t index, CalibrationCapture what);

    // clampToDance borne l'angle et l'impulsion aux butées de calibration.
    // velocityCap > 0 ralentit le pas (0 = vitesse max de l'axe).
    SafetyOutput step(const float targetVirtual[kJointCount], const bool enable[kJointCount],
                      float dtSeconds, bool clampToDance = true, float velocityCap = 0.0f);

private:
    JointConfig joints_[kJointCount]{};
    float command_[kJointCount]{};
    float velocity_[kJointCount]{};
    const PoseGuard* guard_ = nullptr;
};

}  // namespace dancing
