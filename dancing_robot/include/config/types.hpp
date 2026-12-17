#pragma once

#include <cstddef>
#include <cstdint>

// Contrats de données partagés. Les modules matériels et réseau viendront
// dans les phases suivantes ; ces structures restent valables.

namespace dancing {

constexpr uint8_t kJointCount = 5;
constexpr uint16_t kConfigSchemaVersion = 1;

enum class JointId : uint8_t {
    BaseYaw = 0,
    Shoulder = 1,
    Elbow = 2,
    WristPitch = 3,
    WristRoll = 4,
};

enum class DanceStyle : uint8_t {
    Groove = 0,
    Robot = 1,
    Wave = 2,
};

enum class DanceMode : uint8_t {
    Reference = 0,
    Adaptive = 1,
};

enum class FaceMode : uint8_t {
    Face = 0,
    Equalizer = 1,
    Off = 2,
};

// Origine cinématique : bras complètement tendu, angle virtuel 0 sur les
// cinq axes. Ce n'est pas la pose de repos de la danse (kIdlePose).
// Sur le coude, le bras tendu est à 20° servo : il ne peut reculer que de 20°.
constexpr float kArmOriginDeg = 90.0f;
constexpr float kArmOriginRad = 1.5707963267948966f;
constexpr uint8_t kElbowJoint = 2;
constexpr uint8_t kWristJoint = 3;
constexpr float kElbowStraightRad = 0.3490658503988659f;
constexpr float kElbowBackRad = kElbowStraightRad;

// Pose virtuelle de repos issue de la simulation, en radians depuis le bras
// tendu. Elle ne part pas vers le PCA9685 avant calibration et armement.
constexpr float kIdlePose[kJointCount] = {
    0.0f,
    0.12f,
    1.05f,
    -0.45f,
    0.0f,
};

// Point de fonctionnement de référence de la simulation.
constexpr float kReferenceBpm = 124.0f;
constexpr float kReferenceEnergy = 0.65f;
constexpr float kReferencePhaseOffset = 1.5707963267948966f;  // pi/2
constexpr float kReferenceWristRollAmplitude = 1.3962634015954636f;  // 80 deg

struct JointConfig {
    uint8_t channel = 0;
    // Angle virtuel (rad) du bras tendu. 0 = origine.
    float virtualNeutral = 0.0f;
    // Angle servo (rad) du bras tendu. π/2 sur quatre axes, 20° sur le coude.
    float physicalNeutral = kArmOriginRad;
    float minAngle = 0.0f;
    float maxAngle = 0.0f;
    uint16_t minPulseUs = 1500;
    uint16_t maxPulseUs = 1500;
    uint16_t neutralPulseUs = 1500;
    float maxVelocity = 1.0f;
    float maxAcceleration = 2.0f;
    float gearRatio = 1.0f;
    bool inverted = false;
    bool calibrated = false;
    bool enabled = false;
};

struct GpioConfig {
#if defined(DANCING_ROBOT_BOARD_ESP32)
    // ESP32 classique 38 broches. 6 à 11 sont la flash. OE n'est pas relié
    // à l'ESP : il est tenu à la masse sur la carte PCA.
    int8_t i2cSda = 21;
    int8_t i2cScl = 22;
    int8_t pcaOe = -1;
    int8_t ledData = 17;
    int8_t i2sBclk = 26;
    int8_t i2sWs = 25;
    int8_t i2sDin = 33;
#else
    int8_t i2cSda = 8;
    int8_t i2cScl = 9;
    int8_t pcaOe = 10;  // -1 si la broche OE n'est pas câblée
    int8_t ledData = 4;
    int8_t i2sBclk = 5;
    int8_t i2sWs = 6;
    int8_t i2sDin = 7;
#endif
    uint8_t pcaAddress = 0x40;
    uint16_t pcaPwmHz = 50;
};

struct MatrixConfig {
    uint8_t width = 8;
    uint8_t height = 8;
    bool serpentine = true;
    uint16_t rotation = 0;  // 0, 90, 180 ou 270. 270 ne tient pas dans un uint8_t.
    bool flipHorizontal = false;
    bool flipVertical = false;
    uint8_t maxBrightnessPercent = 25;
};

struct AudioConfig {
    uint32_t sampleRateHz = 16000;
    uint16_t fftSize = 512;
    float fallbackBpm = kReferenceBpm;
    uint32_t playbackStaleMs = 8000;
    uint32_t spotifyPollMs = 400;
    float noiseGate = 0.02f;
};

struct DanceConfig {
    float manualBpm = kReferenceBpm;
    float manualEnergy = kReferenceEnergy;
    float phaseOffset = kReferencePhaseOffset;
    float wristRollAmplitude = kReferenceWristRollAmplitude;
    DanceStyle style = DanceStyle::Groove;
    DanceMode mode = DanceMode::Adaptive;
    bool spotifyAuto = true;
    // Décalage expérimental du battement estimé. Ce n'est pas une grille mesurée.
    int16_t beatOffsetMs = 0;
};

// Réglages du flux audio facultatif envoyé par un PC. Sans paquet, ils ne
// changent ni la danse ni les LED.
struct AudioReactiveConfig {
    bool motionEnabled = true;
    bool ledEnabled = true;
    uint16_t port = 4210;
    uint16_t staleMs = 300;
    uint16_t fadeOutMs = 180;
    uint16_t fadeInMs = 500;
    int16_t latencyMs = 50;
    int16_t wristLatencyMs = 0;
    int16_t panelLatencyMs = 15;
    float minConfidence = 0.40f;
    float maxAlpha = 0.80f;
};

// motion, led, port, stale, fadeOut, fadeIn, latency, wrist, panel, deux f32.
constexpr uint16_t kAudioReactiveConfigBytes = 24;

constexpr uint8_t kMaxWifiNetworks = 4;
constexpr uint8_t kSsidCapacity = 33;  // 32 caractères + NUL
constexpr uint8_t kHostnameCapacity = 32;

struct WifiNetwork {
    char ssid[kSsidCapacity] = {};
};

// Pose gardée par l'opérateur. Vide tant qu'elle n'est pas validée sur le tableau.
struct RestPose {
    bool defined = false;
    float joint[kJointCount] = {};
};

struct UserPreferences {
    char hostname[kHostnameCapacity] = "dancingrobot";
    uint8_t logLevel = 2;  // Info
    bool mdnsEnabled = true;
    FaceMode faceMode = FaceMode::Face;
};

struct AppConfig {
    uint16_t schemaVersion = kConfigSchemaVersion;
    bool workspaceValidated = false;
    UserPreferences user{};
    JointConfig joints[kJointCount]{};
    GpioConfig gpio{};
    MatrixConfig matrix{};
    AudioConfig audio{};
    DanceConfig dance{};
    AudioReactiveConfig reactive{};
    uint8_t wifiCount = 0;
    WifiNetwork wifi[kMaxWifiNetworks]{};
    RestPose rest{};
};

// Secrets hors de la configuration exportable. Pas de client secret :
// l'autorisation Spotify prévue est Authorization Code + PKCE.
constexpr uint8_t kWifiPasswordCapacity = 65;
constexpr uint8_t kClientIdCapacity = 65;
constexpr uint16_t kRefreshTokenCapacity = 512;
constexpr uint8_t kAdminPasswordCapacity = 25;
// Schéma des secrets, indépendant de la configuration exportable.
// 1 : mots de passe Wi-Fi et Spotify. 2 : mot de passe d'interface en plus.
// 1 : Wi-Fi et Spotify. 2 : mot de passe d'interface.
// 3 : ancienne clé Last.fm, lue puis ignorée.
constexpr uint16_t kSecretsSchemaVersion = 2;

struct Secrets {
    char wifiPasswords[kMaxWifiNetworks][kWifiPasswordCapacity] = {};
    char spotifyClientId[kClientIdCapacity] = {};
    char spotifyRefreshToken[kRefreshTokenCapacity] = {};
    char adminPassword[kAdminPasswordCapacity] = {};
};

enum class ConfigError : uint8_t {
    Ok = 0,
    Magic,
    Schema,
    Truncated,
    Crc,
    Range,
    Joint,
    Pulse,
    Gpio,
    Matrix,
    Audio,
    Dance,
    Wifi,
    String,
};

enum class ConfigLoadStatus : uint8_t {
    Loaded,
    MissingDefaults,
    InvalidReplaced,
    NewerSchema,
    SecretsIgnored,
};

struct ByteBlob {
    static constexpr size_t kCapacity = 1536;
    uint8_t data[kCapacity]{};
    size_t size = 0;
};

}  // namespace dancing
