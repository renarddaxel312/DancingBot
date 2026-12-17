#pragma once

#include "music/profile.hpp"

#include <cstddef>
#include <cstdint>

namespace dancing {

// MusicBrainz exige un User-Agent identifiable et au plus une requête par seconde.
constexpr const char* kMusicBrainzUserAgent = "DancingRobot/1.0 ( dancingrobot.local )";
constexpr uint32_t kMusicBrainzIntervalMs = 1000;
constexpr size_t kMbidCapacity = 40;

struct MusicBrainzLink {
    char recording[kMbidCapacity]{};
    char release[kMbidCapacity]{};
    char artist[kMbidCapacity]{};
};

enum class MusicBrainzPage : uint8_t { Isrc, Search, Recording, ReleaseList, Release, Artist };

constexpr uint8_t kMbTriedIsrc = 1u << 0;
constexpr uint8_t kMbTriedSearch = 1u << 1;
constexpr uint8_t kMbTriedRecording = 1u << 2;
constexpr uint8_t kMbTriedReleaseList = 1u << 3;
constexpr uint8_t kMbTriedRelease = 1u << 4;
constexpr uint8_t kMbTriedArtist = 1u << 5;

bool parseReccoBeats(const char* body, size_t length, MusicProfile& profile);
bool parseMusicBrainzLink(const char* body, size_t length, MusicBrainzPage page, MusicBrainzLink& link);
bool parseMusicBrainzGenres(const char* body, size_t length, MusicProfile& profile, GenreOrigin origin);

bool buildReccoBeatsUrl(const char* trackId, char* out, size_t capacity);
bool buildMusicBrainzIsrcUrl(const char* isrc, char* out, size_t capacity);
bool buildMusicBrainzSearchUrl(const char* title, const char* artist, const char* album, char* out, size_t capacity);
bool buildMusicBrainzLookupUrl(MusicBrainzPage page, const char* mbid, char* out, size_t capacity);
bool buildMusicBrainzReleaseListUrl(const char* recordingMbid, char* out, size_t capacity);

// Délai restant avant la prochaine requête. 0 si l'intervalle d'une seconde est passé.
uint32_t musicBrainzDelayMs(uint32_t nowMs, uint32_t previousMs);
bool nextMusicBrainzRequest(bool haveIsrc, const MusicBrainzLink& link, bool haveGenres, uint8_t tried,
                            MusicBrainzPage& page);

void assignGenres(MusicProfile& profile, FeatureSource source);

}  // namespace dancing
