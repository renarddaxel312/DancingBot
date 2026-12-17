#include "config/configuration.hpp"

#include "motion/joint_math.hpp"
#include "net/portal.hpp"

#include <cmath>
#include <cstring>

namespace dancing {
namespace {

constexpr uint32_t kMagic = 0x44424F54u;  // 'DBOT'
constexpr uint16_t kHeaderBytes = 16;

void copyString(char* dst, size_t capacity, const char* src) {
    if (capacity == 0) {
        return;
    }
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    std::strncpy(dst, src, capacity - 1);
    dst[capacity - 1] = '\0';
}

bool fitsString(const char* src, size_t capacity) {
    if (src == nullptr) {
        return false;
    }
    return std::strlen(src) < capacity;
}

class ByteWriter {
public:
    ByteWriter(uint8_t* data, size_t capacity) : data_(data), capacity_(capacity) {}

    bool u8(uint8_t value) { return write(&value, 1); }

    bool u16(uint16_t value) {
        uint8_t bytes[2] = {
            static_cast<uint8_t>(value & 0xFFu),
            static_cast<uint8_t>((value >> 8) & 0xFFu),
        };
        return write(bytes, 2);
    }

    bool u32(uint32_t value) {
        uint8_t bytes[4] = {
            static_cast<uint8_t>(value & 0xFFu),
            static_cast<uint8_t>((value >> 8) & 0xFFu),
            static_cast<uint8_t>((value >> 16) & 0xFFu),
            static_cast<uint8_t>((value >> 24) & 0xFFu),
        };
        return write(bytes, 4);
    }

    bool f32(float value) {
        uint32_t raw = 0;
        static_assert(sizeof(float) == 4, "float 32 bits attendu");
        std::memcpy(&raw, &value, sizeof(raw));
        return u32(raw);
    }

    bool boolean(bool value) { return u8(value ? 1u : 0u); }

    bool chars(const char* src, size_t fixed) {
        if (!ok_ || src == nullptr || fixed == 0 || std::strlen(src) >= fixed ||
            size_ + fixed > capacity_) {
            ok_ = false;
            return false;
        }
        std::memset(data_ + size_, 0, fixed);
        std::memcpy(data_ + size_, src, std::strlen(src));
        size_ += fixed;
        return true;
    }

    size_t size() const { return size_; }
    bool ok() const { return ok_; }

private:
    bool write(const uint8_t* bytes, size_t length) {
        if (!ok_ || size_ + length > capacity_) {
            ok_ = false;
            return false;
        }
        std::memcpy(data_ + size_, bytes, length);
        size_ += length;
        return true;
    }

    uint8_t* data_;
    size_t capacity_;
    size_t size_ = 0;
    bool ok_ = true;
};

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool u8(uint8_t& value) {
        if (offset_ + 1 > size_) {
            return false;
        }
        value = data_[offset_++];
        return true;
    }

    bool u16(uint16_t& value) {
        uint8_t bytes[2];
        if (!raw(bytes, 2)) {
            return false;
        }
        value = static_cast<uint16_t>(bytes[0] | (static_cast<uint16_t>(bytes[1]) << 8));
        return true;
    }

    bool u32(uint32_t& value) {
        uint8_t bytes[4];
        if (!raw(bytes, 4)) {
            return false;
        }
        value = static_cast<uint32_t>(bytes[0]) |
                (static_cast<uint32_t>(bytes[1]) << 8) |
                (static_cast<uint32_t>(bytes[2]) << 16) |
                (static_cast<uint32_t>(bytes[3]) << 24);
        return true;
    }

    bool f32(float& value) {
        uint32_t rawBits = 0;
        if (!u32(rawBits)) {
            return false;
        }
        std::memcpy(&value, &rawBits, sizeof(value));
        return true;
    }

    bool boolean(bool& value) {
        uint8_t rawValue = 0;
        if (!u8(rawValue) || rawValue > 1u) {
            return false;
        }
        value = rawValue == 1u;
        return true;
    }

    bool chars(char* dst, size_t fixed) {
        if (offset_ + fixed > size_) {
            return false;
        }
        std::memcpy(dst, data_ + offset_, fixed);
        offset_ += fixed;
        dst[fixed - 1] = '\0';
        return std::strlen(dst) < fixed;
    }

    bool exhausted() const { return offset_ == size_; }

private:
    bool raw(uint8_t* dst, size_t length) {
        if (offset_ + length > size_) {
            return false;
        }
        std::memcpy(dst, data_ + offset_, length);
        offset_ += length;
        return true;
    }

