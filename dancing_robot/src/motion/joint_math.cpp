#include "motion/joint_math.hpp"

#include "config/configuration.hpp"

#include <cmath>

namespace dancing {
namespace {

float direction(const JointConfig& joint) {
    return joint.inverted ? -1.0f : 1.0f;
}

float microsecondsPerVirtualRad(const JointConfig& joint) {
    const float span = joint.maxAngle - joint.minAngle;
    if (!(span > 0.0f)) {
        return 0.0f;
    }
    return static_cast<float>(joint.maxPulseUs - joint.minPulseUs) / span;
}

}  // namespace

uint16_t servoRadToMg996PulseUs(float servoRad) {
    constexpr float kPulseAt0Us = 500.0f;
    constexpr float kPulseAt180Us = 2500.0f;
    constexpr float kPi = 3.141592653589793f;
    const float degrees = servoRad * (180.0f / kPi);
    const float pulse = kPulseAt0Us + degrees * ((kPulseAt180Us - kPulseAt0Us) / 180.0f);
    const int rounded = static_cast<int>(std::lround(pulse));
    if (rounded < 500) {
        return 500;
    }
    if (rounded > 2500) {
        return 2500;
    }
    return static_cast<uint16_t>(rounded);
}

void applyElbowServoRange(JointConfig& joint) {
    const uint16_t previousNeutral = joint.neutralPulseUs;
    const uint16_t previousMax = joint.maxPulseUs;
    joint.physicalNeutral = kElbowStraightRad;
    joint.minAngle = -kElbowBackRad;
    joint.minPulseUs = servoRadToMg996PulseUs(0.0f);
    joint.neutralPulseUs = servoRadToMg996PulseUs(kElbowStraightRad);
    // Une butée déjà enregistrée avec le bras tendu à 722 µs est un choix.
    // L'ancienne fenêtre 1500/1900, elle, est remplacée par la course de l'angle.
    const bool keepMax = previousNeutral == joint.neutralPulseUs && previousMax > joint.neutralPulseUs &&
                         previousMax <= 2500;
    joint.maxPulseUs =
        keepMax ? previousMax : servoRadToMg996PulseUs(kElbowStraightRad + joint.maxAngle);
}

void applyWristServoRange(JointConfig& joint) {
    joint.minPulseUs = servoRadToMg996PulseUs(0.0f);
    joint.neutralPulseUs = servoRadToMg996PulseUs(kArmOriginRad);
    joint.maxPulseUs = servoRadToMg996PulseUs(kArmOriginRad * 2.0f);
}

float virtualToServoRad(const JointConfig& joint, float virtualRad) {
    const float delta = (virtualRad - joint.virtualNeutral) * joint.gearRatio;
    return joint.physicalNeutral + direction(joint) * delta;
}

int virtualToPulseCount(const JointConfig& joint, float virtualRad) {
    const float scale = microsecondsPerVirtualRad(joint);
    const float delta = direction(joint) * (virtualRad - joint.virtualNeutral) * scale;
    const float pulse = static_cast<float>(joint.neutralPulseUs) + delta;
    if (!std::isfinite(pulse)) {
        return static_cast<int>(joint.neutralPulseUs);
    }
    return static_cast<int>(std::lround(pulse));
}

uint16_t virtualToPulseUs(const JointConfig& joint, float virtualRad) {
    return clampPulseUs(joint, virtualToPulseCount(joint, virtualRad));
}

uint16_t virtualToPulseUsWide(const JointConfig& joint, float virtualRad) {
    const int pulse = virtualToPulseCount(joint, virtualRad);
    if (pulse < 400) {
        return 400;
    }
    if (pulse > 2800) {
        return 2800;
    }
    return static_cast<uint16_t>(pulse);
}

bool virtualPulseOutsideCalibration(const JointConfig& joint, float virtualRad) {
    const int pulse = virtualToPulseCount(joint, virtualRad);
    return pulse < static_cast<int>(joint.minPulseUs) || pulse > static_cast<int>(joint.maxPulseUs);
}

float virtualInsideCalibration(const JointConfig& joint, float virtualRad) {
    const int pulse = virtualToPulseCount(joint, virtualRad);
    if (pulse < static_cast<int>(joint.minPulseUs)) {
        return pulseUsToVirtual(joint, joint.minPulseUs);
    }
    if (pulse > static_cast<int>(joint.maxPulseUs)) {
        return pulseUsToVirtual(joint, joint.maxPulseUs);
    }
    return virtualRad;
}

float pulseUsToVirtual(const JointConfig& joint, uint16_t pulseUs) {
    const float scale = microsecondsPerVirtualRad(joint);
    if (!(scale > 0.0f)) {
        return joint.virtualNeutral;
    }
    const float deltaUs = static_cast<float>(pulseUs) - static_cast<float>(joint.neutralPulseUs);
    return joint.virtualNeutral + direction(joint) * deltaUs / scale;
}

float clampVirtual(const JointConfig& joint, float virtualRad) {
    if (!(virtualRad > joint.minAngle)) {
        return joint.minAngle;
    }
    if (virtualRad > joint.maxAngle) {
        return joint.maxAngle;
    }
    return virtualRad;
}

uint16_t clampPulseUs(const JointConfig& joint, int pulseUs) {
    if (pulseUs < static_cast<int>(joint.minPulseUs)) {
        return joint.minPulseUs;
    }
    if (pulseUs > static_cast<int>(joint.maxPulseUs)) {
        return joint.maxPulseUs;
    }
    return static_cast<uint16_t>(pulseUs);
}

uint16_t pulseUsToTicks(uint16_t pulseUs) {
    // 50 Hz : 20 000 µs pour 4096 pas. 4096 est le bit FULL, donc 4095 max.
    const uint32_t ticks = (static_cast<uint32_t>(pulseUs) * 4096u + 10000u) / 20000u;
    if (ticks > 4095u) {
        return 4095;
    }
    return static_cast<uint16_t>(ticks);
}

bool captureCalibration(JointConfig& joint, CalibrationCapture what, uint16_t pulseUs) {
    if (pulseUs < 400 || pulseUs > 2800) {
        return false;
    }
    JointConfig next = joint;
    if (what == CalibrationCapture::Origin) {
        if (pulseUs <= next.minPulseUs || pulseUs >= next.maxPulseUs) {
            return false;
        }
        next.neutralPulseUs = pulseUs;
        next.virtualNeutral = 0.0f;
        next.physicalNeutral = next.channel == kElbowJoint ? kElbowStraightRad : kArmOriginRad;
    } else if (what == CalibrationCapture::Min) {
        if (pulseUs + 50 >= next.neutralPulseUs) {
            return false;
        }
        next.minPulseUs = pulseUs;
    } else {
        if (pulseUs <= next.neutralPulseUs + 50) {
            return false;
        }
        next.maxPulseUs = pulseUs;
    }
    AppConfig probe = ConfigurationManager::makeDefaults();
    bool placed = false;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (probe.joints[i].channel == next.channel) {
            probe.joints[i] = next;
            placed = true;
            break;
        }
    }
    if (!placed || validateConfig(probe) != ConfigError::Ok) {
        return false;
    }
    joint = next;
    return true;
}

}  // namespace dancing
