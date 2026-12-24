// A question mark in the Soul Gems while they bring random Skylanders (gem_mark_hook.cpp).

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

// From where_hook.cpp's hook at the start of the game's per-frame update, on the game thread: this level's gems show
// the question mark while run_gem_random is on in a Soul Gem run, and their Skylanders otherwise.
void GemMarkFrame(PPCContext& ctx, uint8_t* base);

}  // namespace ssarecomp