    const uint8_t* data_;
    size_t size_;
    size_t offset_ = 0;
};

bool writeJoint(ByteWriter& w, const JointConfig& joint) {
    return w.u8(joint.channel) && w.f32(joint.virtualNeutral) && w.f32(joint.physicalNeutral) &&
           w.f32(joint.minAngle) && w.f32(joint.maxAngle) && w.u16(joint.minPulseUs) &&
           w.u16(joint.maxPulseUs) && w.u16(joint.neutralPulseUs) && w.f32(joint.maxVelocity) &&
           w.f32(joint.maxAcceleration) && w.f32(joint.gearRatio) && w.boolean(joint.inverted) &&
           w.boolean(joint.calibrated) && w.boolean(joint.enabled);
}

bool readJoint(ByteReader& r, JointConfig& joint) {
    return r.u8(joint.channel) && r.f32(joint.virtualNeutral) && r.f32(joint.physicalNeutral) &&
           r.f32(joint.minAngle) && r.f32(joint.maxAngle) && r.u16(joint.minPulseUs) &&
           r.u16(joint.maxPulseUs) && r.u16(joint.neutralPulseUs) && r.f32(joint.maxVelocity) &&
           r.f32(joint.maxAcceleration) && r.f32(joint.gearRatio) && r.boolean(joint.inverted) &&
           r.boolean(joint.calibrated) && r.boolean(joint.enabled);
}

bool writePayload(ByteWriter& w, const AppConfig& config) {
    if (!w.u8(config.workspaceValidated ? 1u : 0u) || !w.chars(config.user.hostname, kHostnameCapacity) ||
        !w.u8(config.user.logLevel) || !w.boolean(config.user.mdnsEnabled) ||
        !w.u8(static_cast<uint8_t>(config.user.faceMode))) {
        return false;
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!writeJoint(w, config.joints[i])) {
            return false;
        }
    }
    const GpioConfig& gpio = config.gpio;
    if (!w.u8(static_cast<uint8_t>(gpio.i2cSda)) || !w.u8(static_cast<uint8_t>(gpio.i2cScl)) ||
        !w.u8(static_cast<uint8_t>(gpio.pcaOe)) || !w.u8(static_cast<uint8_t>(gpio.ledData)) ||
        !w.u8(static_cast<uint8_t>(gpio.i2sBclk)) || !w.u8(static_cast<uint8_t>(gpio.i2sWs)) ||
        !w.u8(static_cast<uint8_t>(gpio.i2sDin)) || !w.u8(gpio.pcaAddress) || !w.u16(gpio.pcaPwmHz)) {
        return false;
    }
    const MatrixConfig& matrix = config.matrix;
    if (!w.u8(matrix.width) || !w.u8(matrix.height) || !w.boolean(matrix.serpentine) ||
        !w.u16(matrix.rotation) || !w.boolean(matrix.flipHorizontal) ||
        !w.boolean(matrix.flipVertical) || !w.u8(matrix.maxBrightnessPercent)) {
        return false;
    }
    const AudioConfig& audio = config.audio;
    if (!w.u32(audio.sampleRateHz) || !w.u16(audio.fftSize) || !w.f32(audio.fallbackBpm) ||
        !w.u32(audio.playbackStaleMs) || !w.u32(audio.spotifyPollMs) || !w.f32(audio.noiseGate)) {
        return false;
    }
    const DanceConfig& dance = config.dance;
    if (!w.f32(dance.manualBpm) || !w.f32(dance.manualEnergy) || !w.f32(dance.phaseOffset) ||
        !w.f32(dance.wristRollAmplitude) || !w.u8(static_cast<uint8_t>(dance.style)) ||
        !w.u8(static_cast<uint8_t>(dance.mode)) || !w.boolean(dance.spotifyAuto) ||
        !w.u8(config.wifiCount)) {
        return false;
    }
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        if (!w.chars(config.wifi[i].ssid, kSsidCapacity)) {
            return false;
        }
    }
    if (!w.u8(config.rest.defined ? 1u : 0u)) {
        return false;
    }
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!w.f32(config.rest.joint[i])) {
            return false;
        }
    }
    if (!w.u16(static_cast<uint16_t>(config.dance.beatOffsetMs))) {
        return false;
    }
    const AudioReactiveConfig& reactive = config.reactive;
    if (!w.boolean(reactive.motionEnabled) || !w.boolean(reactive.ledEnabled) || !w.u16(reactive.port) ||
        !w.u16(reactive.staleMs) || !w.u16(reactive.fadeOutMs) || !w.u16(reactive.fadeInMs) ||
        !w.u16(static_cast<uint16_t>(reactive.latencyMs)) ||
        !w.u16(static_cast<uint16_t>(reactive.wristLatencyMs)) ||
        !w.u16(static_cast<uint16_t>(reactive.panelLatencyMs)) || !w.f32(reactive.minConfidence) ||
        !w.f32(reactive.maxAlpha)) {
        return false;
    }
    return w.ok();
}

