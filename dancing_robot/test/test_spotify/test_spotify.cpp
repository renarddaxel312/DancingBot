#include "spotify/player.hpp"

#include <cstring>
#include <unity.h>

using namespace dancing;

namespace {

const char* kTrackA =
    "{\"is_playing\":true,\"progress_ms\":1200,\"currently_playing_type\":\"track\","
    "\"item\":{\"id\":\"trackA\",\"name\":\"Song\",\"duration_ms\":180000,\"type\":\"track\","
    "\"artists\":[{\"name\":\"Ada\"},{\"name\":\"Max\"}]},"
    "\"device\":{\"name\":\"Salon\",\"type\":\"Speaker\"}}";

const char* kTrackB =
    "{\"is_playing\":true,\"progress_ms\":10,\"currently_playing_type\":\"track\","
    "\"item\":{\"id\":\"trackB\",\"name\":\"Other\",\"duration_ms\":90000,\"type\":\"track\","
    "\"artists\":[{\"name\":\"Bea\"}]},\"device\":{\"name\":\"Poche\",\"type\":\"Smartphone\"}}";

const char* kPause =
    "{\"is_playing\":false,\"progress_ms\":4000,\"currently_playing_type\":\"track\","
    "\"item\":{\"id\":\"trackA\",\"name\":\"Song\",\"duration_ms\":180000,\"type\":\"track\","
    "\"artists\":[{\"name\":\"Ada\"}]}}";

const char* kEpisode =
    "{\"is_playing\":true,\"currently_playing_type\":\"episode\","
    "\"item\":{\"id\":\"ep1\",\"name\":\"Bulletin\",\"duration_ms\":60000,\"type\":\"episode\"}}";

size_t len(const char* text) {
    return std::strlen(text);
}

}  // namespace

void test_track_starts_pauses_and_resumes() {
    SpotifySession session;
    const SpotifyStep start = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    TEST_ASSERT_TRUE(start.postStarted);
    TEST_ASSERT_FALSE(start.postTrackChanged);
    TEST_ASSERT_TRUE(start.status.playing);
    TEST_ASSERT_EQUAL_STRING("lecture", start.status.summary);
    TEST_ASSERT_EQUAL_STRING("Song", start.status.track);
    TEST_ASSERT_EQUAL_STRING("Ada, Max", start.status.artist);
    TEST_ASSERT_EQUAL_STRING("Salon / Speaker", start.status.device);
    TEST_ASSERT_EQUAL_UINT32(1200, start.status.progressMs);
    TEST_ASSERT_EQUAL_UINT32(180000, start.status.durationMs);

    const SpotifyStep pause = session.notePlayer(200, nullptr, kPause, len(kPause), 2000, 8000);
    TEST_ASSERT_TRUE(pause.postPaused);
    TEST_ASSERT_FALSE(pause.postStopped);
    TEST_ASSERT_FALSE(pause.status.playing);
    TEST_ASSERT_EQUAL_STRING("pause", pause.status.summary);

    const SpotifyStep again = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 3000, 8000);
    TEST_ASSERT_TRUE(again.postStarted);
    TEST_ASSERT_FALSE(again.postTrackChanged);
}

void test_track_change_is_separate_from_start() {
    SpotifySession session;
    const SpotifyStep first = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    TEST_ASSERT_TRUE(first.postStarted);
    const SpotifyStep next = session.notePlayer(200, nullptr, kTrackB, len(kTrackB), 2000, 8000);
    TEST_ASSERT_FALSE(next.postStarted);
    TEST_ASSERT_TRUE(next.postTrackChanged);
    TEST_ASSERT_EQUAL_STRING("Other", next.status.track);
}

