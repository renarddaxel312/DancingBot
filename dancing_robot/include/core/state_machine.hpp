#pragma once

#include <cstdint>

namespace dancing {

// Machine à états du robot. Aucune dépendance matérielle : les tâches
// réseau et servo observeront ces décisions dans les phases suivantes.
enum class RobotState : uint8_t {
    Boot,
    WifiSetup,
    ConnectingWifi,
    SpotifySetup,
    Idle,
    Dancing,
    ReturningToIdle,
    Calibration,
    ManualControl,
    Fault,
};

enum class RobotEvent : uint8_t {
    WifiConnectRequested,
    WifiConnected,
    WifiAttemptFailed,
    WifiLost,
    SpotifyReady,
    SpotifyCleared,
    PlaybackStarted,
    PlaybackStopped,
    PlaybackPaused,
    PlaybackExpired,
    TrackChanged,
    EnterCalibration,
    ExitCalibration,
    EnterManual,
    ExitManual,
    ReturnToRest,
    RestReached,
    StopMotion,
    FaultRaised,
    FaultCleared,
    ArmRequested,
    DisarmRequested,
};

enum class FaultCode : uint8_t {
    None = 0,
    Unspecified,
    CalibrationLost,
};

struct BootContext {
    bool wifiConfigured = false;
    bool spotifyProvisioned = false;
    bool allJointsCalibrated = false;
    bool workspaceValidated = false;
    uint8_t maxWifiAttempts = 5;
};

class StateMachine {
public:
    void reset(const BootContext& context);
    void start();

    // false : événement refusé, l'état ne change pas
    // (sauf mise à jour de drapeaux documentée dans l'implémentation).
    bool handle(RobotEvent event);

    void setWifiConfigured(bool configured);
    void setMechanicalReady(bool allJointsCalibrated, bool workspaceValidated);

    RobotState state() const { return state_; }
    FaultCode fault() const { return fault_; }
    bool armed() const { return armed_; }
    bool linkUp() const { return linkUp_; }
    bool playbackActive() const { return playbackActive_; }
    bool spotifyFresh() const { return spotifyFresh_; }
    bool restPoseRequested() const { return restPoseRequested_; }
    uint8_t wifiFailCount() const { return wifiFailCount_; }
    uint32_t trackGeneration() const { return trackGeneration_; }

    // Commandes de danse vers les servos. Faux tant que les cinq axes
    // ne sont pas calibrés, la zone validée, et les sorties armées.
    bool motionCommandsPermitted() const;

    // Essai d'un seul axe pendant la calibration. Ne demande pas que
    // les cinq axes soient déjà calibrés, sinon la calibration est impossible.
    bool calibrationMotionPermitted() const;

    static const char* stateName(RobotState state);
    const char* stateName() const { return stateName(state_); }

private:
    bool tryArm();
    void enterFault(FaultCode code);
    void enterReady();
    void enterOffline();
    bool rememberPlayback(bool active, bool fresh);

    BootContext context_{};
    RobotState state_ = RobotState::Boot;
    FaultCode fault_ = FaultCode::None;
    bool armed_ = false;
    bool linkUp_ = false;
    bool playbackActive_ = false;
    bool spotifyFresh_ = false;
    bool restPoseRequested_ = true;
    uint8_t wifiFailCount_ = 0;
    uint32_t trackGeneration_ = 0;
};

}  // namespace dancing