bool readPayload(ByteReader& r, AppConfig& config) {
    uint8_t workspace = 0;
    uint8_t face = 0;
    if (!r.u8(workspace) || workspace > 1u || !r.chars(config.user.hostname, kHostnameCapacity) ||
        !r.u8(config.user.logLevel) || !r.boolean(config.user.mdnsEnabled) || !r.u8(face)) {
        return false;
    }
    config.workspaceValidated = workspace == 1u;
    config.user.faceMode = static_cast<FaceMode>(face);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!readJoint(r, config.joints[i])) {
            return false;
        }
    }
    uint8_t sda = 0, scl = 0, oe = 0, led = 0, bclk = 0, ws = 0, din = 0;
    if (!r.u8(sda) || !r.u8(scl) || !r.u8(oe) || !r.u8(led) || !r.u8(bclk) || !r.u8(ws) ||
        !r.u8(din) || !r.u8(config.gpio.pcaAddress) || !r.u16(config.gpio.pcaPwmHz)) {
        return false;
    }
    config.gpio.i2cSda = static_cast<int8_t>(sda);
    config.gpio.i2cScl = static_cast<int8_t>(scl);
    config.gpio.pcaOe = static_cast<int8_t>(oe);
    config.gpio.ledData = static_cast<int8_t>(led);
    config.gpio.i2sBclk = static_cast<int8_t>(bclk);
    config.gpio.i2sWs = static_cast<int8_t>(ws);
    config.gpio.i2sDin = static_cast<int8_t>(din);
    if (!r.u8(config.matrix.width) || !r.u8(config.matrix.height) ||
        !r.boolean(config.matrix.serpentine) || !r.u16(config.matrix.rotation) ||
        !r.boolean(config.matrix.flipHorizontal) || !r.boolean(config.matrix.flipVertical) ||
        !r.u8(config.matrix.maxBrightnessPercent)) {
        return false;
    }
    if (!r.u32(config.audio.sampleRateHz) || !r.u16(config.audio.fftSize) ||
        !r.f32(config.audio.fallbackBpm) || !r.u32(config.audio.playbackStaleMs) ||
        !r.u32(config.audio.spotifyPollMs) || !r.f32(config.audio.noiseGate)) {
        return false;
    }
    uint8_t style = 0;
    uint8_t mode = 0;
    if (!r.f32(config.dance.manualBpm) || !r.f32(config.dance.manualEnergy) ||
        !r.f32(config.dance.phaseOffset) || !r.f32(config.dance.wristRollAmplitude) ||
        !r.u8(style) || !r.u8(mode) || !r.boolean(config.dance.spotifyAuto) ||
        !r.u8(config.wifiCount)) {
        return false;
    }
    config.dance.style = static_cast<DanceStyle>(style);
    config.dance.mode = static_cast<DanceMode>(mode);
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        if (!r.chars(config.wifi[i].ssid, kSsidCapacity)) {
            return false;
        }
    }
    // Les sauvegardes d'avant la position de repos s'arrêtent ici.
    if (r.exhausted()) {
        config.rest.defined = false;
        config.dance.beatOffsetMs = 0;
        config.reactive = AudioReactiveConfig{};
        return true;
    }
    uint8_t defined = 0;
    if (!r.u8(defined) || defined > 1u) {
        return false;
    }
    config.rest.defined = defined == 1u;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!r.f32(config.rest.joint[i])) {
            return false;
        }
    }
    if (r.exhausted()) {
        config.dance.beatOffsetMs = 0;
        config.reactive = AudioReactiveConfig{};
        return true;
    }
    uint16_t offset = 0;
    if (!r.u16(offset)) {
        return false;
    }
    config.dance.beatOffsetMs = static_cast<int16_t>(offset);
    if (r.exhausted()) {
        config.reactive = AudioReactiveConfig{};
        return true;
    }
    AudioReactiveConfig reactive;
    uint16_t latency = 0;
    uint16_t wrist = 0;
    uint16_t panel = 0;
    if (!r.boolean(reactive.motionEnabled) || !r.boolean(reactive.ledEnabled) || !r.u16(reactive.port) ||
        !r.u16(reactive.staleMs) || !r.u16(reactive.fadeOutMs) || !r.u16(reactive.fadeInMs) ||
        !r.u16(latency) || !r.u16(wrist) || !r.u16(panel) || !r.f32(reactive.minConfidence) ||
        !r.f32(reactive.maxAlpha)) {
        return false;
    }
    reactive.latencyMs = static_cast<int16_t>(latency);
    reactive.wristLatencyMs = static_cast<int16_t>(wrist);
    reactive.panelLatencyMs = static_cast<int16_t>(panel);
    config.reactive = reactive;
    return r.exhausted();
}

bool finite(float value) {
    return std::isfinite(value);
}

bool angleSpan(float minAngle, float maxAngle, float neutral) {
    if (!finite(minAngle) || !finite(maxAngle) || !finite(neutral)) {
        return false;
    }
    if (!(minAngle < maxAngle) || minAngle < -6.3f || maxAngle > 6.3f) {
        return false;
    }
    return neutral >= minAngle && neutral <= maxAngle;
}

