#pragma once

#include "config/types.hpp"
#include "display/frame.hpp"

#include <Adafruit_NeoPixel.h>

namespace dancing {

class LedMatrix {
public:
    LedMatrix();
    bool begin(int pin, const MatrixConfig& matrix);
    void showLogical(const Rgb* logical, int count, uint8_t brightnessPercent);

private:
    Adafruit_NeoPixel strip_;
    MatrixConfig matrix_{};
    bool ready_ = false;
};

}  // namespace dancing
