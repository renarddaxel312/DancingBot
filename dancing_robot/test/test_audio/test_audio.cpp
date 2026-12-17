#include "audio/reactive.hpp"

#include <cmath>
#include <cstring>
#include <limits>

#include <unity.h>

using namespace dancing;

namespace {

void putU16(uint8_t* dst, uint16_t value) {
    dst[0] = static_cast<uint8_t>(value);
    dst[1] = static_cast<uint8_t>(value >> 8);
}

void putU32(uint8_t* dst, uint32_t value) {
    dst[0] = static_cast<uint8_t>(value);
    dst[1] = static_cast<uint8_t>(value >> 8);
    dst[2] = static_cast<uint8_t>(value >> 16);
    dst[3] = static_cast<uint8_t>(value >> 24);
}

void putF32(uint8_t* dst, float value) {
    std::memcpy(dst, &value, sizeof(value));
}

void makePacket(uint8_t* dst, uint32_t sequence, float phase, float confidence, float low, float mid,
                float high, float loudness, float flux, float onset, int16_t predict, uint16_t period = 500) {
    std::memset(dst, 0, kAudioPacketBytes);
    dst[0] = 'D';
    dst[1] = 'B';
    dst[2] = 'A';
    dst[3] = 'R';
    dst[4] = 1;
    dst[5] = onset >= 0.6f ? 0x01u : 0u;
    putU32(dst + 8, sequence);
    putF32(dst + 16, phase);
    putU16(dst + 20, period);
    putU16(dst + 22, static_cast<uint16_t>(confidence * 1000.0f));
    putF32(dst + 24, low);
    putF32(dst + 28, mid);
    putF32(dst + 32, high);
    putF32(dst + 36, loudness);
    putF32(dst + 40, flux);
    putF32(dst + 44, onset);
    putU16(dst + 48, static_cast<uint16_t>(predict));
}

AudioReactiveConfig quietConfig() {
    AudioReactiveConfig cfg;
    cfg.latencyMs = 0;
    cfg.wristLatencyMs = 0;
    cfg.panelLatencyMs = 0;
    cfg.fadeInMs = 500;
    cfg.fadeOutMs = 100;
    cfg.staleMs = 200;
    cfg.minConfidence = 0.40f;
    cfg.maxAlpha = 0.80f;
    cfg.motionEnabled = true;
    cfg.ledEnabled = false;
    return cfg;
}

void test_alpha_starts_at_zero_and_stays_there_without_a_pc() {
    reactiveReset();
    ReactiveView view;
    for (int i = 0; i < 200; ++i) {
        reactiveAdvance(static_cast<uint32_t>(i * 10), 0.01f, view);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, view.alpha);
    TEST_ASSERT_FALSE(view.fresh);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, view.ledGain);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.4f, mixHead(0.4f, view.alpha, 3.0f));
}

void test_invalid_packet_is_ignored() {
    reactiveReset();
    reactiveSetConfig(quietConfig());
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 1, 0.0f, 0.9f, 1.0f, 0.2f, 0.2f, 1.0f, 0.1f, 0.0f, -1);
    packet[0] = 'X';
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    packet[0] = 'D';
    packet[4] = 2;
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    packet[4] = 1;
    putF32(packet + 16, 1.4f);
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    putF32(packet + 16, 0.0f);
    putU16(packet + 22, 1001);
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    TEST_ASSERT_FALSE(reactiveIngest(packet, 8, 1000));
    putU16(packet + 22, 900);
    putF32(packet + 16, std::numeric_limits<float>::quiet_NaN());
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1000));

    makePacket(packet, 4, 0.0f, 0.9f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1);
    TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    ReactiveView view;
    reactiveAdvance(1000, 0.01f, view);
    makePacket(packet, 5, 0.0f, 0.9f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1);
    packet[3] = 'X';
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1080));
    reactiveAdvance(1080, 0.01f, view);
    TEST_ASSERT_EQUAL_UINT32(4u, view.sequence);
    TEST_ASSERT_EQUAL_UINT32(80u, view.ageMs);
}

void test_alpha_rises_and_falls_without_a_step() {
    reactiveReset();
    AudioReactiveConfig cfg = quietConfig();
    reactiveSetConfig(cfg);
    uint8_t packet[kAudioPacketBytes];
    ReactiveView view;
    uint32_t now = 1000;
    float previous = 0.0f;
    float maxRise = 0.0f;
    for (int i = 0; i < 80; ++i) {
        makePacket(packet, static_cast<uint32_t>(i + 1), 0.0f, 0.9f, 1.0f, 0.2f, 0.2f, 0.8f, 0.1f, 0.0f, -1);
        TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, now));
        reactiveAdvance(now, 0.01f, view);
        const float rise = view.alpha - previous;
        if (rise > maxRise) {
            maxRise = rise;
        }
        previous = view.alpha;
        now += 10;
    }
    TEST_ASSERT_TRUE(view.fresh);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.80f, view.alpha);
    TEST_ASSERT_TRUE(maxRise < 0.03f);

    previous = view.alpha;
    float maxDrop = 0.0f;
    for (int i = 0; i < 50; ++i) {
        reactiveAdvance(now, 0.01f, view);
        const float drop = previous - view.alpha;
        if (drop > maxDrop) {
            maxDrop = drop;
        }
        previous = view.alpha;
        now += 10;
    }
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, view.alpha);
    TEST_ASSERT_FALSE(view.fresh);
    TEST_ASSERT_TRUE(maxDrop < 0.12f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.25f, mixHead(0.25f, view.alpha, view.wristRad));
}