bool listed(int8_t pin, const int8_t* items, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        if (items[i] == pin) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool gpioAcceptable(int8_t pin, bool optional, bool classicEsp32) {
    if (pin == -1) {
        return optional;
    }
    if (classicEsp32) {
        // Sorties utilisables sur un ESP32-WROOM. Hors de cette liste :
        // flash (6-11), strapping, UART0, et entrées seules 34-39.
        static const int8_t kAllowed[] = {4,  5,  13, 14, 15, 16, 17, 18, 19, 21,
                                          22, 23, 25, 26, 27, 32, 33};
        return listed(pin, kAllowed, sizeof(kAllowed) / sizeof(kAllowed[0]));
    }
    if (pin < 0 || pin > 48) {
        return false;
    }
    // Broches absentes sur l'ESP32-S3, ou de boot (strapping).
    switch (pin) {
        case 0:
        case 3:
        case 22:
        case 23:
        case 24:
        case 25:
        case 45:
        case 46:
            return false;
        default:
            return true;
    }
}

namespace {

bool pinAllowed(int8_t pin, bool optional) {
#if defined(DANCING_ROBOT_BOARD_ESP32)
    return gpioAcceptable(pin, optional, true);
#else
    return gpioAcceptable(pin, optional, false);
#endif
}

bool samePin(int8_t a, int8_t b) {
    return a >= 0 && a == b;
}

JointConfig makeJoint(uint8_t channel, float minAngle, float maxAngle, float maxVelocity,
                      float maxAcceleration) {
    JointConfig joint;
    joint.channel = channel;
    joint.virtualNeutral = 0.0f;
    joint.physicalNeutral = kArmOriginRad;
    joint.minAngle = minAngle;
    joint.maxAngle = maxAngle;
    // Fenêtre d'impulsion intérieure, volontairement pas 500–2500 µs.
    // Ces valeurs ne sont pas une calibration.
    joint.minPulseUs = 1100;
    joint.maxPulseUs = 1900;
    joint.neutralPulseUs = 1500;
    joint.maxVelocity = maxVelocity;
    joint.maxAcceleration = maxAcceleration;
    joint.gearRatio = 1.0f;
    joint.inverted = false;
    joint.calibrated = false;
    joint.enabled = false;
    return joint;
}

}  // namespace

uint32_t crc32(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

ConfigError encodeConfig(const AppConfig& config, ByteBlob& out) {
    if (config.schemaVersion != kConfigSchemaVersion) {
        return ConfigError::Schema;
    }
    const ConfigError valid = validateConfig(config);
    if (valid != ConfigError::Ok) {
        return valid;
    }

    uint8_t payload[ByteBlob::kCapacity];
    ByteWriter writer(payload, sizeof(payload));
    if (!writePayload(writer, config)) {
        return ConfigError::Truncated;
    }

    const uint32_t payloadCrc = crc32(payload, writer.size());
    ByteWriter header(out.data, ByteBlob::kCapacity);
    if (!header.u32(kMagic) || !header.u16(config.schemaVersion) || !header.u16(kHeaderBytes) ||
        !header.u32(static_cast<uint32_t>(writer.size())) || !header.u32(payloadCrc)) {
        return ConfigError::Truncated;
    }
    if (header.size() + writer.size() > ByteBlob::kCapacity) {
        return ConfigError::Truncated;
    }
    std::memcpy(out.data + header.size(), payload, writer.size());
    out.size = header.size() + writer.size();
    return ConfigError::Ok;
}

ConfigError decodeConfig(const ByteBlob& in, AppConfig& out) {
    if (in.size < kHeaderBytes) {
        return ConfigError::Truncated;
    }
    ByteReader header(in.data, kHeaderBytes);
    uint32_t magic = 0;
    uint16_t schema = 0;
    uint16_t headerBytes = 0;
    uint32_t payloadBytes = 0;
    uint32_t expectedCrc = 0;
    if (!header.u32(magic) || !header.u16(schema) || !header.u16(headerBytes) ||
        !header.u32(payloadBytes) || !header.u32(expectedCrc)) {
        return ConfigError::Truncated;
    }
    if (magic != kMagic) {
        return ConfigError::Magic;
    }
    if (schema > kConfigSchemaVersion) {
        return ConfigError::Schema;
    }
    if (schema != kConfigSchemaVersion || headerBytes != kHeaderBytes) {
        return ConfigError::Schema;
    }
    if (kHeaderBytes + payloadBytes != in.size || payloadBytes > ByteBlob::kCapacity) {
        return ConfigError::Truncated;
    }
    const uint8_t* payload = in.data + kHeaderBytes;
    if (crc32(payload, payloadBytes) != expectedCrc) {
        return ConfigError::Crc;
    }
    AppConfig decoded = ConfigurationManager::makeDefaults();
    ByteReader reader(payload, payloadBytes);
    if (!readPayload(reader, decoded)) {
        return ConfigError::Truncated;
    }
    decoded.schemaVersion = schema;
    out = decoded;
    return ConfigError::Ok;
}

namespace {

constexpr uint32_t kSecretMagic = 0x44425343u;  // 'DBSC'

}  // namespace

ConfigError encodeSecrets(const Secrets& secrets, ByteBlob& out) {
    uint8_t payload[ByteBlob::kCapacity];
    ByteWriter writer(payload, sizeof(payload));
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        if (!writer.chars(secrets.wifiPasswords[i], kWifiPasswordCapacity)) {
            return ConfigError::String;
        }
    }
    if (!writer.chars(secrets.spotifyClientId, kClientIdCapacity) ||
        !writer.chars(secrets.spotifyRefreshToken, kRefreshTokenCapacity) ||
        !writer.chars(secrets.adminPassword, kAdminPasswordCapacity) || !writer.ok()) {
        return ConfigError::String;
    }

    ByteWriter header(out.data, ByteBlob::kCapacity);
    if (!header.u32(kSecretMagic) || !header.u16(kSecretsSchemaVersion) || !header.u16(16) ||
        !header.u32(static_cast<uint32_t>(writer.size())) ||
        !header.u32(crc32(payload, writer.size()))) {
        return ConfigError::Truncated;
    }
    if (header.size() + writer.size() > ByteBlob::kCapacity) {
        return ConfigError::Truncated;
    }
    std::memcpy(out.data + header.size(), payload, writer.size());
    out.size = header.size() + writer.size();
    return ConfigError::Ok;
}

ConfigError decodeSecrets(const ByteBlob& in, Secrets& out) {
    out = ConfigurationManager::makeEmptySecrets();
    if (in.size < 16) {
        return ConfigError::Truncated;
    }
    ByteReader header(in.data, 16);
    uint32_t magic = 0;
    uint16_t schema = 0;
    uint16_t headerBytes = 0;
    uint32_t payloadBytes = 0;
    uint32_t expectedCrc = 0;
    if (!header.u32(magic) || !header.u16(schema) || !header.u16(headerBytes) ||
        !header.u32(payloadBytes) || !header.u32(expectedCrc)) {
        return ConfigError::Truncated;
    }
    if (magic != kSecretMagic) {
        return ConfigError::Magic;
    }
    if ((schema != 1 && schema != 2 && schema != 3) || headerBytes != 16) {
        return ConfigError::Schema;
    }
    if (16u + payloadBytes != in.size) {
        return ConfigError::Truncated;
    }
    const uint8_t* payload = in.data + 16;
    if (crc32(payload, payloadBytes) != expectedCrc) {
        return ConfigError::Crc;
    }
    ByteReader reader(payload, payloadBytes);
    Secrets decoded = ConfigurationManager::makeEmptySecrets();
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        if (!reader.chars(decoded.wifiPasswords[i], kWifiPasswordCapacity)) {
            return ConfigError::Truncated;
        }
    }
    if (!reader.chars(decoded.spotifyClientId, kClientIdCapacity) ||
        !reader.chars(decoded.spotifyRefreshToken, kRefreshTokenCapacity)) {
        return ConfigError::Truncated;
    }
    if (schema >= 2) {
        if (!reader.chars(decoded.adminPassword, kAdminPasswordCapacity)) {
            return ConfigError::Truncated;
        }
    }
    if (schema >= 3) {
        char discarded[40];
        if (!reader.chars(discarded, sizeof(discarded))) {
            return ConfigError::Truncated;
        }
    }
    if (!reader.exhausted()) {
        return ConfigError::Truncated;
    }
    out = decoded;
    return ConfigError::Ok;
}

