#include "config/configuration.hpp"
#include "motion/dance_engine.hpp"
#include "music/cache.hpp"
#include "music/clock.hpp"
#include "music/conduct.hpp"
#include "music/remote.hpp"

#include <cstring>

#include <unity.h>

using namespace dancing;

namespace {

const char* kRecco = R"({
  "content": [{
    "id": "abc",
    "acousticness": 0.2,
    "danceability": 0.8,
    "energy": 0.9,
    "instrumentalness": 0.1,
    "key": 7,
    "liveness": 0.12,
    "loudness": -6.5,
    "mode": 1,
    "speechiness": 0.04,
    "tempo": 126.0,
    "valence": 0.7
  }]
})";

const char* kIsrc = R"json({
  "isrc": "GBAHT1600302",
  "recordings": [{
    "id": "026fa041-3917-4c73-9079-ed16e36f20f8",
    "title": "Blow Your Mind"
  }]
})json";

const char* kRecording = R"json({
  "id": "026fa041-3917-4c73-9079-ed16e36f20f8",
  "title": "Blow Your Mind",
  "genres": [{"name": "tech house", "count": 4}],
  "tags": [{"name": "seen live", "count": 2}, {"name": "pop", "count": 1}],
  "artist-credit": [{"name": "Dua Lipa", "artist": {"id": "6f1a58bf-9b1b-49cf-a44a-6cef9f7b274e", "name": "Dua Lipa"}}],
  "releases": [{"id": "9eff0482-170f-3e93-8c65-73ce18e10ee7", "title": "OK Computer"}]
})json";

const char* kRelease = R"json({
  "id": "9eff0482-170f-3e93-8c65-73ce18e10ee7",
  "title": "OK Computer",
  "genres": [{"name": "jazz", "count": 3}],
  "tags": []
})json";

const char* kArtist = R"json({
  "id": "6f1a58bf-9b1b-49cf-a44a-6cef9f7b274e",
  "name": "Dua Lipa",
  "genres": [],
  "tags": [{"name": "rock", "count": 8}]
})json";

}  // namespace

void test_reccobeats_keeps_only_present_fields() {
    MusicProfile profile;
    TEST_ASSERT_TRUE(parseReccoBeats(kRecco, std::strlen(kRecco), profile));
    TEST_ASSERT_EQUAL(FeatureSource::Measured, profile.featureSource);
    TEST_ASSERT_TRUE(featurePresent(profile, kFeatureTempo));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 126.0f, profile.tempo);
    TEST_ASSERT_TRUE(featurePresent(profile, kFeatureEnergy));
    TEST_ASSERT_FALSE(parseReccoBeats("{\"content\":[]}", 14, profile));
    TEST_ASSERT_EQUAL(FeatureSource::Unavailable, profile.featureSource);
    TEST_ASSERT_FALSE(featurePresent(profile, kFeatureTempo));
}