void test_low_confidence_and_motion_off_keep_alpha_at_zero() {
    reactiveReset();
    AudioReactiveConfig cfg = quietConfig();
    reactiveSetConfig(cfg);
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 1, 0.0f, 0.2f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1);
    TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, 10));
    ReactiveView view;
    reactiveAdvance(10, 0.01f, view);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, view.alpha);
    TEST_ASSERT_FALSE(view.fresh);

    makePacket(packet, 2, 0.0f, 0.9f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1);
    cfg.motionEnabled = false;
    cfg.ledEnabled = true;
    reactiveSetConfig(cfg);
    reactiveNoteDancing(true);
    TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, 20));
    reactiveAdvance(20, 0.01f, view);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, view.alpha);
    TEST_ASSERT_TRUE(view.ledGain > 1.05f);
    reactiveNoteDancing(false);
    reactiveAdvance(30, 0.01f, view);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, view.ledGain);
}

void test_dance_leds_follow_loudness_beats_and_bands() {
    reactiveReset();
    AudioReactiveConfig cfg = quietConfig();
    cfg.ledEnabled = true;
    reactiveSetConfig(cfg);
    reactiveNoteDancing(true);
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 1, 0.0f, 0.9f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, 100);
    ReactiveView beat;
    reactiveAdvance(100, 0.01f, beat);
    TEST_ASSERT_TRUE(beat.ledLive);
    TEST_ASSERT_TRUE(beat.ledGain > 1.15f);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 1.0f, beat.ledLow);

    uint32_t now = 110;
    ReactiveView quiet = beat;
    for (int i = 0; i < 40; ++i) {
        makePacket(packet, static_cast<uint32_t>(i + 2), 0.5f, 0.9f, 0.0f, 0.2f, 1.0f, 1.0f, 0.0f, 0.0f, -1);
        reactiveIngest(packet, kAudioPacketBytes, now);
        reactiveAdvance(now, 0.01f, quiet);
        now += 10;
    }
    TEST_ASSERT_TRUE(beat.ledGain > quiet.ledGain + 0.10f);
    TEST_ASSERT_TRUE(quiet.ledHigh > 0.7f);
    const float lowBeforeJump = quiet.ledLow;

    makePacket(packet, 80, 0.5f, 0.9f, 1.0f, 0.2f, 1.0f, 1.0f, 1.0f, 1.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, now);
    ReactiveView onset;
    reactiveAdvance(now, 0.01f, onset);
    TEST_ASSERT_TRUE(onset.ledGain > quiet.ledGain + 0.10f);
    TEST_ASSERT_TRUE(onset.ledLow < lowBeforeJump + 0.15f);

    float bands[8];
    audioEqualizerBands(0.0f, 0.2f, 1.0f, onset.ledAccent, bands);
    TEST_ASSERT_TRUE(bands[0] < 0.25f);
    TEST_ASSERT_TRUE(bands[6] > 0.70f);
    TEST_ASSERT_TRUE(bands[6] > bands[0] + 0.40f);
    float flat[8];
    audioEqualizerBands(0.6f, 0.6f, 0.6f, 0.0f, flat);
    float flatLo = flat[0];
    float flatHi = flat[0];
    for (int i = 1; i < 8; ++i) {
        if (flat[i] < flatLo) {
            flatLo = flat[i];
        }
        if (flat[i] > flatHi) {
            flatHi = flat[i];
        }
    }
    TEST_ASSERT_TRUE(flatHi > flatLo + 0.25f);
}

void test_led_gate_does_not_flicker_when_confidence_hovers_at_threshold() {
    reactiveReset();
    AudioReactiveConfig cfg = quietConfig();
    cfg.ledEnabled = true;
    reactiveSetConfig(cfg);
    reactiveNoteDancing(true);
    uint8_t packet[kAudioPacketBytes];
    uint32_t now = 100;
    bool sawOff = false;
    for (int i = 0; i < 200; ++i) {
        const float conf = (i % 2) ? 0.36f : 0.44f;
        makePacket(packet, static_cast<uint32_t>(i + 1), 0.5f, conf, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f, -1);
        reactiveIngest(packet, kAudioPacketBytes, now);
        ReactiveView view;
        reactiveAdvance(now, 0.01f, view);
        if (!view.ledLive) {
            sawOff = true;
        }
        now += 10;
    }
    TEST_ASSERT_FALSE(sawOff);

    ReactiveView dropped;
    for (int i = 0; i < 40; ++i) {
        makePacket(packet, static_cast<uint32_t>(300 + i), 0.5f, 0.1f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.0f, -1);
        reactiveIngest(packet, kAudioPacketBytes, now);
        reactiveAdvance(now, 0.01f, dropped);
        now += 10;
    }
    TEST_ASSERT_FALSE(dropped.ledLive);
}

