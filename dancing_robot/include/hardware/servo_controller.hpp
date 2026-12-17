#pragma once

#include "config/types.hpp"
#include "motion/joint_safety.hpp"

#include <PCA9685.h>

namespace dancing {

struct ServoFrame {
    uint8_t channel[kJointCount]{};
    uint16_t pulseUs[kJointCount]{};
    bool enabled[kJointCount]{};
};

// Seul écrivain du PCA9685. OE est actif à l'état bas : un niveau haut coupe
// les sorties. begin() laisse les sorties coupées.
class ServoController {
public:
    explicit ServoController(uint8_t i2cAddress);
    bool begin(const GpioConfig& gpio);
    bool ready() const { return ready_; }
    bool connected();
    void apply(const ServoFrame& frame);
    void forceOff();

private:
    PCA9685 pca_;
    bool ready_ = false;
    bool oePin_ = false;
};

}  // namespace dancing
