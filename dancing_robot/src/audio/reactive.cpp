#include "audio/reactive.hpp"

#include <cmath>
#include <cstring>

#if defined(ARDUINO)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#else
#include <mutex>
#endif

namespace dancing {
namespace {

constexpr float kTwoPi = 6.2831853f;
constexpr float kHeadLimitRad = 0.22f;
constexpr uint8_t kFlagOnset = 0x01u;

#if defined(ARDUINO)
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;

struct Lock {
    Lock() { portENTER_CRITICAL(&gMux); }
    ~Lock() { portEXIT_CRITICAL(&gMux); }
};
#else
std::mutex gMux;

struct Lock {
    Lock() { gMux.lock(); }
    ~Lock() { gMux.unlock(); }
};
#endif

float readF32(const uint8_t* data) {
    float value = 0.0f;
    std::memcpy(&value, data, sizeof(value));
    return value;
}

uint16_t readU16(const uint8_t* data) {
    return static_cast<uint16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8));
}

uint32_t readU32(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) | (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) | (static_cast<uint32_t>(data[3]) << 24);
}

bool unit(float value) {
    return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
}

float wrap01(float phase) {
    if (!std::isfinite(phase)) {
        return 0.0f;
    }
    phase = phase - std::floor(phase);
    if (phase < 0.0f) {
        phase += 1.0f;
    }
    return phase;
}

float clampHead(float radians) {
    if (radians > kHeadLimitRad) {
        return kHeadLimitRad;
    }
    if (radians < -kHeadLimitRad) {
        return -kHeadLimitRad;
    }
    return radians;
}

float compensatedPhase(const AudioPacket& packet, int latencyMs) {
    float phase = wrap01(packet.beatPhase);
    if (packet.beatPeriodMs < 200 || packet.beatPeriodMs > 2000) {
        return phase;
    }
    const float period = static_cast<float>(packet.beatPeriodMs);
    phase = wrap01(phase + static_cast<float>(latencyMs) / period);
    if (packet.predictMs >= 0 && packet.confidence >= 0.55f) {
        float predicted = wrap01(1.0f - static_cast<float>(packet.predictMs) / period);
        float delta = predicted - phase;
        if (delta > 0.5f) {
            delta -= 1.0f;
        } else if (delta < -0.5f) {
            delta += 1.0f;
        }
        phase = wrap01(phase + delta * 0.35f);
    }
    return phase;
}

struct Store {
    AudioReactiveConfig cfg{};
    AudioPacket packet{};
    bool have = false;
    bool dancing = false;
    bool ledTracking = false;
    bool ledGate = false;
    uint32_t ledLowSinceMs = 0;
    uint32_t lastRxMs = 0;
    uint32_t lastSequence = 0;
    float alpha = 0.0f;
    float smoothLow = 0.0f;
    float smoothMid = 0.0f;
    float smoothHigh = 0.0f;
    float smoothLoud = 0.0f;
    float accentEnv = 0.0f;
    ReactiveView view{};
};

void follow(float& state, float target, float dtSeconds, float ratePerSec) {
    float step = dtSeconds * ratePerSec;
    if (step < 0.0f) {
        step = 0.0f;
    }
    if (step > 1.0f) {
        step = 1.0f;
    }
    state += (target - state) * step;
}

Store g;

float onsetOf(const AudioPacket& packet) {
    float onset = packet.onset;
    if ((packet.flags & kFlagOnset) != 0 && onset < 0.6f) {
        onset = 0.6f;
    }
    return onset;
}

void fillOffsets(const AudioPacket& packet, const AudioReactiveConfig& cfg, float& wrist, float& panel) {
    const float onset = onsetOf(packet);
    const float wristPhase = compensatedPhase(packet, cfg.latencyMs + cfg.wristLatencyMs);
    const float panelPhase = compensatedPhase(packet, cfg.latencyMs + cfg.panelLatencyMs);
    const float bass = 0.35f + 0.65f * packet.low;
    const float treble = 0.35f + 0.65f * packet.high;
    wrist = clampHead(0.12f * std::cos(wristPhase * kTwoPi) * bass +
                      0.07f * onset * (0.4f + 0.6f * packet.flux));
    panel = clampHead(0.09f * std::sin(panelPhase * kTwoPi) * treble + 0.05f * onset * packet.mid);
}

}  // namespace