ConfigError validateConfig(const AppConfig& config) {
    if (config.schemaVersion != kConfigSchemaVersion) {
        return ConfigError::Schema;
    }
    if (config.user.hostname[0] == '\0' || std::strlen(config.user.hostname) >= kHostnameCapacity) {
        return ConfigError::String;
    }
    if (config.user.logLevel > 3) {
        return ConfigError::Range;
    }
    if (static_cast<uint8_t>(config.user.faceMode) > static_cast<uint8_t>(FaceMode::Off)) {
        return ConfigError::Range;
    }

    for (uint8_t i = 0; i < kJointCount; ++i) {
        const JointConfig& joint = config.joints[i];
        if (joint.channel > 15) {
            return ConfigError::Joint;
        }
        for (uint8_t other = 0; other < i; ++other) {
            if (config.joints[other].channel == joint.channel) {
                return ConfigError::Joint;
            }
        }
        if (!angleSpan(joint.minAngle, joint.maxAngle, joint.virtualNeutral)) {
            return ConfigError::Joint;
        }
        // L'origine servo est un angle de servo, pas un angle virtuel.
        // 0° et 180° ne sont pas des origines acceptées.
        if (!finite(joint.physicalNeutral) || joint.physicalNeutral <= 0.15f ||
            joint.physicalNeutral >= 3.0f) {
            return ConfigError::Joint;
        }
        if (joint.minPulseUs < 400 || joint.maxPulseUs > 2800 ||
            !(joint.minPulseUs < joint.neutralPulseUs && joint.neutralPulseUs < joint.maxPulseUs) ||
            (joint.maxPulseUs - joint.minPulseUs) < 100) {
            return ConfigError::Pulse;
        }
        if (!finite(joint.maxVelocity) || !finite(joint.maxAcceleration) || !finite(joint.gearRatio) ||
            !(joint.maxVelocity > 0.0f && joint.maxVelocity < 20.0f) ||
            !(joint.maxAcceleration > 0.0f && joint.maxAcceleration < 200.0f) ||
            !(joint.gearRatio > 0.0f && joint.gearRatio <= 4.0f)) {
            return ConfigError::Joint;
        }
    }

    const int8_t pins[] = {
        config.gpio.i2cSda, config.gpio.i2cScl, config.gpio.pcaOe,   config.gpio.ledData,
        config.gpio.i2sBclk, config.gpio.i2sWs, config.gpio.i2sDin,
    };
    const bool optional[] = {false, false, true, false, false, false, false};
    constexpr size_t kPinCount = sizeof(pins) / sizeof(pins[0]);
    for (size_t i = 0; i < kPinCount; ++i) {
        if (!pinAllowed(pins[i], optional[i])) {
            return ConfigError::Gpio;
        }
        for (size_t j = i + 1; j < kPinCount; ++j) {
            if (samePin(pins[i], pins[j])) {
                return ConfigError::Gpio;
            }
        }
    }
    if (config.gpio.pcaAddress < 0x40 || config.gpio.pcaAddress > 0x7F || config.gpio.pcaPwmHz != 50) {
        return ConfigError::Gpio;
    }

    const uint16_t pixels = static_cast<uint16_t>(config.matrix.width) * config.matrix.height;
    if (config.matrix.width == 0 || config.matrix.height == 0 || pixels > 256 ||
        (config.matrix.rotation != 0 && config.matrix.rotation != 90 && config.matrix.rotation != 180 &&
         config.matrix.rotation != 270) ||
        config.matrix.maxBrightnessPercent < 1 || config.matrix.maxBrightnessPercent > 100) {
        return ConfigError::Matrix;
    }

    if (config.audio.sampleRateHz != 16000 || (config.audio.fftSize != 512 && config.audio.fftSize != 1024) ||
        !finite(config.audio.fallbackBpm) || config.audio.fallbackBpm < 40.0f ||
        config.audio.fallbackBpm > 180.0f || config.audio.playbackStaleMs < 1000 ||
        config.audio.playbackStaleMs > 60000 || config.audio.spotifyPollMs > 10000 ||
        !finite(config.audio.noiseGate) ||
        config.audio.noiseGate < 0.0f || config.audio.noiseGate > 1.0f) {
        return ConfigError::Audio;
    }

    const DanceConfig& dance = config.dance;
    if (!finite(dance.manualBpm) || dance.manualBpm < 40.0f || dance.manualBpm > 180.0f ||
        !finite(dance.manualEnergy) || dance.manualEnergy < 0.0f || dance.manualEnergy > 1.0f ||
        !finite(dance.phaseOffset) || dance.phaseOffset < 0.0f || dance.phaseOffset > 6.2831855f ||
        !finite(dance.wristRollAmplitude) || dance.wristRollAmplitude < 0.0f ||
        dance.wristRollAmplitude > 1.5707964f ||
        static_cast<uint8_t>(dance.style) > static_cast<uint8_t>(DanceStyle::Wave) ||
        static_cast<uint8_t>(dance.mode) > static_cast<uint8_t>(DanceMode::Adaptive) ||
        dance.beatOffsetMs < -2000 || dance.beatOffsetMs > 2000) {
        return ConfigError::Dance;
    }

    const AudioReactiveConfig& reactive = config.reactive;
    if (reactive.port < 1024 || reactive.staleMs < 80 || reactive.staleMs > 2000 ||
        reactive.fadeOutMs < 40 || reactive.fadeOutMs > 800 || reactive.fadeInMs < 40 ||
        reactive.fadeInMs > 2000 || reactive.latencyMs < -500 || reactive.latencyMs > 500 ||
        reactive.wristLatencyMs < -200 || reactive.wristLatencyMs > 200 ||
        reactive.panelLatencyMs < -200 || reactive.panelLatencyMs > 200 ||
        !finite(reactive.minConfidence) || reactive.minConfidence < 0.0f || reactive.minConfidence > 1.0f ||
        !finite(reactive.maxAlpha) || reactive.maxAlpha < 0.0f || reactive.maxAlpha > 1.0f) {
        return ConfigError::Audio;
    }

    if (config.rest.defined) {
        for (uint8_t i = 0; i < kJointCount; ++i) {
            const float angle = config.rest.joint[i];
            const int pulse = virtualToPulseCount(config.joints[i], angle);
            // Le repos peut sortir des butées de danse. Il reste dans 400..2800 µs.
            if (!finite(angle) || pulse < 400 || pulse > 2800) {
                return ConfigError::Joint;
            }
        }
    }
    if (config.wifiCount > kMaxWifiNetworks) {
        return ConfigError::Wifi;
    }
    for (uint8_t i = 0; i < kMaxWifiNetworks; ++i) {
        const size_t length = std::strlen(config.wifi[i].ssid);
        if (i < config.wifiCount) {
            if (length == 0 || length > 32) {
                return ConfigError::Wifi;
            }
        } else if (length != 0) {
            return ConfigError::Wifi;
        }
    }
    return ConfigError::Ok;
}

