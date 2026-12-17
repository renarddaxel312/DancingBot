#include "music/profile.hpp"

#include <cstring>

namespace dancing {
namespace {

struct TagRule {
    const char* needle;
    GenreFamily family;
};

// Les aiguilles les plus longues passent avant les mots qu'elles contiennent.
constexpr TagRule kRules[] = {
    {"tech house", GenreFamily::House},
    {"deep house", GenreFamily::House},
    {"progressive house", GenreFamily::House},
    {"house", GenreFamily::House},
    {"heavy metal", GenreFamily::Metal},
    {"metal", GenreFamily::Metal},
    {"hip-hop", GenreFamily::HipHop},
    {"hip hop", GenreFamily::HipHop},
    {"rap", GenreFamily::HipHop},
    {"trap", GenreFamily::HipHop},
    {"techno", GenreFamily::Techno},
    {"trance", GenreFamily::Techno},
    {"edm", GenreFamily::Techno},
    {"disco", GenreFamily::Funk},
    {"funk", GenreFamily::Funk},
    {"soul", GenreFamily::Funk},
    {"ambient", GenreFamily::Ambient},
    {"downtempo", GenreFamily::Ambient},
    {"chillout", GenreFamily::Ambient},
    {"classical", GenreFamily::Classical},
    {"baroque", GenreFamily::Classical},
    {"jazz", GenreFamily::Jazz},
    {"rock", GenreFamily::Rock},
    {"indie", GenreFamily::Rock},
    {"pop", GenreFamily::Pop},
};

void lowerCopy(const char* text, char* out, size_t capacity) {
    size_t i = 0;
    if (text == nullptr || capacity == 0) {
        if (capacity > 0) {
            out[0] = '\0';
        }
        return;
    }
    while (text[i] != '\0' && i + 1 < capacity) {
        char c = text[i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        out[i] = c;
        ++i;
    }
    out[i] = '\0';
}

bool contains(const char* haystack, const char* needle) {
    if (haystack == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    return std::strstr(haystack, needle) != nullptr;
}

}  // namespace

bool featurePresent(const MusicProfile& profile, uint16_t bit) {
    return (profile.features & bit) != 0 &&
           (profile.featureSource == FeatureSource::Measured ||
            profile.featureSource == FeatureSource::Simulated);
}

const char* genreFamilyName(GenreFamily family) {
    switch (family) {
        case GenreFamily::House:
            return "house";
        case GenreFamily::Techno:
            return "techno";
        case GenreFamily::HipHop:
            return "hip-hop";
        case GenreFamily::Pop:
            return "pop";
        case GenreFamily::Rock:
            return "rock";
        case GenreFamily::Metal:
            return "metal";
        case GenreFamily::Jazz:
            return "jazz";
        case GenreFamily::Funk:
            return "funk";
        case GenreFamily::Classical:
            return "classique";
        case GenreFamily::Ambient:
            return "ambient";
        case GenreFamily::Unknown:
            break;
    }
    return "inconnu";
}

GenreFamily genreFamilyFromTag(const char* tag) {
    char lower[kMusicTagCapacity];
    lowerCopy(tag, lower, sizeof(lower));
    for (const TagRule& rule : kRules) {
        if (contains(lower, rule.needle)) {
            return rule.family;
        }
    }
    return GenreFamily::Unknown;
}

MotionBias biasFor(GenreFamily family) {
    MotionBias bias;
    switch (family) {
        case GenreFamily::House:
            bias = {0.7f, 0.6f, 0.6f, 1.0f, 0x1Fu, 16, DanceStyle::Groove};
            break;
        case GenreFamily::Techno:
            bias = {0.3f, 0.5f, 0.4f, 0.5f, 0x1Fu, 32, DanceStyle::Robot};
            break;
        case GenreFamily::HipHop:
            bias = {0.4f, 0.7f, 0.5f, 2.0f, 0x17u, 8, DanceStyle::Groove};
            break;
        case GenreFamily::Pop:
            bias = {0.6f, 0.5f, 0.7f, 1.0f, 0x1Fu, 16, DanceStyle::Groove};
            break;
        case GenreFamily::Rock:
            bias = {0.4f, 0.6f, 0.5f, 1.0f, 0x1Fu, 8, DanceStyle::Groove};
            break;
        case GenreFamily::Metal:
            bias = {0.2f, 0.7f, 0.3f, 0.5f, 0x1Fu, 8, DanceStyle::Robot};
            break;
        case GenreFamily::Jazz:
            bias = {0.8f, 0.8f, 0.6f, 2.0f, 0x1Eu, 12, DanceStyle::Wave};
            break;
        case GenreFamily::Funk:
            bias = {0.5f, 0.8f, 0.8f, 1.0f, 0x1Fu, 8, DanceStyle::Groove};
            break;
        case GenreFamily::Classical:
            bias = {0.9f, 0.4f, 0.5f, 4.0f, 0x1Cu, 32, DanceStyle::Wave};
            break;
        case GenreFamily::Ambient:
            bias = {0.95f, 0.3f, 0.4f, 4.0f, 0x0Eu, 32, DanceStyle::Wave};
            break;
        case GenreFamily::Unknown:
            bias = {0.5f, 0.4f, 0.5f, 2.0f, 0x1Fu, 16, DanceStyle::Groove};
            break;
    }
    return bias;
}

}  // namespace dancing
