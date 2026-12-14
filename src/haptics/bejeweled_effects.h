#pragma once

// What each board event feels like, ported from Haptic Vision (haptic_vision/bejeweled.py and
// ideas/gems.py), which stays the reference: tools/linux/compare_effects.py checks them.

#include "effects.h"

namespace haptics {

struct Strengths {
    double cursor = 0.6, explosion = 1.0, stacking = 0.8;
};

// `message` is one line as listed in src/mod/haptics.cpp. Empty when there is nothing to feel.
Effect EffectFor(const char* message, const Strengths& strengths, Random* random);

}  // namespace haptics
