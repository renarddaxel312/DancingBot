#include "config/configuration.hpp"
#include "motion/joint_math.hpp"
#include "motion/joint_safety.hpp"

#include <limits>

#include <unity.h>

using namespace dancing;

namespace {

class SumGuard : public PoseGuard {
public:
    bool allows(const float virtualRad[kJointCount]) const override {
        return virtualRad[1] + virtualRad[2] <= 1.2f;
    }
};

JointConfig joint0() {
    return ConfigurationManager::makeDefaults().joints[0];
}

}  // namespace

void test_extended_arm_is_ninety_degrees_on_every_servo() {
    const AppConfig config = ConfigurationManager::makeDefaults();
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const float servo = virtualToServoRad(config.joints[i], 0.0f);
        const float straight = i == kElbowJoint ? kElbowStraightRad : kArmOriginRad;
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, straight, servo);
        const uint16_t originPulse = i == kElbowJoint ? config.joints[i].neutralPulseUs : 1500;
        TEST_ASSERT_EQUAL_UINT16(originPulse, virtualToPulseUs(config.joints[i], 0.0f));
        TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, pulseUsToVirtual(config.joints[i], originPulse));
    }
    const float rollPlus = virtualToServoRad(config.joints[4], 1.0f);
    const float rollMinus = virtualToServoRad(config.joints[4], -1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, kArmOriginRad + 1.0f, rollPlus);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, kArmOriginRad - 1.0f, rollMinus);
    TEST_ASSERT_EQUAL_UINT16(307, pulseUsToTicks(1500));
    TEST_ASSERT_EQUAL_UINT16(0, pulseUsToTicks(0));
    TEST_ASSERT_EQUAL_UINT16(4095, pulseUsToTicks(65535));
}

void test_saved_rest_pulses_round_trip_and_motion_does_not_jump() {
    const uint16_t saved[kJointCount] = {1500, 2428, 1629, 500, 1400};
    const AppConfig config = ConfigurationManager::makeDefaults();
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const float angle = pulseUsToVirtual(config.joints[i], saved[i]);
        TEST_ASSERT_EQUAL_UINT16(saved[i], virtualToPulseUsWide(config.joints[i], angle));
    }

    JointSafetyManager safety;
    safety.reset(config.joints);
    float pose[kJointCount] = {};
    pose[1] = pulseUsToVirtual(config.joints[1], 2428);
    safety.seed(pose, false);
    safety.freeze();
    float target[kJointCount] = {};
    bool enable[kJointCount] = {};
    enable[1] = true;
    const uint16_t first = safety.step(target, enable, 0.02f, true, 0.40f).joints[1].pulseUs;
    TEST_ASSERT_TRUE(first > 2200);
    TEST_ASSERT_TRUE(first < 2428);
}

void test_mg996_twenty_degrees_is_722_microseconds() {
    TEST_ASSERT_EQUAL_UINT16(500, servoRadToMg996PulseUs(0.0f));
    TEST_ASSERT_EQUAL_UINT16(722, servoRadToMg996PulseUs(kElbowStraightRad));
    TEST_ASSERT_EQUAL_UINT16(1500, servoRadToMg996PulseUs(kArmOriginRad));
    TEST_ASSERT_EQUAL_UINT16(2500, servoRadToMg996PulseUs(kArmOriginRad * 2.0f));
    const JointConfig elbow = ConfigurationManager::makeDefaults().joints[kElbowJoint];
    TEST_ASSERT_EQUAL_UINT16(722, elbow.neutralPulseUs);
    JointConfig stale = elbow;
    stale.neutralPulseUs = 1500;
    stale.minPulseUs = 1100;
    stale.maxPulseUs = 1900;
    applyElbowServoRange(stale);
    JointSafetyManager safety;
    JointConfig joints[kJointCount] = {};
    joints[kElbowJoint] = stale;
    safety.reset(joints);
    safety.commandToNeutral(kElbowJoint);
    float target[kJointCount] = {};
    bool enable[kJointCount] = {};
    enable[kElbowJoint] = true;
    TEST_ASSERT_EQUAL_UINT16(722, safety.step(target, enable, 0.02f, false).joints[kElbowJoint].pulseUs);
    TEST_ASSERT_EQUAL_UINT16(500, elbow.minPulseUs);
    TEST_ASSERT_TRUE(elbow.neutralPulseUs > elbow.minPulseUs);
    TEST_ASSERT_TRUE(elbow.neutralPulseUs < elbow.maxPulseUs);
    JointConfig chosen = elbow;
    chosen.maxPulseUs = 1300;
    applyElbowServoRange(chosen);
    TEST_ASSERT_EQUAL_UINT16(500, chosen.minPulseUs);
    TEST_ASSERT_EQUAL_UINT16(722, chosen.neutralPulseUs);
    TEST_ASSERT_EQUAL_UINT16(1300, chosen.maxPulseUs);
}

