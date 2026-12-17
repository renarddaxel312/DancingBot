#include "core/state_machine.hpp"

#include <unity.h>

using dancing::BootContext;
using dancing::FaultCode;
using dancing::RobotEvent;
using dancing::RobotState;
using dancing::StateMachine;

namespace {

BootContext bare() {
    BootContext ctx;
    ctx.maxWifiAttempts = 3;
    return ctx;
}

BootContext online() {
    BootContext ctx = bare();
    ctx.wifiConfigured = true;
    ctx.spotifyProvisioned = true;
    ctx.allJointsCalibrated = true;
    ctx.workspaceValidated = true;
    return ctx;
}

void connectToIdle(StateMachine& sm) {
    sm.handle(RobotEvent::WifiConnected);
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
}

}  // namespace

void test_boot_is_disarmed_and_still() {
    StateMachine sm;
    sm.reset(online());
    TEST_ASSERT_EQUAL(RobotState::Boot, sm.state());
    TEST_ASSERT_FALSE(sm.armed());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_FALSE(sm.calibrationMotionPermitted());
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::EnterManual));
    TEST_ASSERT_EQUAL(RobotState::Boot, sm.state());
}

void test_missing_wifi_goes_to_setup() {
    StateMachine sm;
    sm.reset(bare());
    sm.start();
    TEST_ASSERT_EQUAL(RobotState::WifiSetup, sm.state());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_known_wifi_waits_for_connection() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    TEST_ASSERT_EQUAL(RobotState::ConnectingWifi, sm.state());
    sm.handle(RobotEvent::WifiConnected);
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
    TEST_ASSERT_TRUE(sm.linkUp());
}

void test_wifi_without_spotify_stops_at_setup() {
    BootContext ctx = bare();
    ctx.wifiConfigured = true;
    StateMachine sm;
    sm.reset(ctx);
    sm.start();
    sm.handle(RobotEvent::WifiConnected);
    TEST_ASSERT_EQUAL(RobotState::SpotifySetup, sm.state());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::PlaybackStarted));
    TEST_ASSERT_EQUAL(RobotState::SpotifySetup, sm.state());
    TEST_ASSERT_TRUE(sm.playbackActive());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_failed_attempts_return_to_setup() {
    BootContext ctx = bare();
    ctx.wifiConfigured = true;
    ctx.maxWifiAttempts = 3;
    StateMachine sm;
    sm.reset(ctx);
    sm.start();
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiAttemptFailed));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiAttemptFailed));
    TEST_ASSERT_EQUAL(RobotState::ConnectingWifi, sm.state());
    TEST_ASSERT_EQUAL_UINT8(2, sm.wifiFailCount());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiAttemptFailed));
    TEST_ASSERT_EQUAL(RobotState::WifiSetup, sm.state());
    TEST_ASSERT_EQUAL_UINT8(0, sm.wifiFailCount());
}

void test_arm_can_hold_during_wifi_connect() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    TEST_ASSERT_EQUAL(RobotState::ConnectingWifi, sm.state());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_TRUE(sm.armed());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_spotify_alone_starts_dance_before_any_audio() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::PlaybackStarted));
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
    TEST_ASSERT_TRUE(sm.spotifyFresh());
    TEST_ASSERT_TRUE(sm.motionCommandsPermitted());
}

void test_unarmed_dance_computes_without_driving_servos() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_arm_requires_calibration_outside_calibration_mode() {
    BootContext ctx = online();
    ctx.allJointsCalibrated = false;
    ctx.workspaceValidated = false;
    StateMachine sm;
    sm.reset(ctx);
    sm.start();
    connectToIdle(sm);
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_FALSE(sm.armed());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::EnterCalibration));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_TRUE(sm.calibrationMotionPermitted());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_pause_holds_and_can_resume() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::PlaybackPaused));
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
    TEST_ASSERT_TRUE(sm.armed());
    TEST_ASSERT_FALSE(sm.restPoseRequested());
    TEST_ASSERT_TRUE(sm.spotifyFresh());
    TEST_ASSERT_FALSE(sm.playbackActive());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::PlaybackStarted));
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
}

void test_expired_playback_is_not_fresh() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::PlaybackStarted);
    sm.handle(RobotEvent::PlaybackExpired);
    TEST_ASSERT_EQUAL(RobotState::ReturningToIdle, sm.state());
    TEST_ASSERT_FALSE(sm.spotifyFresh());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::RestReached));
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_track_change_keeps_state_and_counts() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::TrackChanged));
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::TrackChanged));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::TrackChanged));
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
    TEST_ASSERT_EQUAL_UINT32(2, sm.trackGeneration());
}

void test_wifi_loss_while_dancing_ends_at_reconnect() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiLost));
    TEST_ASSERT_EQUAL(RobotState::ReturningToIdle, sm.state());
    TEST_ASSERT_FALSE(sm.linkUp());
    TEST_ASSERT_FALSE(sm.spotifyFresh());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::RestReached));
    TEST_ASSERT_EQUAL(RobotState::ConnectingWifi, sm.state());
}

