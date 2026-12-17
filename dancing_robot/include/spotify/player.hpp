#pragma once

#include "config/types.hpp"

#include <cstddef>
#include <cstdint>

#if defined(ARDUINO)
class Stream;
#endif

namespace dancing {

constexpr size_t kTrackIdCapacity = 32;
constexpr size_t kAlbumCapacity = 48;
constexpr size_t kIsrcCapacity = 16;
constexpr size_t kTrackNameCapacity = 80;
constexpr size_t kArtistCapacity = 80;
constexpr size_t kDeviceCapacity = 48;
constexpr size_t kContentCapacity = 16;
constexpr size_t kSpotifySummaryCapacity = 48;
constexpr size_t kAccessTokenCapacity = 1024;
constexpr uint32_t kAccessRefreshSkewMs = 60000;
constexpr uint32_t kQuotaFloorMs = 15u * 60u * 1000u;
constexpr uint32_t kAuthFailureWaitMs = 60000;
constexpr uint32_t kRateLimitDefaultMs = 30000;
constexpr uint32_t kBackoffCapMs = 60000;
// Un morceau déjà confirmé survit aux 204 et aux trous réseau. Seule une
// pause explicite, ou ce délai sans aucun état valide, arrête la danse.
constexpr uint32_t kPlaybackHoldMs = 45000;

struct SpotifyStatus {
    char summary[kSpotifySummaryCapacity] = {};
    char track[kTrackNameCapacity] = {};
    char artist[kArtistCapacity] = {};
    char device[kDeviceCapacity] = {};
    char trackId[kTrackIdCapacity] = {};
    char album[kAlbumCapacity] = {};
    char isrc[kIsrcCapacity] = {};
    uint32_t progressMs = 0;
    uint32_t durationMs = 0;
    bool playing = false;
};

struct SpotifyStep {
    bool refresh = false;
    bool postStarted = false;
    bool postStopped = false;
    bool postPaused = false;
    bool postExpired = false;
    bool postTrackChanged = false;
    uint32_t waitMs = 0;
    SpotifyStatus status{};
};

struct TokenGrant {
    bool ok = false;
    bool rotated = false;
    uint32_t expiresInSec = 0;
    char accessToken[kAccessTokenCapacity] = {};
    char refreshToken[kRefreshTokenCapacity] = {};
};

bool spotifyClientIdAcceptable(const char* clientId);
bool spotifyRefreshAcceptable(const char* refreshToken);
bool accessTokenDue(uint32_t nowMs, uint32_t expiresAtMs);
uint32_t spotifyBackoffMs(uint8_t failures);
bool parseTokenGrant(const char* body, size_t length, TokenGrant& out);
void wipeTokenGrant(TokenGrant& grant);

// Garde seulement les champs lus par notePlayer. Le document Spotify complet
// ne tient pas en mémoire à côté du TLS.
bool compactPlayerJson(const char* body, size_t length, char* out, size_t capacity);

#if defined(ARDUINO)
bool compactPlayerStream(::Stream& input, char* out, size_t capacity);
#endif

// Décisions du client, sans réseau. Le firmware HTTPS s'en sert tel quel.
class SpotifySession {
public:
    void setAutomatic(bool on);
    void clear();
    SpotifyStep noteOffline();
    SpotifyStep notePlayer(int httpStatus, const char* retryAfter, const char* body, size_t bodyLength,
                           uint32_t nowMs, uint32_t staleMs);
    SpotifyStep noteTransport(uint32_t nowMs, uint32_t staleMs);
    SpotifyStep noteAuthRejected(uint32_t nowMs);
    SpotifyStep noteTime(uint32_t nowMs, uint32_t staleMs);

private:
    bool automatic_ = true;
    bool announced_ = false;
    bool fresh_ = false;
    uint32_t updatedMs_ = 0;
    uint8_t failures_ = 0;
    char trackId_[kTrackIdCapacity] = {};
    SpotifyStatus shown_{};

    SpotifyStep make(uint32_t waitMs) const;
    SpotifyStep fail(uint32_t nowMs, uint32_t staleMs, const char* summary);
    void rememberStop();
    bool expire(SpotifyStep& step, uint32_t nowMs, uint32_t staleMs);
    void showFacts(const char* summary, bool playing, const char* track, const char* artist, const char* device,
                   uint32_t progressMs, uint32_t durationMs);
};

}  // namespace dancing
