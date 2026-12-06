// Gather: every other player to the one who pressed gather_buttons (gather_hook.cpp).

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

// The button entry and its handler (the lib's ButtonAction::kGather). After the lib's input is set up.
void InstallGather();

// Moves the players for a press since the last frame. From where_hook.cpp's hook at the start of the game's
// per-frame update, on the game thread; an atomic read when nothing was pressed.
void GatherFrame(PPCContext& ctx, uint8_t* base);

}  // namespace ssarecomp