void test_calibration_suspends_dance_then_resumes() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::EnterCalibration));
    TEST_ASSERT_EQUAL(RobotState::Calibration, sm.state());
    TEST_ASSERT_TRUE(sm.playbackActive());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_TRUE(sm.calibrationMotionPermitted());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ExitCalibration));
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
    TEST_ASSERT_TRUE(sm.motionCommandsPermitted());
}

void test_manual_mode_holds_until_exit() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::EnterManual));
    TEST_ASSERT_EQUAL(RobotState::ManualControl, sm.state());
    TEST_ASSERT_TRUE(sm.motionCommandsPermitted());
    sm.handle(RobotEvent::PlaybackStarted);
    sm.handle(RobotEvent::PlaybackStopped);
    TEST_ASSERT_EQUAL(RobotState::ManualControl, sm.state());
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ExitManual));
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
}

void test_manual_is_available_without_network() {
    StateMachine sm;
    sm.reset(bare());
    sm.start();
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::EnterManual));
    TEST_ASSERT_EQUAL(RobotState::ManualControl, sm.state());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_return_to_rest_stays_armed_stop_disarms() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ReturnToRest));
    TEST_ASSERT_EQUAL(RobotState::ReturningToIdle, sm.state());
    TEST_ASSERT_TRUE(sm.armed());
    TEST_ASSERT_TRUE(sm.motionCommandsPermitted());
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::StopMotion));
    TEST_ASSERT_FALSE(sm.armed());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_EQUAL(RobotState::ReturningToIdle, sm.state());
}

void test_fault_blocks_motion_until_cleared_and_rearmed() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::FaultRaised));
    TEST_ASSERT_EQUAL(RobotState::Fault, sm.state());
    TEST_ASSERT_EQUAL(FaultCode::Unspecified, sm.fault());
    TEST_ASSERT_FALSE(sm.armed());
    TEST_ASSERT_FALSE(sm.playbackActive());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::PlaybackStarted));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::FaultCleared));
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
    TEST_ASSERT_FALSE(sm.armed());
    sm.handle(RobotEvent::PlaybackStarted);
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::ArmRequested));
    TEST_ASSERT_TRUE(sm.motionCommandsPermitted());
}

void test_losing_calibration_while_dancing_faults() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    sm.handle(RobotEvent::ArmRequested);
    sm.handle(RobotEvent::PlaybackStarted);
    sm.setMechanicalReady(false, false);
    TEST_ASSERT_EQUAL(RobotState::Fault, sm.state());
    TEST_ASSERT_EQUAL(FaultCode::CalibrationLost, sm.fault());
    TEST_ASSERT_FALSE(sm.motionCommandsPermitted());
}

void test_playback_already_active_when_link_comes_up() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::PlaybackStarted));
    TEST_ASSERT_EQUAL(RobotState::ConnectingWifi, sm.state());
    sm.handle(RobotEvent::WifiConnected);
    TEST_ASSERT_EQUAL(RobotState::Dancing, sm.state());
}

void test_wifi_returns_during_calibration_without_leaving_it() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::EnterCalibration));
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiLost));
    TEST_ASSERT_EQUAL(RobotState::Calibration, sm.state());
    TEST_ASSERT_FALSE(sm.linkUp());
    TEST_ASSERT_TRUE(sm.handle(RobotEvent::WifiConnected));
    TEST_ASSERT_EQUAL(RobotState::Calibration, sm.state());
    TEST_ASSERT_TRUE(sm.linkUp());
}

void test_rejected_event_does_not_change_state() {
    StateMachine sm;
    sm.reset(online());
    sm.start();
    connectToIdle(sm);
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::ExitCalibration));
    TEST_ASSERT_FALSE(sm.handle(RobotEvent::RestReached));
    TEST_ASSERT_EQUAL(RobotState::Idle, sm.state());
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_boot_is_disarmed_and_still);
    RUN_TEST(test_missing_wifi_goes_to_setup);
    RUN_TEST(test_known_wifi_waits_for_connection);
    RUN_TEST(test_wifi_without_spotify_stops_at_setup);
    RUN_TEST(test_failed_attempts_return_to_setup);
    RUN_TEST(test_arm_can_hold_during_wifi_connect);
    RUN_TEST(test_spotify_alone_starts_dance_before_any_audio);
    RUN_TEST(test_unarmed_dance_computes_without_driving_servos);
    RUN_TEST(test_arm_requires_calibration_outside_calibration_mode);
    RUN_TEST(test_pause_holds_and_can_resume);
    RUN_TEST(test_expired_playback_is_not_fresh);
    RUN_TEST(test_track_change_keeps_state_and_counts);
    RUN_TEST(test_wifi_loss_while_dancing_ends_at_reconnect);
    RUN_TEST(test_calibration_suspends_dance_then_resumes);
    RUN_TEST(test_manual_mode_holds_until_exit);
    RUN_TEST(test_manual_is_available_without_network);
    RUN_TEST(test_return_to_rest_stays_armed_stop_disarms);
    RUN_TEST(test_fault_blocks_motion_until_cleared_and_rearmed);
    RUN_TEST(test_losing_calibration_while_dancing_faults);
    RUN_TEST(test_playback_already_active_when_link_comes_up);
    RUN_TEST(test_wifi_returns_during_calibration_without_leaving_it);
    RUN_TEST(test_rejected_event_does_not_change_state);
    return UNITY_END();
}
