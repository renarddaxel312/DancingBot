#pragma once

#include "config/types.hpp"
#include "spotify/player.hpp"

#include <cstdint>

namespace dancing {

// Profil musical normalisé. Une caractéristique absente reste invalide :
// aucune valeur de repli n'est présentée comme une mesure.
constexpr uint8_t kMusicTagCount = 4;
constexpr uint8_t kMusicTagCapacity = 24;
constexpr uint8_t kMusicSecondaryCount = 2;

enum class GenreOrigin : uint8_t {
    None = 0,
    Recording,
    Release,
    Artist,
};

enum class FeatureSource : uint8_t {
    None = 0,
    Measured,
    Simulated,
    Unavailable,
};

enum class GenreFamily : uint8_t {
    Unknown = 0,
    House,
    Techno,
    HipHop,
    Pop,
    Rock,
    Metal,
    Jazz,
    Funk,
    Classical,
    Ambient,
};

enum FeatureBit : uint16_t {
    kFeatureTempo = 1u << 0,
    kFeatureEnergy = 1u << 1,
    kFeatureDanceability = 1u << 2,
    kFeatureValence = 1u << 3,
    kFeatureAcousticness = 1u << 4,
    kFeatureInstrumentalness = 1u << 5,
    kFeatureLoudness = 1u << 6,
    kFeatureLiveness = 1u << 7,
    kFeatureSpeechiness = 1u << 8,
    kFeatureKey = 1u << 9,
    kFeatureMode = 1u << 10,
};

struct MusicProfile {
    char trackId[kTrackIdCapacity]{};
    char title[kTrackNameCapacity]{};
    char artist[kArtistCapacity]{};
    char album[kAlbumCapacity]{};
    uint32_t durationMs = 0;
    float tempo = 0.0f;
    float energy = 0.0f;
    float danceability = 0.0f;
    float valence = 0.0f;
    float acousticness = 0.0f;
    float instrumentalness = 0.0f;
    float loudness = 0.0f;
    float liveness = 0.0f;
    float speechiness = 0.0f;
    int8_t key = -1;
    int8_t mode = -1;
    GenreFamily genre = GenreFamily::Unknown;
    GenreFamily secondary[kMusicSecondaryCount]{};
    char tags[kMusicTagCount][kMusicTagCapacity]{};
    uint8_t tagCount = 0;
    uint16_t features = 0;
    FeatureSource featureSource = FeatureSource::None;
    FeatureSource genreSource = FeatureSource::None;
    // D'où viennent les tags : morceau, album, puis artiste.
    GenreOrigin genreOrigin = GenreOrigin::None;
};

bool featurePresent(const MusicProfile& profile, uint16_t bit);
const char* genreFamilyName(GenreFamily family);
GenreFamily genreFamilyFromTag(const char* tag);

// Biais de mouvement, hors du moteur de danse. Deux morceaux du même genre
// restent distincts : ces chiffres ne font que pondérer les caractéristiques.
struct MotionBias {
    float fluidity = 0.5f;
    float complexity = 0.5f;
    float expression = 0.5f;
    float preferredBeats = 1.0f;
    uint8_t jointMask = 0x1Fu;
    uint16_t transitionBeats = 16;
    DanceStyle styleHint = DanceStyle::Groove;
};

MotionBias biasFor(GenreFamily family);

}  // namespace dancing
