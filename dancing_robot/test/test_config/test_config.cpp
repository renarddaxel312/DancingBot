#include "config/configuration.hpp"
#include "motion/joint_math.hpp"

#include <cstring>
#include <unity.h>

using namespace dancing;

namespace {

bool contains(const ByteBlob& blob, const char* text) {
    const size_t length = std::strlen(text);
    if (length == 0 || blob.size < length) {
        return false;
    }
    for (size_t i = 0; i + length <= blob.size; ++i) {
        if (std::memcmp(blob.data + i, text, length) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace

void test_crc32_known_vector() {
    const char* text = "123456789";
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(reinterpret_cast<const uint8_t*>(text), 9));
}

void test_defaults_match_reference_and_stay_disarmed() {
    const AppConfig config = ConfigurationManager::makeDefaults();
    TEST_ASSERT_EQUAL(ConfigError::Ok, validateConfig(config));
    TEST_ASSERT_FALSE(config.workspaceValidated);
    TEST_ASSERT_EQUAL_UINT8(25, config.matrix.maxBrightnessPercent);
    TEST_ASSERT_EQUAL_UINT8(8, config.matrix.width);
    TEST_ASSERT_EQUAL_UINT16(50, config.gpio.pcaPwmHz);
    TEST_ASSERT_EQUAL_UINT8(0x40, config.gpio.pcaAddress);
    TEST_ASSERT_EQUAL_UINT32(16000, config.audio.sampleRateHz);
    TEST_ASSERT_EQUAL_UINT16(512, config.audio.fftSize);
    TEST_ASSERT_EQUAL_UINT32(400, config.audio.spotifyPollMs);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kReferenceBpm, config.dance.manualBpm);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kReferenceEnergy, config.dance.manualEnergy);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kReferencePhaseOffset, config.dance.phaseOffset);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kReferenceWristRollAmplitude, config.dance.wristRollAmplitude);
    TEST_ASSERT_EQUAL(DanceMode::Adaptive, config.dance.mode);
    TEST_ASSERT_EQUAL(DanceStyle::Groove, config.dance.style);

    for (uint8_t i = 0; i < kJointCount; ++i) {
        TEST_ASSERT_EQUAL_UINT8(i, config.joints[i].channel);
        TEST_ASSERT_FALSE(config.joints[i].calibrated);
        TEST_ASSERT_FALSE(config.joints[i].enabled);
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, config.joints[i].virtualNeutral);
        const float straight = i == kElbowJoint ? kElbowStraightRad : kArmOriginRad;
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, straight, config.joints[i].physicalNeutral);
        const uint16_t neutral = i == kElbowJoint ? servoRadToMg996PulseUs(kElbowStraightRad) : 1500;
        TEST_ASSERT_EQUAL_UINT16(neutral, config.joints[i].neutralPulseUs);
        TEST_ASSERT_TRUE(kIdlePose[i] >= config.joints[i].minAngle);
        TEST_ASSERT_TRUE(kIdlePose[i] <= config.joints[i].maxAngle);
    }
    TEST_ASSERT_EQUAL_UINT16(500, config.joints[kWristJoint].minPulseUs);
    TEST_ASSERT_EQUAL_UINT16(1500, config.joints[kWristJoint].neutralPulseUs);
    TEST_ASSERT_EQUAL_UINT16(2500, config.joints[kWristJoint].maxPulseUs);
    TEST_ASSERT_LESS_THAN_FLOAT(1.5707963f, config.joints[4].maxAngle);
    TEST_ASSERT_GREATER_THAN_FLOAT(-1.5707963f, config.joints[4].minAngle);
}

void test_config_roundtrip_and_secrets_roundtrip() {
    MemoryConfigStore store;
    ConfigurationManager saved(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::MissingDefaults, saved.load());
    TEST_ASSERT_TRUE(saved.setWifiNetwork(0, "Salon", "mot-de-passe-salon"));
    TEST_ASSERT_TRUE(saved.setSpotifyClientId("client-public"));
    TEST_ASSERT_TRUE(saved.setSpotifyRefreshToken("refresh_token_should_not_leak"));
    saved.config().joints[4].inverted = true;
    saved.config().joints[4].calibrated = true;
    saved.config().joints[4].maxVelocity = 1.25f;
    TEST_ASSERT_TRUE(saved.saveConfig());
    TEST_ASSERT_TRUE(saved.saveSecrets());

    ConfigurationManager loaded(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::Loaded, loaded.load());
    TEST_ASSERT_EQUAL_STRING("Salon", loaded.config().wifi[0].ssid);
    TEST_ASSERT_EQUAL_STRING("mot-de-passe-salon", loaded.secrets().wifiPasswords[0]);
    TEST_ASSERT_EQUAL_STRING("refresh_token_should_not_leak", loaded.secrets().spotifyRefreshToken);
    TEST_ASSERT_TRUE(loaded.hasRefreshToken());
    TEST_ASSERT_TRUE(loaded.config().joints[4].inverted);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.25f, loaded.config().joints[4].maxVelocity);
    TEST_ASSERT_FALSE(loaded.allJointsCalibrated());
}

