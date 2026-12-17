#include "music/remote.hpp"

#include <ArduinoJson.h>

#include <cmath>
#include <cstring>

namespace dancing {
namespace {

void copyField(char* dst, size_t capacity, const char* src) {
    if (dst == nullptr || capacity == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::strncpy(dst, src, capacity - 1);
    dst[capacity - 1] = '\0';
}

bool finiteUnit(float value) {
    return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
}

bool appendRaw(char* dst, size_t capacity, size_t& used, const char* text) {
    if (text == nullptr) {
        return false;
    }
    while (*text != '\0') {
        if (used + 1 >= capacity) {
            return false;
        }
        dst[used++] = *text++;
    }
    dst[used] = '\0';
    return true;
}

bool appendEncoded(char* dst, size_t capacity, size_t& used, const char* text) {
    static const char* kHex = "0123456789ABCDEF";
    if (text == nullptr) {
        return false;
    }
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != 0; ++p) {
        const bool plain = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
                           *p == '-' || *p == '_' || *p == '.' || *p == '~';
        const size_t need = plain ? 1 : 3;
        if (used + need >= capacity) {
            return false;
        }
        if (plain) {
            dst[used++] = static_cast<char>(*p);
        } else {
            dst[used++] = '%';
            dst[used++] = kHex[*p >> 4];
            dst[used++] = kHex[*p & 0x0F];
        }
    }
    dst[used] = '\0';
    return true;
}

void rememberTag(MusicProfile& profile, const char* name) {
    if (name == nullptr || name[0] == '\0' || profile.tagCount >= kMusicTagCount) {
        return;
    }
    copyField(profile.tags[profile.tagCount], kMusicTagCapacity, name);
    ++profile.tagCount;
}

}  // namespace

bool buildReccoBeatsUrl(const char* trackId, char* out, size_t capacity) {
    if (trackId == nullptr || trackId[0] == '\0' || out == nullptr) {
        return false;
    }
    size_t used = 0;
    out[0] = '\0';
    return appendRaw(out, capacity, used, "https://api.reccobeats.com/v1/audio-features?ids=") &&
           appendEncoded(out, capacity, used, trackId);
}

namespace {

bool copyMbid(char* dst, const char* src) {
    if (dst == nullptr || dst[0] != '\0' || src == nullptr || std::strlen(src) != 36) {
        return false;
    }
    for (size_t i = 0; i < 36; ++i) {
        const char c = src[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') {
                return false;
            }
            continue;
        }
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) {
            return false;
        }
    }
    copyField(dst, kMbidCapacity, src);
    return true;
}

bool validIsrc(const char* isrc) {
    if (isrc == nullptr || std::strlen(isrc) != 12) {
        return false;
    }
    for (size_t i = 0; i < 12; ++i) {
        const char c = isrc[i];
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        if (!ok) {
            return false;
        }
    }
    return true;
}

void absorbLink(JsonObject entity, MusicBrainzPage page, MusicBrainzLink& link) {
    const char* id = entity["id"] | "";
    if (page == MusicBrainzPage::Isrc || page == MusicBrainzPage::Search || page == MusicBrainzPage::Recording) {
        copyMbid(link.recording, id);
    } else if (page == MusicBrainzPage::Release) {
        copyMbid(link.release, id);
    } else {
        copyMbid(link.artist, id);
    }
    JsonArray credits = entity["artist-credit"].as<JsonArray>();
    if (!credits.isNull() && credits.size() > 0) {
        copyMbid(link.artist, credits[0]["artist"]["id"] | "");
    }
    JsonArray releases = entity["releases"].as<JsonArray>();
    if (!releases.isNull() && releases.size() > 0) {
        copyMbid(link.release, releases[0]["id"] | "");
    }
}

