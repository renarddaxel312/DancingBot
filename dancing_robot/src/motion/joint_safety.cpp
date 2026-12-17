#include "motion/joint_safety.hpp"

#include <cmath>

namespace dancing {
namespace {

bool finite(float value) {
    return std::isfinite(value);
}

float clampf(float value, float lo, float hi) {
    if (value < lo) {
        return lo;
    }
    if (value > hi) {
        return hi;
    }
    return value;
}

}  // namespace

void JointSafetyManager::reset(const JointConfig joints[kJointCount]) {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        joints_[i] = joints[i];
        command_[i] = joints[i].virtualNeutral;
        velocity_[i] = 0.0f;
    }
}

void JointSafetyManager::seed(const float pose[kJointCount], bool clampToDance) {
    if (pose == nullptr) {
        return;
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!finite(pose[i])) {
            continue;
        }
        command_[i] = clampToDance ? clampVirtual(joints_[i], pose[i]) : pose[i];
        velocity_[i] = 0.0f;
    }
}

void JointSafetyManager::freeze() {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        velocity_[i] = 0.0f;
    }
}

void JointSafetyManager::commandToNeutral(uint8_t index) {
    if (index >= kJointCount) {
        return;
    }
    command_[index] = joints_[index].virtualNeutral;
    velocity_[index] = 0.0f;
}

void JointSafetyManager::holdOrigin() {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        command_[i] = joints_[i].virtualNeutral;
        velocity_[i] = 0.0f;
    }
}

bool JointSafetyManager::capture(uint8_t index, CalibrationCapture what) {
    if (index >= kJointCount) {
        return false;
    }
    const uint16_t pulse = virtualToPulseUs(joints_[index], command_[index]);
    if (!captureCalibration(joints_[index], what, pulse)) {
        return false;
    }
    if (what == CalibrationCapture::Origin) {
        command_[index] = joints_[index].virtualNeutral;
        velocity_[index] = 0.0f;
    }
    return true;
}

SafetyOutput JointSafetyManager::step(const float targetVirtual[kJointCount],
                                      const bool enable[kJointCount], float dtSeconds,
                                      bool clampToDance, float velocityCap) {
    SafetyOutput out;
    float dt = dtSeconds;
    if (!(dt > 0.0f) || dt > 0.05f) {
        dt = 0.02f;
    }

    float savedCommand[kJointCount];
    float savedVelocity[kJointCount];
    for (uint8_t i = 0; i < kJointCount; ++i) {
        savedCommand[i] = command_[i];
        savedVelocity[i] = velocity_[i];
    }

    float desired[kJointCount];
    bool invalid = false;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!enable[i]) {
            velocity_[i] = 0.0f;
            desired[i] = command_[i];
            continue;
        }
        if (!finite(targetVirtual[i])) {
            invalid = true;
            desired[i] = command_[i];
            continue;
        }
        const float goal =
            clampToDance ? clampVirtual(joints_[i], targetVirtual[i]) : targetVirtual[i];
        float speed = joints_[i].maxVelocity;
        if (velocityCap > 0.0f && velocityCap < speed) {
            speed = velocityCap;
        }
        const float error = goal - command_[i];
        const float maxDv = joints_[i].maxAcceleration * dt;
        float desiredVel = clampf(error / dt, -speed, speed);
        desiredVel = clampf(desiredVel, velocity_[i] - maxDv, velocity_[i] + maxDv);
        desiredVel = clampf(desiredVel, -speed, speed);
        const float step = desiredVel * dt;
        if (std::fabs(step) >= std::fabs(error)) {
            command_[i] = goal;
            velocity_[i] = 0.0f;
        } else {
            command_[i] += step;
            velocity_[i] = desiredVel;
        }
        desired[i] = command_[i];
    }

    if (guard_ != nullptr && !guard_->allows(desired)) {
        out.poseRejected = true;
        for (uint8_t i = 0; i < kJointCount; ++i) {
            command_[i] = savedCommand[i];
            velocity_[i] = savedVelocity[i];
            desired[i] = command_[i];
        }
    }

    out.invalidTarget = invalid;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        out.joints[i].virtualRad = desired[i];
        out.joints[i].servoRad = virtualToServoRad(joints_[i], desired[i]);
        const int rawPulse = virtualToPulseCount(joints_[i], desired[i]);
        const bool rawOutside = rawPulse < static_cast<int>(joints_[i].minPulseUs) ||
                                rawPulse > static_cast<int>(joints_[i].maxPulseUs);
        // Tant que la consigne est hors des butées, l'impulsion suit la consigne.
        // La ramener d'un coup à la butée ferait sauter le servo.
        out.joints[i].pulseUs = (!clampToDance || rawOutside)
                                    ? virtualToPulseUsWide(joints_[i], desired[i])
                                    : virtualToPulseUs(joints_[i], desired[i]);
        // Une consigne invalide est ignorée. La sortie reste armée sur la
        // dernière commande finie, pour ne pas couper le PWM au milieu d'un pas.
        out.joints[i].enabled = enable[i];
    }
    return out;
}

}  // namespace dancing