void test_export_omits_secrets() {
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    TEST_ASSERT_TRUE(manager.setWifiNetwork(0, "Salon", "mot-de-passe-salon"));
    TEST_ASSERT_TRUE(manager.setSpotifyRefreshToken("refresh_token_should_not_leak"));
    ByteBlob exported;
    TEST_ASSERT_EQUAL(ConfigError::Ok, manager.exportConfig(exported));
    TEST_ASSERT_TRUE(contains(exported, "Salon"));
    TEST_ASSERT_FALSE(contains(exported, "mot-de-passe-salon"));
    TEST_ASSERT_FALSE(contains(exported, "refresh_token_should_not_leak"));
}

void test_clear_spotify_drops_token_only_from_secrets() {
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    manager.setWifiNetwork(0, "Salon", "mot-de-passe-salon");
    manager.setSpotifyRefreshToken("refresh_token_should_not_leak");
    manager.clearSpotify();
    TEST_ASSERT_FALSE(manager.hasRefreshToken());
    TEST_ASSERT_EQUAL_STRING("mot-de-passe-salon", manager.secrets().wifiPasswords[0]);
    TEST_ASSERT_EQUAL_STRING("", manager.secrets().spotifyRefreshToken);
}

void test_corrupt_blob_is_not_written_back() {
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    TEST_ASSERT_TRUE(manager.saveConfig());
    ByteBlob original;
    TEST_ASSERT_TRUE(store.readConfig(original));
    ByteBlob corrupt = original;
    corrupt.data[corrupt.size - 1] ^= 0xFFu;
    TEST_ASSERT_TRUE(store.writeConfig(corrupt));

    ConfigurationManager reloaded(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::InvalidReplaced, reloaded.load());
    TEST_ASSERT_EQUAL_FLOAT(kReferenceBpm, reloaded.config().dance.manualBpm);
    ByteBlob still;
    TEST_ASSERT_TRUE(store.readConfig(still));
    TEST_ASSERT_EQUAL_UINT8(corrupt.data[corrupt.size - 1], still.data[still.size - 1]);
}

void test_newer_schema_is_left_untouched() {
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    TEST_ASSERT_TRUE(manager.saveConfig());
    ByteBlob blob;
    TEST_ASSERT_TRUE(store.readConfig(blob));
    blob.data[4] = 9;
    blob.data[5] = 0;
    TEST_ASSERT_TRUE(store.writeConfig(blob));

    ConfigurationManager reloaded(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::NewerSchema, reloaded.load());
    ByteBlob after;
    TEST_ASSERT_TRUE(store.readConfig(after));
    TEST_ASSERT_EQUAL_UINT8(9, after.data[4]);
}

void writeLe32(uint8_t* dst, uint32_t value) {
    dst[0] = static_cast<uint8_t>(value);
    dst[1] = static_cast<uint8_t>(value >> 8);
    dst[2] = static_cast<uint8_t>(value >> 16);
    dst[3] = static_cast<uint8_t>(value >> 24);
}