void test_empty_and_non_musical_do_not_dance() {
    SpotifySession session;
    const SpotifyStep absent = session.notePlayer(204, nullptr, "", 0, 1000, 8000);
    TEST_ASSERT_FALSE(absent.postStopped);
    TEST_ASSERT_EQUAL_STRING("aucun morceau", absent.status.summary);

    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    const SpotifyStep empty = session.notePlayer(204, nullptr, "", 0, 2000, 8000);
    TEST_ASSERT_FALSE(empty.postStopped);
    TEST_ASSERT_FALSE(empty.postExpired);
    TEST_ASSERT_TRUE(empty.status.playing);
    TEST_ASSERT_EQUAL_STRING("lecture", empty.status.summary);
    TEST_ASSERT_EQUAL_STRING("Song", empty.status.track);

    const SpotifyStep episode = session.notePlayer(200, nullptr, kEpisode, len(kEpisode), 3000, 8000);
    TEST_ASSERT_TRUE(episode.postStopped);
    TEST_ASSERT_FALSE(episode.postStarted);
    TEST_ASSERT_EQUAL_STRING("piste non musicale", episode.status.summary);
}

void test_automatic_off_ignores_playback() {
    SpotifySession session;
    session.setAutomatic(false);
    const SpotifyStep ignored = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    TEST_ASSERT_FALSE(ignored.postStarted);
    TEST_ASSERT_EQUAL_STRING("lecture ignoree", ignored.status.summary);
    TEST_ASSERT_EQUAL_STRING("Song", ignored.status.track);
}

void test_token_expiry_requests_refresh_and_rotation() {
    SpotifySession session;
    const SpotifyStep denied = session.notePlayer(401, nullptr, "", 0, 1000, 8000);
    TEST_ASSERT_TRUE(denied.refresh);
    TEST_ASSERT_FALSE(denied.postStopped);
    TEST_ASSERT_FALSE(denied.postStarted);

    const char* body =
        "{\"access_token\":\"aaaaaaaaaaaaaaaa\",\"token_type\":\"Bearer\",\"expires_in\":3600,"
        "\"refresh_token\":\"bbbbbbbbbbbbbbbbbbbb\"}";
    TokenGrant grant;
    TEST_ASSERT_TRUE(parseTokenGrant(body, len(body), grant));
    TEST_ASSERT_TRUE(grant.ok);
    TEST_ASSERT_TRUE(grant.rotated);
    TEST_ASSERT_EQUAL_UINT32(3600, grant.expiresInSec);
    TEST_ASSERT_EQUAL_STRING("bbbbbbbbbbbbbbbbbbbb", grant.refreshToken);
    wipeTokenGrant(grant);

    const char* kept = "{\"access_token\":\"aaaaaaaaaaaaaaaa\",\"expires_in\":120}";
    TokenGrant same;
    TEST_ASSERT_TRUE(parseTokenGrant(kept, len(kept), same));
    TEST_ASSERT_FALSE(same.rotated);
    wipeTokenGrant(same);

    const char* bad = "{\"access_token\":\"aaaaaaaaaaaaaaaa\",\"refresh_token\":\"short\"}";
    TokenGrant broken;
    TEST_ASSERT_FALSE(parseTokenGrant(bad, len(bad), broken));

    TEST_ASSERT_TRUE(accessTokenDue(1000, 0));
    TEST_ASSERT_TRUE(accessTokenDue(1000, 50000));
    TEST_ASSERT_FALSE(accessTokenDue(1000, 70000));
    TEST_ASSERT_TRUE(accessTokenDue(0xFFFFFFF0u, 0x00001000u));
}

void test_forbidden_stops_without_looking_like_a_rate_limit() {
    SpotifySession session;
    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    const SpotifyStep denied = session.notePlayer(403, nullptr, "{\"error\":\"no\"}", 16, 2000, 8000);
    TEST_ASSERT_FALSE(denied.refresh);
    TEST_ASSERT_TRUE(denied.postStopped);
    TEST_ASSERT_EQUAL_STRING("acces refuse", denied.status.summary);
    TEST_ASSERT_EQUAL_UINT32(kAuthFailureWaitMs, denied.waitMs);
}

