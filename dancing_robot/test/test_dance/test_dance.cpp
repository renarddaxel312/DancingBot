#include "config/configuration.hpp"
#include "motion/dance_engine.hpp"
#include "motion/joint_safety.hpp"

#include <cmath>
#include <limits>

#include <unity.h>

using namespace dancing;

namespace {

constexpr float kPhase252 = 4.39822971502571f;
constexpr float kEnergy43 = 0.43f;

DanceParameters referencePoint(DanceStyle style) {
    DanceParameters params;
    params.bpm = 124.0f;
    params.targetEnergy = kEnergy43;
    params.phaseOffset = kPhase252;
    params.wristRollAmplitude = kReferenceWristRollAmplitude;
    params.style = style;
    return params;
}

void expectPose(const float actual[kJointCount], const float expected[kJointCount]) {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        TEST_ASSERT_FLOAT_WITHIN(0.00002f, expected[i], actual[i]);
    }
}

bool allFinite(const float values[kJointCount]) {
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!std::isfinite(values[i])) {
            return false;
        }
    }
    return true;
}

}  // namespace

void test_reference_equations_at_the_specified_point() {
    const DanceStyle styles[] = {DanceStyle::Groove, DanceStyle::Robot, DanceStyle::Wave};
    const float atZero[3][kJointCount] = {
        {0.0f, 0.12f, 0.7800901607f, -0.6163856756f, 0.5916573786f},
        {0.0f, 0.12f, 0.7680809153f, -0.6609004206f, 0.5971540430f},
        {0.0f, 0.12f, 0.7800901607f, -0.6163856756f, 0.5916573786f},
    };
    const float atOne[3][kJointCount] = {
        {0.1752300344f, 0.2900612860f, 0.8303709082f, -0.5307363655f, 0.5681521971f},
        {0.3534630936f, 0.3210854687f, 0.8201683859f, -0.6241148592f, 0.5925255638f},
        {0.0904261471f, 0.2168919014f, 0.7710866804f, -0.5307363655f, 0.5985110469f},
    };
    for (int style = 0; style < 3; ++style) {
        float pose[kJointCount];
        const DanceParameters params = referencePoint(styles[style]);
        evaluateReferenceTargets(0.0f, kEnergy43, params, pose);
        expectPose(pose, atZero[style]);
        evaluateReferenceTargets(1.0f, kEnergy43, params, pose);
        expectPose(pose, atOne[style]);
        TEST_ASSERT_TRUE(std::fabs(pose[4]) > 0.5f);
    }
}

void test_elbow_dance_stays_within_twenty_degrees_back() {
    const DanceStyle styles[] = {DanceStyle::Groove, DanceStyle::Robot, DanceStyle::Wave};
    for (DanceStyle style : styles) {
        DanceParameters params = referencePoint(style);
        for (int step = 0; step < 64; ++step) {
            float pose[kJointCount];
            const float theta = static_cast<float>(step) * 0.2f;
            evaluateReferenceTargets(theta, 1.0f, params, pose);
            TEST_ASSERT_TRUE(pose[kElbowJoint] >= -kElbowBackRad);
        }
    }
}

void test_zero_energy_is_the_idle_pose() {
    DanceParameters params = referencePoint(DanceStyle::Groove);
    float pose[kJointCount];
    evaluateReferenceTargets(1.7f, 0.0f, params, pose);
    expectPose(pose, kIdlePose);
}

void test_phase_stays_continuous_when_bpm_changes() {
    DanceEngine engine;
    DanceParameters params = referencePoint(DanceStyle::Groove);
    params.bpm = 124.0f;
    engine.reset(params);
    engine.setTargetEnergy(0.0f);
    engine.step(0.0f);
    const float origin = engine.theta();
    engine.step(0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.00001f, 1.1298524963f - 1.0f, engine.theta() - origin);
    engine.setBpm(160.0f);
    const float before = engine.theta();
    engine.step(0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.00001f, 0.1675516082f, engine.theta() - before);
}

void test_energy_and_pose_filters_follow_the_simulation() {
    DanceEngine engine;
    DanceParameters params = referencePoint(DanceStyle::Groove);
    params.bpm = 0.0f;
    engine.reset(params);
    engine.step(0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0172f, engine.filteredEnergy());
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, engine.theta());
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const float expected = kIdlePose[i] + (engine.target()[i] - kIdlePose[i]) * 0.07f;
        TEST_ASSERT_FLOAT_WITHIN(0.00001f, expected, engine.pose()[i]);
    }
}