void test_musicbrainz_isrc_then_album_then_artist() {
    MusicBrainzLink link{};
    TEST_ASSERT_TRUE(parseMusicBrainzLink(kIsrc, std::strlen(kIsrc), MusicBrainzPage::Isrc, link));
    TEST_ASSERT_EQUAL_STRING("026fa041-3917-4c73-9079-ed16e36f20f8", link.recording);
    MusicProfile profile;
    TEST_ASSERT_FALSE(parseMusicBrainzGenres(kIsrc, std::strlen(kIsrc), profile, GenreOrigin::Recording));
    TEST_ASSERT_EQUAL(GenreOrigin::None, profile.genreOrigin);

    TEST_ASSERT_TRUE(parseMusicBrainzLink(kRecording, std::strlen(kRecording), MusicBrainzPage::Recording, link));
    TEST_ASSERT_EQUAL_STRING("9eff0482-170f-3e93-8c65-73ce18e10ee7", link.release);
    TEST_ASSERT_EQUAL_STRING("6f1a58bf-9b1b-49cf-a44a-6cef9f7b274e", link.artist);
    TEST_ASSERT_TRUE(parseMusicBrainzGenres(kRecording, std::strlen(kRecording), profile, GenreOrigin::Recording));
    TEST_ASSERT_EQUAL(GenreFamily::House, profile.genre);
    TEST_ASSERT_EQUAL(GenreFamily::Pop, profile.secondary[0]);
    TEST_ASSERT_EQUAL(GenreOrigin::Recording, profile.genreOrigin);
    TEST_ASSERT_EQUAL(FeatureSource::Measured, profile.genreSource);

    TEST_ASSERT_TRUE(parseMusicBrainzGenres(kRelease, std::strlen(kRelease), profile, GenreOrigin::Release));
    TEST_ASSERT_EQUAL(GenreFamily::Jazz, profile.genre);
    TEST_ASSERT_EQUAL(GenreOrigin::Release, profile.genreOrigin);
    TEST_ASSERT_TRUE(parseMusicBrainzGenres(kArtist, std::strlen(kArtist), profile, GenreOrigin::Artist));
    TEST_ASSERT_EQUAL(GenreFamily::Rock, profile.genre);
    TEST_ASSERT_EQUAL(GenreOrigin::Artist, profile.genreOrigin);

    const char* noise = "{\"genres\":[],\"tags\":[{\"name\":\"seen live\",\"count\":3}]}";
    TEST_ASSERT_TRUE(parseMusicBrainzGenres(noise, std::strlen(noise), profile, GenreOrigin::Recording));
    TEST_ASSERT_EQUAL(GenreFamily::Unknown, profile.genre);
    TEST_ASSERT_EQUAL(FeatureSource::Unavailable, profile.genreSource);
    TEST_ASSERT_EQUAL(GenreOrigin::Recording, profile.genreOrigin);
    const MotionBias generic = biasFor(GenreFamily::Unknown);
    TEST_ASSERT_EQUAL_FLOAT(2.0f, generic.preferredBeats);
    TEST_ASSERT_EQUAL(DanceStyle::Groove, generic.styleHint);
    const char* broken = "{\"error\":\"not found\"}";
    TEST_ASSERT_FALSE(parseMusicBrainzLink(broken, std::strlen(broken), MusicBrainzPage::Isrc, link));

    char url[512];
    TEST_ASSERT_TRUE(buildReccoBeatsUrl("6rqhFgbbKwnb9MLmUQDhG6", url, sizeof(url)));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "ids=6rqhFgbbKwnb9MLmUQDhG6"));
    TEST_ASSERT_TRUE(buildMusicBrainzIsrcUrl("GBAHT1600302", url, sizeof(url)));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "/ws/2/isrc/GBAHT1600302?fmt=json"));
    TEST_ASSERT_NULL(std::strstr(url, "api_key"));
    TEST_ASSERT_FALSE(buildMusicBrainzIsrcUrl("bad", url, sizeof(url)));
    TEST_ASSERT_TRUE(buildMusicBrainzSearchUrl("Hells Bells", "AC/DC", "Back in Black", url, sizeof(url)));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "musicbrainz.org/ws/2/recording"));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "AC%2FDC"));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "Hells%20Bells"));
    TEST_ASSERT_NULL(std::strstr(url, "api_key"));
    TEST_ASSERT_EQUAL_STRING("DancingRobot/1.0 ( dancingrobot.local )", kMusicBrainzUserAgent);
    TEST_ASSERT_EQUAL_UINT32(500, musicBrainzDelayMs(4500, 4000));
    TEST_ASSERT_EQUAL_UINT32(0, musicBrainzDelayMs(5000, 4000));
    TEST_ASSERT_EQUAL_UINT32(0, musicBrainzDelayMs(1000, 0));

    MusicBrainzPage page = MusicBrainzPage::Artist;
    MusicBrainzLink empty{};
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(true, empty, false, 0, page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::Isrc, page);
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(true, empty, false, kMbTriedIsrc, page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::Search, page);
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(false, link, false, 0, page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::Recording, page);
    MusicBrainzLink bare = link;
    bare.release[0] = '\0';
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(false, bare, false, kMbTriedRecording, page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::ReleaseList, page);
    const char* oneRelease =
        "{\"releases\":[{\"id\":\"9eff0482-170f-3e93-8c65-73ce18e10ee7\",\"title\":\"OK Computer\"}]}";
    TEST_ASSERT_TRUE(parseMusicBrainzLink(oneRelease, std::strlen(oneRelease), MusicBrainzPage::ReleaseList, bare));
    TEST_ASSERT_EQUAL_STRING("9eff0482-170f-3e93-8c65-73ce18e10ee7", bare.release);
    TEST_ASSERT_TRUE(buildMusicBrainzReleaseListUrl(link.recording, url, sizeof(url)));
    TEST_ASSERT_NOT_NULL(std::strstr(url, "limit=1"));
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(false, link, false, kMbTriedRecording, page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::Release, page);
    TEST_ASSERT_TRUE(nextMusicBrainzRequest(false, link, false,
                                            static_cast<uint8_t>(kMbTriedRecording | kMbTriedRelease), page));
    TEST_ASSERT_EQUAL(MusicBrainzPage::Artist, page);
    TEST_ASSERT_FALSE(nextMusicBrainzRequest(true, link, true, 0, page));
}

