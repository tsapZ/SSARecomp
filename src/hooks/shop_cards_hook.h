#pragma once
// The run's shop in the game's own upgrade menu (shop_cards_hook.cpp). Everything on the game thread.

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

// Opens it for `player` (0-3; `user` is the game's control user of theirs) and this visit to the seller. False: nothing to
// sell now, or the menu can't open; then the library's shop page (portal_rex/run_shop.h) says what there is to say.
bool OpenShopCards(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t user, uint32_t visit);

// Once a frame while the hub is there: notices when the menu went another way.
void ShopCardsFrame(PPCContext& ctx, uint8_t* base);

}  // namespace ssarecomp