AppConfig ConfigurationManager::makeDefaults() {
    AppConfig config;
    config.schemaVersion = kConfigSchemaVersion;
    config.workspaceValidated = false;
    copyString(config.user.hostname, kHostnameCapacity, "dancingrobot");
    config.user.logLevel = 2;
    config.user.mdnsEnabled = true;
    config.user.faceMode = FaceMode::Face;

    // Limites logicielles initiales, plus étroites que la course théorique
    // des servos. J5 reste sous ±90° pour ménager le câble de la matrice.
    // Vitesses : plafonds logiciels, pas des vitesses à vide des datasheets.
    config.joints[0] = makeJoint(0, -1.20f, 1.20f, 1.5f, 4.0f);
    config.joints[1] = makeJoint(1, -0.60f, 0.90f, 1.2f, 3.0f);
    // Le coude inclut 0 : le bras tendu doit rester dans la fenêtre virtuelle.
    config.joints[2] = makeJoint(2, -kElbowBackRad, 2.00f, 1.2f, 3.0f);
    applyElbowServoRange(config.joints[2]);
    config.joints[3] = makeJoint(3, -1.20f, 0.40f, 2.0f, 4.0f);
    applyWristServoRange(config.joints[3]);
    config.joints[4] = makeJoint(4, -1.00f, 1.00f, 2.0f, 4.0f);

    config.gpio = GpioConfig{};
    config.matrix = MatrixConfig{};
    config.audio = AudioConfig{};
    config.dance = DanceConfig{};
    config.wifiCount = 0;
    return config;
}