void collectNames(JsonObject entity, MusicProfile& profile) {
    auto take = [&](const char* key) {
        JsonArray list = entity[key].as<JsonArray>();
        if (list.isNull()) {
            return;
        }
        for (JsonObject item : list) {
            rememberTag(profile, item["name"] | "");
        }
    };
    take("genres");
    take("tags");
}

bool appendQuoted(char* dst, size_t capacity, size_t& used, const char* text) {
    if (!appendRaw(dst, capacity, used, "\"")) {
        return false;
    }
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') {
            continue;
        }
        if (used + 1 >= capacity) {
            return false;
        }
        dst[used++] = *p;
    }
    dst[used] = '\0';
    return appendRaw(dst, capacity, used, "\"");
}

}  // namespace

bool parseReccoBeats(const char* body, size_t length, MusicProfile& profile) {
    profile.features = 0;
    profile.featureSource = FeatureSource::Unavailable;
    if (body == nullptr || length == 0) {
        return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, body, length) != DeserializationError::Ok) {
        return false;
    }
    JsonArray content = doc["content"].as<JsonArray>();
    if (content.isNull() || content.size() == 0) {
        return false;
    }
    JsonObject item = content[0];
    auto takeUnit = [&](const char* key, uint16_t bit, float& slot) {
        if (!item[key].is<float>() && !item[key].is<int>()) {
            return;
        }
        const float value = item[key].as<float>();
        if (!finiteUnit(value)) {
            return;
        }
        slot = value;
        profile.features = static_cast<uint16_t>(profile.features | bit);
    };
    takeUnit("energy", kFeatureEnergy, profile.energy);
    takeUnit("danceability", kFeatureDanceability, profile.danceability);
    takeUnit("valence", kFeatureValence, profile.valence);
    takeUnit("acousticness", kFeatureAcousticness, profile.acousticness);
    takeUnit("instrumentalness", kFeatureInstrumentalness, profile.instrumentalness);
    takeUnit("liveness", kFeatureLiveness, profile.liveness);
    takeUnit("speechiness", kFeatureSpeechiness, profile.speechiness);
    if (item["tempo"].is<float>() || item["tempo"].is<int>()) {
        const float tempo = item["tempo"].as<float>();
        if (std::isfinite(tempo) && tempo >= 40.0f && tempo <= 250.0f) {
            profile.tempo = tempo;
            profile.features = static_cast<uint16_t>(profile.features | kFeatureTempo);
        }
    }
    if (item["loudness"].is<float>() || item["loudness"].is<int>()) {
        const float loudness = item["loudness"].as<float>();
        if (std::isfinite(loudness) && loudness >= -60.0f && loudness <= 5.0f) {
            profile.loudness = loudness;
            profile.features = static_cast<uint16_t>(profile.features | kFeatureLoudness);
        }
    }
    if (item["key"].is<int>()) {
        const int key = item["key"].as<int>();
        if (key >= -1 && key <= 11) {
            profile.key = static_cast<int8_t>(key);
            profile.features = static_cast<uint16_t>(profile.features | kFeatureKey);
        }
    }
    if (item["mode"].is<int>()) {
        const int mode = item["mode"].as<int>();
        if (mode == 0 || mode == 1) {
            profile.mode = static_cast<int8_t>(mode);
            profile.features = static_cast<uint16_t>(profile.features | kFeatureMode);
        }
    }
    if (profile.features == 0) {
        profile.featureSource = FeatureSource::Unavailable;
        return false;
    }
    profile.featureSource = FeatureSource::Measured;
    return true;
}

bool buildMusicBrainzIsrcUrl(const char* isrc, char* out, size_t capacity) {
    if (!validIsrc(isrc) || out == nullptr) {
        return false;
    }
    size_t used = 0;
    out[0] = '\0';
    return appendRaw(out, capacity, used, "https://musicbrainz.org/ws/2/isrc/") &&
           appendEncoded(out, capacity, used, isrc) && appendRaw(out, capacity, used, "?fmt=json");
}

