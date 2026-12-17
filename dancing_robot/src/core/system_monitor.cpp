#include "core/system_monitor.hpp"

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace dancing {
namespace {

StateMachine* gState = nullptr;
Logger* gLogger = nullptr;
Clock* gClock = nullptr;
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;
SystemSnapshot gSnapshot{};
TaskHandle_t gTask = nullptr;

void monitorTask(void* /*unused*/) {
    TickType_t lastWake = xTaskGetTickCount();
    uint32_t ticks = 0;
    while (true) {
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(1000));
        SystemSnapshot sample;
        if (gClock != nullptr) {
            sample.uptimeMs = static_cast<uint32_t>(gClock->monotonicMicros() / 1000ull);
        }
        sample.freeHeap = static_cast<uint32_t>(ESP.getFreeHeap());
        sample.minFreeHeap = static_cast<uint32_t>(ESP.getMinFreeHeap());
        sample.stackHighWaterWords = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr));
        if (gState != nullptr) {
            sample.state = gState->state();
            sample.motionPermitted = gState->motionCommandsPermitted();
            sample.calibrationPermitted = gState->calibrationMotionPermitted();
        }

        portENTER_CRITICAL(&gMux);
        gSnapshot = sample;
        portEXIT_CRITICAL(&gMux);

        ++ticks;
        if (gLogger != nullptr && (ticks % 10u) == 0u) {
            gLogger->infof("monitor",
                           "etat=%s mouvement=%s heap=%lu hwm=%lu uptime=%lus",
                           StateMachine::stateName(sample.state),
                           sample.motionPermitted ? "oui" : "non",
                           static_cast<unsigned long>(sample.freeHeap),
                           static_cast<unsigned long>(sample.stackHighWaterWords),
                           static_cast<unsigned long>(sample.uptimeMs / 1000u));
        }
    }
}

}  // namespace

void systemMonitorStart(StateMachine& stateMachine, Logger& logger, Clock& clock) {
    if (gTask != nullptr) {
        return;
    }
    gState = &stateMachine;
    gLogger = &logger;
    gClock = &clock;
    // Priorité basse, cœur 0. Les tâches de mouvement (phase 2/3) iront sur le cœur 1.
    xTaskCreatePinnedToCore(monitorTask, "monitor", 4096, nullptr, 1, &gTask, 0);
}

bool systemMonitorCopy(SystemSnapshot& out) {
    if (gTask == nullptr) {
        return false;
    }
    portENTER_CRITICAL(&gMux);
    out = gSnapshot;
    portEXIT_CRITICAL(&gMux);
    return true;
}

}  // namespace dancing
