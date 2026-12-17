#include "config/configuration.hpp"
#include "motion/joint_math.hpp"
#include "net/portal.hpp"
#include "net/settings.hpp"
#include "net/sha1.hpp"

#include <cstring>
#include <unity.h>

using namespace dancing;

bool containsText(const ByteBlob& blob, const char* text) {
    const size_t length = std::strlen(text);
    if (blob.size < length) {
        return false;
    }
    for (size_t i = 0; i + length <= blob.size; ++i) {
        if (std::memcmp(blob.data + i, text, length) == 0) {
            return true;
        }
    }
    return false;
}

namespace {

void putU32(uint8_t* dst, uint32_t value) {
    dst[0] = static_cast<uint8_t>(value & 0xFFu);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
    dst[2] = static_cast<uint8_t>((value >> 16) & 0xFFu);
    dst[3] = static_cast<uint8_t>((value >> 24) & 0xFFu);
}

void putU16(uint8_t* dst, uint16_t value) {
    dst[0] = static_cast<uint8_t>(value & 0xFFu);
    dst[1] = static_cast<uint8_t>((value >> 8) & 0xFFu);
}

}  // namespace

void test_sha1_and_websocket_accept() {
    uint8_t digest[20];
    const char* abc = "abc";
    sha1(reinterpret_cast<const uint8_t*>(abc), 3, digest);
    const uint8_t expected[20] = {0xA9, 0x99, 0x3E, 0x36, 0x47, 0x06, 0x81, 0x6A, 0xBA, 0x3E,
                                  0x25, 0x71, 0x78, 0x50, 0xC2, 0x6C, 0x9C, 0xD0, 0xD8, 0x9D};
    TEST_ASSERT_EQUAL_UINT8_ARRAY(expected, digest, 20);
    char accept[29];
    TEST_ASSERT_TRUE(websocketAccept("dGhlIHNhbXBsZSBub25jZQ==", accept));
    TEST_ASSERT_EQUAL_STRING("s3pPLMBiTxaQ9kYGzzhZRbK+xOo=", accept);
}

void test_admin_password_and_throttle() {
    uint8_t entropy[12];
    for (uint8_t i = 0; i < 12; ++i) {
        entropy[i] = static_cast<uint8_t>(i * 17u);
    }
    char password[16];
    TEST_ASSERT_TRUE(fillAdminPassword(password, sizeof(password), entropy, sizeof(entropy)));
    TEST_ASSERT_EQUAL_UINT32(12, std::strlen(password));
    TEST_ASSERT_TRUE(adminPasswordAcceptable(password));
    TEST_ASSERT_TRUE(adminPasswordEqual(password, password));
    TEST_ASSERT_FALSE(adminPasswordEqual(password, "autre-mot-de-passe"));
    TEST_ASSERT_FALSE(adminPasswordAcceptable("court"));
    TEST_ASSERT_FALSE(wifiPasswordAcceptable("court"));
    TEST_ASSERT_TRUE(wifiPasswordAcceptable(""));
    TEST_ASSERT_TRUE(ssidAcceptable("Livebox-AB12"));
    TEST_ASSERT_FALSE(ssidAcceptable(""));
    TEST_ASSERT_EQUAL_UINT8(1, selectWifiIndex(3, 4));
    TEST_ASSERT_EQUAL_UINT8(255, selectWifiIndex(0, 1));
    TEST_ASSERT_TRUE(ipv4Same24(0xC0A8040A, 0xC0A80401));
    TEST_ASSERT_FALSE(ipv4Same24(0xC0A8050A, 0xC0A80401));
    TEST_ASSERT_TRUE(mdnsLabelOk("dancingrobot"));
    TEST_ASSERT_FALSE(mdnsLabelOk("DancingRobot"));

    LoginThrottle throttle;
    for (int i = 0; i < 7; ++i) {
        throttle.fail(1000);
        TEST_ASSERT_TRUE(throttle.allow(1000));
    }
    throttle.fail(1000);
    TEST_ASSERT_FALSE(throttle.allow(1000));
    TEST_ASSERT_TRUE(throttle.allow(31000));
}

