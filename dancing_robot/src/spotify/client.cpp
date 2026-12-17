#include "spotify/client.hpp"

#include "hardware/runtime.hpp"
#include "music/cache.hpp"
#include "music/remote.hpp"
#include "net/web_server.hpp"
#include "net/wifi_manager.hpp"
#include "spotify/player.hpp"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>

namespace dancing {
namespace {

char gBody[4096];
char gForm[2048];
char gAccess[kAccessTokenCapacity];
char gRefresh[kRefreshTokenCapacity];
char gClientId[kClientIdCapacity];
uint32_t gExpiresAt = 0;
Logger* gLogger = nullptr;

void wipe(char* text, size_t capacity) {
    if (text != nullptr && capacity > 0) {
        std::memset(text, 0, capacity);
    }
}

// Spotify TLS bloque le tableau : on attend qu'aucune requête web ne soit en cours,
// puis on laisse encore un peu d'air pour qu'un nouvel accept puisse passer.
void yieldForDashboard() {
    uint32_t waited = 0;
    while (webHasClients() && waited < 2000u) {
        vTaskDelay(pdMS_TO_TICKS(40));
        waited += 40u;
    }
    vTaskDelay(pdMS_TO_TICKS(40));
}

void wipeSecrets() {
    wipe(gAccess, sizeof(gAccess));
    wipe(gRefresh, sizeof(gRefresh));
    wipe(gClientId, sizeof(gClientId));
    wipe(gForm, sizeof(gForm));
    wipe(gBody, sizeof(gBody));
    gExpiresAt = 0;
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

constexpr uint32_t kHttpBodyMs = 8000;

bool payloadReady(NetworkClient& stream, uint32_t deadline) {
    while (static_cast<int32_t>(deadline - millis()) > 0) {
        const int avail = stream.available();
        if (avail < 0) {
            return false;
        }
        if (avail > 0) {
            return true;
        }
        if (!stream.connected()) {
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}

enum class HeaderLine : uint8_t { Ready, TooLong, Closed };

HeaderLine readHeaderLine(NetworkClient& stream, char* line, size_t capacity, size_t& used, int& spilled,
                          uint32_t deadline) {
    used = 0;
    spilled = -1;
    if (capacity == 0) {
        return HeaderLine::TooLong;
    }
    while (static_cast<int32_t>(deadline - millis()) > 0) {
        if (!payloadReady(stream, deadline)) {
            line[used] = '\0';
            return used > 0 ? HeaderLine::Ready : HeaderLine::Closed;
        }
        const int raw = stream.read();
        if (raw < 0) {
            line[used] = '\0';
            return used > 0 ? HeaderLine::Ready : HeaderLine::Closed;
        }
        if (raw == '\n') {
            line[used] = '\0';
            return HeaderLine::Ready;
        }
        if (raw == '\r') {
            continue;
        }
        if (used + 1 >= capacity) {
            line[used] = '\0';
            spilled = raw;
            return HeaderLine::TooLong;
        }
        line[used++] = static_cast<char>(raw);
    }
    line[used] = '\0';
    return used > 0 ? HeaderLine::Ready : HeaderLine::Closed;
}

bool chunkLength(const char* line, size_t used, size_t& length) {
    if (line == nullptr || used == 0) {
        return false;
    }
    size_t value = 0;
    size_t i = 0;
    for (; i < used && line[i] != ';'; ++i) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<unsigned>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<unsigned>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<unsigned>(c - 'A' + 10);
        } else {
            return false;
        }
        if (value > (1024u * 1024u) / 16u) {
            return false;
        }
        value = (value << 4) + digit;
    }
    if (i == 0) {
        return false;
    }
    length = value;
    return true;
}

bool readExact(NetworkClient& stream, char* dst, size_t count, uint32_t deadline) {
    size_t got = 0;
    while (got < count) {
        if (!payloadReady(stream, deadline)) {
            return false;
        }
        const int avail = stream.available();
        if (avail <= 0) {
            return false;
        }
        size_t chunk = static_cast<size_t>(avail);
        if (chunk > count - got) {
            chunk = count - got;
        }
        const int n = stream.read(reinterpret_cast<uint8_t*>(dst + got), chunk);
        if (n <= 0) {
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

void skipChunkCrlf(NetworkClient& stream, uint32_t deadline) {
    if (!payloadReady(stream, deadline)) {
        return;
    }
    if (stream.read() != '\r' || !payloadReady(stream, deadline)) {
        return;
    }
    (void)stream.read();
}

void blankBody() {
    gBody[0] = '{';
    gBody[1] = '\0';
}

// getStreamPtr() est le socket brut. ReccoBeats et les 503 MusicBrainz arrivent
// en Transfer-Encoding: chunked, sans Content-Length. Le décodage est fait ici.
bool readChunked(NetworkClient& stream, size_t limit, uint32_t deadline, size_t firstLen) {
    size_t got = 0;
    size_t length = firstLen;
    while (true) {
        if (length == 0) {
            gBody[got] = '\0';
            return true;
        }
        if (length > limit - got) {
            return false;
        }
        if (!readExact(stream, gBody + got, length, deadline)) {
            return false;
        }
        got += length;
        skipChunkCrlf(stream, deadline);
        char line[24];
        size_t used = 0;
        int spilled = -1;
        const HeaderLine header = readHeaderLine(stream, line, sizeof(line), used, spilled, deadline);
        (void)spilled;
        if (header == HeaderLine::Closed && got > 0 && (gBody[0] == '{' || gBody[0] == '[')) {
            gBody[got] = '\0';
            return true;
        }
        if (header != HeaderLine::Ready || !chunkLength(line, used, length)) {
            return false;
        }
    }
}

void readOpenBody(NetworkClient* stream, int declared) {
    const size_t limit = sizeof(gBody) - 1;
    if (stream == nullptr || declared > static_cast<int>(limit)) {
        blankBody();
        return;
    }
    const uint32_t deadline = millis() + kHttpBodyMs;
    if (declared > 0) {
        size_t got = 0;
        const size_t target = static_cast<size_t>(declared);
        const bool complete = readExact(*stream, gBody, target, deadline);
        got = complete ? target : 0;
        if (!complete) {
            blankBody();
            return;
        }
        gBody[got] = '\0';
        return;
    }
    char line[24];
    size_t used = 0;
    int spilled = -1;
    const HeaderLine kind = readHeaderLine(*stream, line, sizeof(line), used, spilled, deadline);
    size_t firstLen = 0;
    if (kind == HeaderLine::Ready && chunkLength(line, used, firstLen)) {
        if (!readChunked(*stream, limit, deadline, firstLen)) {
            blankBody();
        }
        return;
    }
    size_t got = 0;
    if (kind == HeaderLine::TooLong) {
        if (used >= limit) {
            blankBody();
            return;
        }
        std::memcpy(gBody, line, used);
        got = used;
        if (spilled >= 0 && got < limit) {
            gBody[got++] = static_cast<char>(spilled);
        }
    } else if (used > 0) {
        if (used >= limit) {
            blankBody();
            return;
        }
        std::memcpy(gBody, line, used);
        got = used;
    }
    uint32_t idle = 0;
    while (got < limit && static_cast<int32_t>(deadline - millis()) > 0) {
        const int avail = stream->available();
        if (avail < 0) {
            break;
        }
        if (avail == 0) {
            if (!stream->connected()) {
                break;
            }
            if (got == 0) {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
            if (idle == 0) {
                idle = millis();
            }
            if (static_cast<int32_t>(millis() - idle) > 500) {
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        idle = 0;
        size_t chunk = static_cast<size_t>(avail);
        if (chunk > limit - got) {
            blankBody();
            return;
        }
        const int n = stream->read(reinterpret_cast<uint8_t*>(gBody + got), chunk);
        if (n <= 0) {
            break;
        }
        got += static_cast<size_t>(n);
    }
    if (got >= limit && stream->available() > 0) {
        blankBody();
        return;
    }
    gBody[got] = '\0';
}

uint32_t retryAfterMs(const char* text) {
    uint32_t value = 0;
    bool any = false;
    if (text != nullptr) {
        for (const char* cursor = text; *cursor >= '0' && *cursor <= '9'; ++cursor) {
            any = true;
            value = value * 10u + static_cast<uint32_t>(*cursor - '0');
            if (value > 120u) {
                return 120000u;
            }
        }
    }
    if (!any || value == 0u) {
        return 1000u;
    }
    return value * 1000u;
}

int https(const char* url, const char* authorization, const char* contentType, const char* payload, char* retryAfter,
          size_t retryCapacity, bool playback, const char* userAgent = nullptr, uint32_t timeoutMs = 8000) {
    if (retryAfter != nullptr && retryCapacity > 0) {
        retryAfter[0] = '\0';
    }
    if (timeoutMs < 1000u) {
        timeoutMs = 1000u;
    }
    if (timeoutMs > 8000u) {
        timeoutMs = 8000u;
    }
    NetworkClientSecure tls;
    tls.setHandshakeTimeout(timeoutMs);
    tls.useBuiltinCACertBundle();
    HTTPClient http;
    http.setTimeout(static_cast<int>(timeoutMs));
    http.setConnectTimeout(static_cast<int>(timeoutMs));
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.setReuse(false);
    if (!http.begin(tls, url)) {
        return -1;
    }
    http.setUserAgent(userAgent != nullptr && userAgent[0] != '\0' ? userAgent : "DancingRobot");
    const char* keys[] = {"Retry-After"};
    http.collectHeaders(keys, 1);
    if (userAgent != nullptr && userAgent[0] != '\0') {
        http.addHeader("Accept", "application/json");
    }
    if (authorization != nullptr && authorization[0] != '\0') {
        http.addHeader("Authorization", authorization);
    }
    if (contentType != nullptr) {
        http.addHeader("Content-Type", contentType);
    }
    int code;
    if (payload == nullptr) {
        code = http.GET();
    } else {
        code = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(payload)), std::strlen(payload));
    }
    if (retryAfter != nullptr && retryCapacity > 0) {
        const String value = http.header("Retry-After");
        size_t i = 0;
        while (i + 1 < retryCapacity && i < value.length()) {
            retryAfter[i] = value[i];
            ++i;
        }
        retryAfter[i] = '\0';
    }
    gBody[0] = '\0';
    if (code <= 0 && gLogger != nullptr) {
        gLogger->infof("spotify", "https %d", code);
    }
    NetworkClient* stream = http.getStreamPtr();
    if (code == 200 && playback) {
        if (stream == nullptr || !compactPlayerStream(*stream, gBody, sizeof(gBody))) {
            // Ne pas laisser "{}" : notePlayer croirait à une réponse 200 vide
            // et couperait la lecture. Corps vide = tenir l'état annoncé.
            gBody[0] = '\0';
            if (stream != nullptr) {
                int guard = 0;
                while (stream->available() > 0 && guard++ < 4096) {
                    (void)stream->read();
                }
            }
        }
    } else if (code > 0 && code != 204) {
        readOpenBody(stream, http.getSize());
    }
    http.end();
    return code;
}

enum class RefreshResult : uint8_t { Ok, Denied, Unavailable };

RefreshResult refreshAccess() {
    wipe(gForm, sizeof(gForm));
    size_t used = 0;
    if (!appendRaw(gForm, sizeof(gForm), used, "grant_type=refresh_token&refresh_token=") ||
        !appendEncoded(gForm, sizeof(gForm), used, gRefresh) ||
        !appendRaw(gForm, sizeof(gForm), used, "&client_id=") ||
        !appendEncoded(gForm, sizeof(gForm), used, gClientId)) {
        wipe(gForm, sizeof(gForm));
        return RefreshResult::Unavailable;
    }
    char retry[24] = {};
    const int code = https("https://accounts.spotify.com/api/token", nullptr, "application/x-www-form-urlencoded",
                           gForm, retry, sizeof(retry), false);
    wipe(gForm, sizeof(gForm));
    if (code != 200) {
        char line[40];
        std::snprintf(line, sizeof(line), "Spotify jeton %d", code);
        runtimeNoteApi(line);
    }
    (void)retry;
    if (code == 400 || code == 401 || code == 403) {
        wipe(gBody, sizeof(gBody));
        wipe(gAccess, sizeof(gAccess));
        gExpiresAt = 0;
        return RefreshResult::Denied;
    }
    if (code != 200) {
        wipe(gBody, sizeof(gBody));
        return RefreshResult::Unavailable;
    }
    TokenGrant grant;
    const bool parsed = parseTokenGrant(gBody, std::strlen(gBody), grant);
    wipe(gBody, sizeof(gBody));
    if (!parsed || !grant.ok) {
        wipeTokenGrant(grant);
        return RefreshResult::Unavailable;
    }
    std::memcpy(gAccess, grant.accessToken, sizeof(gAccess));
    gExpiresAt = millis() + grant.expiresInSec * 1000u;
    if (grant.rotated) {
        runtimeReplaceSpotifyRefresh(grant.refreshToken);
        std::memcpy(gRefresh, grant.refreshToken, sizeof(gRefresh));
    }
    wipeTokenGrant(grant);
    return RefreshResult::Ok;
}

const char* focusBody(const char* body) {
    if (body == nullptr || body[0] == '\0') {
        return "corps tronque";
    }
    if (body[0] == '{' && body[1] == '\0') {
        return "corps tronque";
    }
    if (std::strstr(body, "access_token") != nullptr || std::strstr(body, "refresh_token") != nullptr) {
        return "corps masque";
    }
    const char* keys[] = {"\"error\"", "\"genres\"", "\"content\"", "\"tempo\"", "\"isrc\"", "\"recordings\""};
    for (const char* key : keys) {
        const char* found = std::strstr(body, key);
        if (found != nullptr) {
            return found;
        }
    }
    return body;
}

void noteApiBody(const char* name, int code, const char* body) {
    char line[RuntimeView::kApiLogCapacity];
    const char* focus = focusBody(body);
    size_t used = 0;
    line[0] = '\0';
    const int head = std::snprintf(line, sizeof(line), "%s %d ", name == nullptr ? "api" : name, code);
    if (head > 0 && static_cast<size_t>(head) < sizeof(line)) {
        used = static_cast<size_t>(head);
    }
    bool spaced = false;
    for (const char* cursor = focus; *cursor != '\0' && used + 1 < sizeof(line); ++cursor) {
        unsigned char c = static_cast<unsigned char>(*cursor);
        if (c < 32) {
            if (!spaced && used > 0) {
                line[used++] = ' ';
                spaced = true;
            }
            continue;
        }
        spaced = false;
        line[used++] = static_cast<char>(c);
    }
    line[used] = '\0';
    runtimeNoteApi(line);
}

void notePlayerExchange(int code) {
    static int seenCode = -9999;
    static uint32_t seenHash = 0;
    const char* focus = focusBody(gBody);
    uint32_t hash = 2166136261u;
    for (int i = 0; focus[i] != '\0' && i < 48; ++i) {
        hash ^= static_cast<uint8_t>(focus[i]);
        hash *= 16777619u;
    }
    if (code == seenCode && hash == seenHash && (code == 200 || code == 204)) {
        return;
    }
    seenCode = code;
    seenHash = hash;
    noteApiBody("Spotify", code, code == 204 ? "sans corps" : gBody);
}

const char* musicBrainzName(MusicBrainzPage page) {
    switch (page) {
        case MusicBrainzPage::Isrc:
            return "MusicBrainz isrc";
        case MusicBrainzPage::Search:
            return "MusicBrainz recherche";
        case MusicBrainzPage::Recording:
            return "MusicBrainz morceau";
        case MusicBrainzPage::ReleaseList:
            return "MusicBrainz albums";
        case MusicBrainzPage::Release:
            return "MusicBrainz album";
        case MusicBrainzPage::Artist:
            return "MusicBrainz artiste";
    }
    return "MusicBrainz";
}

void copyText(char* dst, size_t capacity, const char* src) {
    if (dst == nullptr || capacity == 0) {
        return;
    }
    std::strncpy(dst, src == nullptr ? "" : src, capacity - 1);
    dst[capacity - 1] = '\0';
}

void fetchMusic(const SpotifyStatus& status) {
    static bool loaded = false;
    static uint32_t lastMusicBrainzMs = 0;
    static char asked[kTrackIdCapacity] = {};
    if (!loaded) {
        musicCacheLoad();
        loaded = true;
    }
    if (status.trackId[0] == '\0' || !status.playing) {
        return;
    }
    // Une pause puis la reprise du même titre ne relance rien. Seul un autre
    // identifiant Spotify ouvre ReccoBeats et MusicBrainz.
    if (std::strcmp(asked, status.trackId) == 0) {
        return;
    }
    std::strncpy(asked, status.trackId, sizeof(asked) - 1);
    asked[sizeof(asked) - 1] = '\0';
    if (!runtimeMusicMissing(status.trackId)) {
        static char cachedId[kTrackIdCapacity] = {};
        if (std::strcmp(cachedId, status.trackId) != 0) {
            std::strncpy(cachedId, status.trackId, sizeof(cachedId) - 1);
            cachedId[sizeof(cachedId) - 1] = '\0';
            runtimeNoteApi("cache profil deja connu, aucune requete");
        }
        return;
    }
    MusicProfile profile;
    copyText(profile.trackId, sizeof(profile.trackId), status.trackId);
    copyText(profile.title, sizeof(profile.title), status.track);
    copyText(profile.artist, sizeof(profile.artist), status.artist);
    copyText(profile.album, sizeof(profile.album), status.album);
    profile.durationMs = status.durationMs;
    profile.featureSource = FeatureSource::Unavailable;
    profile.genreSource = FeatureSource::None;
    profile.genreOrigin = GenreOrigin::None;
    bool reccoFailed = false;
    bool brainzFailed = false;
    char url[1024];
    char retry[24];
    // Genre d'abord : le visage LED ne doit pas attendre un ReccoBeats en timeout.
    const bool haveIsrc = status.isrc[0] != '\0';
    MusicBrainzLink link{};
    bool haveGenres = false;
    uint8_t tried = 0;
    for (uint8_t guard = 0; !brainzFailed && guard < 6; ++guard) {
        MusicBrainzPage page = MusicBrainzPage::Search;
        if (!nextMusicBrainzRequest(haveIsrc, link, haveGenres, tried, page)) {
            break;
        }
        uint8_t bit = kMbTriedSearch;
        GenreOrigin origin = GenreOrigin::Recording;
        bool built = false;
        if (page == MusicBrainzPage::Isrc) {
            bit = kMbTriedIsrc;
            built = buildMusicBrainzIsrcUrl(status.isrc, url, sizeof(url));
        } else if (page == MusicBrainzPage::Search) {
            bit = kMbTriedSearch;
            built = buildMusicBrainzSearchUrl(status.track, status.artist, status.album, url, sizeof(url));
        } else if (page == MusicBrainzPage::Recording) {
            bit = kMbTriedRecording;
            built = buildMusicBrainzLookupUrl(page, link.recording, url, sizeof(url));
        } else if (page == MusicBrainzPage::ReleaseList) {
            bit = kMbTriedReleaseList;
            built = buildMusicBrainzReleaseListUrl(link.recording, url, sizeof(url));
        } else if (page == MusicBrainzPage::Release) {
            bit = kMbTriedRelease;
            origin = GenreOrigin::Release;
            built = buildMusicBrainzLookupUrl(page, link.release, url, sizeof(url));
        } else {
            bit = kMbTriedArtist;
            origin = GenreOrigin::Artist;
            built = buildMusicBrainzLookupUrl(page, link.artist, url, sizeof(url));
        }
        if (!built) {
            tried = static_cast<uint8_t>(tried | bit);
            continue;
        }
        int code = 0;
        for (uint8_t attempt = 0; attempt < 3; ++attempt) {
            uint32_t wait = musicBrainzDelayMs(millis(), lastMusicBrainzMs);
            if (attempt > 0) {
                const uint32_t again = retryAfterMs(retry);
                if (again > wait) {
                    wait = again;
                }
                // Un -1 (TLS/DNS) juste après Spotify/ReccoBeats se résout souvent
                // avec une courte pause, sans abandonner tout le genre.
                if (code < 0 && wait < 500u) {
                    wait = 500u;
                }
                if (wait > 5000) {
                    break;
                }
            }
            if (wait > 0) {
                vTaskDelay(pdMS_TO_TICKS(wait));
            }
            yieldForDashboard();
            code = https(url, nullptr, nullptr, nullptr, retry, sizeof(retry), false, kMusicBrainzUserAgent, 3500u);
            lastMusicBrainzMs = millis();
            noteApiBody(musicBrainzName(page), code, gBody);
            if (code != 429 && code != 503 && code >= 0) {
                break;
            }
        }
        tried = static_cast<uint8_t>(tried | bit);
        if (code == 429 || code == 503) {
            brainzFailed = true;
            runtimeNoteApi("MusicBrainz occupe, genre laisse en attente");
        } else if (code < 0) {
            // Étape injoignable : on enchaîne sur la suivante (recherche, etc.).
            runtimeNoteApi("MusicBrainz injoignable, etape suivante");
        } else if (code == 200) {
            parseMusicBrainzLink(gBody, std::strlen(gBody), page, link);
            if (page != MusicBrainzPage::ReleaseList &&
                parseMusicBrainzGenres(gBody, std::strlen(gBody), profile, origin)) {
                // Un tag non classé ne doit pas stopper la chaîne ni le visage.
                if (profile.genreSource == FeatureSource::Measured &&
                    profile.genre != GenreFamily::Unknown) {
                    haveGenres = true;
                    runtimePublishProfile(profile);
                    if (gLogger != nullptr) {
                        gLogger->infof("music", "genre %s, visage mis a jour", genreFamilyName(profile.genre));
                    }
                }
            }
        }
        wipe(gBody, sizeof(gBody));
    }
    if (buildReccoBeatsUrl(status.trackId, url, sizeof(url))) {
        yieldForDashboard();
        const int code = https(url, nullptr, nullptr, nullptr, retry, sizeof(retry), false, nullptr, 3500u);
        noteApiBody("ReccoBeats", code, gBody);
        if (code < 0) {
            reccoFailed = true;
        } else if (code == 200 && parseReccoBeats(gBody, std::strlen(gBody), profile) &&
                   profile.featureSource == FeatureSource::Measured) {
            runtimePublishProfile(profile);
            if (gLogger != nullptr) {
                gLogger->info("music", "reccobeats recu, danse procedurale");
            }
        }
        wipe(gBody, sizeof(gBody));
    }
    if (brainzFailed) {
        // Ne pas effacer un genre déjà publié pour le visage.
        if (profile.featureSource == FeatureSource::Measured && !haveGenres) {
            profile.genre = GenreFamily::Unknown;
            profile.secondary[0] = GenreFamily::Unknown;
            profile.secondary[1] = GenreFamily::Unknown;
            profile.tagCount = 0;
            profile.genreSource = FeatureSource::None;
            profile.genreOrigin = GenreOrigin::None;
        }
        if (haveGenres || profile.featureSource == FeatureSource::Measured) {
            runtimePublishProfile(profile);
        } else {
            runtimeNoteUnanswered(profile);
        }
        if (gLogger != nullptr) {
            gLogger->info("music", "profil incomplet pour ce titre");
        }
        return;
    }
    if (profile.genreSource == FeatureSource::None) {
        profile.genreSource = FeatureSource::Unavailable;
    }
    const bool useful = profile.featureSource == FeatureSource::Measured ||
                        profile.genreSource == FeatureSource::Measured;
    if (reccoFailed && !useful) {
        runtimeNoteUnanswered(profile);
        if (gLogger != nullptr) {
            gLogger->info("music", "profil indisponible pour ce titre");
        }
        return;
    }
    runtimePublishProfile(profile);
    if (gLogger != nullptr) {
        if (featurePresent(profile, kFeatureTempo)) {
            const int bpm = static_cast<int>(profile.tempo + 0.5f);
            gLogger->infof("music", "profil %s %d bpm", genreFamilyName(profile.genre), bpm);
        } else {
            gLogger->infof("music", "profil %s, tempo et energie manuels", genreFamilyName(profile.genre));
        }
    }
}

void applyStep(SpotifySession& session, const SpotifyStep& step, char* lastSummary) {
    (void)session;
    runtimePublishSpotify(step.status);
    if (step.postPaused) {
        runtimeNoteSpotify(RobotEvent::PlaybackPaused);
    } else if (step.postStopped) {
        runtimeNoteSpotify(RobotEvent::PlaybackStopped);
    }
    if (step.postExpired) {
        runtimeNoteSpotify(RobotEvent::PlaybackExpired);
    }
    if (step.postStarted) {
        runtimeNoteSpotify(RobotEvent::PlaybackStarted);
    }
    if (step.postTrackChanged) {
        runtimeNoteSpotify(RobotEvent::TrackChanged);
    }
    if (gLogger != nullptr && std::strcmp(lastSummary, step.status.summary) != 0) {
        gLogger->info("spotify", step.status.summary);
        std::memset(lastSummary, 0, kSpotifySummaryCapacity);
        std::strncpy(lastSummary, step.status.summary, kSpotifySummaryCapacity - 1);
    }
}

void waitMs(SpotifySession& session, uint32_t waitMs, char* lastSummary) {
    if (waitMs == 0) {
        vTaskDelay(1);
        return;
    }
    const uint32_t start = millis();
    while (static_cast<int32_t>(millis() - start) < static_cast<int32_t>(waitMs)) {
        uint32_t poll = 2000;
        uint32_t stale = 8000;
        bool automatic = true;
        bool provisioned = false;
        runtimeSpotifyTiming(poll, stale, automatic, provisioned);
        (void)poll;
        if (!provisioned) {
            return;
        }
        session.setAutomatic(automatic);
        WifiLink link;
        wifiCopyLink(link);
        if (!link.connected) {
            applyStep(session, session.noteOffline(), lastSummary);
            return;
        }
        applyStep(session, session.noteTime(millis(), stale), lastSummary);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

void spotifyTask(void* /*unused*/) {
    SpotifySession session;
    char lastSummary[kSpotifySummaryCapacity] = {};
    while (true) {
        uint32_t poll = 2000;
        uint32_t stale = 8000;
        bool automatic = true;
        bool provisioned = false;
        runtimeSpotifyTiming(poll, stale, automatic, provisioned);
        session.setAutomatic(automatic);
        if (!provisioned) {
            session.clear();
            wipeSecrets();
            applyStep(session, session.noteTime(millis(), stale), lastSummary);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        WifiLink link;
        wifiCopyLink(link);
        if (!link.connected) {
            applyStep(session, session.noteOffline(), lastSummary);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!link.timeValid) {
            SpotifyStep waiting = session.noteTime(millis(), stale);
            std::strncpy(waiting.status.summary, "attente NTP", sizeof(waiting.status.summary) - 1);
            applyStep(session, waiting, lastSummary);
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (!runtimeCopySpotifySecrets(gClientId, sizeof(gClientId), gRefresh, sizeof(gRefresh))) {
            session.clear();
            wipeSecrets();
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }
        if (accessTokenDue(millis(), gExpiresAt) || gAccess[0] == '\0') {
            yieldForDashboard();
            const RefreshResult renewed = refreshAccess();
            if (renewed == RefreshResult::Denied) {
                applyStep(session, session.noteAuthRejected(millis()), lastSummary);
                waitMs(session, kAuthFailureWaitMs, lastSummary);
                continue;
            }
            if (renewed != RefreshResult::Ok) {
                applyStep(session, session.noteTransport(millis(), stale), lastSummary);
                waitMs(session, spotifyBackoffMs(1), lastSummary);
                continue;
            }
        }
        char authorization[kAccessTokenCapacity + 8] = {};
        std::strncpy(authorization, "Bearer ", sizeof(authorization) - 1);
        std::strncat(authorization, gAccess, sizeof(authorization) - std::strlen(authorization) - 1);
        char retry[24] = {};
        yieldForDashboard();
        const int code = https("https://api.spotify.com/v1/me/player", authorization, nullptr, nullptr, retry,
                               sizeof(retry), true);
        wipe(authorization, sizeof(authorization));
        notePlayerExchange(code);
        SpotifyStep step;
        if (code < 0) {
            step = session.noteTransport(millis(), stale);
        } else {
            step = session.notePlayer(code, retry, gBody, std::strlen(gBody), millis(), stale);
        }
        wipe(gBody, sizeof(gBody));
        if (step.refresh) {
            const RefreshResult renewed = refreshAccess();
            if (renewed == RefreshResult::Denied) {
                step = session.noteAuthRejected(millis());
            } else if (renewed != RefreshResult::Ok) {
                step = session.noteTransport(millis(), stale);
            } else {
                std::strncpy(authorization, "Bearer ", sizeof(authorization) - 1);
                std::strncat(authorization, gAccess, sizeof(authorization) - std::strlen(authorization) - 1);
                yieldForDashboard();
                const int again =
                    https("https://api.spotify.com/v1/me/player", authorization, nullptr, nullptr, retry, sizeof(retry),
                         true);
                wipe(authorization, sizeof(authorization));
                notePlayerExchange(again);
                if (again == 401 || again == 403) {
                    step = session.noteAuthRejected(millis());
                } else if (again < 0) {
                    step = session.noteTransport(millis(), stale);
                } else {
                    step = session.notePlayer(again, retry, gBody, std::strlen(gBody), millis(), stale);
                    if (step.refresh) {
                        step = session.noteAuthRejected(millis());
                    }
                }
                wipe(gBody, sizeof(gBody));
            }
        }
        applyStep(session, step, lastSummary);
        fetchMusic(step.status);
        uint32_t pause = step.waitMs > poll ? step.waitMs : poll;
        // Sans musique, on laisse largement la main au tableau. En lecture,
        // 800 ms suffisent pour qu'un GET / aboutisse entre deux TLS Spotify.
        const uint32_t floor = step.status.playing ? 800u : 1500u;
        if (step.waitMs == 0 && pause < floor) {
            pause = floor;
        }
        waitMs(session, pause, lastSummary);
    }
}

}  // namespace

void spotifyStart(Logger& logger) {
    static bool started = false;
    if (started) {
        return;
    }
    started = true;
    gLogger = &logger;
    xTaskCreatePinnedToCore(spotifyTask, "spotify", 20480, nullptr, 1, nullptr, 0);
    logger.info("spotify", "client sur le coeur 0");
}

}  // namespace dancing