bool parseAudioPacket(const uint8_t* data, size_t length, AudioPacket& out) {
    if (data == nullptr || length < kAudioPacketBytes) {
        return false;
    }
    if (data[0] != 'D' || data[1] != 'B' || data[2] != 'A' || data[3] != 'R' || data[4] != 1u) {
        return false;
    }
    AudioPacket packet;
    packet.flags = data[5];
    packet.sequence = readU32(data + 8);
    packet.timeMs = readU32(data + 12);
    packet.beatPhase = readF32(data + 16);
    packet.beatPeriodMs = readU16(data + 20);
    const uint16_t confidenceMilli = readU16(data + 22);
    packet.low = readF32(data + 24);
    packet.mid = readF32(data + 28);
    packet.high = readF32(data + 32);
    packet.loudness = readF32(data + 36);
    packet.flux = readF32(data + 40);
    packet.onset = readF32(data + 44);
    packet.predictMs = static_cast<int16_t>(readU16(data + 48));
    if (!std::isfinite(packet.beatPhase) || packet.beatPhase < 0.0f || packet.beatPhase > 1.0f) {
        return false;
    }
    const bool periodKnown = packet.beatPeriodMs == 0 ||
                             (packet.beatPeriodMs >= 200 && packet.beatPeriodMs <= 2000);
    if (!periodKnown || confidenceMilli > 1000u) {
        return false;
    }
    packet.confidence = static_cast<float>(confidenceMilli) / 1000.0f;
    if (!unit(packet.low) || !unit(packet.mid) || !unit(packet.high) || !unit(packet.loudness) ||
        !unit(packet.flux) || !unit(packet.onset)) {
        return false;
    }
    if (packet.predictMs < -1 || packet.predictMs > 4000) {
        return false;
    }
    out = packet;
    return true;
}

void audioEqualizerBands(float low, float mid, float high, float accent, float bands[8]) {
    if (bands == nullptr) {
        return;
    }
    const auto unit = [](float value) {
        if (value < 0.0f) {
            return 0.0f;
        }
        if (value > 1.0f) {
            return 1.0f;
        }
        return value;
    };
    low = unit(low);
    mid = unit(mid);
    high = unit(high);
    accent = unit(accent);
    // Colonnes plus séparées : les mélanges croisés étaient trop proches
    // et allumaient presque tout le panneau.
    float column[8] = {
        low,
        low * 0.55f + mid * 0.10f,
        low * 0.10f + mid * 0.75f,
        mid,
        mid * 0.55f + high * 0.10f,
        mid * 0.10f + high * 0.75f,
        high,
        high * (0.40f + 0.60f * accent),
    };
    float lo = column[0];
    float hi = column[0];
    for (int i = 1; i < 8; ++i) {
        if (column[i] < lo) {
            lo = column[i];
        }
        if (column[i] > hi) {
            hi = column[i];
        }
    }
    const float span = hi - lo;
    const float floor = 0.12f;
    for (int i = 0; i < 8; ++i) {
        float v = column[i];
        if (span > 0.06f) {
            v = (column[i] - lo) / span;
            v = v * v;
            v = hi * (0.05f + 0.95f * v);
        } else {
            // Spectre plat : silhouette fixe pour garder des pics et des creux.
            static const float dip[8] = {0.95f, 0.28f, 0.70f, 0.18f, 0.88f, 0.22f, 0.75f, 0.40f};
            v = hi * dip[i];
            v = v * v;
        }
        bands[i] = floor + (1.0f - floor) * unit(v);
    }
}

float mixHead(float procedural, float alpha, float audio) {
    if (!(alpha > 0.0f) || !std::isfinite(audio) || !std::isfinite(procedural)) {
        return procedural;
    }
    return procedural + alpha * audio;
}

void reactiveReset() {
    Lock lock;
    g = Store{};
    g.view.ledGain = 1.0f;
}

void reactiveSetConfig(const AudioReactiveConfig& config) {
    Lock lock;
    g.cfg = config;
}

void reactiveNoteDancing(bool dancing) {
    Lock lock;
    g.dancing = dancing;
}

uint16_t reactivePort() {
    Lock lock;
    return g.cfg.port == 0 ? static_cast<uint16_t>(4210) : g.cfg.port;
}

bool reactiveIngest(const uint8_t* data, size_t length, uint32_t nowMs) {
    AudioPacket packet;
    if (!parseAudioPacket(data, length, packet)) {
        return false;
    }
    Lock lock;
    if (g.have && packet.sequence <= g.lastSequence) {
        const uint32_t age = nowMs - g.lastRxMs;
        if (age < static_cast<uint32_t>(g.cfg.staleMs) * 2u) {
            return false;
        }
    }
    g.packet = packet;
    g.have = true;
    g.lastSequence = packet.sequence;
    g.lastRxMs = nowMs;
    return true;
}

