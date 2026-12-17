#include "hardware/servo_controller.hpp"

#include "motion/joint_math.hpp"

#include <Wire.h>

namespace dancing {

ServoController::ServoController(uint8_t i2cAddress) : pca_(i2cAddress) {}

bool ServoController::begin(const GpioConfig& gpio) {
    ready_ = false;
    if (gpio.pcaOe >= 0) {
        pinMode(gpio.pcaOe, OUTPUT);
        digitalWrite(gpio.pcaOe, HIGH);
        pca_.setOutputEnablePin(static_cast<uint8_t>(gpio.pcaOe));
        oePin_ = true;
    }
    Wire.begin(gpio.i2cSda, gpio.i2cScl, 400000);
    if (!pca_.begin() || !pca_.isConnected()) {
        forceOff();
        return false;
    }
    if (pca_.setFrequency(gpio.pcaPwmHz) != PCA9685_OK) {
        forceOff();
        return false;
    }
    forceOff();
    ready_ = true;
    return true;
}

bool ServoController::connected() {
    return pca_.isConnected();
}

void ServoController::forceOff() {
    pca_.allOFF();
    if (oePin_) {
        pca_.setOutputEnable(false);
    }
}

void ServoController::apply(const ServoFrame& frame) {
    if (!ready_) {
        return;
    }
    bool any = false;
    for (uint8_t i = 0; i < kJointCount; ++i) {
        if (!frame.enabled[i]) {
            pca_.write1(frame.channel[i], LOW);
            continue;
        }
        any = true;
        pca_.setPWM(frame.channel[i], pulseUsToTicks(frame.pulseUs[i]));
    }
    if (!any) {
        forceOff();
        return;
    }
    if (oePin_) {
        pca_.setOutputEnable(true);
    }
}

}  // namespace dancing
