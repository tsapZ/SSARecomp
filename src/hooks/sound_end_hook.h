#pragma once

#include <cstdint>

namespace ssarecomp {

// Whether the sound system's call back(kind, info) means a block the game has given back already (sound_end_hook.cpp).
bool SoundBlockGone(uint8_t* base, uint32_t kind, uint32_t info);

}  // namespace ssarecomp
