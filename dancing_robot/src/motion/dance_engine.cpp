#include "motion/dance_engine.hpp"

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

float styleFactor(DanceStyle style) {
    if (style == DanceStyle::Robot) {
        return 1.5f;
    }
    if (style == DanceStyle::Wave) {
        return 0.5f;
    }
    return 1.0f;
}

float danceWave(DanceStyle style, float x) {
    const float s = std::sin(x);
    if (style == DanceStyle::Robot) {
        return std::tanh(3.0f * s);
    }
    return s;
}

void evaluateReferenceTargets(float theta, float filteredEnergy, const DanceParameters& params,
                              float qTarget[kJointCount]) {
    const float a = filteredEnergy;
    const float t = theta;
    const float p = params.phaseOffset;
    const float f = styleFactor(params.style);
    qTarget[0] = a * 0.85f * danceWave(params.style, t * 0.5f * f);
    qTarget[1] = 0.12f + a * 0.47f * danceWave(params.style, t * f);
    qTarget[2] = 1.05f + a * 0.66f * danceWave(params.style, t * f + p);
    // Le coude ne recule que de 20° derrière le bras tendu (angle virtuel 0).
    if (qTarget[2] < -kElbowBackRad) {
        qTarget[2] = -kElbowBackRad;
    }
    qTarget[3] = -0.45f + a * 0.50f * danceWave(params.style, t * 0.5f + p + 1.0f);
    qTarget[4] = params.wristRollAmplitude * a * danceWave(params.style, t * 0.5f * f + 1.4f);
}

float chooseSubdivision(float bpm, float amplitude, float maxVelocity, float preferred) {
    float beats = preferred;
    if (!(beats == 0.5f || beats == 1.0f || beats == 2.0f || beats == 4.0f)) {
        beats = 1.0f;
    }
    if (!finite(bpm) || !finite(amplitude) || !finite(maxVelocity) || !(maxVelocity > 0.0f)) {
        return 4.0f;
    }
    const float travel = std::fabs(amplitude);
    for (uint8_t attempt = 0; attempt < 4; ++attempt) {
        const float omega = travel * (bpm / 60.0f) * kTwoPi / beats;
        if (omega <= maxVelocity * 0.85f) {
            return beats;
        }
        beats *= 2.0f;
        if (beats > 4.0f) {
            return 4.0f;
        }
    }
    return 4.0f;
}

uint32_t mixSeed(uint32_t seed, uint32_t sequence) {
    uint32_t hash = seed ^ (sequence * 2246822519u);
    hash *= 16777619u;
    return hash;
}

void evaluateProceduralTargets(float theta, float filteredEnergy, const DanceParameters& params,
                               const MotionCue& cue, float qTarget[kJointCount]) {
    DanceParameters varied = params;
    const uint32_t span = cue.transitionBeats == 0 ? 16u : cue.transitionBeats;
    const uint32_t sequence = cue.beatIndex / span;
    const uint32_t hash = mixSeed(cue.seed == 0 ? 1u : cue.seed, sequence);
    const float amp = 0.75f + 0.25f * (static_cast<float>(hash & 255u) / 255.0f);
    varied.phaseOffset += (static_cast<float>((hash >> 8) & 255u) / 255.0f) * 0.8f * cue.danceability;
    const float slowed = theta / cue.subdivisionBeats;
    evaluateReferenceTargets(slowed, filteredEnergy * amp, varied, qTarget);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const bool used = (cue.jointMask & (1u << i)) != 0;
        if (!used) {
            qTarget[i] = kIdlePose[i];
        }
        if (qTarget[i] < cue.minAngle[i]) {
            qTarget[i] = cue.minAngle[i];
        }
        if (qTarget[i] > cue.maxAngle[i]) {
            qTarget[i] = cue.maxAngle[i];
        }
    }
    if (qTarget[kElbowJoint] < -kElbowBackRad) {
        qTarget[kElbowJoint] = -kElbowBackRad;
    }
}