void test_led_stays_unchanged_until_explicitly_enabled() {
    reactiveReset();
    AudioReactiveConfig cfg = quietConfig();
    cfg.ledEnabled = false;
    reactiveSetConfig(cfg);
    reactiveNoteDancing(true);
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 1, 0.0f, 0.95f, 0.2f, 0.2f, 0.2f, 1.0f, 0.2f, 0.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, 50);
    ReactiveView view;
    reactiveAdvance(50, 0.01f, view);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 1.0f, view.ledGain);
    TEST_ASSERT_FALSE(view.ledLive);
}

void test_head_follows_beat_onset_and_prediction_within_a_small_range() {
    reactiveReset();
    reactiveSetConfig(quietConfig());
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 1, 0.0f, 0.9f, 1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, 100);
    ReactiveView beat;
    reactiveAdvance(100, 0.01f, beat);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.12f, beat.wristRad);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, beat.panelRad);

    makePacket(packet, 2, 0.25f, 0.9f, 0.0f, 0.0f, 1.0f, 0.5f, 1.0f, 1.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, 110);
    ReactiveView onset;
    reactiveAdvance(110, 0.01f, onset);
    TEST_ASSERT_TRUE(onset.wristRad > 0.05f);
    TEST_ASSERT_TRUE(onset.panelRad > 0.08f);
    TEST_ASSERT_TRUE(std::fabs(onset.wristRad) <= 0.22f);
    TEST_ASSERT_TRUE(std::fabs(onset.panelRad) <= 0.22f);

    makePacket(packet, 3, 0.25f, 0.9f, 1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, -1);
    reactiveIngest(packet, kAudioPacketBytes, 120);
    ReactiveView plain;
    reactiveAdvance(120, 0.01f, plain);
    makePacket(packet, 4, 0.25f, 0.9f, 1.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0);
    reactiveIngest(packet, kAudioPacketBytes, 130);
    ReactiveView predicted;
    reactiveAdvance(130, 0.01f, predicted);
    TEST_ASSERT_TRUE(predicted.wristRad > plain.wristRad + 0.02f);
}

void test_old_sequence_is_dropped_until_the_stream_goes_quiet() {
    reactiveReset();
    reactiveSetConfig(quietConfig());
    uint8_t packet[kAudioPacketBytes];
    makePacket(packet, 8, 0.1f, 0.9f, 0.5f, 0.5f, 0.5f, 0.5f, 0.1f, 0.0f, -1);
    TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, 1000));
    makePacket(packet, 7, 0.2f, 0.9f, 0.5f, 0.5f, 0.5f, 0.5f, 0.1f, 0.0f, -1);
    TEST_ASSERT_FALSE(reactiveIngest(packet, kAudioPacketBytes, 1020));
    ReactiveView view;
    reactiveAdvance(1020, 0.01f, view);
    TEST_ASSERT_EQUAL_UINT32(8u, view.sequence);

    makePacket(packet, 1, 0.0f, 0.9f, 0.5f, 0.5f, 0.5f, 0.5f, 0.1f, 0.0f, -1);
    TEST_ASSERT_TRUE(reactiveIngest(packet, kAudioPacketBytes, 1000 + 500));
    reactiveAdvance(1500, 0.01f, view);
    TEST_ASSERT_EQUAL_UINT32(1u, view.sequence);
}

void test_nan_audio_term_does_not_replace_the_procedural_pose() {
    const float procedural = -0.45f;
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, procedural,
                             mixHead(procedural, 0.0f, std::numeric_limits<float>::quiet_NaN()));
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, procedural, mixHead(procedural, 0.0f, 0.2f));
    TEST_ASSERT_FLOAT_WITHIN(0.000001f, procedural + 0.1f, mixHead(procedural, 0.5f, 0.2f));
}

}  // namespace

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_alpha_starts_at_zero_and_stays_there_without_a_pc);
    RUN_TEST(test_invalid_packet_is_ignored);
    RUN_TEST(test_alpha_rises_and_falls_without_a_step);
    RUN_TEST(test_low_confidence_and_motion_off_keep_alpha_at_zero);
    RUN_TEST(test_led_stays_unchanged_until_explicitly_enabled);
    RUN_TEST(test_dance_leds_follow_loudness_beats_and_bands);
    RUN_TEST(test_led_gate_does_not_flicker_when_confidence_hovers_at_threshold);
    RUN_TEST(test_head_follows_beat_onset_and_prediction_within_a_small_range);
    RUN_TEST(test_old_sequence_is_dropped_until_the_stream_goes_quiet);
    RUN_TEST(test_nan_audio_term_does_not_replace_the_procedural_pose);
    return UNITY_END();
}
