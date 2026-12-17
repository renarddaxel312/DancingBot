#pragma once

#include "core/clock.hpp"
#include "core/logger.hpp"
#include "core/state_machine.hpp"

#include <cstdint>

namespace dancing {

struct SystemSnapshot {
    uint32_t uptimeMs = 0;
    uint32_t freeHeap = 0;
    uint32_t minFreeHeap = 0;
    uint32_t stackHighWaterWords = 0;
    RobotState state = RobotState::Boot;
    bool motionPermitted = false;
    bool calibrationPermitted = false;
};

// Tâche FreeRTOS à 1 Hz. Uniquement compilée pour l'ESP32.
void systemMonitorStart(StateMachine& stateMachine, Logger& logger, Clock& clock);
bool systemMonitorCopy(SystemSnapshot& out);

}  // namespace dancing
