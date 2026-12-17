#include "display/frame.hpp"
#include "display/matrix_map.hpp"

#include <unity.h>

using namespace dancing;

namespace {

MatrixConfig matrix() {
    return MatrixConfig{};
}

int lit(const Rgb* pixels, int count) {
    int n = 0;
    for (int i = 0; i < count; ++i) {
        if (pixels[i].r || pixels[i].g || pixels[i].b) {
            ++n;
        }
    }
    return n;
}

}  // namespace

void test_serpentine_map_and_panel_roll_is_ignored() {
    const MatrixConfig cfg = matrix();
    int physical = -1;
    TEST_ASSERT_TRUE(mapLogicalToPhysical(cfg, 0, false, 1.2f, physical));
    TEST_ASSERT_EQUAL_INT(0, physical);
    TEST_ASSERT_TRUE(mapLogicalToPhysical(cfg, 9, false, 0.0f, physical));
    TEST_ASSERT_EQUAL_INT(14, physical);
    int compensated = -1;
    TEST_ASSERT_TRUE(mapLogicalToPhysical(cfg, 9, true, 1.2f, compensated));
    TEST_ASSERT_EQUAL_INT(physical, compensated);
}

void test_reference_faces_stay_inside_the_logical_matrix() {
    int count = 0;
    const uint8_t* happy = happyFaceIndices(count);
    TEST_ASSERT_EQUAL_INT(10, count);
    const uint8_t* sleeping = sleepingFaceIndices(count);
    TEST_ASSERT_EQUAL_INT(8, count);
    const uint8_t* blinking = blinkingFaceIndices(count);
    TEST_ASSERT_EQUAL_INT(10, count);
    Rgb frame[64];
    renderLogical(MatrixAnimation::Happy, 0.0f, DanceStyle::Groove, nullptr, frame, 64);
    for (int i = 0; i < 10; ++i) {
        TEST_ASSERT_TRUE(happy[i] < 64);
        TEST_ASSERT_TRUE(frame[happy[i]].b > 0 || frame[happy[i]].g > 0);
    }
    Rgb sleepLater[64];
    renderLogical(MatrixAnimation::Sleep, 0.0f, DanceStyle::Groove, nullptr, frame, 64);
    renderLogical(MatrixAnimation::Sleep, 0.5f, DanceStyle::Groove, nullptr, sleepLater, 64);
    TEST_ASSERT_EQUAL_INT(8, lit(frame, 64));
    TEST_ASSERT_TRUE(frame[sleeping[0]].b > 0);
    TEST_ASSERT_EQUAL_UINT8(0, frame[1].r);
    TEST_ASSERT_EQUAL_UINT8(0, frame[1].g);
    TEST_ASSERT_EQUAL_UINT8(0, frame[1].b);
    for (int i = 0; i < 64; ++i) {
        TEST_ASSERT_EQUAL_UINT8(frame[i].r, sleepLater[i].r);
        TEST_ASSERT_EQUAL_UINT8(frame[i].g, sleepLater[i].g);
        TEST_ASSERT_EQUAL_UINT8(frame[i].b, sleepLater[i].b);
    }
    renderLogical(MatrixAnimation::Rest, 0.0f, DanceStyle::Groove, nullptr, frame, 64);
    TEST_ASSERT_TRUE(frame[1].b > 0);
    renderLogical(MatrixAnimation::Rest, 0.5f, DanceStyle::Groove, nullptr, frame, 64);
    TEST_ASSERT_TRUE(frame[sleeping[0]].b > 0);
    TEST_ASSERT_TRUE(frame[4].b > 0);
    TEST_ASSERT_EQUAL(MatrixAnimation::Rest, animationForState(RobotState::ReturningToIdle, 3.0f));
    renderLogical(MatrixAnimation::Blink, 0.0f, DanceStyle::Robot, nullptr, frame, 64);
    TEST_ASSERT_TRUE(frame[blinking[0]].r > frame[blinking[0]].b);
    (void)sleeping;
}

