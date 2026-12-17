#include "net/audio_link.hpp"

#include "audio/reactive.hpp"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>

namespace dancing {
namespace {

WiFiUDP gUdp;
bool gBound = false;
uint16_t gPort = 0;
uint32_t gNextBindMs = 0;

}  // namespace

void audioLinkPoll(uint16_t port) {
    if (port < 1024u) {
        return;
    }
    if (!gBound || gPort != port) {
        const uint32_t now = millis();
        if (static_cast<int32_t>(now - gNextBindMs) < 0) {
            return;
        }
        if (gBound) {
            gUdp.stop();
            gBound = false;
        }
        gBound = gUdp.begin(port) != 0;
        gPort = port;
        gNextBindMs = now + 1000u;
        return;
    }
    // Un seul paquet conservé : le plus récent. Les autres sont jetés pour
    // ne pas laisser la file UDP occuper la mémoire du Wi-Fi.
    uint8_t latest[64];
    int latestLen = 0;
    for (int i = 0; i < 4; ++i) {
        const int size = gUdp.parsePacket();
        if (size <= 0) {
            break;
        }
        const int got = gUdp.read(latest, sizeof(latest));
        if (got > 0) {
            latestLen = got;
        }
        uint8_t discard[32];
        while (gUdp.available() > 0) {
            if (gUdp.read(discard, sizeof(discard)) <= 0) {
                break;
            }
        }
    }
    if (latestLen > 0) {
        reactiveIngest(latest, static_cast<size_t>(latestLen), millis());
    }
}

}  // namespace dancing
