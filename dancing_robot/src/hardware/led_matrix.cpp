#include "hardware/led_matrix.hpp"

#include "display/matrix_map.hpp"

namespace dancing {
namespace {

constexpr float kMaxEstimatedMa = 1000.0f;
constexpr int kMaxPixels = 256;

}  // namespace

LedMatrix::LedMatrix() : strip_(0, 4, NEO_GRB + NEO_KHZ800) {}

bool LedMatrix::begin(int pin, const MatrixConfig& matrix) {
    matrix_ = matrix;
    const uint16_t count = static_cast<uint16_t>(matrix.width) * matrix.height;
    strip_.setPin(pin);
    strip_.updateLength(count);
    strip_.begin();
    strip_.setBrightness(255);
    strip_.clear();
    strip_.show();
    ready_ = true;
    return true;
}

void LedMatrix::showLogical(const Rgb* logical, int count, uint8_t brightnessPercent) {
    if (!ready_ || logical == nullptr || count <= 0 || count > kMaxPixels) {
        return;
    }
    Rgb scaled[kMaxPixels];
    for (int i = 0; i < count; ++i) {
        scaled[i] = logical[i];
    }
    scaleBrightness(scaled, count, brightnessPercent);
    limitCurrent(scaled, count, kMaxEstimatedMa);

    Rgb physical[kMaxPixels]{};
    for (int logicalIndex = 0; logicalIndex < count; ++logicalIndex) {
        int physicalIndex = 0;
        if (!mapLogicalToPhysical(matrix_, logicalIndex, false, 0.0f, physicalIndex)) {
            continue;
        }
        if (physicalIndex >= 0 && physicalIndex < count) {
            physical[physicalIndex] = scaled[logicalIndex];
        }
    }
    for (int i = 0; i < count; ++i) {
        strip_.setPixelColor(static_cast<uint16_t>(i), physical[i].r, physical[i].g, physical[i].b);
    }
    strip_.show();
}

}  // namespace dancing
