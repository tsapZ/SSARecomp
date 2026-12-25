// A shop character in the hub (seller_hook.cpp), behind run_seller, off by default.

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

// Places the character once per visit to the hub and watches for it. From where_hook.cpp's hook at the start of the
// game's per-frame update, on the game thread.
void SellerFrame(PPCContext& ctx, uint8_t* base);

}  // namespace ssarecomp
