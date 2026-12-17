#include "net/web_server.hpp"

#include "core/system_monitor.hpp"
#include "hardware/runtime.hpp"
#include "net/portal.hpp"
#include "net/settings.hpp"
#include "net/wifi_manager.hpp"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_random.h>

#include <cstdio>
#include <cstring>

namespace dancing {
namespace {

constexpr int kSlots = 3;

struct Slot {
    WiFiClient client;
    uint8_t data[1280]{};
    size_t length = 0;
    bool used = false;
    bool websocket = false;
    uint32_t seenMs = 0;
};

Slot gSlots[kSlots];
WiFiServer gServer(80);
bool gFs = false;
char gSession[33] = {};
LoginThrottle gThrottle;
char gStatus[5120]{};

const char* faultText(FaultCode fault) {
    if (fault == FaultCode::CalibrationLost) {
        return "calibration";
    }
    if (fault == FaultCode::Unspecified) {
        return "unspecified";
    }
    return "none";
}

void sendRaw(WiFiClient& client, const char* head, const uint8_t* body, size_t bodyLen) {
    client.print(head);
    if (body != nullptr && bodyLen > 0) {
        client.write(body, bodyLen);
    }
}

void sendText(WiFiClient& client, int code, const char* type, const char* body, const char* extra) {
    char head[256];
    const char* reason = "OK";
    if (code == 401) {
        reason = "Unauthorized";
    } else if (code == 403) {
        reason = "Forbidden";
    } else if (code == 404) {
        reason = "Not Found";
    } else if (code == 429) {
        reason = "Too Many Requests";
    } else if (code >= 400) {
        reason = "Error";
    }
    const size_t n = body == nullptr ? 0 : std::strlen(body);
    std::snprintf(head, sizeof(head),
                  "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n%s\r\n",
                  code, reason, type, static_cast<unsigned>(n), extra == nullptr ? "" : extra);
    sendRaw(client, head, reinterpret_cast<const uint8_t*>(body), n);
}

void sendJson(WiFiClient& client, int code, const char* json, const char* extra) {
    sendText(client, code, "application/json", json, extra);
}

void sendRedirect(WiFiClient& client) {
    const char* head =
        "HTTP/1.1 302 Found\r\nLocation: http://192.168.4.1/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    client.print(head);
}

void sendFile(WiFiClient& client, const char* path, const char* type) {
    if (!gFs) {
        const char* fallback =
            "<!doctype html><meta charset=utf-8><title>Dancing Robot</title>"
            "<p>Fichiers LittleFS absents. Commande : pio run -e esp32s3 -t uploadfs</p>";
        sendText(client, 200, "text/html; charset=utf-8", fallback, "Cache-Control: no-cache\r\n");
        return;
    }
    if (!LittleFS.exists(path)) {
        sendText(client, 404, "text/plain", "absent", nullptr);
        return;
    }
    File file = LittleFS.open(path, "r");
    if (!file) {
        sendText(client, 404, "text/plain", "absent", nullptr);
        return;
    }
    char head[192];
    std::snprintf(head, sizeof(head),
                  "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %u\r\n"
                  "Cache-Control: no-cache\r\nConnection: close\r\n\r\n",
                  type, static_cast<unsigned>(file.size()));
    client.print(head);
    uint8_t chunk[512];
    while (file.available()) {
        const int n = file.read(chunk, sizeof(chunk));
        if (n <= 0) {
            break;
        }
        client.write(chunk, static_cast<size_t>(n));
        // Laisse lwIP envoyer le bloc et le cœur 0 servir d'autres sockets.
        delay(1);
    }
    file.close();
}

bool sessionMatches(const char* presented) {
    if (gSession[0] == '\0' || presented == nullptr || std::strlen(presented) != 32) {
        return false;
    }
    unsigned diff = 0;
    for (int i = 0; i < 32; ++i) {
        diff |= static_cast<unsigned>(gSession[i] ^ presented[i]);
    }
    return diff == 0;
}

void newSession() {
    uint8_t bytes[16];
    esp_fill_random(bytes, sizeof(bytes));
    static const char* kHex = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) {
        gSession[i * 2] = kHex[bytes[i] >> 4];
        gSession[i * 2 + 1] = kHex[bytes[i] & 0x0F];
    }
    gSession[32] = '\0';
}

void buildStatus(char* out, size_t capacity) {
    RuntimeView view;
    runtimeCopy(view);
    WifiLink link;
    wifiCopyLink(link);
    SystemSnapshot monitor;
    const bool haveMonitor = systemMonitorCopy(monitor);
    JsonDocument doc;
    doc["state"] = StateMachine::stateName(view.state);
    doc["fault"] = faultText(view.fault);
    doc["armed"] = view.armed;
    doc["motion"] = view.motion;
    doc["calibration"] = view.calibrationMotion;
    doc["wifi"] = link.connected ? "online" : (link.portal ? "portail" : "hors ligne");
    doc["ip"] = link.ip;
    doc["ssid"] = link.ssid;
    doc["mdns"] = "dancingrobot.local";
    doc["timeValid"] = link.timeValid;
    doc["spotify"] = view.playback.summary[0] != '\0'
                         ? view.playback.summary
                         : (view.spotifyProvisioned ? "en attente" : "non configure");
    doc["track"] = view.playback.track;
    doc["artist"] = view.playback.artist;
    doc["device"] = view.playback.device;
    doc["progressMs"] = view.playback.progressMs;
    doc["durationMs"] = view.playback.durationMs;
    doc["playing"] = view.playback.playing;
    doc["bpm"] = view.bpm;
    doc["energy"] = view.energyTarget;
    doc["energyFiltered"] = view.energyFiltered;
    JsonArray spectrum = doc["spectrum"].to<JsonArray>();
    for (int i = 0; i < 8; ++i) {
        spectrum.add(0);
    }
    doc["spectrumLive"] = false;
    doc["danceMode"] = danceModeName(view.mode);
    doc["danceComputed"] = view.musicActive ? "profile" : "reference";
    doc["musicActive"] = view.musicActive;
    doc["musicTempo"] = view.musicTempo;
    doc["musicBpm"] = view.musicBpm;
    doc["musicDanceability"] = view.musicDanceability;
    doc["danceability"] = view.danceability;
    doc["musicEnergy"] = view.musicEnergy;
    doc["musicEnergyValue"] = view.musicEnergyValue;
    doc["musicValence"] = view.musicValence;
    doc["valence"] = view.valence;
    doc["musicAcousticness"] = view.musicAcousticness;
    doc["acousticness"] = view.acousticness;
    doc["musicLoudness"] = view.musicLoudness;
    doc["loudness"] = view.loudness;
    doc["audioAlpha"] = view.audioAlpha;
    doc["audioFresh"] = view.audioFresh;
    doc["audioAgeMs"] = view.audioAgeMs;
    doc["musicGenre"] = view.musicGenre;
    JsonArray apiLogs = doc["apiLogs"].to<JsonArray>();
    for (uint8_t i = 0; i < view.apiLogCount; ++i) {
        apiLogs.add(view.apiLog[i]);
    }
    doc["style"] = danceStyleName(view.style);
    doc["face"] = faceModeName(view.face);
    doc["brightness"] = view.brightness;
    doc["phase"] = view.phaseOffset;
    doc["wrist"] = view.wristRoll;
    doc["spotifyAuto"] = view.spotifyAuto;
    doc["driveServos"] = view.driveServos;
    doc["simulated"] = !view.driveServos;
    doc["restDefined"] = view.restDefined;
    JsonArray restPulses = doc["restPulses"].to<JsonArray>();
    for (uint8_t i = 0; i < kJointCount; ++i) {
        restPulses.add(view.restPulses[i]);
    }
    doc["heap"] = haveMonitor ? monitor.freeHeap : 0;
    doc["minHeap"] = haveMonitor ? monitor.minFreeHeap : 0;
    doc["uptimeMs"] = haveMonitor ? monitor.uptimeMs : 0;
    doc["servoHz"] = view.servoHz;
    doc["ledHz"] = view.ledHz;
    doc["danceHz"] = view.danceHz;
    doc["selectedJoint"] = view.selectedJoint;
    doc["portal"] = link.portal;
    JsonArray networks = doc["networks"].to<JsonArray>();
    for (uint8_t i = 0; i < view.wifiCount; ++i) {
        networks.add(view.ssid[i]);
    }
    JsonArray joints = doc["joints"].to<JsonArray>();
    for (uint8_t i = 0; i < kJointCount; ++i) {
        JsonObject joint = joints.add<JsonObject>();
        joint["commanded"] = view.joints[i].commanded;
        joint["simulated"] = view.joints[i].simulated;
        joint["pulse"] = view.joints[i].pulseUs;
        joint["minPulse"] = view.joints[i].minPulseUs;
        joint["maxPulse"] = view.joints[i].maxPulseUs;
        joint["neutral"] = view.joints[i].neutralPulseUs;
        joint["velocity"] = view.joints[i].maxVelocity;
        joint["accel"] = view.joints[i].maxAcceleration;
        joint["enabled"] = view.joints[i].enabled;
        joint["calibrated"] = view.joints[i].calibrated;
        joint["inverted"] = view.joints[i].inverted;
    }
    serializeJson(doc, out, capacity);
}

void sendWs(WiFiClient& client, const char* text) {
    const size_t n = std::strlen(text);
    uint8_t header[4];
    header[0] = 0x81;
    if (n < 126) {
        header[1] = static_cast<uint8_t>(n);
        client.write(header, 2);
    } else {
        header[1] = 126;
        header[2] = static_cast<uint8_t>((n >> 8) & 0xFFu);
        header[3] = static_cast<uint8_t>(n & 0xFFu);
        client.write(header, 4);
    }
    client.write(reinterpret_cast<const uint8_t*>(text), n);
}

bool readJson(const HttpRequestView& request, JsonDocument& doc) {
    if (request.body == nullptr || request.bodyLength == 0) {
        return false;
    }
    return !deserializeJson(doc, request.body, request.bodyLength);
}

RuntimeReply applyControl(JsonDocument& doc) {
    const char* action = doc["action"] | "";
    RuntimeRequest request;
    if (std::strcmp(action, "manual") == 0) {
        request.action = RuntimeAction::EnterManual;
    } else if (std::strcmp(action, "auto") == 0) {
        request.action = RuntimeAction::ExitManual;
    } else if (std::strcmp(action, "rest") == 0) {
        request.action = RuntimeAction::Rest;
    } else if (std::strcmp(action, "stop") == 0) {
        request.action = RuntimeAction::Stop;
    } else if (std::strcmp(action, "arm") == 0) {
        request.action = RuntimeAction::Arm;
    } else if (std::strcmp(action, "disarm") == 0) {
        request.action = RuntimeAction::Disarm;
    } else if (std::strcmp(action, "drive_on") == 0) {
        request.action = RuntimeAction::DriveOn;
    } else if (std::strcmp(action, "drive_off") == 0) {
        request.action = RuntimeAction::DriveOff;
    } else if (std::strcmp(action, "save") == 0) {
        request.action = RuntimeAction::Save;
    } else if (std::strcmp(action, "rest_try") == 0 || std::strcmp(action, "rest_save") == 0 ||
               std::strcmp(action, "rest_go") == 0) {
        if (std::strcmp(action, "rest_go") == 0) {
            request.action = RuntimeAction::RestGo;
        } else {
            request.action = std::strcmp(action, "rest_save") == 0 ? RuntimeAction::RestSave
                                                                  : RuntimeAction::RestPreview;
            JsonArray pulses = doc["pulses"].as<JsonArray>();
            if (pulses.size() != kJointCount) {
                RuntimeReply reply;
                reply.ok = false;
                std::strncpy(reply.message, "cinq impulsions attendues", sizeof(reply.message) - 1);
                return reply;
            }
            for (uint8_t i = 0; i < kJointCount; ++i) {
                const int pulse = pulses[i] | -1;
                if (pulse < 400 || pulse > 2800) {
                    RuntimeReply reply;
                    reply.ok = false;
                    std::strncpy(reply.message, "impulsion hors plage", sizeof(reply.message) - 1);
                    return reply;
                }
                request.restPulses[i] = static_cast<uint16_t>(pulse);
            }
            request.setRestPulses = true;
        }
    } else {
        RuntimeReply reply;
        reply.ok = false;
        std::strncpy(reply.message, "action inconnue", sizeof(reply.message) - 1);
        return reply;
    }
    return runtimeApply(request);
}

RuntimeReply applyCalibration(JsonDocument& doc) {
    RuntimeRequest request;
    request.jointIndex = doc["joint"] | -1;
    const char* action = doc["action"] | "";
    if (std::strcmp(action, "select") == 0) {
        request.action = RuntimeAction::SelectJoint;
    } else if (std::strcmp(action, "jog") == 0) {
        request.action = RuntimeAction::Jog;
        request.jogUs = doc["us"] | 0;
    } else if (std::strcmp(action, "origin") == 0) {
        request.action = RuntimeAction::CaptureOrigin;
    } else if (std::strcmp(action, "min") == 0) {
        request.action = RuntimeAction::CaptureMin;
    } else if (std::strcmp(action, "max") == 0) {
        request.action = RuntimeAction::CaptureMax;
    } else if (std::strcmp(action, "invert") == 0) {
        request.action = RuntimeAction::Invert;
    } else if (std::strcmp(action, "done") == 0) {
        request.action = RuntimeAction::MarkDone;
    } else if (std::strcmp(action, "zone") == 0) {
        request.action = RuntimeAction::ZoneOk;
    } else {
        RuntimeReply reply;
        reply.ok = false;
        std::strncpy(reply.message, "action inconnue", sizeof(reply.message) - 1);
        return reply;
    }
    return runtimeApply(request);
}

void fillDance(JsonDocument& doc, DancePatch& patch) {
    if (doc["bpm"].is<float>() || doc["bpm"].is<int>()) {
        patch.setBpm = true;
        patch.bpm = doc["bpm"].as<float>();
    }
    if (doc["energy"].is<float>() || doc["energy"].is<int>()) {
        patch.setEnergy = true;
        patch.energy = doc["energy"].as<float>();
    }
    if (doc["phase"].is<float>() || doc["phase"].is<int>()) {
        patch.setPhaseDeg = true;
        patch.phaseDeg = doc["phase"].as<float>();
    }
    if (doc["wrist"].is<float>() || doc["wrist"].is<int>()) {
        patch.setWristDeg = true;
        patch.wristDeg = doc["wrist"].as<float>();
    }
    DanceStyle style;
    if (danceStyleFromName(doc["style"] | "", style)) {
        patch.setStyle = true;
        patch.style = style;
    }
    DanceMode mode;
    if (danceModeFromName(doc["mode"] | "", mode)) {
        patch.setMode = true;
        patch.mode = mode;
    }
    FaceMode face;
    if (faceModeFromName(doc["face"] | "", face)) {
        patch.setFace = true;
        patch.face = face;
    }
    if (doc["brightness"].is<int>()) {
        patch.setBrightness = true;
        patch.brightness = static_cast<uint8_t>(doc["brightness"].as<int>());
    }
    if (doc["spotifyAuto"].is<bool>()) {
        patch.setSpotifyAuto = true;
        patch.spotifyAuto = doc["spotifyAuto"].as<bool>();
    }
}

void fillJoint(JsonDocument& doc, JointPatch& patch) {
    if (doc["minPulse"].is<int>()) {
        patch.setMinPulse = true;
        patch.minPulse = static_cast<uint16_t>(doc["minPulse"].as<int>());
    }
    if (doc["maxPulse"].is<int>()) {
        patch.setMaxPulse = true;
        patch.maxPulse = static_cast<uint16_t>(doc["maxPulse"].as<int>());
    }
    if (doc["neutral"].is<int>()) {
        patch.setNeutralPulse = true;
        patch.neutralPulse = static_cast<uint16_t>(doc["neutral"].as<int>());
    }
    if (doc["velocity"].is<float>() || doc["velocity"].is<int>()) {
        patch.setVelocity = true;
        patch.velocity = doc["velocity"].as<float>();
    }
    if (doc["accel"].is<float>() || doc["accel"].is<int>()) {
        patch.setAcceleration = true;
        patch.acceleration = doc["accel"].as<float>();
    }
    if (doc["inverted"].is<bool>()) {
        patch.setInverted = true;
        patch.inverted = doc["inverted"].as<bool>();
    }
}

void wipeBody(const HttpRequestView& request) {
    if (request.body != nullptr && request.bodyLength > 0) {
        std::memset(const_cast<char*>(request.body), 0, request.bodyLength);
    }
}

void replyApply(WiFiClient& client, const RuntimeReply& reply) {
    JsonDocument doc;
    doc["ok"] = reply.ok;
    doc["message"] = reply.message;
    char body[160];
    serializeJson(doc, body, sizeof(body));
    sendJson(client, reply.ok ? 200 : 400, body, nullptr);
}

void handleHttp(Slot& slot, const HttpRequestView& request, bool portal, uint32_t apIp) {
    const IPAddress remote = slot.client.remoteIP();
    const uint32_t host = (static_cast<uint32_t>(remote[0]) << 24) | (static_cast<uint32_t>(remote[1]) << 16) |
                          (static_cast<uint32_t>(remote[2]) << 8) | static_cast<uint32_t>(remote[3]);
    const bool onPortal = portal && ipv4Same24(host, apIp);
    const bool session = sessionMatches(request.session);
    const RoutePolicy policy = routePolicy(request.method, request.path);
    const bool post = std::strcmp(request.method, "POST") == 0;
    if (post && !request.clientHeader) {
        sendJson(slot.client, 403, "{\"ok\":false}", nullptr);
        return;
    }
    if (!routeAllowed(policy, session, onPortal)) {
        if (portal && std::strcmp(request.method, "GET") == 0) {
            sendRedirect(slot.client);
            return;
        }
        sendJson(slot.client, 401, "{\"ok\":false}", nullptr);
        return;
    }
    if (portal && captiveProbe(request.path)) {
        sendRedirect(slot.client);
        return;
    }
    if (request.websocket && std::strcmp(request.path, "/ws") == 0) {
        char accept[29];
        if (!websocketAccept(request.websocketKey, accept)) {
            sendText(slot.client, 400, "text/plain", "websocket", nullptr);
            return;
        }
        char head[192];
        std::snprintf(head, sizeof(head),
                      "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                      "Sec-WebSocket-Accept: %s\r\n\r\n",
                      accept);
        slot.client.print(head);
        slot.websocket = true;
        slot.length = 0;
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 &&
        (std::strcmp(request.path, "/") == 0 || std::strcmp(request.path, "/index.html") == 0)) {
        sendFile(slot.client, "/index.html", "text/html; charset=utf-8");
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 && std::strcmp(request.path, "/app.js") == 0) {
        sendFile(slot.client, "/app.js", "text/javascript; charset=utf-8");
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 && std::strcmp(request.path, "/style.css") == 0) {
        sendFile(slot.client, "/style.css", "text/css; charset=utf-8");
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 && std::strcmp(request.path, "/favicon.ico") == 0) {
        sendText(slot.client, 204, "text/plain", "", nullptr);
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 && std::strcmp(request.path, "/api/status") == 0) {
        buildStatus(gStatus, sizeof(gStatus));
        sendJson(slot.client, 200, gStatus, nullptr);
        return;
    }
    if (std::strcmp(request.method, "GET") == 0 && std::strcmp(request.path, "/api/scan") == 0) {
        wifiRequestScan();
        WifiScanItem items[12];
        const uint8_t count = wifiCopyScan(items, 12);
        JsonDocument doc;
        JsonArray list = doc["networks"].to<JsonArray>();
        for (uint8_t i = 0; i < count; ++i) {
            JsonObject item = list.add<JsonObject>();
            item["ssid"] = items[i].ssid;
            item["rssi"] = items[i].rssi;
            item["open"] = items[i].open;
        }
        char body[700];
        serializeJson(doc, body, sizeof(body));
        sendJson(slot.client, 200, body, nullptr);
        return;
    }
    if (!post) {
        sendText(slot.client, 404, "text/plain", "absent", nullptr);
        return;
    }
    JsonDocument doc;
    if (std::strcmp(request.path, "/api/logout") == 0) {
        gSession[0] = '\0';
        sendJson(slot.client, 200, "{\"ok\":true}", "Set-Cookie: dr=; HttpOnly; Path=/; Max-Age=0\r\n");
        return;
    }
    if (!readJson(request, doc) && std::strcmp(request.path, "/api/login") != 0) {
        sendJson(slot.client, 400, "{\"ok\":false}", nullptr);
        return;
    }
    if (std::strcmp(request.path, "/api/login") == 0) {
        if (!gThrottle.allow(millis())) {
            sendJson(slot.client, 429, "{\"ok\":false}", nullptr);
            return;
        }
        const char* password = doc["password"] | "";
        char stored[kAdminPasswordCapacity] = {};
        runtimeCopyAdminPassword(stored, sizeof(stored));
        const bool ok = adminPasswordEqual(stored, password);
        std::memset(stored, 0, sizeof(stored));
        if (!ok) {
            gThrottle.fail(millis());
            sendJson(slot.client, 401, "{\"ok\":false}", nullptr);
            return;
        }
        gThrottle.success();
        newSession();
        char extra[96];
        std::snprintf(extra, sizeof(extra), "Set-Cookie: dr=%s; HttpOnly; Path=/; Max-Age=86400\r\n", gSession);
        sendJson(slot.client, 200, "{\"ok\":true}", extra);
        return;
    }
    if (std::strcmp(request.path, "/api/control") == 0) {
        replyApply(slot.client, applyControl(doc));
        return;
    }
    if (std::strcmp(request.path, "/api/calibration") == 0) {
        replyApply(slot.client, applyCalibration(doc));
        return;
    }
    if (std::strcmp(request.path, "/api/dance") == 0) {
        RuntimeRequest command;
        command.action = RuntimeAction::ApplyDance;
        fillDance(doc, command.dance);
        replyApply(slot.client, runtimeApply(command));
        return;
    }
    if (std::strcmp(request.path, "/api/joint") == 0) {
        RuntimeRequest command;
        command.action = RuntimeAction::ApplyJoint;
        command.jointIndex = doc["joint"] | -1;
        fillJoint(doc, command.joint);
        replyApply(slot.client, runtimeApply(command));
        return;
    }
    if (std::strcmp(request.path, "/api/wifi") == 0) {
        RuntimeRequest command;
        command.action = RuntimeAction::RememberWifi;
        std::strncpy(command.ssid, doc["ssid"] | "", sizeof(command.ssid) - 1);
        std::strncpy(command.wifiPassword, doc["password"] | "", sizeof(command.wifiPassword) - 1);
        replyApply(slot.client, runtimeApply(command));
        return;
    }
    if (std::strcmp(request.path, "/api/wifi/forget") == 0) {
        RuntimeRequest command;
        command.action = RuntimeAction::ForgetWifi;
        command.forgetIndex = static_cast<uint8_t>(doc["index"] | 0);
        replyApply(slot.client, runtimeApply(command));
        return;
    }
    if (std::strcmp(request.path, "/api/spotify/forget") == 0) {
        replyApply(slot.client, runtimeClearSpotify());
        return;
    }
    if (std::strcmp(request.path, "/api/spotify") == 0) {
        const char* clientId = doc["clientId"] | "";
        const char* refreshToken = doc["refreshToken"] | "";
        const RuntimeReply reply = runtimeProvisionSpotify(clientId, refreshToken);
        wipeBody(request);
        replyApply(slot.client, reply);
        return;
    }
    sendText(slot.client, 404, "text/plain", "absent", nullptr);
}

void dropSlot(Slot& slot) {
    slot.client.stop();
    slot.used = false;
    slot.websocket = false;
    slot.length = 0;
}

void handleSocket(Slot& slot) {
    if (slot.length < 2) {
        return;
    }
    const uint8_t first = slot.data[0];
    const uint8_t second = slot.data[1];
    const bool fin = (first & 0x80u) != 0;
    const uint8_t opcode = first & 0x0Fu;
    const bool masked = (second & 0x80u) != 0;
    uint32_t payloadLen = second & 0x7Fu;
    size_t header = 2;
    if (!masked || payloadLen == 127 || !fin) {
        dropSlot(slot);
        return;
    }
    if (payloadLen == 126) {
        if (slot.length < 4) {
            return;
        }
        payloadLen = (static_cast<uint32_t>(slot.data[2]) << 8) | slot.data[3];
        header = 4;
    }
    if (payloadLen > 400 || slot.length < header + 4 + payloadLen) {
        if (payloadLen > 400) {
            dropSlot(slot);
        }
        return;
    }
    const uint8_t* mask = slot.data + header;
    uint8_t payload[400];
    const uint8_t* source = mask + 4;
    for (uint32_t i = 0; i < payloadLen; ++i) {
        payload[i] = source[i] ^ mask[i % 4];
    }
    const size_t frame = header + 4 + payloadLen;
    std::memmove(slot.data, slot.data + frame, slot.length - frame);
    slot.length -= frame;
    if (opcode == 0x8) {
        dropSlot(slot);
        return;
    }
    if (opcode == 0x9) {
        uint8_t pong[4] = {0x8A, static_cast<uint8_t>(payloadLen), 0, 0};
        if (payloadLen < 126) {
            slot.client.write(pong, 2);
            if (payloadLen > 0) {
                slot.client.write(payload, payloadLen);
            }
        }
    }
}

void takeClient() {
    if (!gServer.hasClient()) {
        return;
    }
    WiFiClient incoming = gServer.accept();
    int freeSlot = -1;
    for (int i = 0; i < kSlots; ++i) {
        if (!gSlots[i].used) {
            freeSlot = i;
            break;
        }
    }
    if (freeSlot < 0) {
        incoming.stop();
        return;
    }
    Slot& slot = gSlots[freeSlot];
    slot.client = incoming;
    slot.used = true;
    slot.websocket = false;
    slot.length = 0;
    slot.seenMs = millis();
}

}  // namespace