void test_inversion_and_gear_flip_the_servo_side() {
    JointConfig joint = joint0();
    const float straight = virtualToServoRad(joint, 0.0f);
    const float positive = virtualToServoRad(joint, 0.4f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.4f, positive - straight);
    joint.inverted = true;
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, -0.4f, virtualToServoRad(joint, 0.4f) - straight);
    joint.inverted = false;
    joint.gearRatio = 2.0f;
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.8f, virtualToServoRad(joint, 0.4f) - straight);

    const uint16_t forward = virtualToPulseUs(joint0(), 0.5f);
    JointConfig flipped = joint0();
    flipped.inverted = true;
    const uint16_t backward = virtualToPulseUs(flipped, 0.5f);
    TEST_ASSERT_TRUE(forward > 1500);
    TEST_ASSERT_TRUE(backward < 1500);
}

void test_capture_origin_keeps_ninety_degrees() {
    JointConfig joint = joint0();
    TEST_ASSERT_TRUE(captureCalibration(joint, CalibrationCapture::Origin, 1600));
    TEST_ASSERT_EQUAL_UINT16(1600, joint.neutralPulseUs);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kArmOriginRad, joint.physicalNeutral);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, joint.virtualNeutral);
    TEST_ASSERT_EQUAL_UINT16(1600, virtualToPulseUs(joint, 0.0f));
    TEST_ASSERT_FALSE(captureCalibration(joint, CalibrationCapture::Min, 1590));
    TEST_ASSERT_TRUE(captureCalibration(joint, CalibrationCapture::Min, 1200));
    TEST_ASSERT_EQUAL_UINT16(1200, joint.minPulseUs);
    TEST_ASSERT_TRUE(captureCalibration(joint, CalibrationCapture::Max, 1800));
    TEST_ASSERT_EQUAL_UINT16(1800, joint.maxPulseUs);
}

void test_safety_holds_origin_until_enabled_and_limits_rate() {
    AppConfig config = ConfigurationManager::makeDefaults();
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {};
    bool enable[kJointCount] = {};
    target[0] = 1.0f;
    SafetyOutput held = safety.step(target, enable, 0.02f);
    TEST_ASSERT_FALSE(held.joints[0].enabled);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kArmOriginRad, held.joints[0].servoRad);
    TEST_ASSERT_EQUAL_UINT16(1500, held.joints[0].pulseUs);

    config.joints[0].maxVelocity = 1.0f;
    config.joints[0].maxAcceleration = 1000.0f;
    safety.reset(config.joints);
    enable[0] = true;
    const float limited = safety.step(target, enable, 0.05f).joints[0].virtualRad;
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.05f, limited);

    // Un trou d'horloge trop long est ramené à 20 ms : le bras ne saute pas.
    safety.reset(config.joints);
    const float stalled = safety.step(target, enable, 0.1f).joints[0].virtualRad;
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.02f, stalled);

    config.joints[0].maxVelocity = 100.0f;
    safety.reset(config.joints);
    target[0] = 5.0f;
    const float clamped = safety.step(target, enable, 0.05f).joints[0].virtualRad;
    TEST_ASSERT_FLOAT_WITHIN(0.001f, config.joints[0].maxAngle, clamped);
}

