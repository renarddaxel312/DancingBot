#include "net/portal.hpp"

#include "net/sha1.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dancing {
namespace {

bool printableToken(const char* text, size_t minLen, size_t maxLen) {
    if (text == nullptr) {
        return false;
    }
    const size_t length = std::strlen(text);
    if (length < minLen || length > maxLen) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        if (ch < 0x21 || ch > 0x7E) {
            return false;
        }
    }
    return true;
}

bool hex32(const char* text) {
    if (text == nullptr || std::strlen(text) != 32) {
        return false;
    }
    for (int i = 0; i < 32; ++i) {
        const char ch = text[i];
        const bool digit = ch >= '0' && ch <= '9';
        const bool lower = ch >= 'a' && ch <= 'f';
        const bool upper = ch >= 'A' && ch <= 'F';
        if (!digit && !lower && !upper) {
            return false;
        }
    }
    return true;
}

char lowerChar(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

bool startsWithIgnoreCase(const char* text, const char* prefix) {
    for (; *prefix != '\0'; ++text, ++prefix) {
        if (*text == '\0' || lowerChar(*text) != lowerChar(*prefix)) {
            return false;
        }
    }
    return true;
}

const char* headerValue(const char* headers, const char* name) {
    const size_t nameLen = std::strlen(name);
    const char* cursor = headers;
    while (cursor != nullptr && *cursor != '\0') {
        const char* lineEnd = std::strstr(cursor, "\r\n");
        const size_t lineLen = lineEnd != nullptr ? static_cast<size_t>(lineEnd - cursor) : std::strlen(cursor);
        if (lineLen > nameLen + 1 && startsWithIgnoreCase(cursor, name) && cursor[nameLen] == ':') {
            const char* value = cursor + nameLen + 1;
            while (*value == ' ') {
                ++value;
            }
            return value;
        }
        if (lineEnd == nullptr) {
            break;
        }
        cursor = lineEnd + 2;
    }
    return nullptr;
}

void copyToken(char* dst, size_t capacity, const char* src) {
    size_t i = 0;
    if (src == nullptr) {
        dst[0] = '\0';
        return;
    }
    while (src[i] != '\0' && src[i] != '\r' && src[i] != ';' && src[i] != ' ' && i + 1 < capacity) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

}  // namespace

bool ssidAcceptable(const char* ssid) {
    if (ssid == nullptr) {
        return false;
    }
    const size_t length = std::strlen(ssid);
    if (length == 0 || length > 32) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        const unsigned char ch = static_cast<unsigned char>(ssid[i]);
        if (ch < 0x20 || ch > 0x7E) {
            return false;
        }
    }
    return true;
}

bool wifiPasswordAcceptable(const char* password) {
    if (password == nullptr) {
        return false;
    }
    const size_t length = std::strlen(password);
    if (length == 0) {
        return true;
    }
    return printableToken(password, 8, 63);
}

bool adminPasswordAcceptable(const char* password) {
    return printableToken(password, 8, 24);
}

bool adminPasswordEqual(const char* stored, const char* given) {
    uint8_t left[24] = {};
    uint8_t right[24] = {};
    const size_t storedLen = stored == nullptr ? 0 : std::strlen(stored);
    const size_t givenLen = given == nullptr ? 0 : std::strlen(given);
    const size_t copyLeft = storedLen < 24 ? storedLen : 24;
    const size_t copyRight = givenLen < 24 ? givenLen : 24;
    if (stored != nullptr) {
        std::memcpy(left, stored, copyLeft);
    }
    if (given != nullptr) {
        std::memcpy(right, given, copyRight);
    }
    unsigned diff = static_cast<unsigned>(storedLen ^ givenLen);
    for (int i = 0; i < 24; ++i) {
        diff |= static_cast<unsigned>(left[i] ^ right[i]);
    }
    return diff == 0 && storedLen >= 8 && storedLen <= 24;
}

