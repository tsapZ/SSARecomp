// The Extras page's cheats (settings_pages.cpp), done each frame from where_hook.cpp's hook of the
// game's per-frame state update.

#pragma once

#include <cstdint>

namespace ssarecomp {

// Called at the start of the game's per-frame update while it plays (game state 2).
void ApplyExtras(uint8_t* base);

// A player object's Skylander: its health now and its full health. False while it isn't set up.
bool ReadSkylanderHealth(uint8_t* base, uint32_t player_object, float& now, float& full);
void WriteSkylanderHealth(uint8_t* base, uint32_t player_object, float health);

}  // namespace ssarecomp