void webBegin(Logger& logger) {
    gFs = LittleFS.begin(false);
    if (gFs) {
        logger.info("web", "LittleFS monte");
    } else {
        logger.warn("web", "LittleFS absent. pio run -e esp32s3 -t uploadfs");
    }
    gServer.begin();
    logger.info("web", "http://dancingrobot.local une fois le lien etabli");
}

void webPoll(bool portal, uint32_t apIp) {
    takeClient();
    for (int i = 0; i < kSlots; ++i) {
        Slot& slot = gSlots[i];
        if (!slot.used) {
            continue;
        }
        if (!slot.client.connected()) {
            dropSlot(slot);
            continue;
        }
        while (slot.client.available() > 0 && slot.length + 1 < sizeof(slot.data)) {
            slot.data[slot.length++] = static_cast<uint8_t>(slot.client.read());
            slot.seenMs = millis();
        }
        if (slot.websocket) {
            handleSocket(slot);
            continue;
        }
        HttpRequestView request;
        const HttpParse parsed =
            parseHttpRequest(reinterpret_cast<const char*>(slot.data), slot.length, request);
        if (parsed == HttpParse::Incomplete) {
            if (millis() - slot.seenMs > 5000u) {
                dropSlot(slot);
            }
            continue;
        }
        if (parsed == HttpParse::Bad) {
            sendText(slot.client, 400, "text/plain", "requete", nullptr);
            dropSlot(slot);
            continue;
        }
        const bool upgrading = request.websocket;
        handleHttp(slot, request, portal, apIp);
        if (!slot.used) {
            continue;
        }
        if (upgrading && slot.websocket) {
            continue;
        }
        dropSlot(slot);
    }
}

void webPushStatus() {
    bool any = false;
    for (int i = 0; i < kSlots; ++i) {
        if (gSlots[i].used && gSlots[i].websocket) {
            any = true;
        }
    }
    if (!any) {
        return;
    }
    buildStatus(gStatus, sizeof(gStatus));
    for (int i = 0; i < kSlots; ++i) {
        if (gSlots[i].used && gSlots[i].websocket) {
            sendWs(gSlots[i].client, gStatus);
        }
    }
}

bool webHasClients() {
    for (int i = 0; i < kSlots; ++i) {
        if (gSlots[i].used) {
            return true;
        }
    }
    return false;
}

}  // namespace dancing