bool fillAdminPassword(char* out, size_t capacity, const uint8_t* entropy, size_t entropyLen) {
    static const char kAlphabet[] = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    constexpr size_t kAlphabetLen = sizeof(kAlphabet) - 1;
    constexpr size_t kLength = 12;
    if (out == nullptr || capacity <= kLength || entropy == nullptr || entropyLen < kLength) {
        return false;
    }
    for (size_t i = 0; i < kLength; ++i) {
        out[i] = kAlphabet[entropy[i] % kAlphabetLen];
    }
    out[kLength] = '\0';
    return true;
}

uint8_t selectWifiIndex(uint8_t count, uint8_t attempt) {
    if (count == 0) {
        return 255;
    }
    return static_cast<uint8_t>(attempt % count);
}

bool ipv4Same24(uint32_t host, uint32_t ap) {
    if (ap == 0 || host == 0) {
        return false;
    }
    return (host >> 8) == (ap >> 8);
}

bool mdnsLabelOk(const char* host) {
    if (host == nullptr) {
        return false;
    }
    const size_t length = std::strlen(host);
    if (length == 0 || length > 31) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        const char ch = host[i];
        const bool digit = ch >= '0' && ch <= '9';
        const bool lower = ch >= 'a' && ch <= 'z';
        const bool dash = ch == '-';
        if (!digit && !lower && !dash) {
            return false;
        }
    }
    return host[0] != '-' && host[length - 1] != '-';
}

bool LoginThrottle::allow(uint32_t nowMs) const {
    return lockedUntilMs == 0 || nowMs >= lockedUntilMs;
}

void LoginThrottle::fail(uint32_t nowMs) {
    if (failures < 8) {
        ++failures;
    }
    if (failures >= 8) {
        lockedUntilMs = nowMs + 30000u;
        failures = 0;
    }
}

void LoginThrottle::success() {
    failures = 0;
    lockedUntilMs = 0;
}

RoutePolicy routePolicy(const char* method, const char* path) {
    if (method == nullptr || path == nullptr) {
        return RoutePolicy::Deny;
    }
    const bool get = std::strcmp(method, "GET") == 0;
    const bool post = std::strcmp(method, "POST") == 0;
    if (get && (std::strcmp(path, "/") == 0 || std::strcmp(path, "/index.html") == 0 ||
                std::strcmp(path, "/app.js") == 0 || std::strcmp(path, "/style.css") == 0 ||
                std::strcmp(path, "/favicon.ico") == 0 || captiveProbe(path))) {
        return RoutePolicy::Public;
    }
    if (post && std::strcmp(path, "/api/login") == 0) {
        return RoutePolicy::Public;
    }
    if ((get && (std::strcmp(path, "/api/status") == 0 || std::strcmp(path, "/api/scan") == 0)) ||
        (post && std::strcmp(path, "/api/wifi") == 0) || (get && std::strcmp(path, "/ws") == 0)) {
        return RoutePolicy::PortalOrSession;
    }
    if (post && std::strncmp(path, "/api/", 5) == 0) {
        return RoutePolicy::Session;
    }
    return RoutePolicy::Deny;
}

bool routeAllowed(RoutePolicy policy, bool sessionOk, bool onPortal) {
    if (policy == RoutePolicy::Public) {
        return true;
    }
    if (policy == RoutePolicy::PortalOrSession) {
        return sessionOk || onPortal;
    }
    if (policy == RoutePolicy::Session) {
        return sessionOk;
    }
    return false;
}

bool captiveProbe(const char* path) {
    if (path == nullptr) {
        return false;
    }
    static const char* kPaths[] = {
        "/generate_204", "/gen_204", "/hotspot-detect.html", "/library/test/success.html",
        "/connecttest.txt", "/ncsi.txt", "/success.txt",
    };
    for (const char* known : kPaths) {
        if (std::strcmp(path, known) == 0) {
            return true;
        }
    }
    return false;
}