bool buildMusicBrainzSearchUrl(const char* title, const char* artist, const char* album, char* out, size_t capacity) {
    if (title == nullptr || title[0] == '\0' || artist == nullptr || artist[0] == '\0' || out == nullptr) {
        return false;
    }
    char query[320];
    size_t q = 0;
    query[0] = '\0';
    if (!appendRaw(query, sizeof(query), q, "recording:") || !appendQuoted(query, sizeof(query), q, title) ||
        !appendRaw(query, sizeof(query), q, " AND artist:") || !appendQuoted(query, sizeof(query), q, artist)) {
        return false;
    }
    if (album != nullptr && album[0] != '\0') {
        if (!appendRaw(query, sizeof(query), q, " AND release:") || !appendQuoted(query, sizeof(query), q, album)) {
            return false;
        }
    }
    size_t used = 0;
    out[0] = '\0';
    return appendRaw(out, capacity, used, "https://musicbrainz.org/ws/2/recording?fmt=json&limit=1&query=") &&
           appendEncoded(out, capacity, used, query);
}

bool buildMusicBrainzLookupUrl(MusicBrainzPage page, const char* mbid, char* out, size_t capacity) {
    const char* entity = nullptr;
    const char* inc = nullptr;
    if (page == MusicBrainzPage::Recording) {
        entity = "recording";
        inc = "genres+tags+artist-credits";
    } else if (page == MusicBrainzPage::Release) {
        entity = "release";
        inc = "genres+tags+artists";
    } else if (page == MusicBrainzPage::Artist) {
        entity = "artist";
        inc = "genres+tags";
    } else {
        return false;
    }
    if (mbid == nullptr || std::strlen(mbid) != 36 || out == nullptr) {
        return false;
    }
    size_t used = 0;
    out[0] = '\0';
    return appendRaw(out, capacity, used, "https://musicbrainz.org/ws/2/") &&
           appendRaw(out, capacity, used, entity) && appendRaw(out, capacity, used, "/") &&
           appendEncoded(out, capacity, used, mbid) && appendRaw(out, capacity, used, "?inc=") &&
           appendRaw(out, capacity, used, inc) && appendRaw(out, capacity, used, "&fmt=json");
}

bool buildMusicBrainzReleaseListUrl(const char* recordingMbid, char* out, size_t capacity) {
    if (recordingMbid == nullptr || std::strlen(recordingMbid) != 36 || out == nullptr) {
        return false;
    }
    size_t used = 0;
    out[0] = '\0';
    return appendRaw(out, capacity, used, "https://musicbrainz.org/ws/2/release?fmt=json&limit=1&recording=") &&
           appendEncoded(out, capacity, used, recordingMbid);
}

bool parseMusicBrainzLink(const char* body, size_t length, MusicBrainzPage page, MusicBrainzLink& link) {
    if (body == nullptr || length == 0) {
        return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, body, length) != DeserializationError::Ok || doc["error"].is<const char*>()) {
        return false;
    }
    JsonObject entity;
    if (page == MusicBrainzPage::ReleaseList) {
        JsonArray releases = doc["releases"].as<JsonArray>();
        if (releases.isNull() || releases.size() == 0) {
            return false;
        }
        return copyMbid(link.release, releases[0]["id"] | "");
    }
    if (page == MusicBrainzPage::Isrc || page == MusicBrainzPage::Search) {
        JsonArray recordings = doc["recordings"].as<JsonArray>();
        if (recordings.isNull() || recordings.size() == 0) {
            return false;
        }
        entity = recordings[0];
    } else {
        entity = doc.as<JsonObject>();
    }
    if (entity.isNull()) {
        return false;
    }
    absorbLink(entity, page, link);
    if (page == MusicBrainzPage::Release) {
        return link.release[0] != '\0';
    }
    if (page == MusicBrainzPage::Artist) {
        return link.artist[0] != '\0';
    }
    return link.recording[0] != '\0';
}

