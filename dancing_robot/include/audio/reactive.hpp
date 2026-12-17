#pragma once

#include "config/types.hpp"

#include <cstddef>
#include <cstdint>

// Couche facultative. Sans paquet récent et fiable, alpha reste 0 et
// mixHead rend la consigne procédurale telle quelle.

namespace dancing {

constexpr size_t kAudioPacketBytes = 52;

struct AudioPacket {
    uint8_t flags = 0;
    uint32_t sequence = 0;
    uint32_t timeMs = 0;
    float beatPhase = 0.0f;
    uint16_t beatPeriodMs = 0;
    float confidence = 0.0f;
    float low = 0.0f;
    float mid = 0.0f;
    float high = 0.0f;
    float loudness = 0.0f;
    float flux = 0.0f;
    float onset = 0.0f;
    int16_t predictMs = -1;
};

struct ReactiveView {
    float alpha = 0.0f;
    float wristRad = 0.0f;
    float panelRad = 0.0f;
    float ledGain = 1.0f;
    float ledAccent = 0.0f;
    float ledLow = 0.0f;
    float ledMid = 0.0f;
    float ledHigh = 0.0f;
    bool ledLive = false;
    bool fresh = false;
    uint32_t sequence = 0;
    uint32_t ageMs = 0;
    float confidence = 0.0f;
};

bool parseAudioPacket(const uint8_t* data, size_t length, AudioPacket& out);

// q_head = q_procedural quand alpha vaut 0, y compris si q_audio n'est pas fini.
float mixHead(float procedural, float alpha, float audio);

// Huit colonnes de l'égaliseur existant, dérivées des énergies reçues.
void audioEqualizerBands(float low, float mid, float high, float accent, float bands[8]);

void reactiveReset();
void reactiveSetConfig(const AudioReactiveConfig& config);
void reactiveNoteDancing(bool dancing);
uint16_t reactivePort();
bool reactiveIngest(const uint8_t* data, size_t length, uint32_t nowMs);
void reactiveAdvance(uint32_t nowMs, float dtSeconds, ReactiveView& out);
ReactiveView reactiveView();

}  // namespace dancing