Secrets ConfigurationManager::makeEmptySecrets() {
    return Secrets{};
}

ConfigurationManager::ConfigurationManager(ConfigStore& store) : store_(store) {
    config_ = makeDefaults();
    secrets_ = makeEmptySecrets();
}

ConfigLoadStatus ConfigurationManager::load() {
    config_ = makeDefaults();
    secrets_ = makeEmptySecrets();

    ByteBlob blob;
    if (!store_.readConfig(blob) || blob.size == 0) {
        return ConfigLoadStatus::MissingDefaults;
    }

    AppConfig parsed;
    const ConfigError decoded = decodeConfig(blob, parsed);
    if (decoded == ConfigError::Schema) {
        return ConfigLoadStatus::NewerSchema;
    }
    if (decoded != ConfigError::Ok || validateConfig(parsed) != ConfigError::Ok) {
        return ConfigLoadStatus::InvalidReplaced;
    }
    config_ = parsed;
    // 0 laisse le Wi-Fi occupé en permanence et la page ne répond plus.
    // 2000 est l'ancien défaut, trop lent pour la pause.
    if (config_.audio.spotifyPollMs == 0 || config_.audio.spotifyPollMs == 2000) {
        config_.audio.spotifyPollMs = 400;
    }
    // Le coude : bras tendu à 20° = 722 µs, pas au centre 1500 µs.
    // Une configuration déjà sauvée gardait cette impulsion de 90°.
    applyElbowServoRange(config_.joints[kElbowJoint]);
    // Le poignet est un MG996 : la butée basse est 500 µs, pas 1100.
    // L'impulsion de repos déjà enregistrée reste la même après le changement d'échelle.
    {
        const bool keepRest = config_.rest.defined;
        const uint16_t restPulse =
            keepRest ? virtualToPulseUsWide(config_.joints[kWristJoint], config_.rest.joint[kWristJoint])
                     : 0;
        applyWristServoRange(config_.joints[kWristJoint]);
        if (keepRest) {
            config_.rest.joint[kWristJoint] = pulseUsToVirtual(config_.joints[kWristJoint], restPulse);
        }
    }
#if defined(DANCING_ROBOT_BOARD_ESP32)
    // Le GPIO 4 était le défaut logiciel, pas le câble de cette carte.
    // Une configuration déjà sauvée le conserve : on le ramène au GPIO 17.
    if (config_.gpio.ledData == 4) {
        config_.gpio.ledData = 17;
    }
#endif

    ByteBlob secretBlob;
    if (!store_.readSecrets(secretBlob) || secretBlob.size == 0) {
        return ConfigLoadStatus::Loaded;
    }
    Secrets parsedSecrets;
    if (decodeSecrets(secretBlob, parsedSecrets) != ConfigError::Ok) {
        secrets_ = makeEmptySecrets();
        return ConfigLoadStatus::SecretsIgnored;
    }
    secrets_ = parsedSecrets;
    return ConfigLoadStatus::Loaded;
}

