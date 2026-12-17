#pragma once

#include "config/types.hpp"

namespace dancing {

// Stockage persistant. L'implémentation NVS est réservée à l'ESP32.
// Les tests utilisent une mémoire vive.
class ConfigStore {
public:
    virtual ~ConfigStore() = default;
    virtual bool readConfig(ByteBlob& out) = 0;
    virtual bool writeConfig(const ByteBlob& in) = 0;
    virtual bool readSecrets(ByteBlob& out) = 0;
    virtual bool writeSecrets(const ByteBlob& in) = 0;
};

class MemoryConfigStore : public ConfigStore {
public:
    bool readConfig(ByteBlob& out) override {
        return read(hasConfig_, config_, out);
    }

    bool writeConfig(const ByteBlob& in) override {
        return write(hasConfig_, config_, in);
    }

    bool readSecrets(ByteBlob& out) override {
        return read(hasSecrets_, secrets_, out);
    }

    bool writeSecrets(const ByteBlob& in) override {
        return write(hasSecrets_, secrets_, in);
    }

private:
    static bool read(bool present, const ByteBlob& src, ByteBlob& out) {
        if (!present) {
            out.size = 0;
            return false;
        }
        out = src;
        return true;
    }

    static bool write(bool& present, ByteBlob& dst, const ByteBlob& in) {
        if (in.size > ByteBlob::kCapacity) {
            return false;
        }
        dst = in;
        present = true;
        return true;
    }

    bool hasConfig_ = false;
    bool hasSecrets_ = false;
    ByteBlob config_{};
    ByteBlob secrets_{};
};

}  // namespace dancing