void test_rest_pose_roundtrip_and_old_blob_stays_calibrated() {
    const float rest[kJointCount] = {0.2f, 0.1f, 0.4f, -0.2f, 0.3f};
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    manager.config().joints[2].calibrated = true;
    manager.config().joints[2].enabled = true;
    manager.config().rest.defined = true;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        manager.config().rest.joint[i] = rest[i];
    }
    TEST_ASSERT_TRUE(manager.saveConfig());

    ConfigurationManager loaded(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::Loaded, loaded.load());
    TEST_ASSERT_TRUE(loaded.config().rest.defined);
    TEST_ASSERT_TRUE(loaded.config().joints[2].calibrated);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, rest[i], loaded.config().rest.joint[i]);
    }
    loaded.config().reactive.port = 4300;
    loaded.config().reactive.ledEnabled = true;
    loaded.config().reactive.latencyMs = -25;
    loaded.config().reactive.maxAlpha = 0.5f;
    TEST_ASSERT_TRUE(loaded.saveConfig());
    ConfigurationManager again(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::Loaded, again.load());
    TEST_ASSERT_EQUAL_UINT16(4300, again.config().reactive.port);
    TEST_ASSERT_TRUE(again.config().reactive.ledEnabled);
    TEST_ASSERT_EQUAL_INT16(-25, again.config().reactive.latencyMs);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.5f, again.config().reactive.maxAlpha);
    TEST_ASSERT_TRUE(again.config().rest.defined);

    ByteBlob blob;
    TEST_ASSERT_TRUE(store.readConfig(blob));
    const uint32_t payloadBytes = static_cast<uint32_t>(blob.data[8]) |
                                  (static_cast<uint32_t>(blob.data[9]) << 8) |
                                  (static_cast<uint32_t>(blob.data[10]) << 16) |
                                  (static_cast<uint32_t>(blob.data[11]) << 24);
    const uint32_t tail = kAudioReactiveConfigBytes + 1u + 4u * kJointCount + 2u;
    TEST_ASSERT_TRUE(payloadBytes > tail);
    const uint32_t kept = payloadBytes - tail;
    blob.size = 16u + kept;
    writeLe32(blob.data + 8, kept);
    writeLe32(blob.data + 12, crc32(blob.data + 16, kept));
    TEST_ASSERT_TRUE(store.writeConfig(blob));

    ConfigurationManager legacy(store);
    TEST_ASSERT_EQUAL(ConfigLoadStatus::Loaded, legacy.load());
    TEST_ASSERT_FALSE(legacy.config().rest.defined);
    TEST_ASSERT_TRUE(legacy.config().joints[2].calibrated);
    TEST_ASSERT_EQUAL_UINT16(4210, legacy.config().reactive.port);
    TEST_ASSERT_TRUE(legacy.config().reactive.ledEnabled);
    TEST_ASSERT_EQUAL_INT16(0, legacy.config().dance.beatOffsetMs);

    AppConfig rejected = ConfigurationManager::makeDefaults();
    rejected.rest.defined = true;
    rejected.rest.joint[0] = 4.0f;
    TEST_ASSERT_EQUAL(ConfigError::Joint, validateConfig(rejected));

    AppConfig beyond = ConfigurationManager::makeDefaults();
    beyond.rest.defined = true;
    beyond.rest.joint[0] = 1.5f;
    TEST_ASSERT_EQUAL(ConfigError::Ok, validateConfig(beyond));
    TEST_ASSERT_TRUE(virtualToPulseCount(beyond.joints[0], 1.5f) > beyond.joints[0].maxPulseUs);
    TEST_ASSERT_TRUE(virtualToPulseCount(beyond.joints[0], 1.5f) <= 2800);
}

void test_classic_esp32_accepts_the_wired_i2c_pins() {
    TEST_ASSERT_TRUE(gpioAcceptable(21, false, true));
    TEST_ASSERT_TRUE(gpioAcceptable(22, false, true));
    TEST_ASSERT_TRUE(gpioAcceptable(-1, true, true));
    TEST_ASSERT_FALSE(gpioAcceptable(8, false, true));
    TEST_ASSERT_FALSE(gpioAcceptable(6, false, true));
    TEST_ASSERT_FALSE(gpioAcceptable(22, false, false));
    TEST_ASSERT_TRUE(gpioAcceptable(8, false, false));
}

void test_invalid_joint_and_gpio_are_rejected() {
    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[2].minAngle = 2.0f;
    config.joints[2].maxAngle = 0.2f;
    TEST_ASSERT_EQUAL(ConfigError::Joint, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.gpio.i2cSda = 0;
    TEST_ASSERT_EQUAL(ConfigError::Gpio, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.gpio.ledData = config.gpio.i2cSda;
    TEST_ASSERT_EQUAL(ConfigError::Gpio, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.joints[0].channel = config.joints[1].channel;
    TEST_ASSERT_EQUAL(ConfigError::Joint, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.matrix.maxBrightnessPercent = 0;
    TEST_ASSERT_EQUAL(ConfigError::Matrix, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.dance.manualBpm = 10.0f;
    TEST_ASSERT_EQUAL(ConfigError::Dance, validateConfig(config));

    config = ConfigurationManager::makeDefaults();
    config.reactive.port = 80;
    TEST_ASSERT_EQUAL(ConfigError::Audio, validateConfig(config));

    MemoryConfigStore store;
    ConfigurationManager manager(store);
    manager.load();
    TEST_ASSERT_TRUE(manager.saveConfig());
    manager.config().joints[0].minPulseUs = 2000;
    manager.config().joints[0].neutralPulseUs = 1500;
    TEST_ASSERT_FALSE(manager.saveConfig());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_crc32_known_vector);
    RUN_TEST(test_defaults_match_reference_and_stay_disarmed);
    RUN_TEST(test_config_roundtrip_and_secrets_roundtrip);
    RUN_TEST(test_export_omits_secrets);
    RUN_TEST(test_clear_spotify_drops_token_only_from_secrets);
    RUN_TEST(test_corrupt_blob_is_not_written_back);
    RUN_TEST(test_newer_schema_is_left_untouched);
    RUN_TEST(test_rest_pose_roundtrip_and_old_blob_stays_calibrated);
    RUN_TEST(test_classic_esp32_accepts_the_wired_i2c_pins);
    RUN_TEST(test_invalid_joint_and_gpio_are_rejected);
    return UNITY_END();
}