void test_rate_limit_and_quota_are_distinct() {
    SpotifySession session;
    const SpotifyStep limited = session.notePlayer(429, "9", "{}", 2, 1000, 8000);
    TEST_ASSERT_EQUAL_UINT32(9000, limited.waitMs);
    TEST_ASSERT_EQUAL_STRING("ralenti", limited.status.summary);
    TEST_ASSERT_FALSE(limited.postExpired);

    const char* quota = "{\"error\":{\"status\":429,\"reason\":\"QUOTA_EXCEEDED\"}}";
    const SpotifyStep blocked = session.notePlayer(429, "2", quota, len(quota), 1000, 8000);
    TEST_ASSERT_EQUAL_UINT32(kQuotaFloorMs, blocked.waitMs);
    TEST_ASSERT_EQUAL_STRING("quota depasse", blocked.status.summary);
}

void test_network_loss_then_stale_playback() {
    SpotifySession session;
    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    const SpotifyStep loss = session.noteTransport(2000, 8000);
    TEST_ASSERT_EQUAL_UINT32(2000, loss.waitMs);
    TEST_ASSERT_FALSE(loss.postExpired);
    TEST_ASSERT_EQUAL_STRING("reseau coupe", loss.status.summary);
    const SpotifyStep again = session.noteTransport(3000, 8000);
    TEST_ASSERT_EQUAL_UINT32(4000, again.waitMs);
    const SpotifyStep held = session.noteTime(9001, 8000);
    TEST_ASSERT_FALSE(held.postExpired);
    TEST_ASSERT_TRUE(held.status.playing);
    const SpotifyStep stale = session.noteTime(1000 + kPlaybackHoldMs + 1, 8000);
    TEST_ASSERT_TRUE(stale.postExpired);
    TEST_ASSERT_FALSE(stale.status.playing);
    TEST_ASSERT_EQUAL_STRING("lecture perimee", stale.status.summary);
}

void test_invalid_json_does_not_start_playback() {
    SpotifySession session;
    const SpotifyStep bad = session.notePlayer(200, nullptr, "{", 1, 1000, 8000);
    TEST_ASSERT_FALSE(bad.postStarted);
    TEST_ASSERT_FALSE(bad.status.playing);
    TEST_ASSERT_EQUAL_STRING("reponse illisible", bad.status.summary);
    TEST_ASSERT_EQUAL_UINT32(2000, bad.waitMs);
    const SpotifyStep junk = session.notePlayer(200, nullptr, "not-json", 8, 1500, 8000);
    TEST_ASSERT_FALSE(junk.postStarted);
    TEST_ASSERT_EQUAL_UINT32(4000, junk.waitMs);
}

void test_truncated_body_keeps_announced_playback() {
    SpotifySession session;
    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    const SpotifyStep empty = session.notePlayer(200, nullptr, "", 0, 2000, 8000);
    TEST_ASSERT_FALSE(empty.postPaused);
    TEST_ASSERT_FALSE(empty.postStopped);
    TEST_ASSERT_TRUE(empty.status.playing);
    TEST_ASSERT_EQUAL_STRING("lecture", empty.status.summary);
    const SpotifyStep brace = session.notePlayer(200, nullptr, "{}", 2, 3000, 8000);
    TEST_ASSERT_FALSE(brace.postPaused);
    TEST_ASSERT_TRUE(brace.status.playing);
}

void test_offline_allows_the_same_track_to_start_again() {
    SpotifySession session;
    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    const SpotifyStep down = session.noteOffline();
    TEST_ASSERT_EQUAL_STRING("hors ligne", down.status.summary);
    const SpotifyStep back = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 2000, 8000);
    TEST_ASSERT_TRUE(back.postStarted);
    TEST_ASSERT_FALSE(back.postTrackChanged);
}

