#include <Arduino.h>

#include "config/configuration.hpp"
#include "core/clock.hpp"
#include "core/logger.hpp"
#include "core/state_machine.hpp"
#include "core/system_monitor.hpp"
#include "hardware/runtime.hpp"
#include "net/wifi_manager.hpp"

namespace dancing {

ConfigStore& nvsConfigStore();
Clock& systemClock();

class SerialLogSink : public LogSink {
public:
    void write(LogLevel level, const char* tag, const char* message) override {
        Serial.printf("%lu %s [%s] %s\n",
                      static_cast<unsigned long>(millis()),
                      logLevelName(level),
                      tag,
                      message);
    }
};

SerialLogSink gSerialSink;
Logger gLogger;
ConfigurationManager* gConfig = nullptr;
StateMachine gState;

const char* loadStatusText(ConfigLoadStatus status) {
    switch (status) {
        case ConfigLoadStatus::Loaded:
            return "chargee";
        case ConfigLoadStatus::MissingDefaults:
            return "absente, defauts en RAM";
        case ConfigLoadStatus::InvalidReplaced:
            return "invalide, defauts en RAM (flash non ecrasee)";
        case ConfigLoadStatus::NewerSchema:
            return "schema plus recent, defauts en RAM (flash non ecrasee)";
        case ConfigLoadStatus::SecretsIgnored:
            return "configuration chargee, secrets illisibles ignores";
    }
    return "inconnu";
}

void setup() {
    Serial.begin(115200);
    gLogger.setSink(&gSerialSink);
    gLogger.setLevel(LogLevel::Info);
    gLogger.info("boot", "Dancing Robot phase 5");
    gLogger.info("boot", "Origine = bras tendu. Coude a 20 deg, les autres servos a 90 deg.");

    static ConfigurationManager config(nvsConfigStore());
    gConfig = &config;
    const ConfigLoadStatus status = config.load();
    if (config.config().rest.defined) {
        gLogger.info("boot", "Position de repos validee. Retour a l'origine, un axe apres l'autre.");
    } else {
        gLogger.info("boot", "Pas de position de repos validee.");
    }
    gLogger.infof("config", "schema=%u etat=%s",
                  static_cast<unsigned>(config.config().schemaVersion),
                  loadStatusText(status));

    BootContext boot;
    boot.wifiConfigured = config.wifiNetworkCount() > 0;
    boot.spotifyProvisioned = config.hasRefreshToken();
    boot.allJointsCalibrated = config.allJointsCalibrated();
    if (boot.allJointsCalibrated) {
        config.config().workspaceValidated = true;
    }
    boot.workspaceValidated = config.config().workspaceValidated;
    boot.maxWifiAttempts = 5;
    gState.reset(boot);
    gState.start();

    gLogger.infof("state", "etat=%s mouvement=%s calibration=%s",
                  gState.stateName(),
                  gState.motionCommandsPermitted() ? "oui" : "non",
                  gState.calibrationMotionPermitted() ? "oui" : "non");
    gLogger.info("boot", "Spotify actif. Profil musical sans microphone.");

    systemMonitorStart(gState, gLogger, systemClock());
    hardwareStart(config, gState, gLogger, systemClock());
    networkStart(config, gState, gLogger);
}

void loop() {
    hardwarePoll();
    vTaskDelay(pdMS_TO_TICKS(20));
}

}  // namespace dancing

void setup() { dancing::setup(); }
void loop() { dancing::loop(); }
