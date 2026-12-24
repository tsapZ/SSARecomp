// Gather: every other player to the one who pressed gather_buttons (gather_hook.cpp).

#pragma once

#include <cstdint>
#include <optional>

#include <rex/ppc/context.h>

#include "portal_rex/portal_menu.h"

namespace ssarecomp {

// The button entry and its handler (the lib's ButtonAction::kGather). After the lib's input is set up.
void InstallGather();

// The point over a user's Skylander on the screen (0 .. 1), from the last fifth of a second; nullopt when it isn't in
// view (extra_players_hook.cpp, for the swap wheel). Any thread.
std::optional<skylanders::ScreenPoint> SkylanderOnScreen(uint32_t user);

// Moves the players for a press since the last frame. From where_hook.cpp's hook at the start of the game's
// per-frame update, on the game thread; an atomic read when nothing was pressed.
void GatherFrame(PPCContext& ctx, uint8_t* base);

// An extra player (by his control user: player 3's 3, player 4's 2) to player 1 (GatherFrame says where), at the
// next frame's GatherFrame, also in a cutscene (extra_players_hook.cpp part 29: a cutscene moved players 1 and 2
// on without him). From the game thread.
void RequestExtraToFirst(uint32_t user);

// Whether such a move would be made now: not on a load, in an arena, or under the portal prompt or a session screen.
bool ExtraMovesTaken(uint8_t* base);

// An extra player (by his control user) one step aside from where he stands, at the next frame's GatherFrame
// (extra_players_hook.cpp part 35: after a level's start he stood inside another player). From the game thread.
void RequestExtraAside(uint32_t user);

// An extra player (by his control user) to this place, at the next frame's GatherFrame, also in a cutscene
// (extra_players_hook.cpp part 48: a scene let him sink). From the game thread.
void RequestExtraToPlace(uint32_t user, float x, float y, float z);

}  // namespace ssarecomp
