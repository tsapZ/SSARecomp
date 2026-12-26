// Gold and experience gained right before a change of Skylander aren't lost.
//
// Every character has an object that keeps the values of its figure. sub_8275DBC8 gets each change: with a new level, gold
// spent, or 100 gold gathered since the last write the timer at +144 becomes 0; a smaller gain sets it to 5 s, and the one at
// +148 to 30 s, which a row of gains can't push further. sub_8275D370 runs both, every frame, and at 0 saves the figure
// (sub_8275AC68). Our portal menu and the quick swap take the figure off faster than that.
//
// Before the timers run, the menu (skylanders-portal portal/save_wait.h) hears whether one waits. When the menu waits to take
// that figure off, the timer becomes 0, as the game itself makes it for a new level, and the game saves in the same call.
// Nothing else is written here, and in ordinary play nothing is saved earlier than before.
//
// Read in the recompiled code on 2026-12-26 (constants 5.0, 30.0 and 0.0 in the image). Safe: the function reads and writes
// these very fields of the same object right after, and a save that can't begin yet (the portal is busy) puts the 0 back
// itself and tries again in the next frame. Players 3 and 4 have such objects of their own, with their own toys.

#include <cstdint>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "portal/save_wait.h"

namespace {

constexpr uint32_t kState = 100;   // 1 and 2 while it is loaded, 3 when another toy stands there: nothing is saved then
constexpr uint32_t kSerial = 132;  // the first four bytes of the figure, the lowest first
constexpr uint32_t kTimer = 144;   // seconds until the save, below 0 for none
constexpr uint32_t kLoaded = 204;

}  // namespace

extern "C" void __imp__sub_8275D370(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_8275D370) {
  uint8_t* const save = base + ctx.r3.u32;
  if (save[kLoaded]) {
    const uint32_t state = rex::memory::load_and_swap<uint32_t>(save + kState);
    const bool waits = rex::memory::load_and_swap<float>(save + kTimer) >= 0.0f && (state < 1 || state > 3);
    const uint32_t serial = rex::memory::load_and_swap<uint32_t>(save + kSerial);
    if (skylanders::portal::GameFigureSaves().Report(serial, waits) && waits) {
      rex::memory::store_and_swap<float>(save + kTimer, 0.0f);
    }
  }
  __imp__sub_8275D370(ctx, base);
}
