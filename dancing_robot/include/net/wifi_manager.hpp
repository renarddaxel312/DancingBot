#pragma once

#include "config/configuration.hpp"
#include "core/logger.hpp"
#include "core/state_machine.hpp"

#include <cstdint>

namespace dancing {

struct WifiLink {
    char ip[16] = {};
    char ssid[kSsidCapacity] = {};
    bool connected = false;
    bool portal = false;
    bool timeValid = false;
    char hostname[kHostnameCapacity] = {};
};

struct WifiScanItem {
    char ssid[kSsidCapacity] = {};
    int8_t rssi = 0;
    bool open = false;
};

void networkStart(ConfigurationManager& config, StateMachine& state, Logger& logger);
bool wifiCopyLink(WifiLink& out);
void wifiRequestScan();
uint8_t wifiCopyScan(WifiScanItem* out, uint8_t capacity);

}  // namespace dancing