void test_clock_pauses_seeks_and_does_not_claim_a_grid() {
    MusicClock clock;
    clock.observe("track", 1000, 180000, true, 5000);
    TEST_ASSERT_EQUAL_UINT32(1000, clock.progressAt(5000));
    TEST_ASSERT_EQUAL_UINT32(1600, clock.progressAt(5600));
    clock.observe("track", 1500, 180000, true, 5600);
    const uint32_t nudged = clock.progressAt(5600);
    TEST_ASSERT_TRUE(nudged > 1500);
    TEST_ASSERT_TRUE(nudged < 1600);
    clock.observe("track", 20000, 180000, true, 5700);
    TEST_ASSERT_TRUE(clock.snapped());
    TEST_ASSERT_EQUAL_UINT32(20000, clock.progressAt(5700));
    clock.observe("track", 20100, 180000, false, 5800);
    TEST_ASSERT_FALSE(clock.playing());
    TEST_ASSERT_EQUAL_UINT32(clock.progressAt(5800), clock.progressAt(9000));
    float phase = 0.0f;
    uint32_t index = 0;
    TEST_ASSERT_TRUE(clock.beatAt(5800, 120.0f, 0, phase, index));
    TEST_ASSERT_FALSE(clock.beatAt(5800, 0.0f, 0, phase, index));
}

void test_cache_roundtrip_and_eviction() {
    ProfileCache cache;
    for (uint8_t i = 0; i < kMusicCacheSlots + 1; ++i) {
        MusicProfile profile;
        profile.trackId[0] = 'a';
        profile.trackId[1] = static_cast<char>('0' + i);
        profile.tempo = 100.0f + i;
        profile.features = kFeatureTempo;
        profile.featureSource = FeatureSource::Measured;
        cache.store(profile);
    }
    TEST_ASSERT_EQUAL_UINT8(kMusicCacheSlots, cache.size());
    MusicProfile found;
    TEST_ASSERT_FALSE(cache.find("a0", found));
    TEST_ASSERT_TRUE(cache.find("a8", found));
    uint8_t blob[4096];
    size_t used = 0;
    TEST_ASSERT_TRUE(cache.encode(blob, sizeof(blob), used));
    ProfileCache loaded;
    TEST_ASSERT_TRUE(loaded.decode(blob, used));
    TEST_ASSERT_TRUE(loaded.find("a8", found));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 108.0f, found.tempo);
}