void test_acceleration_ramps_before_full_speed() {
    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[0].maxVelocity = 10.0f;
    config.joints[0].maxAcceleration = 2.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {5, 0, 0, 0, 0};
    bool enable[kJointCount] = {true, false, false, false, false};
    const float first = safety.step(target, enable, 0.05f).joints[0].virtualRad;
    const float second = safety.step(target, enable, 0.05f).joints[0].virtualRad;
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.005f, first);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.015f, second);
}

void test_disabled_joint_keeps_the_last_pulse() {
    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[0].maxVelocity = 100.0f;
    config.joints[0].maxAcceleration = 1000.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {0.4f, 0, 0, 0, 0};
    bool enable[kJointCount] = {true, false, false, false, false};
    const SafetyOutput moved = safety.step(target, enable, 0.05f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.4f, moved.joints[0].virtualRad);
    const uint16_t pulse = moved.joints[0].pulseUs;

    enable[0] = false;
    target[0] = 0.0f;
    const SafetyOutput held = safety.step(target, enable, 0.05f);
    TEST_ASSERT_FALSE(held.joints[0].enabled);
    TEST_ASSERT_EQUAL_UINT16(pulse, held.joints[0].pulseUs);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.4f, safety.command(0));

    enable[0] = true;
    target[0] = 0.4f;
    const SafetyOutput again = safety.step(target, enable, 0.02f);
    TEST_ASSERT_EQUAL_UINT16(pulse, again.joints[0].pulseUs);
}

void test_seed_keeps_the_pose_while_the_output_is_off() {
    const AppConfig config = ConfigurationManager::makeDefaults();
    JointSafetyManager safety;
    safety.reset(config.joints);
    const float pose[kJointCount] = {0.2f, 0.1f, 0.4f, -0.2f, 0.0f};
    safety.seed(pose);
    float target[kJointCount] = {};
    bool enable[kJointCount] = {};
    const SafetyOutput held = safety.step(target, enable, 0.02f);
    TEST_ASSERT_FALSE(held.joints[0].enabled);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.2f, held.joints[0].virtualRad);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.4f, safety.command(2));
}

void test_nan_does_not_leave_the_origin() {
    const AppConfig config = ConfigurationManager::makeDefaults();
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {};
    bool enable[kJointCount] = {true, false, false, false, false};
    target[0] = std::numeric_limits<float>::quiet_NaN();
    const SafetyOutput out = safety.step(target, enable, 0.02f);
    TEST_ASSERT_TRUE(out.invalidTarget);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.joints[0].virtualRad);
    TEST_ASSERT_EQUAL_UINT16(1500, out.joints[0].pulseUs);
    TEST_ASSERT_TRUE(out.joints[0].enabled);
}

void test_pose_guard_rejects_without_a_built_in_collision_model() {
    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[1].maxVelocity = 100.0f;
    config.joints[1].maxAcceleration = 1000.0f;
    config.joints[2].maxVelocity = 100.0f;
    config.joints[2].maxAcceleration = 1000.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    SumGuard guard;
    safety.setPoseGuard(&guard);
    float target[kJointCount] = {};
    bool enable[kJointCount] = {false, true, true, false, false};
    target[1] = 0.8f;
    target[2] = 0.8f;
    const SafetyOutput out = safety.step(target, enable, 0.05f);
    TEST_ASSERT_TRUE(out.poseRejected);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.joints[1].virtualRad);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, out.joints[2].virtualRad);
    TEST_ASSERT_TRUE(out.joints[1].enabled);
}

