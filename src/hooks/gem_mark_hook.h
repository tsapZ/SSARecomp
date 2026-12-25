// A question mark in the Soul Gems while they bring random Skylanders (gem_mark_hook.cpp).

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

// From where_hook.cpp's hook at the start of the game's per-frame update, on the game thread: this level's gems show
// the question mark while run_gem_random is on in a Soul Gem run, and their Skylanders otherwise.
void GemMarkFrame(PPCContext& ctx, uint8_t* base);

// The game hands out the Soul Gem of this toy id and opens its message next: while the gems are random it names the one
// who joins.
void GemTaken(uint8_t* base, int toy);
// Something else is handed out: the message's texts and picture are the game's again.
void GemMessageOver(uint8_t* base);
// The picture of the message that opens next, by its texture's key: the question mark's while the message is ours.
uint32_t GemPicture(uint32_t key);
// The message's film gets its place in the page: the material's name for it, "questionmark" while the message is ours.
uint32_t GemFilmPlace(uint8_t* base, uint32_t item, uint32_t material_name);

}  // namespace ssarecomp
