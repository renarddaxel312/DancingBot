#include "core/state_machine.hpp"

namespace dancing {

const char* StateMachine::stateName(RobotState state) {
    switch (state) {
        case RobotState::Boot:
            return "BOOT";
        case RobotState::WifiSetup:
            return "WIFI_SETUP";
        case RobotState::ConnectingWifi:
            return "CONNECTING_WIFI";
        case RobotState::SpotifySetup:
            return "SPOTIFY_SETUP";
        case RobotState::Idle:
            return "IDLE";
        case RobotState::Dancing:
            return "DANCING";
        case RobotState::ReturningToIdle:
            return "RETURNING_TO_IDLE";
        case RobotState::Calibration:
            return "CALIBRATION";
        case RobotState::ManualControl:
            return "MANUAL_CONTROL";
        case RobotState::Fault:
            return "FAULT";
    }
    return "UNKNOWN";
}

void StateMachine::reset(const BootContext& context) {
    context_ = context;
    if (context_.maxWifiAttempts == 0) {
        context_.maxWifiAttempts = 5;
    }
    state_ = RobotState::Boot;
    fault_ = FaultCode::None;
    armed_ = false;
    linkUp_ = false;
    playbackActive_ = false;
    spotifyFresh_ = false;
    restPoseRequested_ = true;
    wifiFailCount_ = 0;
    trackGeneration_ = 0;
}

void StateMachine::start() {
    if (state_ != RobotState::Boot) {
        return;
    }
    if (context_.wifiConfigured) {
        state_ = RobotState::ConnectingWifi;
    } else {
        state_ = RobotState::WifiSetup;
    }
}

void StateMachine::setWifiConfigured(bool configured) {
    context_.wifiConfigured = configured;
}

void StateMachine::setMechanicalReady(bool allJointsCalibrated, bool workspaceValidated) {
    context_.allJointsCalibrated = allJointsCalibrated;
    context_.workspaceValidated = workspaceValidated;
    if (motionCommandsPermitted()) {
        return;
    }
    if (armed_ && state_ != RobotState::Calibration && state_ != RobotState::Boot &&
        state_ != RobotState::Fault) {
        if (!allJointsCalibrated || !workspaceValidated) {
            if (state_ == RobotState::Dancing || state_ == RobotState::ManualControl ||
                state_ == RobotState::ReturningToIdle) {
                enterFault(FaultCode::CalibrationLost);
            } else {
                armed_ = false;
            }
        }
    }
}

bool StateMachine::motionCommandsPermitted() const {
    if (!armed_ || !context_.allJointsCalibrated || !context_.workspaceValidated ||
        fault_ != FaultCode::None) {
        return false;
    }
    return state_ == RobotState::Dancing || state_ == RobotState::ManualControl ||
           state_ == RobotState::ReturningToIdle;
}

bool StateMachine::calibrationMotionPermitted() const {
    return armed_ && state_ == RobotState::Calibration && fault_ == FaultCode::None;
}

bool StateMachine::tryArm() {
    if (fault_ != FaultCode::None || state_ == RobotState::Boot || state_ == RobotState::Fault) {
        return false;
    }
    if (state_ == RobotState::Calibration) {
        armed_ = true;
        return true;
    }
    if (!context_.allJointsCalibrated || !context_.workspaceValidated) {
        return false;
    }
    armed_ = true;
    return true;
}

void StateMachine::enterFault(FaultCode code) {
    fault_ = code;
    armed_ = false;
    playbackActive_ = false;
    spotifyFresh_ = false;
    restPoseRequested_ = true;
    state_ = RobotState::Fault;
}

void StateMachine::enterReady() {
    if (playbackActive_ && context_.spotifyProvisioned && linkUp_) {
        restPoseRequested_ = false;
        state_ = RobotState::Dancing;
        return;
    }
    restPoseRequested_ = true;
    state_ = RobotState::Idle;
}

void StateMachine::enterOffline() {
    linkUp_ = false;
    if (context_.wifiConfigured) {
        state_ = RobotState::ConnectingWifi;
    } else {
        state_ = RobotState::WifiSetup;
    }
}

bool StateMachine::rememberPlayback(bool active, bool fresh) {
    if (state_ == RobotState::Boot || state_ == RobotState::Fault) {
        return false;
    }
    playbackActive_ = active;
    if (fresh) {
        spotifyFresh_ = true;
    } else if (!active) {
        spotifyFresh_ = false;
    }
    return true;
}

bool StateMachine::handle(RobotEvent event) {
    if (event == RobotEvent::FaultRaised) {
        if (state_ == RobotState::Fault) {
            return true;
        }
        enterFault(FaultCode::Unspecified);
        return true;
    }

    if (event == RobotEvent::DisarmRequested) {
        armed_ = false;
        return true;
    }

    if (event == RobotEvent::ArmRequested) {
        return tryArm();
    }

    if (event == RobotEvent::TrackChanged) {
        if (state_ == RobotState::Dancing || state_ == RobotState::ReturningToIdle) {
            ++trackGeneration_;
            return true;
        }
        return false;
    }

    switch (event) {
        case RobotEvent::WifiConnectRequested:
            if (!context_.wifiConfigured) {
                return false;
            }
            if (state_ != RobotState::WifiSetup && state_ != RobotState::Idle &&
                state_ != RobotState::SpotifySetup && state_ != RobotState::ConnectingWifi) {
                return false;
            }
            linkUp_ = false;
            wifiFailCount_ = 0;
            state_ = RobotState::ConnectingWifi;
            return true;

        case RobotEvent::WifiConnected:
            if (state_ == RobotState::Calibration || state_ == RobotState::ManualControl) {
                linkUp_ = true;
                wifiFailCount_ = 0;
                return true;
            }
            if (state_ != RobotState::ConnectingWifi && state_ != RobotState::WifiSetup) {
                return false;
            }
            linkUp_ = true;
            wifiFailCount_ = 0;
            if (!context_.spotifyProvisioned) {
                state_ = RobotState::SpotifySetup;
            } else {
                enterReady();
            }
            return true;

        case RobotEvent::WifiAttemptFailed:
            if (state_ != RobotState::ConnectingWifi) {
                return false;
            }
            ++wifiFailCount_;
            if (wifiFailCount_ >= context_.maxWifiAttempts) {
                wifiFailCount_ = 0;
                linkUp_ = false;
                state_ = RobotState::WifiSetup;
            }
            return true;

        case RobotEvent::WifiLost:
            if (state_ == RobotState::Boot || state_ == RobotState::Fault) {
                return false;
            }
            linkUp_ = false;
            if (state_ == RobotState::Dancing || state_ == RobotState::ReturningToIdle) {
                restPoseRequested_ = true;
                playbackActive_ = false;
                spotifyFresh_ = false;
                state_ = RobotState::ReturningToIdle;
                return true;
            }
            if (state_ == RobotState::Calibration || state_ == RobotState::ManualControl) {
                return true;
            }
            enterOffline();
            return true;

        case RobotEvent::SpotifyReady:
            if (state_ == RobotState::Boot || state_ == RobotState::Fault) {
                return false;
            }
            context_.spotifyProvisioned = true;
            if (state_ == RobotState::Calibration || state_ == RobotState::ManualControl ||
                state_ == RobotState::Dancing || state_ == RobotState::ReturningToIdle) {
                return true;
            }
            if (!linkUp_) {
                enterOffline();
                return true;
            }
            enterReady();
            return true;

        case RobotEvent::SpotifyCleared:
            if (state_ == RobotState::Boot) {
                return false;
            }
            context_.spotifyProvisioned = false;
            playbackActive_ = false;
            spotifyFresh_ = false;
            if (state_ == RobotState::Dancing || state_ == RobotState::ReturningToIdle) {
                restPoseRequested_ = true;
                state_ = RobotState::ReturningToIdle;
                return true;
            }
            if (state_ == RobotState::Idle || state_ == RobotState::SpotifySetup) {
                state_ = RobotState::SpotifySetup;
                return true;
            }
            return true;

        case RobotEvent::PlaybackStarted:
            if (!rememberPlayback(true, true)) {
                return false;
            }
            if (state_ == RobotState::Idle || state_ == RobotState::ReturningToIdle) {
                restPoseRequested_ = false;
                state_ = RobotState::Dancing;
            }
            return true;

        case RobotEvent::PlaybackStopped:
            if (!rememberPlayback(false, true)) {
                return false;
            }
            if (state_ == RobotState::Dancing) {
                restPoseRequested_ = true;
                state_ = RobotState::ReturningToIdle;
            }
            return true;

        case RobotEvent::PlaybackPaused:
            if (!rememberPlayback(false, true)) {
                return false;
            }
            if (state_ == RobotState::Dancing) {
                restPoseRequested_ = false;
                state_ = RobotState::Idle;
            }
            return true;

        case RobotEvent::PlaybackExpired:
            if (!rememberPlayback(false, false)) {
                return false;
            }
            if (state_ == RobotState::Dancing) {
                restPoseRequested_ = true;
                state_ = RobotState::ReturningToIdle;
            }
            return true;

        case RobotEvent::EnterCalibration:
            if (state_ == RobotState::Boot || state_ == RobotState::Fault) {
                return false;
            }
            state_ = RobotState::Calibration;
            return true;

        case RobotEvent::ExitCalibration:
            if (state_ != RobotState::Calibration) {
                return false;
            }
            if (!linkUp_) {
                enterOffline();
            } else if (!context_.spotifyProvisioned) {
                state_ = RobotState::SpotifySetup;
            } else {
                enterReady();
            }
            return true;

        case RobotEvent::EnterManual:
            if (state_ == RobotState::Boot || state_ == RobotState::Fault) {
                return false;
            }
            state_ = RobotState::ManualControl;
            return true;

        case RobotEvent::ExitManual:
            if (state_ != RobotState::ManualControl) {
                return false;
            }
            if (!linkUp_) {
                enterOffline();
            } else if (!context_.spotifyProvisioned) {
                state_ = RobotState::SpotifySetup;
            } else {
                enterReady();
            }
            return true;

        case RobotEvent::ReturnToRest:
            if (state_ == RobotState::Dancing || state_ == RobotState::ManualControl) {
                restPoseRequested_ = true;
                playbackActive_ = false;
                state_ = RobotState::ReturningToIdle;
                return true;
            }
            if (state_ == RobotState::Idle || state_ == RobotState::ReturningToIdle) {
                restPoseRequested_ = true;
                return true;
            }
            return false;

        case RobotEvent::RestReached:
            if (state_ != RobotState::ReturningToIdle) {
                return false;
            }
            if (playbackActive_ && linkUp_ && context_.spotifyProvisioned) {
                restPoseRequested_ = false;
                state_ = RobotState::Dancing;
                return true;
            }
            restPoseRequested_ = true;
            if (!linkUp_) {
                enterOffline();
            } else if (!context_.spotifyProvisioned) {
                state_ = RobotState::SpotifySetup;
            } else {
                state_ = RobotState::Idle;
            }
            return true;

        case RobotEvent::StopMotion:
            armed_ = false;
            restPoseRequested_ = true;
            if (state_ == RobotState::Dancing || state_ == RobotState::ReturningToIdle ||
                state_ == RobotState::ManualControl) {
                playbackActive_ = false;
                state_ = RobotState::ReturningToIdle;
            }
            return true;

        case RobotEvent::FaultCleared:
            if (state_ != RobotState::Fault) {
                return false;
            }
            fault_ = FaultCode::None;
            armed_ = false;
            playbackActive_ = false;
            restPoseRequested_ = true;
            if (!linkUp_) {
                enterOffline();
            } else if (!context_.spotifyProvisioned) {
                state_ = RobotState::SpotifySetup;
            } else {
                state_ = RobotState::Idle;
            }
            return true;

        case RobotEvent::FaultRaised:
        case RobotEvent::DisarmRequested:
        case RobotEvent::ArmRequested:
        case RobotEvent::TrackChanged:
            break;
    }
    return false;
}

}  // namespace dancing