void reactiveAdvance(uint32_t nowMs, float dtSeconds, ReactiveView& out) {
    Lock lock;
    if (!(dtSeconds > 0.0f) || dtSeconds > 0.05f) {
        dtSeconds = 0.01f;
    }
    const uint32_t age = g.have ? nowMs - g.lastRxMs : 0u;
    const bool recent = g.have && age <= g.cfg.staleMs;
    const bool reliable = recent && g.packet.confidence >= g.cfg.minConfidence;
    // Porte des LEDs à hystérésis : la confiance d'un paquet à l'autre oscille autour du
    // seuil. Elle s'ouvre dès qu'elle atteint le seuil, et ne se ferme qu'après une chute
    // nette maintenue 250 ms. Sans cela, l'égaliseur bascule entre le PC et la sinusoïde
    // interne à chaque paquet.
    if (!recent) {
        g.ledGate = false;
        g.ledLowSinceMs = 0;
    } else if (g.packet.confidence >= g.cfg.minConfidence) {
        g.ledGate = true;
        g.ledLowSinceMs = 0;
    } else if (g.packet.confidence < g.cfg.minConfidence - 0.10f) {
        if (g.ledLowSinceMs == 0u) {
            g.ledLowSinceMs = nowMs == 0u ? 1u : nowMs;
        } else if (nowMs - g.ledLowSinceMs >= 250u) {
            g.ledGate = false;
        }
    } else {
        g.ledLowSinceMs = 0;
    }
    const bool ledReliable = recent && g.ledGate;
    float freshness = 0.0f;
    if (reliable && g.cfg.staleMs > 0) {
        const uint32_t half = g.cfg.staleMs / 2u;
        if (age <= half) {
            freshness = 1.0f;
        } else {
            freshness = 1.0f - static_cast<float>(age - half) / static_cast<float>(g.cfg.staleMs - half);
        }
    }
    float ledFreshness = 0.0f;
    if (ledReliable && g.cfg.staleMs > 0) {
        const uint32_t half = g.cfg.staleMs / 2u;
        if (age <= half) {
            ledFreshness = 1.0f;
        } else {
            ledFreshness = 1.0f - static_cast<float>(age - half) / static_cast<float>(g.cfg.staleMs - half);
        }
    }
    float target = 0.0f;
    if (reliable && g.cfg.motionEnabled) {
        target = g.packet.confidence;
        if (target > g.cfg.maxAlpha) {
            target = g.cfg.maxAlpha;
        }
        target *= freshness;
    }
    const float fadeMs = target >= g.alpha ? static_cast<float>(g.cfg.fadeInMs)
                                           : static_cast<float>(g.cfg.fadeOutMs);
    const float step = dtSeconds * 1000.0f / (fadeMs < 1.0f ? 1.0f : fadeMs);
    if (target > g.alpha) {
        g.alpha = g.alpha + step;
        if (g.alpha > target) {
            g.alpha = target;
        }
    } else {
        g.alpha = g.alpha - step;
        if (g.alpha < target) {
            g.alpha = target;
        }
    }
    if (g.alpha < 0.0005f) {
        g.alpha = 0.0f;
    }

    float wrist = 0.0f;
    float panel = 0.0f;
    if (g.have) {
        fillOffsets(g.packet, g.cfg, wrist, panel);
    }
    float ledGain = 1.0f;
    float ledAccent = 0.0f;
    bool ledLive = false;
    if (g.cfg.ledEnabled && ledReliable && g.dancing) {
        if (!g.ledTracking) {
            g.smoothLow = g.packet.low;
            g.smoothMid = g.packet.mid;
            g.smoothHigh = g.packet.high;
            g.smoothLoud = g.packet.loudness;
            g.accentEnv = 0.0f;
            g.ledTracking = true;
        }
        // Les énergies brutes sautent à chaque fenêtre de 11 ms. Un suivi lent
        // évite qu'une LED de frontière s'allume et s'éteigne à chaque trame.
        follow(g.smoothLow, g.packet.low, dtSeconds, 4.0f);
        follow(g.smoothMid, g.packet.mid, dtSeconds, 4.0f);
        follow(g.smoothHigh, g.packet.high, dtSeconds, 4.0f);
        follow(g.smoothLoud, g.packet.loudness, dtSeconds, 4.0f);
        const float phase = compensatedPhase(g.packet, g.cfg.latencyMs);
        float beat = std::cos(phase * kTwoPi);
        if (beat < 0.0f) {
            beat = 0.0f;
        }
        const float onset = onsetOf(g.packet);
        const float hit = beat > onset ? beat : onset;
        if (hit > g.accentEnv) {
            g.accentEnv = hit;
        } else {
            follow(g.accentEnv, hit, dtSeconds, 4.0f);
        }
        ledAccent = g.accentEnv * ledFreshness;
        float shaped = 0.94f + 0.16f * g.smoothLoud + 0.22f * ledAccent;
        if (shaped > 1.40f) {
            shaped = 1.40f;
        }
        ledGain = 1.0f + (shaped - 1.0f) * ledFreshness;
        ledLive = ledFreshness > 0.0f;
    } else if (!g.cfg.ledEnabled || !g.dancing) {
        g.ledTracking = false;
    }

    g.view.alpha = g.alpha;
    g.view.wristRad = wrist;
    g.view.panelRad = panel;
    g.view.ledGain = ledGain;
    g.view.ledAccent = ledLive ? ledAccent : 0.0f;
    g.view.ledLow = ledLive ? g.smoothLow : 0.0f;
    g.view.ledMid = ledLive ? g.smoothMid : 0.0f;
    g.view.ledHigh = ledLive ? g.smoothHigh : 0.0f;
    g.view.ledLive = ledLive;
    g.view.fresh = reliable;
    g.view.sequence = g.have ? g.packet.sequence : 0u;
    g.view.ageMs = g.have ? age : 0u;
    g.view.confidence = g.have ? g.packet.confidence : 0.0f;
    out = g.view;
}

ReactiveView reactiveView() {
    Lock lock;
    return g.view;
}

}  // namespace dancing
