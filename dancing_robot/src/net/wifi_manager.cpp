#include "net/wifi_manager.hpp"

#include "audio/reactive.hpp"
#include "hardware/runtime.hpp"
#include "net/audio_link.hpp"
#include "net/portal.hpp"
#include "net/web_server.hpp"
#include "spotify/client.hpp"

#include <Arduino.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstring>
#include <ctime>

namespace dancing {
namespace {

Logger* gLogger = nullptr;
DNSServer gDns;
enum class Radio { Idle, Portal, Connecting, Online };
Radio gRadio = Radio::Idle;
uint32_t gAttemptStart = 0;
uint8_t gAttempt = 0;
bool gAttemptLive = false;
bool gMdns = false;
bool gNtp = false;
bool gTimeLogged = false;
uint32_t gDownSince = 0;
bool gLostSent = false;

SemaphoreHandle_t gScanMutex = nullptr;
WifiScanItem gScan[12]{};
uint8_t gScanCount = 0;
bool gScanAsked = false;
int gScanToken = -2;

WifiLink gLink{};

void formatIp(char* out, size_t capacity, const IPAddress& ip) {
    std::snprintf(out, capacity, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

uint32_t ipWord(const IPAddress& ip) {
    return (static_cast<uint32_t>(ip[0]) << 24) | (static_cast<uint32_t>(ip[1]) << 16) |
           (static_cast<uint32_t>(ip[2]) << 8) | static_cast<uint32_t>(ip[3]);
}

void rememberLink(bool connected, bool portal) {
    RuntimeView view;
    runtimeCopy(view);
    WifiLink next;
    std::strncpy(next.hostname, view.hostname, sizeof(next.hostname) - 1);
    next.connected = connected;
    next.portal = portal;
    next.timeValid = time(nullptr) > 1700000000;
    if (connected) {
        formatIp(next.ip, sizeof(next.ip), WiFi.localIP());
        std::strncpy(next.ssid, WiFi.SSID().c_str(), sizeof(next.ssid) - 1);
    } else if (portal) {
        formatIp(next.ip, sizeof(next.ip), WiFi.softAPIP());
    }
    gLink = next;
}

void stopPortal() {
    gDns.stop();
    WiFi.softAPdisconnect(true);
}

void stopMdns() {
    if (gMdns) {
        MDNS.end();
        gMdns = false;
    }
}

void startPortal() {
    char password[kAdminPasswordCapacity] = {};
    if (!runtimeCopyAdminPassword(password, sizeof(password))) {
        if (gLogger != nullptr) {
            gLogger->warn("wifi", "portail en attente du mot de passe d'interface");
        }
        return;
    }
    stopMdns();
    WiFi.mode(WIFI_AP_STA);
    const bool up = WiFi.softAP("DancingRobot-Setup", password);
    std::memset(password, 0, sizeof(password));
    if (!up) {
        if (gLogger != nullptr) {
            gLogger->warn("wifi", "point d'acces refuse");
        }
        return;
    }
    const IPAddress ip = WiFi.softAPIP();
    gDns.start(53, "*", ip);
    gRadio = Radio::Portal;
    gAttemptLive = false;
    rememberLink(false, true);
    if (gLogger != nullptr) {
        gLogger->infof("wifi", "portail DancingRobot-Setup %s", gLink.ip);
    }
}

void beginAttempt() {
    const uint8_t countFail = runtimeWifiFailCount();
    RuntimeView view;
    runtimeCopy(view);
    const uint8_t index = selectWifiIndex(view.wifiCount, countFail);
    char ssid[kSsidCapacity] = {};
    char password[kWifiPasswordCapacity] = {};
    if (index == 255 || !runtimeCopyWifiPassword(index, ssid, sizeof(ssid), password, sizeof(password))) {
        gRadio = Radio::Idle;
        return;
    }
    stopPortal();
    WiFi.mode(WIFI_STA);
    if (mdnsLabelOk(view.hostname)) {
        WiFi.setHostname(view.hostname);
    }
    WiFi.begin(ssid, password);
    std::memset(password, 0, sizeof(password));
    gAttemptStart = millis();
    gAttemptLive = true;
    gAttempt = index;
    gRadio = Radio::Connecting;
    gLostSent = false;
    if (gLogger != nullptr) {
        gLogger->infof("wifi", "tentative %u vers %s", static_cast<unsigned>(index), ssid);
    }
}

void onOnline() {
    WiFi.setSleep(false);
    stopPortal();
    rememberLink(true, false);
    runtimeNoteWifi(RobotEvent::WifiConnected);
    gRadio = Radio::Online;
    gAttemptLive = false;
    gDownSince = 0;
    gLostSent = false;
    if (!gNtp) {
        configTime(0, 0, "pool.ntp.org", "time.nist.gov");
        gNtp = true;
    }
    RuntimeView view;
    runtimeCopy(view);
    if (view.mdnsEnabled && mdnsLabelOk(view.hostname) && MDNS.begin(view.hostname)) {
        MDNS.addService("http", "tcp", 80);
        gMdns = true;
    }
    if (gLogger != nullptr) {
        gLogger->infof("wifi", "connecte %s ip %s", gLink.ssid, gLink.ip);
    }
}

void collectScan() {
    const int found = WiFi.scanComplete();
    gScanToken = found;
    if (found < 0) {
        return;
    }
    WifiScanItem items[12]{};
    uint8_t count = 0;
    for (int i = 0; i < found && count < 12; ++i) {
        const String name = WiFi.SSID(i);
        if (name.length() == 0 || name.length() > 32) {
            continue;
        }
        bool duplicate = false;
        for (uint8_t j = 0; j < count; ++j) {
            if (name.equals(items[j].ssid)) {
                duplicate = true;
            }
        }
        if (duplicate) {
            continue;
        }
        std::strncpy(items[count].ssid, name.c_str(), kSsidCapacity - 1);
        items[count].rssi = static_cast<int8_t>(WiFi.RSSI(i));
        items[count].open = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
        ++count;
    }
    WiFi.scanDelete();
    if (gScanMutex != nullptr) {
        xSemaphoreTake(gScanMutex, portMAX_DELAY);
        std::memcpy(gScan, items, sizeof(gScan));
        gScanCount = count;
        gScanAsked = false;
        xSemaphoreGive(gScanMutex);
    }
}

void serviceRadio() {
    const RobotState state = runtimeRobotState();
    const bool known = runtimeKnownWifi();
    const bool linked = WiFi.status() == WL_CONNECTED;

    if (gRadio == Radio::Online && !linked) {
        if (gDownSince == 0) {
            gDownSince = millis();
        } else if (!gLostSent && millis() - gDownSince > 3000u) {
            gLostSent = true;
            stopMdns();
            runtimeNoteWifi(RobotEvent::WifiLost);
            gRadio = Radio::Idle;
            rememberLink(false, false);
            if (gLogger != nullptr) {
                gLogger->warn("wifi", "lien perdu");
            }
        }
    } else if (linked) {
        gDownSince = 0;
    }

    const RobotState now = runtimeRobotState();
    if (now == RobotState::WifiSetup) {
        if (gRadio != Radio::Portal && (gAttemptStart == 0 || millis() - gAttemptStart > 3000u)) {
            startPortal();
            if (gRadio != Radio::Portal) {
                gAttemptStart = millis();
            }
        }
    } else if (now == RobotState::ConnectingWifi) {
        if (!gAttemptLive) {
            beginAttempt();
        } else if (linked) {
            onOnline();
        } else if (millis() - gAttemptStart > 12000u) {
            gAttemptLive = false;
            runtimeNoteWifi(RobotEvent::WifiAttemptFailed);
            if (gLogger != nullptr) {
                gLogger->warnf("wifi", "echec tentative %u", static_cast<unsigned>(gAttempt));
            }
        }
    } else if (!linked && known &&
               (now == RobotState::Calibration || now == RobotState::ManualControl)) {
        if (gRadio != Radio::Connecting) {
            beginAttempt();
        } else if (millis() - gAttemptStart > 12000u) {
            gAttemptLive = false;
            gRadio = Radio::Idle;
        }
    }

    if (gRadio == Radio::Portal) {
        gDns.processNextRequest();
    }
    if (gRadio == Radio::Online && !gTimeLogged && time(nullptr) > 1700000000) {
        gTimeLogged = true;
        if (gLogger != nullptr) {
            gLogger->info("wifi", "heure NTP valide");
        }
        rememberLink(true, false);
    }

    bool ask = false;
    if (gScanMutex != nullptr) {
        xSemaphoreTake(gScanMutex, portMAX_DELAY);
        ask = gScanAsked && gScanToken < 0;
        xSemaphoreGive(gScanMutex);
    }
    if (ask && WiFi.scanComplete() == -2) {
        WiFi.scanNetworks(true);
        gScanToken = -1;
    }
    if (gScanToken == -1 || WiFi.scanComplete() >= 0) {
        collectScan();
    }
    (void)state;
}

void networkTask(void* /*unused*/) {
    runtimeEnsureAdminPassword();
    webBegin(*gLogger);
    TickType_t wake = xTaskGetTickCount();
    uint32_t lastPush = 0;
    while (true) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(20));
        serviceRadio();
        audioLinkPoll(reactivePort());
        const bool portal = gRadio == Radio::Portal;
        const uint32_t ap = portal ? ipWord(WiFi.softAPIP()) : 0;
        webPoll(portal, ap);
        const uint32_t now = millis();
        if (now - lastPush >= 200u) {
            lastPush = now;
            webPushStatus();
        }
    }
}

}  // namespace

void networkStart(ConfigurationManager& /*config*/, StateMachine& /*state*/, Logger& logger) {
    if (gScanMutex != nullptr) {
        return;
    }
    gLogger = &logger;
    gScanMutex = xSemaphoreCreateMutex();
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, true);
    xTaskCreatePinnedToCore(networkTask, "network", 20480, nullptr, 2, nullptr, 0);
    logger.info("wifi", "tache reseau sur le coeur 0. Les servos restent sur le coeur 1.");
    spotifyStart(logger);
}

bool wifiCopyLink(WifiLink& out) {
    out = gLink;
    return true;
}

void wifiRequestScan() {
    if (gScanMutex == nullptr) {
        return;
    }
    xSemaphoreTake(gScanMutex, portMAX_DELAY);
    gScanAsked = true;
    xSemaphoreGive(gScanMutex);
}

uint8_t wifiCopyScan(WifiScanItem* out, uint8_t capacity) {
    if (out == nullptr || capacity == 0 || gScanMutex == nullptr) {
        return 0;
    }
    xSemaphoreTake(gScanMutex, portMAX_DELAY);
    const uint8_t count = gScanCount < capacity ? gScanCount : capacity;
    std::memcpy(out, gScan, sizeof(WifiScanItem) * count);
    xSemaphoreGive(gScanMutex);
    return count;
}

}  // namespace dancing