bool ConfigurationManager::saveConfig() {
    ByteBlob blob;
    if (encodeConfig(config_, blob) != ConfigError::Ok) {
        return false;
    }
    return store_.writeConfig(blob);
}

bool ConfigurationManager::saveSecrets() {
    ByteBlob blob;
    if (encodeSecrets(secrets_, blob) != ConfigError::Ok) {
        return false;
    }
    return store_.writeSecrets(blob);
}

bool ConfigurationManager::writeConfigBlob(const ByteBlob& blob) {
    return store_.writeConfig(blob);
}

bool ConfigurationManager::writeSecretsBlob(const ByteBlob& blob) {
    return store_.writeSecrets(blob);
}

bool ConfigurationManager::hasRefreshToken() const {
    return secrets_.spotifyRefreshToken[0] != '\0';
}

bool ConfigurationManager::allJointsCalibrated() const {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!config_.joints[i].calibrated) {
            return false;
        }
    }
    return true;
}

bool ConfigurationManager::setWifiNetwork(uint8_t index, const char* ssid, const char* password) {
    if (index >= kMaxWifiNetworks || !fitsString(ssid, kSsidCapacity) || ssid[0] == '\0' ||
        !fitsString(password, kWifiPasswordCapacity)) {
        return false;
    }
    copyString(config_.wifi[index].ssid, kSsidCapacity, ssid);
    copyString(secrets_.wifiPasswords[index], kWifiPasswordCapacity, password);
    if (config_.wifiCount < index + 1) {
        config_.wifiCount = static_cast<uint8_t>(index + 1);
    }
    return true;
}

bool ConfigurationManager::rememberWifi(const char* ssid, const char* password) {
    if (!ssidAcceptable(ssid) || !wifiPasswordAcceptable(password)) {
        return false;
    }
    for (uint8_t i = 0; i < config_.wifiCount; ++i) {
        if (std::strcmp(config_.wifi[i].ssid, ssid) == 0) {
            copyString(secrets_.wifiPasswords[i], kWifiPasswordCapacity, password);
            return true;
        }
    }
    if (config_.wifiCount >= kMaxWifiNetworks) {
        return false;
    }
    return setWifiNetwork(config_.wifiCount, ssid, password);
}

bool ConfigurationManager::forgetWifi(uint8_t index) {
    if (index >= config_.wifiCount) {
        return false;
    }
    for (uint8_t i = index; i + 1 < config_.wifiCount; ++i) {
        copyString(config_.wifi[i].ssid, kSsidCapacity, config_.wifi[i + 1].ssid);
        copyString(secrets_.wifiPasswords[i], kWifiPasswordCapacity, secrets_.wifiPasswords[i + 1]);
    }
    const uint8_t last = static_cast<uint8_t>(config_.wifiCount - 1);
    config_.wifi[last].ssid[0] = '\0';
    secrets_.wifiPasswords[last][0] = '\0';
    config_.wifiCount = last;
    return true;
}

bool ConfigurationManager::setAdminPassword(const char* password) {
    if (!adminPasswordAcceptable(password)) {
        return false;
    }
    copyString(secrets_.adminPassword, kAdminPasswordCapacity, password);
    return true;
}

bool ConfigurationManager::setSpotifyClientId(const char* clientId) {
    if (!fitsString(clientId, kClientIdCapacity)) {
        return false;
    }
    copyString(secrets_.spotifyClientId, kClientIdCapacity, clientId);
    return true;
}

bool ConfigurationManager::setSpotifyRefreshToken(const char* refreshToken) {
    if (!fitsString(refreshToken, kRefreshTokenCapacity)) {
        return false;
    }
    copyString(secrets_.spotifyRefreshToken, kRefreshTokenCapacity, refreshToken);
    return true;
}

void ConfigurationManager::clearSpotify() {
    secrets_.spotifyClientId[0] = '\0';
    secrets_.spotifyRefreshToken[0] = '\0';
}

ConfigError ConfigurationManager::exportConfig(ByteBlob& out) const {
    return encodeConfig(config_, out);
}

}  // namespace dancing
