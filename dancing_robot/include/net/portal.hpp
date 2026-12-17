#pragma once

#include <cstddef>
#include <cstdint>

namespace dancing {

bool ssidAcceptable(const char* ssid);
bool wifiPasswordAcceptable(const char* password);
bool adminPasswordAcceptable(const char* password);
bool adminPasswordEqual(const char* stored, const char* given);
bool fillAdminPassword(char* out, size_t capacity, const uint8_t* entropy, size_t entropyLen);

uint8_t selectWifiIndex(uint8_t count, uint8_t attempt);
bool ipv4Same24(uint32_t host, uint32_t ap);
bool mdnsLabelOk(const char* host);

struct LoginThrottle {
    bool allow(uint32_t nowMs) const;
    void fail(uint32_t nowMs);
    void success();

    uint8_t failures = 0;
    uint32_t lockedUntilMs = 0;
};

enum class RoutePolicy : uint8_t {
    Public,
    PortalOrSession,
    Session,
    Deny,
};

RoutePolicy routePolicy(const char* method, const char* path);
bool routeAllowed(RoutePolicy policy, bool sessionOk, bool onPortal);
bool captiveProbe(const char* path);

enum class HttpParse : uint8_t { Incomplete, Bad, Ok };

struct HttpRequestView {
    char method[8] = {};
    char path[64] = {};
    char session[33] = {};
    char websocketKey[32] = {};
    int contentLength = 0;
    bool websocket = false;
    bool clientHeader = false;
    const char* body = nullptr;
    size_t bodyLength = 0;
};

HttpParse parseHttpRequest(const char* data, size_t length, HttpRequestView& out);

// Clef WebSocket RFC 6455 vers la valeur Sec-WebSocket-Accept, 28 caractères.
bool websocketAccept(const char* key, char out[29]);

}  // namespace dancing
