// Leaving a level while a giant spider's silk pulls a Skylander no longer blocks every teleporter (SSARecomp #98).
//
// While a spider pulls (lux::SpyroSpiderPullSilk, table 0x820B1218), the byte 0x82BB4D29 says so for the whole game: a second
// spider doesn't pull then, and a lux::SpyroTeleportTrigger (sub_829491E0) does nothing. Only the spider's own update takes it
// back (sub_828CB8E8, state 6 at component +104). A beaten spider still ends its pull. But when the level is left or begins again
// during a pull, nobody takes it back: every teleporter stays dead until the game is closed.
//
// So the component gives the byte back when it is destroyed with a pull still going (states 1 to 3). Safe: only one can pull at a
// time, so the byte was this one's, and a component without a pull (state 0) leaves it alone.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "hooks/extra_seats.h"

REXCVAR_DEFINE_BOOL(fix_spider_silk, true, "Extras",
                    "Test: false lets a level left during a spider's pull block the teleporters, as in the game");

namespace {

constexpr uint32_t kPullRuns = 0x82BB4D29;  // a byte
constexpr uint32_t kState = 104;            // 0 rest, 1 starts, 2 pulls, 3 bites, 6 ends

}  // namespace

// In the destructor sub_828CB378, r31 the component.
void SpiderSilkGoneHook(PPCRegister& r31) {
  if (!REXCVAR_GET(fix_spider_silk)) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (ssarecomp::guest::Load(base, r31.u32 + kState) == 0 || base[kPullRuns] == 0) return;
  base[kPullRuns] = 0;
  REXLOG_INFO("Spider's silk: the level was left during a pull, the teleporters work again");
}