void test_rest_returns_progressively_and_style_change_does_not_jump() {
    DanceEngine engine;
    DanceParameters params = referencePoint(DanceStyle::Groove);
    params.bpm = 124.0f;
    engine.reset(params);
    for (int i = 0; i < 400; ++i) {
        engine.step(0.02f);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, kEnergy43, engine.filteredEnergy());
    engine.setTargetEnergy(0.0f);
    for (int i = 0; i < 400; ++i) {
        engine.step(0.02f);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, engine.filteredEnergy());
    for (uint8_t i = 0; i < kJointCount; ++i) {
        TEST_ASSERT_FLOAT_WITHIN(0.02f, kIdlePose[i], engine.pose()[i]);
    }

    engine.setTargetEnergy(kEnergy43);
    engine.setBpm(0.0f);
    for (int i = 0; i < 200; ++i) {
        engine.step(0.02f);
    }
    float before[kJointCount];
    for (uint8_t i = 0; i < kJointCount; ++i) {
        before[i] = engine.pose()[i];
    }
    engine.setStyle(DanceStyle::Robot);
    engine.step(0.01f);
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const float delta = engine.pose()[i] - before[i];
        TEST_ASSERT_FLOAT_WITHIN(0.00005f, (engine.target()[i] - before[i]) * 0.07f, delta);
        TEST_ASSERT_TRUE(std::fabs(delta) < 0.2f);
    }
}

void test_resume_starts_from_the_last_command() {
    DanceEngine engine;
    DanceParameters params = referencePoint(DanceStyle::Groove);
    params.bpm = 0.0f;
    params.targetEnergy = 0.0f;
    engine.reset(params);
    const float before = engine.theta();
    const float held[kJointCount] = {0.2f, 0.3f, 0.4f, -0.2f, 0.1f};
    engine.resumeFrom(held);
    expectPose(engine.pose(), held);
    engine.step(0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, before, engine.theta());
    for (uint8_t i = 0; i < kJointCount; ++i) {
        const float expected = held[i] + (kIdlePose[i] - held[i]) * 0.07f;
        TEST_ASSERT_FLOAT_WITHIN(0.00001f, expected, engine.pose()[i]);
    }
}

void test_phase_correction_does_not_snap_to_the_beat() {
    DanceEngine engine;
    engine.reset(referencePoint(DanceStyle::Groove));
    engine.correctPhase(3.14159265f, 1.0f, 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.06283185f, engine.theta());
    const float held = engine.theta();
    engine.correctPhase(std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.01f);
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, held, engine.theta());
}

void test_safety_clamps_panel_roll_and_limits_speed() {
    DanceParameters params = referencePoint(DanceStyle::Groove);
    params.wristRollAmplitude = kReferenceWristRollAmplitude;
    const float theta = 0.34159265f;
    float raw[kJointCount];
    evaluateReferenceTargets(theta, 1.0f, params, raw);
    TEST_ASSERT_TRUE(raw[4] > 1.2f);

    AppConfig config = ConfigurationManager::makeDefaults();
    config.joints[0].maxVelocity = 1.0f;
    config.joints[0].maxAcceleration = 1000.0f;
    config.joints[4].maxVelocity = 100.0f;
    config.joints[4].maxAcceleration = 1000.0f;
    JointSafetyManager safety;
    safety.reset(config.joints);
    bool enable[kJointCount] = {true, true, true, true, true};
    const SafetyOutput out = safety.step(raw, enable, 0.05f);
    TEST_ASSERT_FLOAT_WITHIN(0.002f, 0.05f, out.joints[0].virtualRad);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, config.joints[4].maxAngle, out.joints[4].virtualRad);
    TEST_ASSERT_TRUE(allFinite(raw));
}

void test_steps_stay_finite_and_track_seed_is_stable() {
    const float timesteps[] = {0.001f, 0.01f, 0.05f};
    float previousTheta = 0.0f;
    for (float dt : timesteps) {
        DanceEngine engine;
        engine.reset(referencePoint(DanceStyle::Wave));
        engine.setBpm(std::numeric_limits<float>::quiet_NaN());
        TEST_ASSERT_FLOAT_WITHIN(0.0001f, 124.0f, engine.parameters().bpm);
        engine.step(0.0f);
        TEST_ASSERT_FLOAT_WITHIN(0.000001f, 0.0f, engine.theta());
        engine.setBpm(124.0f);
        engine.step(dt);
        TEST_ASSERT_TRUE(engine.theta() > previousTheta);
        previousTheta = engine.theta();
        TEST_ASSERT_TRUE(allFinite(engine.pose()));
        TEST_ASSERT_TRUE(allFinite(engine.target()));
    }
    TEST_ASSERT_EQUAL_UINT32(trackChoreographySeed("spotify:track:abc"),
                             trackChoreographySeed("spotify:track:abc"));
    TEST_ASSERT_NOT_EQUAL(trackChoreographySeed("spotify:track:abc"),
                          trackChoreographySeed("spotify:track:xyz"));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_reference_equations_at_the_specified_point);
    RUN_TEST(test_elbow_dance_stays_within_twenty_degrees_back);
    RUN_TEST(test_zero_energy_is_the_idle_pose);
    RUN_TEST(test_phase_stays_continuous_when_bpm_changes);
    RUN_TEST(test_energy_and_pose_filters_follow_the_simulation);
    RUN_TEST(test_rest_returns_progressively_and_style_change_does_not_jump);
    RUN_TEST(test_resume_starts_from_the_last_command);
    RUN_TEST(test_phase_correction_does_not_snap_to_the_beat);
    RUN_TEST(test_safety_clamps_panel_roll_and_limits_speed);
    RUN_TEST(test_steps_stay_finite_and_track_seed_is_stable);
    return UNITY_END();
}
