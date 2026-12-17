#include "display/frame.hpp"

#include <cmath>

namespace dancing {
namespace {

constexpr uint8_t kHappy[] = {9, 14, 17, 22, 41, 46, 50, 51, 52, 53};
constexpr uint8_t kSleeping[] = {17, 18, 19, 21, 22, 23, 43, 44};
constexpr uint8_t kBlinking[] = {17, 18, 21, 22, 41, 46, 50, 51, 52, 53};
constexpr uint8_t kHeart[] = {2,  3,  5,  6,  8,  9,  10, 11, 12, 13, 14, 16, 17, 18, 19,
                              20, 21, 22, 25, 26, 27, 28, 29, 35, 36, 44};
constexpr uint8_t kNote[] = {10, 18, 26, 34, 40, 41, 42, 48, 49, 50};
constexpr uint8_t kError[] = {0, 7, 9, 14, 18, 21, 27, 28, 35, 36, 42, 45, 49, 54, 56, 63};

float wrapHue(float hue) {
    while (hue < 0.0f) {
        hue += 360.0f;
    }
    while (hue >= 360.0f) {
        hue -= 360.0f;
    }
    return hue;
}

uint8_t channel(float value) {
    if (value <= 0.0f) {
        return 0;
    }
    if (value >= 1.0f) {
        return 255;
    }
    return static_cast<uint8_t>(value * 255.0f + 0.5f);
}

void paintRange(Rgb* pixels, int count, int first, int last, Rgb color) {
    if (first < 0) {
        first = 0;
    }
    if (last > count) {
        last = count;
    }
    for (int i = first; i < last; ++i) {
        pixels[i] = color;
    }
}

}  // namespace

Rgb hsvToRgb(float hueDeg, float saturation, float value) {
    const float h = wrapHue(hueDeg) / 60.0f;
    const int sector = static_cast<int>(h);
    const float f = h - static_cast<float>(sector);
    const float p = value * (1.0f - saturation);
    const float q = value * (1.0f - saturation * f);
    const float t = value * (1.0f - saturation * (1.0f - f));
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    switch (sector) {
        case 0:
            r = value;
            g = t;
            b = p;
            break;
        case 1:
            r = q;
            g = value;
            b = p;
            break;
        case 2:
            r = p;
            g = value;
            b = t;
            break;
        case 3:
            r = p;
            g = q;
            b = value;
            break;
        case 4:
            r = t;
            g = p;
            b = value;
            break;
        default:
            r = value;
            g = p;
            b = q;
            break;
    }
    return Rgb{channel(r), channel(g), channel(b)};
}

float styleHue(DanceStyle style) {
    if (style == DanceStyle::Robot) {
        return 35.0f;
    }
    if (style == DanceStyle::Wave) {
        return 280.0f;
    }
    return 190.0f;
}

Rgb styleColor(DanceStyle style, float value) {
    return hsvToRgb(styleHue(style), 1.0f, value);
}

float approachHue(float current, float target, float maxStep) {
    float delta = wrapHue(target) - wrapHue(current);
    if (delta > 180.0f) {
        delta -= 360.0f;
    } else if (delta < -180.0f) {
        delta += 360.0f;
    }
    if (!(maxStep > 0.0f)) {
        return wrapHue(current);
    }
    if (delta > maxStep) {
        delta = maxStep;
    } else if (delta < -maxStep) {
        delta = -maxStep;
    }
    return wrapHue(current + delta);
}

void clearFrame(Rgb* pixels, int count) {
    for (int i = 0; i < count; ++i) {
        pixels[i] = Rgb{};
    }
}

void paintIndices(Rgb* pixels, int count, const uint8_t* indices, int indexCount, Rgb color) {
    for (int i = 0; i < indexCount; ++i) {
        const int index = indices[i];
        if (index >= 0 && index < count) {
            pixels[index] = color;
        }
    }
}

void scaleBrightness(Rgb* pixels, int count, uint8_t percent) {
    const uint8_t limited = percent > 100 ? 100 : percent;
    for (int i = 0; i < count; ++i) {
        pixels[i].r = static_cast<uint8_t>((static_cast<uint16_t>(pixels[i].r) * limited) / 100);
        pixels[i].g = static_cast<uint8_t>((static_cast<uint16_t>(pixels[i].g) * limited) / 100);
        pixels[i].b = static_cast<uint8_t>((static_cast<uint16_t>(pixels[i].b) * limited) / 100);
    }
}

float estimatedCurrentMa(const Rgb* pixels, int count) {
    // 20 mA par canal à 255. Estimation, pas une mesure.
    float ma = 0.0f;
    for (int i = 0; i < count; ++i) {
        ma += (static_cast<float>(pixels[i].r) + pixels[i].g + pixels[i].b) * (20.0f / 255.0f);
    }
    return ma;
}

void limitCurrent(Rgb* pixels, int count, float maxMa) {
    const float estimated = estimatedCurrentMa(pixels, count);
    if (!(maxMa > 0.0f) || estimated <= maxMa || !(estimated > 0.0f)) {
        return;
    }
    // Troncature vers zéro : un arrondi au plus proche peut dépasser le plafond.
    const float scale = maxMa / estimated;
    for (int i = 0; i < count; ++i) {
        pixels[i].r = static_cast<uint8_t>(static_cast<float>(pixels[i].r) * scale);
        pixels[i].g = static_cast<uint8_t>(static_cast<float>(pixels[i].g) * scale);
        pixels[i].b = static_cast<uint8_t>(static_cast<float>(pixels[i].b) * scale);
    }
}

void blendFrames(const Rgb* from, const Rgb* to, int count, float t, Rgb* out) {
    if (t < 0.0f) {
        t = 0.0f;
    }
    if (t > 1.0f) {
        t = 1.0f;
    }
    for (int i = 0; i < count; ++i) {
        out[i].r = channel(from[i].r / 255.0f + (to[i].r - from[i].r) / 255.0f * t);
        out[i].g = channel(from[i].g / 255.0f + (to[i].g - from[i].g) / 255.0f * t);
        out[i].b = channel(from[i].b / 255.0f + (to[i].b - from[i].b) / 255.0f * t);
    }
}

const uint8_t* happyFaceIndices(int& count) {
    count = static_cast<int>(sizeof(kHappy));
    return kHappy;
}

const uint8_t* sleepingFaceIndices(int& count) {
    count = static_cast<int>(sizeof(kSleeping));
    return kSleeping;
}

const uint8_t* blinkingFaceIndices(int& count) {
    count = static_cast<int>(sizeof(kBlinking));
    return kBlinking;
}

MatrixAnimation animationForState(RobotState state, float seconds) {
    if (state == RobotState::Fault) {
        return MatrixAnimation::Error;
    }
    if (seconds < 1.5f) {
        return MatrixAnimation::Startup;
    }
    switch (state) {
        case RobotState::Boot:
        case RobotState::WifiSetup:
        case RobotState::ConnectingWifi:
            return MatrixAnimation::Wifi;
        case RobotState::SpotifySetup:
            return MatrixAnimation::Spotify;
        case RobotState::Idle:
            return MatrixAnimation::Sleep;
        case RobotState::ReturningToIdle:
            return MatrixAnimation::Rest;
        case RobotState::Calibration:
            return MatrixAnimation::Note;
        case RobotState::Fault:
            return MatrixAnimation::Error;
        case RobotState::Dancing:
        case RobotState::ManualControl:
            return MatrixAnimation::Happy;
    }
    return MatrixAnimation::Off;
}

void renderLogical(MatrixAnimation animation, float phase, DanceStyle style, const float bands[8],
                   Rgb* pixels, int count, float equalizerHue) {
    clearFrame(pixels, count);
    if (phase < 0.0f) {
        phase = 0.0f;
    }
    if (phase > 1.0f) {
        phase = 1.0f;
    }
    const Rgb color = styleColor(style, 1.0f);
    const Rgb equalizerColor = equalizerHue >= 0.0f ? hsvToRgb(equalizerHue, 1.0f, 1.0f) : color;
    int faceCount = 0;
    const uint8_t* face = nullptr;
    switch (animation) {
        case MatrixAnimation::Off:
            break;
        case MatrixAnimation::Startup:
            paintRange(pixels, count, 0, static_cast<int>(phase * static_cast<float>(count) + 0.5f),
                       hsvToRgb(190.0f, 0.4f, 1.0f));
            break;
        case MatrixAnimation::Wifi: {
            const int index = static_cast<int>(phase * static_cast<float>(count - 1) + 0.5f);
            if (index >= 0 && index < count) {
                pixels[index] = hsvToRgb(200.0f, 0.3f, 1.0f);
            }
            break;
        }
        case MatrixAnimation::Spotify:
            paintIndices(pixels, count, kNote, static_cast<int>(sizeof(kNote)), hsvToRgb(140.0f, 0.8f, 1.0f));
            break;
        case MatrixAnimation::Happy:
            face = happyFaceIndices(faceCount);
            paintIndices(pixels, count, face, faceCount, color);
            break;
        case MatrixAnimation::Sleep:
            face = sleepingFaceIndices(faceCount);
            paintIndices(pixels, count, face, faceCount, hsvToRgb(220.0f, 0.3f, 0.6f));
            break;
        case MatrixAnimation::Rest: {
            const float breath = 0.40f + 0.35f * std::sin(phase * 6.2831853f);
            face = sleepingFaceIndices(faceCount);
            paintIndices(pixels, count, face, faceCount, hsvToRgb(220.0f, 0.35f, breath));
            constexpr uint8_t zA[] = {1, 2, 3, 10};
            constexpr uint8_t zB[] = {4, 5, 6, 13};
            constexpr uint8_t zC[] = {0, 1, 2, 9};
            const uint8_t* zed = zA;
            if (phase >= 0.66f) {
                zed = zC;
            } else if (phase >= 0.33f) {
                zed = zB;
            }
            paintIndices(pixels, count, zed, 4, hsvToRgb(200.0f, 0.5f, 0.9f));
            break;
        }
        case MatrixAnimation::Blink:
            face = blinkingFaceIndices(faceCount);
            paintIndices(pixels, count, face, faceCount, color);
            break;
        case MatrixAnimation::Error:
            paintIndices(pixels, count, kError, static_cast<int>(sizeof(kError)), hsvToRgb(0.0f, 1.0f, 1.0f));
            break;
        case MatrixAnimation::Heart:
            paintIndices(pixels, count, kHeart, static_cast<int>(sizeof(kHeart)), hsvToRgb(350.0f, 0.9f, 1.0f));
            break;
        case MatrixAnimation::Note:
            paintIndices(pixels, count, kNote, static_cast<int>(sizeof(kNote)), color);
            break;
        case MatrixAnimation::Equalizer:
            for (int column = 0; column < 8 && column < count; ++column) {
                float level = bands != nullptr ? bands[column] : 0.0f;
                if (level < 0.0f) {
                    level = 0.0f;
                }
                if (level > 1.0f) {
                    level = 1.0f;
                }
                const int height = static_cast<int>(level * 8.0f + 0.5f);
                for (int row = 0; row < height; ++row) {
                    const int logical = (7 - row) * 8 + column;
                    if (logical >= 0 && logical < count) {
                        pixels[logical] = equalizerColor;
                    }
                }
            }
            break;
        case MatrixAnimation::Pulse: {
            const float value = 0.45f + 0.55f * phase;
            face = happyFaceIndices(faceCount);
            paintIndices(pixels, count, face, faceCount, styleColor(style, value));
            break;
        }
    }
}

namespace {

constexpr uint8_t kSmile[] = {9, 14, 17, 22, 41, 46, 50, 51, 52, 53};
constexpr uint8_t kFierce[] = {8, 15, 18, 21, 41, 42, 43, 44, 45, 46};
constexpr uint8_t kSmirk[] = {10, 13, 21, 44, 45, 46, 53};
constexpr uint8_t kRobot[] = {10, 11, 13, 14, 18, 19, 21, 22, 42, 43, 44, 45};
constexpr uint8_t kSoft[] = {10, 13, 43, 44, 51, 52};
constexpr uint8_t kFocus[] = {8, 9, 14, 15, 17, 22, 42, 43, 44, 45};
constexpr uint8_t kNeutral[] = {10, 13, 43, 44};

struct GenreLook {
    const uint8_t* face;
    int count;
    float hue;
    float saturation;
};

GenreLook lookFor(GenreFamily genre) {
    switch (genre) {
        case GenreFamily::House:
            return {kSmile, static_cast<int>(sizeof(kSmile)), 320.0f, 1.0f};
        case GenreFamily::Techno:
            return {kRobot, static_cast<int>(sizeof(kRobot)), 185.0f, 1.0f};
        case GenreFamily::HipHop:
            return {kFocus, static_cast<int>(sizeof(kFocus)), 28.0f, 1.0f};
        case GenreFamily::Pop:
            return {kSmile, static_cast<int>(sizeof(kSmile)), 52.0f, 0.95f};
        case GenreFamily::Rock:
            return {kFierce, static_cast<int>(sizeof(kFierce)), 4.0f, 1.0f};
        case GenreFamily::Metal:
            return {kFierce, static_cast<int>(sizeof(kFierce)), 275.0f, 1.0f};
        case GenreFamily::Jazz:
            return {kSmirk, static_cast<int>(sizeof(kSmirk)), 225.0f, 1.0f};
        case GenreFamily::Funk:
            return {kSmirk, static_cast<int>(sizeof(kSmirk)), 135.0f, 1.0f};
        case GenreFamily::Classical:
            return {kSoft, static_cast<int>(sizeof(kSoft)), 42.0f, 0.75f};
        case GenreFamily::Ambient:
            return {kSoft, static_cast<int>(sizeof(kSoft)), 168.0f, 0.65f};
        case GenreFamily::Unknown:
            break;
    }
    return {kNeutral, static_cast<int>(sizeof(kNeutral)), 200.0f, 0.25f};
}

float beatBrightness(float beatPhase) {
    if (beatPhase < 0.0f || beatPhase > 1.0f) {
        return 0.85f;
    }
    const float rise = beatPhase < 0.5f ? (1.0f - beatPhase * 2.0f) : ((beatPhase - 0.5f) * 2.0f);
    return 0.62f + 0.38f * rise;
}

}  // namespace

void renderGenreFace(GenreFamily genre, float beatPhase, Rgb* pixels, int count) {
    if (pixels == nullptr || count <= 0) {
        return;
    }
    clearFrame(pixels, count);
    const GenreLook look = lookFor(genre);
    paintIndices(pixels, count, look.face, look.count, hsvToRgb(look.hue, look.saturation, beatBrightness(beatPhase)));
}

void tintMusical(Rgb* pixels, int count, float beatPhase, float valence, float energy, bool musical) {
    if (!musical || pixels == nullptr || count <= 0) {
        return;
    }
    if (beatPhase < 0.0f) {
        beatPhase = 0.0f;
    }
    if (beatPhase > 1.0f) {
        beatPhase = 1.0f;
    }
    if (valence < 0.0f) {
        valence = 0.0f;
    }
    if (valence > 1.0f) {
        valence = 1.0f;
    }
    if (energy < 0.0f) {
        energy = 0.0f;
    }
    if (energy > 1.0f) {
        energy = 1.0f;
    }
    const float hue = 220.0f - valence * 170.0f;
    const float pulse = 0.55f + 0.45f * (beatPhase < 0.5f ? (1.0f - beatPhase * 2.0f) : ((beatPhase - 0.5f) * 2.0f));
    const float value = (0.35f + 0.65f * energy) * pulse;
    const Rgb tint = hsvToRgb(hue, 0.35f + 0.4f * (1.0f - energy * 0.2f), 1.0f);
    for (int i = 0; i < count; ++i) {
        if (pixels[i].r == 0 && pixels[i].g == 0 && pixels[i].b == 0) {
            continue;
        }
        pixels[i].r = static_cast<uint8_t>((static_cast<int>(pixels[i].r) + tint.r) / 2 * value);
        pixels[i].g = static_cast<uint8_t>((static_cast<int>(pixels[i].g) + tint.g) / 2 * value);
        pixels[i].b = static_cast<uint8_t>((static_cast<int>(pixels[i].b) + tint.b) / 2 * value);
    }
}

}  // namespace dancing
