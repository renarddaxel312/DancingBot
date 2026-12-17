#include "core/clock.hpp"

#include <esp_timer.h>

namespace dancing {

class EspClock : public Clock {
public:
    uint64_t monotonicMicros() const override {
        return static_cast<uint64_t>(esp_timer_get_time());
    }
};

Clock& systemClock() {
    static EspClock clock;
    return clock;
}

}  // namespace dancing