void test_rest_pulse_can_leave_the_dance_window() {
    const JointConfig joint = joint0();
    const int wide = virtualToPulseCount(joint, 1.5f);
    TEST_ASSERT_TRUE(wide > joint.maxPulseUs);
    TEST_ASSERT_TRUE(wide <= 2800);
    TEST_ASSERT_EQUAL_UINT16(joint.maxPulseUs, virtualToPulseUs(joint, 1.5f));
    TEST_ASSERT_EQUAL_UINT16(static_cast<uint16_t>(wide), virtualToPulseUsWide(joint, 1.5f));
    TEST_ASSERT_TRUE(virtualPulseOutsideCalibration(joint, 1.5f));
    TEST_ASSERT_FALSE(virtualPulseOutsideCalibration(joint, 0.0f));
    const float edge = virtualInsideCalibration(joint, 1.5f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, pulseUsToVirtual(joint, joint.maxPulseUs), edge);
    TEST_ASSERT_FALSE(virtualPulseOutsideCalibration(joint, edge));

    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[0].maxVelocity = 100.0f;
    config.joints[0].maxAcceleration = 1000.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {1.5f, 0, 0, 0, 0};
    bool enable[kJointCount] = {true, false, false, false, false};
    const SafetyOutput clamped = safety.step(target, enable, 0.05f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, config.joints[0].maxAngle, clamped.joints[0].virtualRad);
    TEST_ASSERT_EQUAL_UINT16(config.joints[0].maxPulseUs, clamped.joints[0].pulseUs);

    safety.reset(config.joints);
    const SafetyOutput travelled = safety.step(target, enable, 0.05f, false);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.5f, travelled.joints[0].virtualRad);
    TEST_ASSERT_TRUE(travelled.joints[0].pulseUs > config.joints[0].maxPulseUs);

    const float outside[kJointCount] = {1.5f, 0, 0, 0, 0};
    safety.seed(outside, false);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.5f, safety.command(0));
    safety.seed(outside, true);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, config.joints[0].maxAngle, safety.command(0));

    safety.reset(config.joints);
    config.joints[0].maxVelocity = 10.0f;
    safety.reset(config.joints);
    const float capped = safety.step(target, enable, 0.05f, false, 0.40f).joints[0].virtualRad;
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.02f, capped);
}

void test_capture_from_the_live_command_does_not_jump() {
    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[0].maxVelocity = 10.0f;
    config.joints[0].maxAcceleration = 80.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    float target[kJointCount] = {0.3f, 0, 0, 0, 0};
    bool enable[kJointCount] = {true, false, false, false, false};
    uint16_t before = 0;
    for (int i = 0; i < 30; ++i) {
        before = safety.step(target, enable, 0.05f).joints[0].pulseUs;
    }
    TEST_ASSERT_TRUE(before > 1500);
    TEST_ASSERT_TRUE(safety.capture(0, CalibrationCapture::Origin));
    target[0] = 0.0f;
    const SafetyOutput after = safety.step(target, enable, 0.02f);
    TEST_ASSERT_EQUAL_UINT16(before, safety.joint(0).neutralPulseUs);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, kArmOriginRad, after.joints[0].servoRad);
    TEST_ASSERT_EQUAL_UINT16(before, after.joints[0].pulseUs);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_extended_arm_is_ninety_degrees_on_every_servo);
    RUN_TEST(test_saved_rest_pulses_round_trip_and_motion_does_not_jump);
    RUN_TEST(test_mg996_twenty_degrees_is_722_microseconds);
    RUN_TEST(test_inversion_and_gear_flip_the_servo_side);
    RUN_TEST(test_capture_origin_keeps_ninety_degrees);
    RUN_TEST(test_safety_holds_origin_until_enabled_and_limits_rate);
    RUN_TEST(test_acceleration_ramps_before_full_speed);
    RUN_TEST(test_disabled_joint_keeps_the_last_pulse);
    RUN_TEST(test_seed_keeps_the_pose_while_the_output_is_off);
    RUN_TEST(test_nan_does_not_leave_the_origin);
    RUN_TEST(test_pose_guard_rejects_without_a_built_in_collision_model);
    RUN_TEST(test_rest_pulse_can_leave_the_dance_window);
    RUN_TEST(test_capture_from_the_live_command_does_not_jump);
    return UNITY_END();
}