HttpParse parseHttpRequest(const char* data, size_t length, HttpRequestView& out) {
    out = HttpRequestView{};
    if (data == nullptr) {
        return HttpParse::Bad;
    }
    const char* headerEnd = nullptr;
    for (size_t i = 0; i + 3 < length; ++i) {
        if (data[i] == '\r' && data[i + 1] == '\n' && data[i + 2] == '\r' && data[i + 3] == '\n') {
            headerEnd = data + i;
            break;
        }
    }
    if (headerEnd == nullptr) {
        return length > 1024 ? HttpParse::Bad : HttpParse::Incomplete;
    }
    const size_t headerLen = static_cast<size_t>(headerEnd - data);
    char first[96] = {};
    size_t firstLen = 0;
    while (firstLen < headerLen && data[firstLen] != '\r' && firstLen + 1 < sizeof(first)) {
        first[firstLen] = data[firstLen];
        ++firstLen;
    }
    first[firstLen] = '\0';
    char method[8] = {};
    char target[80] = {};
    if (std::sscanf(first, "%7s %79s", method, target) != 2) {
        return HttpParse::Bad;
    }
    std::memcpy(out.method, method, sizeof(out.method));
    const char* query = std::strchr(target, '?');
    const size_t pathLen = query != nullptr ? static_cast<size_t>(query - target) : std::strlen(target);
    if (pathLen == 0 || pathLen >= sizeof(out.path)) {
        return HttpParse::Bad;
    }
    std::memcpy(out.path, target, pathLen);
    out.path[pathLen] = '\0';

    char headers[1100];
    if (headerLen >= sizeof(headers)) {
        return HttpParse::Bad;
    }
    std::memcpy(headers, data, headerLen);
    headers[headerLen] = '\0';

    const char* cookie = headerValue(headers, "Cookie");
    if (cookie != nullptr) {
        const char* marker = std::strstr(cookie, "dr=");
        if (marker != nullptr && (marker == cookie || marker[-1] == ' ' || marker[-1] == ';')) {
            char token[40] = {};
            copyToken(token, sizeof(token), marker + 3);
            if (hex32(token)) {
                std::memcpy(out.session, token, 33);
            }
        }
    }
    const char* upgrade = headerValue(headers, "Upgrade");
    const char* wsKey = headerValue(headers, "Sec-WebSocket-Key");
    if (upgrade != nullptr && std::strncmp(upgrade, "websocket", 9) == 0 && wsKey != nullptr) {
        copyToken(out.websocketKey, sizeof(out.websocketKey), wsKey);
        out.websocket = out.websocketKey[0] != '\0';
    }
    const char* marker = headerValue(headers, "X-Dancing-Robot");
    out.clientHeader = marker != nullptr && marker[0] == '1';
    const char* lengthHeader = headerValue(headers, "Content-Length");
    int contentLength = 0;
    if (lengthHeader != nullptr) {
        contentLength = std::atoi(lengthHeader);
    }
    // 960 octets : client id + refresh token, et le tampon de réception fait 1280.
    if (contentLength < 0 || contentLength > 960) {
        return HttpParse::Bad;
    }
    out.contentLength = contentLength;
    const size_t bodyAt = headerLen + 4;
    if (length < bodyAt + static_cast<size_t>(contentLength)) {
        return HttpParse::Incomplete;
    }
    out.body = data + bodyAt;
    out.bodyLength = static_cast<size_t>(contentLength);
    return HttpParse::Ok;
}

bool websocketAccept(const char* key, char out[29]) {
    if (key == nullptr || out == nullptr || std::strlen(key) < 8 || std::strlen(key) > 31) {
        return false;
    }
    char material[96];
    const int written = std::snprintf(material, sizeof(material), "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
    if (written <= 0 || static_cast<size_t>(written) >= sizeof(material)) {
        return false;
    }
    uint8_t digest[20];
    sha1(reinterpret_cast<const uint8_t*>(material), static_cast<size_t>(written), digest);
    char encoded[32];
    base64Encode(digest, 20, encoded, sizeof(encoded));
    if (std::strlen(encoded) != 28) {
        return false;
    }
    std::memcpy(out, encoded, 29);
    return true;
}

}  // namespace dancing
