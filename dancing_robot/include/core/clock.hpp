#pragma once

#include <cstdint>

namespace dancing {

// Temps monotone pour les trajectoires. Pas d'horloge murale ici :
// NTP servira uniquement à TLS, en phase 4/5.
class Clock {
public:
    virtual ~Clock() = default;
    virtual uint64_t monotonicMicros() const = 0;
};

class ManualClock : public Clock {
public:
    uint64_t monotonicMicros() const override { return nowUs_; }
    void setMicros(uint64_t t) { nowUs_ = t; }
    void advanceMicros(uint64_t dt) { nowUs_ += dt; }

private:
    uint64_t nowUs_ = 0;
};

}  // namespace dancing