void test_routes_and_http_parser() {
    TEST_ASSERT_EQUAL(RoutePolicy::Public, routePolicy("GET", "/app.js"));
    TEST_ASSERT_EQUAL(RoutePolicy::Public, routePolicy("POST", "/api/login"));
    TEST_ASSERT_EQUAL(RoutePolicy::PortalOrSession, routePolicy("POST", "/api/wifi"));
    TEST_ASSERT_EQUAL(RoutePolicy::Session, routePolicy("POST", "/api/control"));
    TEST_ASSERT_EQUAL(RoutePolicy::Deny, routePolicy("GET", "/api/control"));
    TEST_ASSERT_TRUE(routeAllowed(RoutePolicy::PortalOrSession, false, true));
    TEST_ASSERT_FALSE(routeAllowed(RoutePolicy::Session, false, true));
    TEST_ASSERT_TRUE(routeAllowed(RoutePolicy::Session, true, false));
    TEST_ASSERT_TRUE(captiveProbe("/generate_204"));

    const char* raw =
        "POST /api/login?x=1 HTTP/1.1\r\n"
        "Host: dancingrobot.local\r\n"
        "X-Dancing-Robot: 1\r\n"
        "Cookie: theme=a; dr=0123456789abcdef0123456789abcdef\r\n"
        "Content-Length: 11\r\n"
        "\r\n"
        "{\"ok\":true}";
    HttpRequestView view;
    TEST_ASSERT_EQUAL(HttpParse::Ok, parseHttpRequest(raw, std::strlen(raw), view));
    TEST_ASSERT_EQUAL_STRING("POST", view.method);
    TEST_ASSERT_EQUAL_STRING("/api/login", view.path);
    TEST_ASSERT_EQUAL_STRING("0123456789abcdef0123456789abcdef", view.session);
    TEST_ASSERT_TRUE(view.clientHeader);
    TEST_ASSERT_EQUAL_UINT32(11, view.bodyLength);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", view.body);
}

void test_dance_and_joint_patches() {
    AppConfig config = ConfigurationManager::makeDefaults();
    DancePatch patch;
    patch.setBpm = true;
    patch.bpm = 90.0f;
    patch.setPhaseDeg = true;
    patch.phaseDeg = 360.0f;
    patch.setWristDeg = true;
    patch.wristDeg = 80.0f;
    patch.setStyle = true;
    patch.style = DanceStyle::Wave;
    patch.setMode = true;
    patch.mode = DanceMode::Reference;
    patch.setBrightness = true;
    patch.brightness = 40;
    TEST_ASSERT_TRUE(applyDancePatch(config, patch));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 90.0f, config.dance.manualBpm);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, config.dance.phaseOffset);
    TEST_ASSERT_EQUAL(DanceStyle::Wave, config.dance.style);
    TEST_ASSERT_EQUAL_UINT8(40, config.matrix.maxBrightnessPercent);
    DanceStyle style;
    TEST_ASSERT_TRUE(danceStyleFromName("robot", style));
    TEST_ASSERT_EQUAL(DanceStyle::Robot, style);
    patch = DancePatch{};
    patch.setBpm = true;
    patch.bpm = 10.0f;
    TEST_ASSERT_FALSE(applyDancePatch(config, patch));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 90.0f, config.dance.manualBpm);

    JointPatch joint;
    joint.setMinPulse = true;
    joint.minPulse = 1000;
    joint.setNeutralPulse = true;
    joint.neutralPulse = 1500;
    joint.setMaxPulse = true;
    joint.maxPulse = 2000;
    config.joints[kWristJoint].minPulseUs = 1100;
    config.joints[kWristJoint].neutralPulseUs = 1500;
    config.joints[kWristJoint].maxPulseUs = 1900;
    config.rest.defined = true;
    config.rest.joint[kWristJoint] = pulseUsToVirtual(config.joints[kWristJoint], 500);
    JointPatch wrist;
    wrist.setMinPulse = true;
    wrist.minPulse = 500;
    wrist.setNeutralPulse = true;
    wrist.neutralPulse = 1500;
    wrist.setMaxPulse = true;
    wrist.maxPulse = 2500;
    TEST_ASSERT_TRUE(applyJointPatch(config, kWristJoint, wrist));
    TEST_ASSERT_EQUAL_UINT16(500, config.joints[kWristJoint].minPulseUs);
    TEST_ASSERT_EQUAL_UINT16(2500, config.joints[kWristJoint].maxPulseUs);
    TEST_ASSERT_EQUAL_UINT16(500, virtualToPulseUsWide(config.joints[kWristJoint], config.rest.joint[kWristJoint]));

    TEST_ASSERT_TRUE(applyJointPatch(config, 2, joint));
    TEST_ASSERT_EQUAL_UINT16(1000, config.joints[2].minPulseUs);
    TEST_ASSERT_EQUAL_UINT16(1900, config.joints[0].maxPulseUs);
    TEST_ASSERT_TRUE(poseNearIdle(kIdlePose, 0.0f));
    float moved[kJointCount];
    for (uint8_t i = 0; i < kJointCount; ++i) {
        moved[i] = kIdlePose[i];
    }
    moved[0] = 0.5f;
    TEST_ASSERT_FALSE(poseNearIdle(moved, 0.0f));
}