uint32_t trackChoreographySeed(const char* trackId) {
    uint32_t hash = 2166136261u;
    if (trackId == nullptr) {
        return hash;
    }
    for (const char* cursor = trackId; *cursor != '\0'; ++cursor) {
        hash ^= static_cast<uint8_t>(*cursor);
        hash *= 16777619u;
    }
    return hash;
}

void DanceEngine::reset(const DanceParameters& params) {
    params_ = params;
    theta_ = 0.0f;
    filteredEnergy_ = 0.0f;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        q_[i] = kIdlePose[i];
        qTarget_[i] = kIdlePose[i];
    }
}

void DanceEngine::resumeFrom(const float pose[kJointCount]) {
    if (pose == nullptr) {
        return;
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!finite(pose[i])) {
            continue;
        }
        q_[i] = pose[i];
        qTarget_[i] = pose[i];
    }
}

void DanceEngine::setParameters(const DanceParameters& params) {
    params_ = params;
}

void DanceEngine::setBpm(float bpm) {
    if (finite(bpm)) {
        params_.bpm = bpm;
    }
}

void DanceEngine::setTargetEnergy(float energy) {
    if (finite(energy)) {
        params_.targetEnergy = energy;
    }
}

void DanceEngine::setStyle(DanceStyle style) {
    params_.style = style;
}

void DanceEngine::setPhaseOffset(float radians) {
    if (finite(radians)) {
        params_.phaseOffset = radians;
    }
}

void DanceEngine::setWristRollAmplitude(float radians) {
    if (finite(radians)) {
        params_.wristRollAmplitude = radians;
    }
}

void DanceEngine::setMotionCue(const MotionCue* cue) {
    if (cue == nullptr || !cue->active) {
        cue_ = MotionCue{};
        return;
    }
    cue_ = *cue;
    if (!(cue_.subdivisionBeats > 0.0f)) {
        cue_.subdivisionBeats = 1.0f;
    }
}

void DanceEngine::correctPhase(float beatPhaseError, float confidence, float dtSeconds) {
    if (!finite(beatPhaseError) || !finite(confidence) || !(dtSeconds > 0.0f)) {
        return;
    }
    const float weight = clampf(confidence, 0.0f, 1.0f) * std::fmin(1.0f, dtSeconds * 2.0f);
    theta_ += beatPhaseError * weight;
}

void DanceEngine::step(float dtSeconds) {
    if (!finite(dtSeconds) || !(dtSeconds > 0.0f)) {
        return;
    }
    const float bpm = (cue_.active && cue_.bpmFromMusic && finite(cue_.bpm)) ? cue_.bpm : params_.bpm;
    if (!finite(bpm)) {
        return;
    }
    theta_ += dtSeconds * bpm / 60.0f * kTwoPi;
    const float targetEnergy =
        (cue_.active && cue_.energyFromMusic && finite(cue_.energy)) ? cue_.energy : params_.targetEnergy;
    if (finite(targetEnergy)) {
        const float energyGain = std::fmin(1.0f, dtSeconds * 4.0f);
        filteredEnergy_ += (targetEnergy - filteredEnergy_) * energyGain;
    }
    float followRate = 7.0f;
    if (cue_.active) {
        evaluateProceduralTargets(theta_, filteredEnergy_, params_, cue_, qTarget_);
        if (cue_.acousticnessKnown) {
            followRate = 7.0f - 4.0f * clampf(cue_.acousticness, 0.0f, 1.0f);
        }
        followRate *= (1.15f - 0.5f * clampf(cue_.fluidity, 0.0f, 1.0f));
    } else {
        evaluateReferenceTargets(theta_, filteredEnergy_, params_, qTarget_);
    }
    const float follow = std::fmin(1.0f, dtSeconds * followRate);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!finite(qTarget_[i])) {
            continue;
        }
        q_[i] += (qTarget_[i] - q_[i]) * follow;
    }
}

}  // namespace dancing
