#include "music/conduct.hpp"

#include <cstring>

namespace dancing {
namespace {

void copyField(char* dst, size_t capacity, const char* src) {
    if (dst == nullptr || capacity == 0) {
        return;
    }
    std::strncpy(dst, src == nullptr ? "" : src, capacity - 1);
    dst[capacity - 1] = '\0';
}

float slowestVelocity(const JointConfig joints[kJointCount], uint8_t mask) {
    float slowest = 0.0f;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if ((mask & (1u << i)) == 0) {
            continue;
        }
        if (!(joints[i].maxVelocity > 0.0f)) {
            continue;
        }
        if (slowest == 0.0f || joints[i].maxVelocity < slowest) {
            slowest = joints[i].maxVelocity;
        }
    }
    return slowest > 0.0f ? slowest : 1.0f;
}

}  // namespace

void fillMotionCue(const MusicProfile& profile, const JointConfig joints[kJointCount], uint32_t beatIndex,
                   MotionCue& cue) {
    cue = MotionCue{};
    const bool measured = profile.featureSource == FeatureSource::Measured ||
                          profile.featureSource == FeatureSource::Simulated;
    const bool genre = profile.genreSource == FeatureSource::Measured ||
                       profile.genreSource == FeatureSource::Simulated;
    if (!measured && !genre) {
        return;
    }
    const MotionBias bias = biasFor(genre ? profile.genre : GenreFamily::Unknown);
    cue.active = true;
    cue.bpmFromMusic = measured && featurePresent(profile, kFeatureTempo);
    cue.bpm = cue.bpmFromMusic ? profile.tempo : 0.0f;
    cue.energyFromMusic = measured && featurePresent(profile, kFeatureEnergy);
    cue.energy = cue.energyFromMusic ? profile.energy : 0.0f;
    if (measured && featurePresent(profile, kFeatureLoudness)) {
        const float lifted = (profile.loudness + 60.0f) / 60.0f;
        const float weight = lifted < 0.0f ? 0.0f : (lifted > 1.0f ? 1.0f : lifted);
        if (cue.energyFromMusic) {
            cue.energy = cue.energy * (0.85f + 0.15f * weight);
        }
    }
    cue.acousticnessKnown = measured && featurePresent(profile, kFeatureAcousticness);
    cue.acousticness = cue.acousticnessKnown ? profile.acousticness : 0.0f;
    cue.valence = (measured && featurePresent(profile, kFeatureValence)) ? profile.valence : bias.expression;
    cue.danceability =
        (measured && featurePresent(profile, kFeatureDanceability)) ? profile.danceability : bias.complexity;
    cue.fluidity = bias.fluidity;
    if (cue.acousticnessKnown) {
        cue.fluidity = cue.fluidity * 0.5f + cue.acousticness * 0.5f;
    }
    cue.jointMask = bias.jointMask;
    cue.transitionBeats = bias.transitionBeats;
    cue.seed = trackChoreographySeed(profile.trackId);
    cue.beatIndex = beatIndex;
    const float bpm = cue.bpmFromMusic ? cue.bpm : 120.0f;
    cue.subdivisionBeats = chooseSubdivision(bpm, 0.85f, slowestVelocity(joints, cue.jointMask), bias.preferredBeats);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        cue.minAngle[i] = joints[i].minAngle;
        cue.maxAngle[i] = joints[i].maxAngle;
        cue.maxVelocity[i] = joints[i].maxVelocity;
    }
}

bool holdPreviousProcedural(bool profileMatchesTrack, bool havePreviousCue, bool performing) {
    return performing && havePreviousCue && !profileMatchesTrack;
}

MusicProfile simulatedProfile(const char* name) {
    MusicProfile profile;
    copyField(profile.trackId, sizeof(profile.trackId), "sim");
    copyField(profile.title, sizeof(profile.title), name == nullptr ? "simulation" : name);
    copyField(profile.artist, sizeof(profile.artist), "simulation");
    profile.featureSource = FeatureSource::Simulated;
    profile.genreSource = FeatureSource::Simulated;
    if (name != nullptr && std::strcmp(name, "empty") == 0) {
        profile.featureSource = FeatureSource::Unavailable;
        profile.genreSource = FeatureSource::Unavailable;
        return profile;
    }
    if (name != nullptr && std::strcmp(name, "fast") == 0) {
        profile.tempo = 174.0f;
        profile.energy = 0.95f;
        profile.danceability = 0.8f;
        profile.valence = 0.4f;
        profile.acousticness = 0.05f;
        profile.loudness = -4.0f;
        profile.genre = GenreFamily::Techno;
    } else if (name != nullptr && std::strcmp(name, "soft") == 0) {
        profile.tempo = 72.0f;
        profile.energy = 0.15f;
        profile.danceability = 0.3f;
        profile.valence = 0.6f;
        profile.acousticness = 0.9f;
        profile.loudness = -18.0f;
        profile.genre = GenreFamily::Ambient;
    } else if (name != nullptr && std::strcmp(name, "loud") == 0) {
        profile.tempo = 96.0f;
        profile.energy = 0.85f;
        profile.danceability = 0.55f;
        profile.valence = 0.2f;
        profile.acousticness = 0.1f;
        profile.loudness = -3.0f;
        profile.genre = GenreFamily::Metal;
    } else {
        profile.tempo = 78.0f;
        profile.energy = 0.35f;
        profile.danceability = 0.45f;
        profile.valence = 0.5f;
        profile.acousticness = 0.4f;
        profile.loudness = -10.0f;
        profile.genre = GenreFamily::Jazz;
        copyField(profile.title, sizeof(profile.title), "slow");
    }
    profile.features = static_cast<uint16_t>(kFeatureTempo | kFeatureEnergy | kFeatureDanceability | kFeatureValence |
                                              kFeatureAcousticness | kFeatureLoudness);
    return profile;
}

}  // namespace dancing
