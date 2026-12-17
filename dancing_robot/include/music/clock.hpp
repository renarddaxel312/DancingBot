#pragma once

#include "spotify/player.hpp"

#include <cstdint>

namespace dancing {

// Horloge de lecture. Elle avance entre deux réponses Spotify à partir d'une
// horloge monotone. Le battement déduit du BPM et de la progression n'est pas
// une grille mesurée : le décalage `beatOffsetMs` ne fait que le recaler.
class MusicClock {
public:
    void reset();
    void observe(const char* trackId, uint32_t progressMs, uint32_t durationMs, bool playing, uint32_t nowMs);
    uint32_t progressAt(uint32_t nowMs) const;
    bool beatAt(uint32_t nowMs, float bpm, int16_t offsetMs, float& phase, uint32_t& index) const;
    bool playing() const { return playing_; }
    bool snapped() const { return snapped_; }
    bool haveTrack() const { return have_; }

private:
    bool have_ = false;
    bool playing_ = false;
    bool snapped_ = false;
    char trackId_[kTrackIdCapacity]{};
    uint32_t anchorProgress_ = 0;
    uint32_t anchorNow_ = 0;
    uint32_t durationMs_ = 0;
};

}  // namespace dancing
