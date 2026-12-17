#include "music/clock.hpp"
#include "spotify/player.hpp"

#include <cmath>
#include <cstring>

namespace dancing {
namespace {

constexpr int32_t kSeekSnapMs = 1500;

uint32_t elapsed(uint32_t nowMs, uint32_t anchorMs) {
    return static_cast<uint32_t>(static_cast<int32_t>(nowMs - anchorMs));
}

}  // namespace

void MusicClock::reset() {
    have_ = false;
    playing_ = false;
    snapped_ = false;
    trackId_[0] = '\0';
    anchorProgress_ = 0;
    anchorNow_ = 0;
    durationMs_ = 0;
}

void MusicClock::observe(const char* trackId, uint32_t progressMs, uint32_t durationMs, bool playing,
                         uint32_t nowMs) {
    const char* id = trackId == nullptr ? "" : trackId;
    const bool changed = !have_ || std::strcmp(trackId_, id) != 0;
    if (changed) {
        std::strncpy(trackId_, id, sizeof(trackId_) - 1);
        trackId_[sizeof(trackId_) - 1] = '\0';
        anchorProgress_ = progressMs;
        anchorNow_ = nowMs;
        durationMs_ = durationMs;
        have_ = id[0] != '\0';
        playing_ = playing && have_;
        snapped_ = true;
        return;
    }
    durationMs_ = durationMs;
    if (!playing) {
        anchorProgress_ = progressAt(nowMs);
        anchorNow_ = nowMs;
        playing_ = false;
        snapped_ = false;
        return;
    }
    if (!playing_) {
        anchorProgress_ = progressMs;
        anchorNow_ = nowMs;
        playing_ = true;
        snapped_ = true;
        return;
    }
    const uint32_t predicted = anchorProgress_ + elapsed(nowMs, anchorNow_);
    const int32_t error = static_cast<int32_t>(progressMs) - static_cast<int32_t>(predicted);
    snapped_ = error > kSeekSnapMs || error < -kSeekSnapMs;
    const int32_t corrected =
        snapped_ ? static_cast<int32_t>(progressMs) : static_cast<int32_t>(predicted) + error / 4;
    anchorProgress_ = corrected > 0 ? static_cast<uint32_t>(corrected) : 0;
    anchorNow_ = nowMs;
    playing_ = true;
}

uint32_t MusicClock::progressAt(uint32_t nowMs) const {
    if (!have_) {
        return 0;
    }
    uint32_t progress = anchorProgress_;
    if (playing_) {
        progress += elapsed(nowMs, anchorNow_);
    }
    if (durationMs_ > 0 && progress > durationMs_) {
        return durationMs_;
    }
    return progress;
}

bool MusicClock::beatAt(uint32_t nowMs, float bpm, int16_t offsetMs, float& phase, uint32_t& index) const {
    phase = 0.0f;
    index = 0;
    if (!have_ || !std::isfinite(bpm) || bpm < 40.0f || bpm > 250.0f) {
        return false;
    }
    const float period = 60000.0f / bpm;
    int32_t position = static_cast<int32_t>(progressAt(nowMs)) + static_cast<int32_t>(offsetMs);
    if (position < 0) {
        position = 0;
    }
    index = static_cast<uint32_t>(static_cast<float>(position) / period);
    phase = (static_cast<float>(position) / period) - static_cast<float>(index);
    return true;
}

}  // namespace dancing
