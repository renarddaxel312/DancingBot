#include "spotify/player.hpp"

#include <ArduinoJson.h>

#include <cstring>

namespace dancing {
namespace {

bool printableToken(const char* text, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x21 || c > 0x7e) {
            return false;
        }
    }
    return true;
}

void copyField(char* dst, size_t capacity, const char* src) {
    if (dst == nullptr || capacity == 0) {
        return;
    }
    size_t i = 0;
    if (src != nullptr) {
        while (src[i] != '\0' && i + 1 < capacity) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

void appendPiece(char* dst, size_t capacity, const char* piece) {
    if (dst == nullptr || piece == nullptr || piece[0] == '\0' || capacity == 0) {
        return;
    }
    size_t used = std::strlen(dst);
    if (used > 0) {
        if (used + 3 >= capacity) {
            return;
        }
        dst[used++] = ',';
        dst[used++] = ' ';
        dst[used] = '\0';
    }
    size_t i = 0;
    while (piece[i] != '\0' && used + 1 < capacity) {
        dst[used++] = piece[i++];
    }
    dst[used] = '\0';
}

bool containsText(const char* body, size_t length, const char* needle) {
    const size_t n = std::strlen(needle);
    if (body == nullptr || n == 0 || length < n) {
        return false;
    }
    for (size_t i = 0; i + n <= length; ++i) {
        if (std::memcmp(body + i, needle, n) == 0) {
            return true;
        }
    }
    return false;
}

uint32_t parseRetryAfter(const char* header) {
    if (header == nullptr) {
        return 0;
    }
    while (*header == ' ') {
        ++header;
    }
    if (*header < '0' || *header > '9') {
        return 0;
    }
    uint32_t seconds = 0;
    while (*header >= '0' && *header <= '9') {
        seconds = seconds * 10u + static_cast<uint32_t>(*header - '0');
        if (seconds > 3600u) {
            seconds = 3600u;
            break;
        }
        ++header;
    }
    if (seconds == 0) {
        return 1000u;
    }
    return seconds * 1000u;
}

void fillPlaybackFilter(JsonDocument& filter) {
    filter["is_playing"] = true;
    filter["progress_ms"] = true;
    filter["currently_playing_type"] = true;
    filter["item"]["id"] = true;
    filter["item"]["name"] = true;
    filter["item"]["duration_ms"] = true;
    filter["item"]["type"] = true;
    filter["item"]["artists"][0]["name"] = true;
    filter["item"]["album"]["name"] = true;
    filter["item"]["external_ids"]["isrc"] = true;
    filter["device"]["name"] = true;
    filter["device"]["type"] = true;
}

bool storeCompact(const JsonDocument& doc, char* out, size_t capacity) {
    if (out == nullptr || capacity < 3) {
        return false;
    }
    const size_t written = serializeJson(doc, out, capacity);
    if (written == 0 || written >= capacity) {
        out[0] = '\0';
        return false;
    }
    return true;
}

bool parsePlayer(const char* body, size_t length, bool& playing, bool& musical, uint32_t& progressMs,
                 uint32_t& durationMs, char* trackId, char* track, char* artist, char* album, char* isrc,
                 char* device, char* content) {
    JsonDocument doc;
    if (body == nullptr || deserializeJson(doc, body, length) != DeserializationError::Ok) {
        return false;
    }
    if (!doc["is_playing"].is<bool>()) {
        return false;
    }
    playing = doc["is_playing"].as<bool>();
    const long progress = doc["progress_ms"] | 0L;
    progressMs = progress > 0 ? static_cast<uint32_t>(progress) : 0;
    const char* type = doc["currently_playing_type"] | "";
    JsonObject item = doc["item"].as<JsonObject>();
    trackId[0] = '\0';
    track[0] = '\0';
    artist[0] = '\0';
    album[0] = '\0';
    if (isrc != nullptr) {
        isrc[0] = '\0';
    }
    durationMs = 0;
    if (!item.isNull()) {
        copyField(trackId, kTrackIdCapacity, item["id"] | "");
        copyField(track, kTrackNameCapacity, item["name"] | "");
        copyField(album, kAlbumCapacity, item["album"]["name"] | "");
        if (isrc != nullptr) {
            copyField(isrc, kIsrcCapacity, item["external_ids"]["isrc"] | "");
        }
        const long duration = item["duration_ms"] | 0L;
        durationMs = duration > 0 ? static_cast<uint32_t>(duration) : 0;
        if (type[0] == '\0') {
            type = item["type"] | "";
        }
        JsonArray artists = item["artists"].as<JsonArray>();
        for (JsonObject person : artists) {
            appendPiece(artist, kArtistCapacity, person["name"] | "");
        }
    }
    copyField(content, kContentCapacity, type);
    musical = std::strcmp(content, "track") == 0;
    device[0] = '\0';
    const char* deviceName = doc["device"]["name"] | "";
    const char* deviceType = doc["device"]["type"] | "";
    copyField(device, kDeviceCapacity, deviceName);
    if (deviceType[0] != '\0') {
        const size_t used = std::strlen(device);
        if (used == 0) {
            copyField(device, kDeviceCapacity, deviceType);
        } else if (used + 3 < kDeviceCapacity) {
            device[used] = ' ';
            device[used + 1] = '/';
            device[used + 2] = ' ';
            device[used + 3] = '\0';
            size_t i = 0;
            size_t at = used + 3;
            while (deviceType[i] != '\0' && at + 1 < kDeviceCapacity) {
                device[at++] = deviceType[i++];
            }
            device[at] = '\0';
        }
    }
    return true;
}

}  // namespace

bool compactPlayerJson(const char* body, size_t length, char* out, size_t capacity) {
    JsonDocument filter;
    fillPlaybackFilter(filter);
    JsonDocument doc;
    if (deserializeJson(doc, body, length, DeserializationOption::Filter(filter),
                        DeserializationOption::NestingLimit(20))) {
        return false;
    }
    return storeCompact(doc, out, capacity);
}

#if defined(ARDUINO)
#include <Stream.h>

bool compactPlayerStream(::Stream& input, char* out, size_t capacity) {
    JsonDocument filter;
    fillPlaybackFilter(filter);
    JsonDocument doc;
    if (deserializeJson(doc, input, DeserializationOption::Filter(filter),
                        DeserializationOption::NestingLimit(20))) {
        return false;
    }
    return storeCompact(doc, out, capacity);
}
#endif

bool spotifyClientIdAcceptable(const char* clientId) {
    if (clientId == nullptr) {
        return false;
    }
    const size_t n = std::strlen(clientId);
    return n >= 8 && n < kClientIdCapacity && printableToken(clientId, n);
}

bool spotifyRefreshAcceptable(const char* refreshToken) {
    if (refreshToken == nullptr) {
        return false;
    }
    const size_t n = std::strlen(refreshToken);
    return n >= 20 && n < kRefreshTokenCapacity && printableToken(refreshToken, n);
}

bool accessTokenDue(uint32_t nowMs, uint32_t expiresAtMs) {
    if (expiresAtMs == 0) {
        return true;
    }
    return static_cast<int32_t>(expiresAtMs - nowMs) < static_cast<int32_t>(kAccessRefreshSkewMs);
}

uint32_t spotifyBackoffMs(uint8_t failures) {
    uint32_t ms = 2000;
    const uint8_t steps = failures == 0 ? 1 : failures;
    for (uint8_t i = 1; i < steps && ms < kBackoffCapMs; ++i) {
        if (ms > kBackoffCapMs / 2) {
            return kBackoffCapMs;
        }
        ms *= 2;
    }
    return ms;
}

bool parseTokenGrant(const char* body, size_t length, TokenGrant& out) {
    wipeTokenGrant(out);
    JsonDocument doc;
    if (body == nullptr || deserializeJson(doc, body, length) != DeserializationError::Ok) {
        return false;
    }
    const char* access = doc["access_token"] | "";
    if (!printableToken(access, std::strlen(access)) || std::strlen(access) < 16 ||
        std::strlen(access) >= kAccessTokenCapacity) {
        return false;
    }
    copyField(out.accessToken, sizeof(out.accessToken), access);
    long expires = doc["expires_in"] | 3600L;
    if (expires < 30) {
        expires = 30;
    }
    if (expires > 86400) {
        expires = 86400;
    }
    out.expiresInSec = static_cast<uint32_t>(expires);
    if (doc["refresh_token"].is<const char*>()) {
        const char* next = doc["refresh_token"].as<const char*>();
        if (next != nullptr && next[0] != '\0') {
            if (!spotifyRefreshAcceptable(next)) {
                wipeTokenGrant(out);
                return false;
            }
            copyField(out.refreshToken, sizeof(out.refreshToken), next);
            out.rotated = true;
        }
    }
    out.ok = true;
    return true;
}

void wipeTokenGrant(TokenGrant& grant) {
    grant = TokenGrant{};
}

void SpotifySession::setAutomatic(bool on) {
    automatic_ = on;
}

void SpotifySession::clear() {
    announced_ = false;
    fresh_ = false;
    updatedMs_ = 0;
    failures_ = 0;
    trackId_[0] = '\0';
    shown_ = SpotifyStatus{};
    copyField(shown_.summary, sizeof(shown_.summary), "non configure");
}

SpotifyStep SpotifySession::noteOffline() {
    announced_ = false;
    fresh_ = false;
    shown_.playing = false;
    copyField(shown_.summary, sizeof(shown_.summary), "hors ligne");
    return make(0);
}

SpotifyStep SpotifySession::make(uint32_t waitMs) const {
    SpotifyStep step;
    step.waitMs = waitMs;
    step.status = shown_;
    return step;
}

void SpotifySession::rememberStop() {
    announced_ = false;
    shown_.playing = false;
}

bool SpotifySession::expire(SpotifyStep& step, uint32_t nowMs, uint32_t staleMs) {
    if (!announced_ || !fresh_ || staleMs == 0) {
        return false;
    }
    uint32_t limit = staleMs;
    if (kPlaybackHoldMs > limit) {
        limit = kPlaybackHoldMs;
    }
    if (static_cast<int32_t>(nowMs - updatedMs_) <= static_cast<int32_t>(limit)) {
        return false;
    }
    announced_ = false;
    fresh_ = false;
    shown_.playing = false;
    copyField(shown_.summary, sizeof(shown_.summary), "lecture perimee");
    step.postExpired = true;
    step.status = shown_;
    return true;
}

void SpotifySession::showFacts(const char* summary, bool playing, const char* track, const char* artist,
                               const char* device, uint32_t progressMs, uint32_t durationMs) {
    copyField(shown_.summary, sizeof(shown_.summary), summary);
    shown_.playing = playing;
    copyField(shown_.track, sizeof(shown_.track), track);
    copyField(shown_.artist, sizeof(shown_.artist), artist);
    copyField(shown_.device, sizeof(shown_.device), device);
    shown_.progressMs = progressMs;
    shown_.durationMs = durationMs;
}

SpotifyStep SpotifySession::fail(uint32_t nowMs, uint32_t staleMs, const char* summary) {
    if (failures_ < 20) {
        ++failures_;
    }
    SpotifyStep step = make(spotifyBackoffMs(failures_));
    copyField(shown_.summary, sizeof(shown_.summary), summary);
    step.status = shown_;
    expire(step, nowMs, staleMs);
    return step;
}

SpotifyStep SpotifySession::noteTransport(uint32_t nowMs, uint32_t staleMs) {
    return fail(nowMs, staleMs, "reseau coupe");
}

SpotifyStep SpotifySession::noteAuthRejected(uint32_t nowMs) {
    (void)nowMs;
    SpotifyStep step = make(kAuthFailureWaitMs);
    if (announced_) {
        step.postStopped = true;
    }
    rememberStop();
    fresh_ = false;
    copyField(shown_.summary, sizeof(shown_.summary), "autorisation refusee");
    step.status = shown_;
    return step;
}

SpotifyStep SpotifySession::noteTime(uint32_t nowMs, uint32_t staleMs) {
    SpotifyStep step = make(0);
    if (!automatic_ && announced_) {
        step.postStopped = true;
        rememberStop();
        copyField(shown_.summary, sizeof(shown_.summary), "lecture ignoree");
        step.status = shown_;
        return step;
    }
    expire(step, nowMs, staleMs);
    return step;
}

SpotifyStep SpotifySession::notePlayer(int httpStatus, const char* retryAfter, const char* body, size_t bodyLength,
                                       uint32_t nowMs, uint32_t staleMs) {
    if (httpStatus == 401) {
        SpotifyStep step = make(0);
        step.refresh = true;
        copyField(shown_.summary, sizeof(shown_.summary), "renouvellement");
        step.status = shown_;
        return step;
    }
    if (httpStatus == 403) {
        SpotifyStep step = make(kAuthFailureWaitMs);
        if (announced_) {
            step.postStopped = true;
        }
        rememberStop();
        fresh_ = false;
        copyField(shown_.summary, sizeof(shown_.summary), "acces refuse");
        step.status = shown_;
        return step;
    }
    if (httpStatus == 429) {
        uint32_t wait = parseRetryAfter(retryAfter);
        const bool quota = containsText(body, bodyLength, "QUOTA_EXCEEDED");
        if (quota) {
            if (wait < kQuotaFloorMs) {
                wait = kQuotaFloorMs;
            }
        } else if (wait == 0) {
            wait = kRateLimitDefaultMs;
        }
        SpotifyStep step = make(wait);
        copyField(shown_.summary, sizeof(shown_.summary), quota ? "quota depasse" : "ralenti");
        step.status = shown_;
        expire(step, nowMs, staleMs);
        return step;
    }
    if (httpStatus != 200 && httpStatus != 204) {
        return noteTransport(nowMs, staleMs);
    }
    // L'iPhone répond souvent 204 au milieu d'un morceau. Ce n'est pas une pause.
    if (httpStatus == 204 && announced_) {
        failures_ = 0;
        SpotifyStep step = make(0);
        step.status = shown_;
        expire(step, nowMs, staleMs);
        return step;
    }

    const bool emptyBody =
        body == nullptr || bodyLength == 0 || (bodyLength == 2 && body[0] == '{' && body[1] == '}');
    // Corps tronqué après un TLS Spotify trop chargé : on garde la lecture en cours.
    if (httpStatus == 200 && emptyBody && announced_) {
        failures_ = 0;
        SpotifyStep step = make(0);
        step.status = shown_;
        expire(step, nowMs, staleMs);
        return step;
    }

    bool playing = false;
    bool musical = false;
    uint32_t progress = 0;
    uint32_t duration = 0;
    char trackId[kTrackIdCapacity] = {};
    char track[kTrackNameCapacity] = {};
    char artist[kArtistCapacity] = {};
    char device[kDeviceCapacity] = {};
    char album[kAlbumCapacity] = {};
    char isrc[kIsrcCapacity] = {};
    char content[kContentCapacity] = {};
    if (httpStatus == 200 &&
        !parsePlayer(body, bodyLength, playing, musical, progress, duration, trackId, track, artist, album, isrc,
                     device, content)) {
        if (announced_) {
            failures_ = 0;
            SpotifyStep step = make(0);
            step.status = shown_;
            expire(step, nowMs, staleMs);
            return step;
        }
        return fail(nowMs, staleMs, "reponse illisible");
    }

    failures_ = 0;
    fresh_ = true;
    updatedMs_ = nowMs;
    const bool dance = httpStatus == 200 && playing && musical;
    if (!dance) {
        SpotifyStep step = make(0);
        const bool paused = httpStatus == 200 && !playing && announced_;
        if (paused) {
            step.postPaused = true;
        } else if (announced_) {
            step.postStopped = true;
        }
        rememberStop();
        const char* summary = "aucun morceau";
        if (httpStatus == 200 && playing && !musical) {
            summary = "piste non musicale";
        } else if (httpStatus == 200 && !playing) {
            summary = "pause";
        }
        showFacts(summary, false, track, artist, device, progress, duration);
        copyField(shown_.trackId, sizeof(shown_.trackId), trackId);
        copyField(shown_.album, sizeof(shown_.album), album);
        copyField(shown_.isrc, sizeof(shown_.isrc), isrc);
        step.status = shown_;
        return step;
    }
    if (!automatic_) {
        SpotifyStep step = make(0);
        if (announced_) {
            step.postStopped = true;
        }
        rememberStop();
        showFacts("lecture ignoree", true, track, artist, device, progress, duration);
        step.status = shown_;
        return step;
    }

    const bool changed = trackId_[0] != '\0' && trackId[0] != '\0' && std::strcmp(trackId_, trackId) != 0;
    copyField(trackId_, sizeof(trackId_), trackId);
    SpotifyStep step = make(0);
    if (!announced_) {
        step.postStarted = true;
    } else if (changed) {
        step.postTrackChanged = true;
    }
    announced_ = true;
    showFacts("lecture", true, track, artist, device, progress, duration);
    copyField(shown_.trackId, sizeof(shown_.trackId), trackId);
    copyField(shown_.album, sizeof(shown_.album), album);
    copyField(shown_.isrc, sizeof(shown_.isrc), isrc);
    step.status = shown_;
    return step;
}

}  // namespace dancing
