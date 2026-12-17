#include "music/cache.hpp"

#include <cstring>

#if defined(ARDUINO)
#include <LittleFS.h>
#endif

namespace dancing {
namespace {

constexpr uint32_t kCacheMagic = 0x44424D43u;  // 'DBMC'
constexpr uint16_t kCacheVersion = 2;

void writeBytes(uint8_t*& cursor, size_t& left, const void* src, size_t n, bool& ok) {
    if (!ok || left < n) {
        ok = false;
        return;
    }
    std::memcpy(cursor, src, n);
    cursor += n;
    left -= n;
}

void readBytes(const uint8_t*& cursor, size_t& left, void* dst, size_t n, bool& ok) {
    if (!ok || left < n) {
        ok = false;
        return;
    }
    std::memcpy(dst, cursor, n);
    cursor += n;
    left -= n;
}

}  // namespace

bool ProfileCache::find(const char* trackId, MusicProfile& out) const {
    if (trackId == nullptr || trackId[0] == '\0') {
        return false;
    }
    for (uint8_t i = 0; i < count_; ++i) {
        if (std::strcmp(slots_[i].trackId, trackId) == 0) {
            out = slots_[i];
            return true;
        }
    }
    return false;
}

void ProfileCache::store(const MusicProfile& profile) {
    if (profile.trackId[0] == '\0') {
        return;
    }
    uint8_t slot = count_;
    for (uint8_t i = 0; i < count_; ++i) {
        if (std::strcmp(slots_[i].trackId, profile.trackId) == 0) {
            slot = i;
            break;
        }
    }
    if (slot == count_) {
        if (count_ < kMusicCacheSlots) {
            slot = count_;
            ++count_;
        } else {
            slot = 0;
            for (uint8_t i = 1; i < count_; ++i) {
                if (used_[i] < used_[slot]) {
                    slot = i;
                }
            }
        }
    }
    slots_[slot] = profile;
    used_[slot] = stamp_++;
}

void ProfileCache::clear() {
    count_ = 0;
    stamp_ = 1;
}

bool ProfileCache::encode(uint8_t* dst, size_t capacity, size_t& used) const {
    used = 0;
    if (dst == nullptr) {
        return false;
    }
    uint8_t* cursor = dst;
    size_t left = capacity;
    bool ok = true;
    const uint32_t magic = kCacheMagic;
    const uint16_t version = kCacheVersion;
    writeBytes(cursor, left, &magic, sizeof(magic), ok);
    writeBytes(cursor, left, &version, sizeof(version), ok);
    writeBytes(cursor, left, &count_, sizeof(count_), ok);
    for (uint8_t i = 0; i < count_; ++i) {
        writeBytes(cursor, left, &slots_[i], sizeof(MusicProfile), ok);
    }
    if (!ok) {
        return false;
    }
    used = static_cast<size_t>(cursor - dst);
    return true;
}

bool ProfileCache::decode(const uint8_t* src, size_t length) {
    clear();
    if (src == nullptr || length < 7) {
        return false;
    }
    const uint8_t* cursor = src;
    size_t left = length;
    bool ok = true;
    uint32_t magic = 0;
    uint16_t version = 0;
    uint8_t count = 0;
    readBytes(cursor, left, &magic, sizeof(magic), ok);
    readBytes(cursor, left, &version, sizeof(version), ok);
    readBytes(cursor, left, &count, sizeof(count), ok);
    if (!ok || magic != kCacheMagic || version != kCacheVersion || count > kMusicCacheSlots) {
        return false;
    }
    for (uint8_t i = 0; i < count; ++i) {
        MusicProfile profile;
        readBytes(cursor, left, &profile, sizeof(profile), ok);
        if (!ok) {
            clear();
            return false;
        }
        store(profile);
    }
    return true;
}

ProfileCache& musicCache() {
    static ProfileCache cache;
    return cache;
}

void musicCacheLoad() {
#if defined(ARDUINO)
    if (!LittleFS.begin(false)) {
        return;
    }
    File file = LittleFS.open("/music-cache.bin", "r");
    if (!file) {
        return;
    }
    uint8_t blob[7 + sizeof(MusicProfile) * kMusicCacheSlots];
    const size_t got = file.read(blob, sizeof(blob));
    file.close();
    musicCache().decode(blob, got);
#else
    (void)0;
#endif
}

void musicCacheSave() {
#if defined(ARDUINO)
    if (!LittleFS.begin(false)) {
        return;
    }
    uint8_t blob[7 + sizeof(MusicProfile) * kMusicCacheSlots];
    size_t used = 0;
    if (!musicCache().encode(blob, sizeof(blob), used)) {
        return;
    }
    File file = LittleFS.open("/music-cache.bin", "w");
    if (!file) {
        return;
    }
    file.write(blob, used);
    file.close();
#endif
}

}  // namespace dancing