void test_wifi_secrets_roundtrip_and_legacy_blob() {
    MemoryConfigStore store;
    ConfigurationManager manager(store);
    TEST_ASSERT_TRUE(manager.rememberWifi("salon", "mot-de-passe"));
    TEST_ASSERT_TRUE(manager.rememberWifi("atelier", ""));
    TEST_ASSERT_TRUE(manager.setAdminPassword("interface-42"));
    TEST_ASSERT_TRUE(manager.saveConfig());
    TEST_ASSERT_TRUE(manager.saveSecrets());
    TEST_ASSERT_TRUE(manager.forgetWifi(0));
    TEST_ASSERT_EQUAL_UINT8(1, manager.wifiNetworkCount());
    TEST_ASSERT_EQUAL_STRING("atelier", manager.config().wifi[0].ssid);
    TEST_ASSERT_EQUAL_STRING("", manager.secrets().wifiPasswords[0]);

    MemoryConfigStore other;
    ConfigurationManager loaded(other);
    ByteBlob configBlob;
    ByteBlob secretBlob;
    TEST_ASSERT_TRUE(store.readConfig(configBlob));
    TEST_ASSERT_TRUE(store.readSecrets(secretBlob));
    TEST_ASSERT_TRUE(other.writeConfig(configBlob));
    TEST_ASSERT_TRUE(other.writeSecrets(secretBlob));
    TEST_ASSERT_EQUAL(ConfigLoadStatus::Loaded, loaded.load());
    TEST_ASSERT_EQUAL_STRING("interface-42", loaded.secrets().adminPassword);
    ByteBlob exported;
    TEST_ASSERT_EQUAL(ConfigError::Ok, loaded.exportConfig(exported));
    TEST_ASSERT_FALSE(containsText(exported, "interface-42"));
    TEST_ASSERT_FALSE(containsText(exported, "mot-de-passe"));

    constexpr size_t kLegacy = 4u * 65u + 65u + 512u;
    uint8_t payload[kLegacy] = {};
    std::memcpy(payload, "ancien-secret", 13);
    ByteBlob legacy;
    putU32(legacy.data, 0x44425343u);
    putU16(legacy.data + 4, 1);
    putU16(legacy.data + 6, 16);
    putU32(legacy.data + 8, static_cast<uint32_t>(kLegacy));
    putU32(legacy.data + 12, crc32(payload, kLegacy));
    std::memcpy(legacy.data + 16, payload, kLegacy);
    legacy.size = 16 + kLegacy;
    Secrets decoded;
    TEST_ASSERT_EQUAL(ConfigError::Ok, decodeSecrets(legacy, decoded));
    TEST_ASSERT_EQUAL_STRING("ancien-secret", decoded.wifiPasswords[0]);
    TEST_ASSERT_EQUAL_STRING("", decoded.adminPassword);

    constexpr size_t kWithKey = kLegacy + 25u + 40u;
    uint8_t retired[kWithKey] = {};
    std::memcpy(retired + kLegacy, "secret-admin", 12);
    std::memcpy(retired + kLegacy + 25u, "SHOULDNOTKEEP000000", 18);
    ByteBlob schema3;
    putU32(schema3.data, 0x44425343u);
    putU16(schema3.data + 4, 3);
    putU16(schema3.data + 6, 16);
    putU32(schema3.data + 8, static_cast<uint32_t>(kWithKey));
    putU32(schema3.data + 12, crc32(retired, kWithKey));
    std::memcpy(schema3.data + 16, retired, kWithKey);
    schema3.size = 16 + kWithKey;
    Secrets ignored;
    TEST_ASSERT_EQUAL(ConfigError::Ok, decodeSecrets(schema3, ignored));
    TEST_ASSERT_EQUAL_STRING("secret-admin", ignored.adminPassword);
    ByteBlob rewritten;
    TEST_ASSERT_EQUAL(ConfigError::Ok, encodeSecrets(ignored, rewritten));
    TEST_ASSERT_FALSE(containsText(rewritten, "SHOULDNOTKEEP000000"));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_sha1_and_websocket_accept);
    RUN_TEST(test_admin_password_and_throttle);
    RUN_TEST(test_routes_and_http_parser);
    RUN_TEST(test_dance_and_joint_patches);
    RUN_TEST(test_wifi_secrets_roundtrip_and_legacy_blob);
    return UNITY_END();
}