void test_credentials_and_backoff_cap() {
    TEST_ASSERT_FALSE(spotifyClientIdAcceptable("court"));
    TEST_ASSERT_TRUE(spotifyClientIdAcceptable("abcdefgh"));
    TEST_ASSERT_FALSE(spotifyRefreshAcceptable("tropcourt"));
    TEST_ASSERT_TRUE(spotifyRefreshAcceptable("bbbbbbbbbbbbbbbbbbbb"));
    TEST_ASSERT_FALSE(spotifyRefreshAcceptable("bbbbbbbbbbbbbbbbbbbb "));
    TEST_ASSERT_EQUAL_UINT32(2000, spotifyBackoffMs(1));
    TEST_ASSERT_EQUAL_UINT32(32000, spotifyBackoffMs(5));
    TEST_ASSERT_EQUAL_UINT32(kBackoffCapMs, spotifyBackoffMs(8));
}

void test_compact_player_drops_the_markets_and_keeps_the_track() {
    const char* raw =
        "{\"is_playing\":true,\"progress_ms\":1200,\"currently_playing_type\":\"track\","
        "\"item\":{\"id\":\"trackA\",\"name\":\"Song\",\"duration_ms\":180000,\"type\":\"track\","
        "\"available_markets\":[\"FR\",\"US\",\"GB\"],"
        "\"album\":{\"name\":\"Disc\",\"available_markets\":[\"FR\"]},"
        "\"external_ids\":{\"isrc\":\"GBAHT1600302\"},"
        "\"artists\":[{\"name\":\"Ada\"},{\"name\":\"Max\"}]},"
        "\"device\":{\"name\":\"Salon\",\"type\":\"Speaker\",\"volume_percent\":10}}";
    char compact[512];
    TEST_ASSERT_TRUE(compactPlayerJson(raw, len(raw), compact, sizeof(compact)));
    TEST_ASSERT_NULL(std::strstr(compact, "available_markets"));
    TEST_ASSERT_NULL(std::strstr(compact, "volume_percent"));
    SpotifySession session;
    const SpotifyStep start = session.notePlayer(200, nullptr, compact, std::strlen(compact), 1000, 8000);
    TEST_ASSERT_TRUE(start.postStarted);
    TEST_ASSERT_EQUAL_STRING("Song", start.status.track);
    TEST_ASSERT_EQUAL_STRING("Ada, Max", start.status.artist);
    TEST_ASSERT_EQUAL_STRING("Salon / Speaker", start.status.device);
    TEST_ASSERT_EQUAL_STRING("GBAHT1600302", start.status.isrc);
}

void test_clear_forgets_the_announced_track() {
    SpotifySession session;
    session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 1000, 8000);
    session.clear();
    const SpotifyStep again = session.notePlayer(200, nullptr, kTrackA, len(kTrackA), 2000, 8000);
    TEST_ASSERT_TRUE(again.postStarted);
    TEST_ASSERT_FALSE(again.postTrackChanged);
    TEST_ASSERT_EQUAL_STRING("lecture", again.status.summary);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_track_starts_pauses_and_resumes);
    RUN_TEST(test_track_change_is_separate_from_start);
    RUN_TEST(test_empty_and_non_musical_do_not_dance);
    RUN_TEST(test_automatic_off_ignores_playback);
    RUN_TEST(test_token_expiry_requests_refresh_and_rotation);
    RUN_TEST(test_forbidden_stops_without_looking_like_a_rate_limit);
    RUN_TEST(test_rate_limit_and_quota_are_distinct);
    RUN_TEST(test_network_loss_then_stale_playback);
    RUN_TEST(test_invalid_json_does_not_start_playback);
    RUN_TEST(test_truncated_body_keeps_announced_playback);
    RUN_TEST(test_offline_allows_the_same_track_to_start_again);
    RUN_TEST(test_credentials_and_backoff_cap);
    RUN_TEST(test_compact_player_drops_the_markets_and_keeps_the_track);
    RUN_TEST(test_clear_forgets_the_announced_track);
    return UNITY_END();
}