void test_missing_features_do_not_drive_and_fast_music_slows_down() {
    const MusicProfile empty = simulatedProfile("empty");
    MotionCue cue;
    const AppConfig config = ConfigurationManager::makeDefaults();
    fillMotionCue(empty, config.joints, 0, cue);
    TEST_ASSERT_FALSE(cue.active);

    const MusicProfile slow = simulatedProfile("slow");
    fillMotionCue(slow, config.joints, 0, cue);
    TEST_ASSERT_TRUE(cue.active);
    TEST_ASSERT_TRUE(cue.bpmFromMusic);
    TEST_ASSERT_EQUAL(GenreFamily::Jazz, slow.genre);

    JointConfig tight[kJointCount];
    for (uint8_t i = 0; i < kJointCount; ++i) {
        tight[i] = config.joints[i];
        tight[i].maxVelocity = 0.2f;
    }
    const MusicProfile fast = simulatedProfile("fast");
    fillMotionCue(fast, tight, 32, cue);
    TEST_ASSERT_EQUAL_FLOAT(4.0f, cue.subdivisionBeats);

    DanceEngine engine;
    DanceParameters params;
    engine.reset(params);
    engine.setMotionCue(&cue);
    for (int i = 0; i < 200; ++i) {
        engine.step(0.02f);
    }
    TEST_ASSERT_TRUE(engine.pose()[kElbowJoint] >= -kElbowBackRad - 0.001f);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        TEST_ASSERT_TRUE(engine.pose()[i] >= tight[i].minAngle - 0.05f);
        TEST_ASSERT_TRUE(engine.pose()[i] <= tight[i].maxAngle + 0.05f);
    }

    DanceEngine reference;
    reference.reset(params);
    reference.step(0.02f);
    DanceEngine plain;
    plain.reset(params);
    plain.setMotionCue(nullptr);
    plain.step(0.02f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, reference.pose()[0], plain.pose()[0]);
}

void test_track_change_keeps_the_previous_procedural_cue() {
    TEST_ASSERT_TRUE(holdPreviousProcedural(false, true, true));
    TEST_ASSERT_FALSE(holdPreviousProcedural(true, true, true));
    TEST_ASSERT_FALSE(holdPreviousProcedural(false, false, true));
    TEST_ASSERT_FALSE(holdPreviousProcedural(false, true, false));
}

void test_two_sequences_are_not_the_same_pose() {
    const AppConfig config = ConfigurationManager::makeDefaults();
    MotionCue first;
    MotionCue second;
    const MusicProfile profile = simulatedProfile("loud");
    fillMotionCue(profile, config.joints, 0, first);
    fillMotionCue(profile, config.joints, first.transitionBeats, second);
    DanceParameters params;
    float a[kJointCount];
    float b[kJointCount];
    evaluateReferenceTargets(1.0f, 0.8f, params, a);
    DanceEngine engine;
    engine.reset(params);
    engine.setMotionCue(&first);
    engine.step(0.02f);
    const float early = engine.target()[1];
    engine.setMotionCue(&second);
    for (int i = 0; i < 80; ++i) {
        engine.step(0.05f);
    }
    TEST_ASSERT_TRUE(early != engine.target()[1] || first.jointMask != second.jointMask);
    (void)a;
    (void)b;
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_reccobeats_keeps_only_present_fields);
    RUN_TEST(test_musicbrainz_isrc_then_album_then_artist);
    RUN_TEST(test_clock_pauses_seeks_and_does_not_claim_a_grid);
    RUN_TEST(test_cache_roundtrip_and_eviction);
    RUN_TEST(test_missing_features_do_not_drive_and_fast_music_slows_down);
    RUN_TEST(test_track_change_keeps_the_previous_procedural_cue);
    RUN_TEST(test_two_sequences_are_not_the_same_pose);
    return UNITY_END();
}
