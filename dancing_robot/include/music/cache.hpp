#pragma once

#include "music/profile.hpp"

#include <cstddef>
#include <cstdint>

namespace dancing {

constexpr uint8_t kMusicCacheSlots = 8;

class ProfileCache {
public:
    bool find(const char* trackId, MusicProfile& out) const;
    void store(const MusicProfile& profile);
    void clear();
    uint8_t size() const { return count_; }
    bool encode(uint8_t* dst, size_t capacity, size_t& used) const;
    bool decode(const uint8_t* src, size_t length);

private:
    MusicProfile slots_[kMusicCacheSlots]{};
    uint32_t used_[kMusicCacheSlots]{};
    uint8_t count_ = 0;
    uint32_t stamp_ = 1;
};

ProfileCache& musicCache();
void musicCacheLoad();
void musicCacheSave();

}  // namespace dancing
