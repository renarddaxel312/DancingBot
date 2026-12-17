#pragma once

#include "motion/dance_engine.hpp"
#include "music/profile.hpp"

namespace dancing {

void fillMotionCue(const MusicProfile& profile, const JointConfig joints[kJointCount], uint32_t beatIndex,
                   MotionCue& cue);
// Au changement de morceau, la dernière cue procédurale continue tant que le
// profil du titre en lecture n'est pas encore celui de ce titre.
bool holdPreviousProcedural(bool profileMatchesTrack, bool havePreviousCue, bool performing);
MusicProfile simulatedProfile(const char* name);

}  // namespace dancing
