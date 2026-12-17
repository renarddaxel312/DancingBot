#include "config/config_store.hpp"

#include <Preferences.h>

#include <cstring>

namespace dancing {
namespace {

constexpr const char* kConfigNs = "drobot_cfg";
constexpr const char* kSecretNs = "drobot_sec";
constexpr const char* kKey = "blob";

bool readNamespace(const char* ns, ByteBlob& out) {
    out.size = 0;
    Preferences prefs;
    if (!prefs.begin(ns, true)) {
        return false;
    }
    const size_t length = prefs.getBytesLength(kKey);
    if (length == 0 || length > ByteBlob::kCapacity) {
        prefs.end();
        return false;
    }
    const size_t read = prefs.getBytes(kKey, out.data, length);
    prefs.end();
    if (read != length) {
        out.size = 0;
        return false;
    }
    out.size = length;
    return true;
}

bool writeNamespace(const char* ns, const ByteBlob& in) {
    if (in.size == 0 || in.size > ByteBlob::kCapacity) {
        return false;
    }
    Preferences prefs;
    if (!prefs.begin(ns, false)) {
        return false;
    }
    const size_t written = prefs.putBytes(kKey, in.data, in.size);
    prefs.end();
    return written == in.size;
}

}  // namespace

class NvsConfigStore : public ConfigStore {
public:
    bool readConfig(ByteBlob& out) override { return readNamespace(kConfigNs, out); }
    bool writeConfig(const ByteBlob& in) override { return writeNamespace(kConfigNs, in); }
    bool readSecrets(ByteBlob& out) override { return readNamespace(kSecretNs, out); }
    bool writeSecrets(const ByteBlob& in) override { return writeNamespace(kSecretNs, in); }
};

ConfigStore& nvsConfigStore() {
    static NvsConfigStore store;
    return store;
}

}  // namespace dancing
