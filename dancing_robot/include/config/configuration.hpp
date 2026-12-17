#pragma once

#include "config/config_store.hpp"

namespace dancing {

uint32_t crc32(const uint8_t* data, size_t length);

// Encode la configuration exportable. N'écrit jamais les secrets.
ConfigError encodeConfig(const AppConfig& config, ByteBlob& out);
ConfigError decodeConfig(const ByteBlob& in, AppConfig& out);

ConfigError encodeSecrets(const Secrets& secrets, ByteBlob& out);
ConfigError decodeSecrets(const ByteBlob& in, Secrets& out);

ConfigError validateConfig(const AppConfig& config);

// `classicEsp32` décrit la puce ESP32 (pas S3) : SDA 21 et SCL 22 sont
// valides, les GPIO 6 à 11 sont ceux de la flash.
bool gpioAcceptable(int8_t pin, bool optional, bool classicEsp32);

class ConfigurationManager {
public:
    explicit ConfigurationManager(ConfigStore& store);

    ConfigLoadStatus load();
    bool saveConfig();
    bool saveSecrets();
    bool writeConfigBlob(const ByteBlob& blob);
    bool writeSecretsBlob(const ByteBlob& blob);

    const AppConfig& config() const { return config_; }
    AppConfig& config() { return config_; }
    const Secrets& secrets() const { return secrets_; }

    bool hasRefreshToken() const;
    bool allJointsCalibrated() const;
    uint8_t wifiNetworkCount() const { return config_.wifiCount; }

    bool setWifiNetwork(uint8_t index, const char* ssid, const char* password);
    bool rememberWifi(const char* ssid, const char* password);
    bool forgetWifi(uint8_t index);
    bool setAdminPassword(const char* password);
    bool setSpotifyClientId(const char* clientId);
    bool setSpotifyRefreshToken(const char* refreshToken);
    void clearSpotify();

    // Blob de configuration seul, identique à ce qui est écrit en NVS public.
    ConfigError exportConfig(ByteBlob& out) const;

    static AppConfig makeDefaults();
    static Secrets makeEmptySecrets();

private:
    ConfigStore& store_;
    AppConfig config_{};
    Secrets secrets_{};
};

}  // namespace dancing