void test_style_hues_brightness_and_current() {
    const Rgb red = hsvToRgb(0.0f, 1.0f, 1.0f);
    TEST_ASSERT_EQUAL_UINT8(255, red.r);
    TEST_ASSERT_EQUAL_UINT8(0, red.g);
    const Rgb groove = styleColor(DanceStyle::Groove, 1.0f);
    const Rgb robot = styleColor(DanceStyle::Robot, 1.0f);
    const Rgb wave = styleColor(DanceStyle::Wave, 1.0f);
    TEST_ASSERT_TRUE(groove.b > groove.r);
    TEST_ASSERT_TRUE(robot.r > robot.b);
    TEST_ASSERT_TRUE(wave.b > wave.g);

    Rgb pixel{200, 0, 0};
    scaleBrightness(&pixel, 1, 25);
    TEST_ASSERT_EQUAL_UINT8(50, pixel.r);

    Rgb white{255, 255, 255};
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 60.0f, estimatedCurrentMa(&white, 1));
    Rgb many[10];
    for (int i = 0; i < 10; ++i) {
        many[i] = Rgb{255, 255, 255};
    }
    limitCurrent(many, 10, 60.0f);
    TEST_ASSERT_TRUE(estimatedCurrentMa(many, 10) <= 60.5f);
}

void test_startup_grows_and_blend_is_continuous() {
    Rgb frame[64];
    renderLogical(MatrixAnimation::Startup, 0.0f, DanceStyle::Groove, nullptr, frame, 64);
    TEST_ASSERT_EQUAL_INT(0, lit(frame, 64));
    renderLogical(MatrixAnimation::Startup, 1.0f, DanceStyle::Groove, nullptr, frame, 64);
    TEST_ASSERT_EQUAL_INT(64, lit(frame, 64));

    Rgb from{0, 0, 0};
    Rgb to{100, 0, 0};
    Rgb mid{};
    blendFrames(&from, &to, 1, 0.0f, &mid);
    TEST_ASSERT_EQUAL_UINT8(0, mid.r);
    blendFrames(&from, &to, 1, 1.0f, &mid);
    TEST_ASSERT_EQUAL_UINT8(100, mid.r);
}

void test_equalizer_uses_eight_bands_and_state_picks_the_face() {
    float bands[8] = {0, 0, 0, 0, 0, 0, 0, 1};
    Rgb frame[64];
    renderLogical(MatrixAnimation::Equalizer, 0.0f, DanceStyle::Wave, bands, frame, 64);
    TEST_ASSERT_TRUE(lit(frame, 64) >= 7);
    TEST_ASSERT_EQUAL_UINT8(0, frame[0].r);
    renderLogical(MatrixAnimation::Equalizer, 0.0f, DanceStyle::Wave, bands, frame, 64, 0.0f);
    TEST_ASSERT_TRUE(frame[63].r > frame[63].b);
    renderLogical(MatrixAnimation::Equalizer, 0.0f, DanceStyle::Wave, bands, frame, 64, 240.0f);
    TEST_ASSERT_TRUE(frame[63].b > frame[63].r);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 220.0f, approachHue(200.0f, 240.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 190.0f, styleHue(DanceStyle::Groove));
    TEST_ASSERT_EQUAL(MatrixAnimation::Startup, animationForState(RobotState::Idle, 0.2f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Sleep, animationForState(RobotState::Idle, 2.0f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Sleep, animationForState(RobotState::Idle, 4.05f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Sleep, animationForState(RobotState::Idle, 8.0f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Error, animationForState(RobotState::Fault, 0.1f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Happy, animationForState(RobotState::Dancing, 3.0f));
    TEST_ASSERT_EQUAL(MatrixAnimation::Wifi, animationForState(RobotState::WifiSetup, 2.0f));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_serpentine_map_and_panel_roll_is_ignored);
    RUN_TEST(test_reference_faces_stay_inside_the_logical_matrix);
    RUN_TEST(test_style_hues_brightness_and_current);
    RUN_TEST(test_startup_grows_and_blend_is_continuous);
    RUN_TEST(test_equalizer_uses_eight_bands_and_state_picks_the_face);
    return UNITY_END();
}
