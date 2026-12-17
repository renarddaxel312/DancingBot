#pragma once

#include "config/configuration.hpp"
#include "core/clock.hpp"
#include "core/logger.hpp"
#include "core/state_machine.hpp"
#include "music/profile.hpp"
#include "net/settings.hpp"
#include "spotify/player.hpp"

namespace dancing {

void hardwareStart(ConfigurationManager& config, StateMachine& state, Logger& logger, Clock& clock);
void hardwarePoll();

struct JointView {
    float commanded = 0.0f;
    float simulated = 0.0f;
    uint16_t pulseUs = 1500;
    uint16_t minPulseUs = 1500;
    uint16_t maxPulseUs = 1500;
    uint16_t neutralPulseUs = 1500;
    float maxVelocity = 0.0f;
    float maxAcceleration = 0.0f;
    bool enabled = false;
    bool calibrated = false;
    bool inverted = false;
};

struct RuntimeView {
    JointView joints[kJointCount]{};
    float bpm = 0.0f;
    float energyTarget = 0.0f;
    float energyFiltered = 0.0f;
    float phaseOffset = 0.0f;
    float wristRoll = 0.0f;
    DanceStyle style = DanceStyle::Groove;
    DanceMode mode = DanceMode::Reference;
    FaceMode face = FaceMode::Face;
    uint8_t brightness = 25;
    bool spotifyAuto = true;
    bool spotifyProvisioned = false;
    bool musicActive = false;
    bool musicTempo = false;
    float musicBpm = 0.0f;
    bool musicDanceability = false;
    float danceability = 0.0f;
    bool musicEnergy = false;
    float musicEnergyValue = 0.0f;
    bool musicValence = false;
    float valence = 0.0f;
    bool musicAcousticness = false;
    float acousticness = 0.0f;
    bool musicLoudness = false;
    float loudness = 0.0f;
    float audioAlpha = 0.0f;
    bool audioFresh = false;
    uint32_t audioAgeMs = 0;
    char musicGenre[16] = {};
    // Huit dernières réponses HTTP, la plus récente en premier. Jamais de jeton.
    static constexpr uint8_t kApiLogLines = 8;
    static constexpr uint8_t kApiLogCapacity = 112;
    char apiLog[kApiLogLines][kApiLogCapacity]{};
    uint8_t apiLogCount = 0;
    SpotifyStatus playback{};
    bool driveServos = false;
    bool restDefined = false;
    uint16_t restPulses[kJointCount]{};
    uint16_t servoHz = 0;
    uint16_t ledHz = 0;
    uint16_t danceHz = 0;
    int selectedJoint = -1;
    RobotState state = RobotState::Boot;
    FaultCode fault = FaultCode::None;
    bool armed = false;
    bool motion = false;
    bool calibrationMotion = false;
    uint8_t wifiCount = 0;
    char ssid[kMaxWifiNetworks][kSsidCapacity]{};
    char hostname[kHostnameCapacity]{};
    bool mdnsEnabled = true;
};

enum class RuntimeAction : uint8_t {
    None,
    EnterManual,
    ExitManual,
    Rest,
    Stop,
    Arm,
    Disarm,
    DriveOn,
    DriveOff,
    Save,
    SelectJoint,
    Jog,
    CaptureOrigin,
    CaptureMin,
    CaptureMax,
    Invert,
    MarkDone,
    ZoneOk,
    ApplyDance,
    ApplyJoint,
    RememberWifi,
    ForgetWifi,
    RestPreview,
    RestSave,
    RestGo,
};

struct RuntimeRequest {
    RuntimeAction action = RuntimeAction::None;
    DancePatch dance{};
    JointPatch joint{};
    int jointIndex = -1;
    int jogUs = 0;
    char ssid[kSsidCapacity]{};
    char wifiPassword[kWifiPasswordCapacity]{};
    uint8_t forgetIndex = 0;
    bool setRestPulses = false;
    uint16_t restPulses[kJointCount]{};
};

struct RuntimeReply {
    bool ok = false;
    char message[72] = {};
};

void runtimeCopy(RuntimeView& out);
RuntimeReply runtimeApply(RuntimeRequest& request);
void runtimeNoteWifi(RobotEvent event);
void runtimeNoteSpotify(RobotEvent event);
void runtimeSpotifyTiming(uint32_t& pollMs, uint32_t& staleMs, bool& automatic, bool& provisioned);
bool runtimeCopySpotifySecrets(char* clientId, size_t clientCapacity, char* refreshToken, size_t refreshCapacity);
bool runtimeReplaceSpotifyRefresh(const char* refreshToken);
void runtimePublishSpotify(const SpotifyStatus& status);
bool runtimeMusicMissing(const char* trackId);
void runtimePublishProfile(const MusicProfile& profile);
// Titre sans réponse utile : la danse ne garde plus le profil précédent. Rien n'est écrit en cache.
void runtimeNoteUnanswered(const MusicProfile& profile);
void runtimeNoteApi(const char* line);
RuntimeReply runtimeProvisionSpotify(const char* clientId, const char* refreshToken);
RuntimeReply runtimeClearSpotify();
void runtimeEnsureAdminPassword();
void runtimeRenewAdminPassword();
bool runtimeCopyAdminPassword(char* out, size_t capacity);
RobotState runtimeRobotState();
bool runtimeKnownWifi();
bool runtimeCopyWifiPassword(uint8_t index, char* ssid, size_t ssidCapacity, char* password,
                             size_t passwordCapacity);
uint8_t runtimeWifiFailCount();

}  // namespace dancing