bool parseMusicBrainzGenres(const char* body, size_t length, MusicProfile& profile, GenreOrigin origin) {
    profile.tagCount = 0;
    profile.genre = GenreFamily::Unknown;
    profile.secondary[0] = GenreFamily::Unknown;
    profile.secondary[1] = GenreFamily::Unknown;
    profile.genreSource = FeatureSource::Unavailable;
    profile.genreOrigin = GenreOrigin::None;
    if (body == nullptr || length == 0) {
        return false;
    }
    JsonDocument doc;
    if (deserializeJson(doc, body, length) != DeserializationError::Ok || doc["error"].is<const char*>()) {
        return false;
    }
    JsonObject entity = doc.as<JsonObject>();
    if (doc["recordings"].is<JsonArray>()) {
        JsonArray recordings = doc["recordings"].as<JsonArray>();
        if (recordings.isNull() || recordings.size() == 0) {
            return false;
        }
        entity = recordings[0];
    }
    if (entity.isNull()) {
        return false;
    }
    collectNames(entity, profile);
    if (profile.tagCount == 0) {
        return false;
    }
    assignGenres(profile, FeatureSource::Measured);
    profile.genreOrigin = origin;
    if (profile.genre == GenreFamily::Unknown) {
        profile.genreSource = FeatureSource::Unavailable;
    }
    return true;
}

uint32_t musicBrainzDelayMs(uint32_t nowMs, uint32_t previousMs) {
    if (previousMs == 0) {
        return 0;
    }
    const uint32_t elapsed = nowMs - previousMs;
    if (elapsed >= kMusicBrainzIntervalMs) {
        return 0;
    }
    return kMusicBrainzIntervalMs - elapsed;
}

bool nextMusicBrainzRequest(bool haveIsrc, const MusicBrainzLink& link, bool haveGenres, uint8_t tried,
                            MusicBrainzPage& page) {
    if (haveGenres) {
        return false;
    }
    if (haveIsrc && (tried & kMbTriedIsrc) == 0) {
        page = MusicBrainzPage::Isrc;
        return true;
    }
    if (link.recording[0] == '\0' && (tried & kMbTriedSearch) == 0) {
        page = MusicBrainzPage::Search;
        return true;
    }
    if (link.recording[0] != '\0' && (tried & kMbTriedRecording) == 0) {
        page = MusicBrainzPage::Recording;
        return true;
    }
    if (link.recording[0] != '\0' && link.release[0] == '\0' && (tried & kMbTriedReleaseList) == 0 &&
        (tried & kMbTriedRecording) != 0) {
        page = MusicBrainzPage::ReleaseList;
        return true;
    }
    if (link.release[0] != '\0' && (tried & kMbTriedRelease) == 0) {
        page = MusicBrainzPage::Release;
        return true;
    }
    if (link.artist[0] != '\0' && (tried & kMbTriedArtist) == 0) {
        page = MusicBrainzPage::Artist;
        return true;
    }
    return false;
}

void assignGenres(MusicProfile& profile, FeatureSource source) {
    profile.genre = GenreFamily::Unknown;
    profile.secondary[0] = GenreFamily::Unknown;
    profile.secondary[1] = GenreFamily::Unknown;
    uint8_t extras = 0;
    for (uint8_t i = 0; i < profile.tagCount; ++i) {
        const GenreFamily family = genreFamilyFromTag(profile.tags[i]);
        if (family == GenreFamily::Unknown) {
            continue;
        }
        if (profile.genre == GenreFamily::Unknown) {
            profile.genre = family;
            continue;
        }
        if (family == profile.genre || family == profile.secondary[0]) {
            continue;
        }
        if (extras < kMusicSecondaryCount) {
            profile.secondary[extras] = family;
            ++extras;
        }
    }
    profile.genreSource = profile.genre == GenreFamily::Unknown ? FeatureSource::Unavailable : source;
}

}  // namespace dancing
