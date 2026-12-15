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

// An extra player (by his control user: player 3's 3, player 4's 2) to player 1 (GatherFrame says where), at the
// next frame's GatherFrame, also in a cutscene (extra_players_hook.cpp part 29: a cutscene moved players 1 and 2
// on without him). From the game thread.
void RequestExtraToFirst(uint32_t user);

// An extra player (by his control user) one step aside from where he stands, at the next frame's GatherFrame
// (extra_players_hook.cpp part 35: after a level's start he stood inside another player). From the game thread.
void RequestExtraAside(uint32_t user);

}  // namespace ssarecomp
