// A guard against a crash in the scene's cull pass (Core of Light #183, a player's report of 2026-12-11, 0.10.0-beta.4,
// Level_Hub with three players, about a minute after player 3 swapped his figure): a read of guest 0x8 in
// sub_8292C6A0, called from sub_82903200 <- sub_82857360 (the scene's render submission).
//
// sub_82903200 walks the render groups in the list at 0x82AA65F4 and hands each group's scene to sub_8292C6A0 with
// r7 = -1. That pass walks the scene's nodes (8-byte entries from [[scene + 16] + 4]; r22 the cursor, r24 the count
// left), tests each node's bounds against the view (vmsum4fp / vcmpgefp, then sub_8292C500) and, for a node in view,
// calls the fourth virtual function of [[node + 48] + 8] (loc_8292CC80: lwz r6,48(r25); lwz r3,8(r6); lwz r11,0(r3);
// lwz r10,12(r11); bctrl) and adds the node's +140 to r23. Found 2026-12-12 by compiling the release build's
// generated file with line tables (debug/kit/host_to_guest.py): the host offset 0x201A is `lwz r3,8(r6)` with r6 = 0,
// and the report's registers agree (r6 = 0, r5 = r25 = the node, r4 = r31).
//
// The hook runs at 0x8292CC8C, before that load: a node with no +48, or whose +48 has no object at +8, or an object
// whose vtable isn't in the game's image, is skipped (to 0x8292CCA8, the loop's next node), as a node out of view is.
// Such a node has nothing the pass could draw; the call would read guest memory near 0 or jump through garbage. The
// loop's next lines only add the node's +140 to a total r23 that the pass hands on; a skipped node counts as one out
// of view does. With a live owner and object it returns false and changes nothing.
//
// Not reproduced in six kit runs of the report's case (route ssa_p3_leash_crash: player 3 swaps Trigger Happy for Sonic
// Boom, then walks to the leash in every direction), with the guard in three of them: it never fired, and the hub ran
// 185.5-187.6 FPS uncapped with it against 185.7 without (route ssa_cull_fps), so the hook in this loop costs nothing
// measurable. A skipped node is logged (three times at most) with what the next look needs.

#include <atomic>
#include <cstdint>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {
constexpr uint32_t kImageStart = 0x82000000;
constexpr uint32_t kImageEnd = 0x83000000;

bool Readable(uint32_t address) { return address >= 0x10000 && address < 0xFFFF0000u; }
}  // namespace

bool CullNodeGuard(PPCRegister& r6, PPCRegister& r22, PPCRegister& r24, PPCRegister& r25, PPCRegister& r28) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t owner = r6.u32;
  const uint32_t object = Readable(owner) ? rex::memory::load_and_swap<uint32_t>(base + owner + 8) : 0;
  const uint32_t vtable = Readable(object) ? rex::memory::load_and_swap<uint32_t>(base + object) : 0;
  if (vtable >= kImageStart && vtable < kImageEnd) return false;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Scene: a node in view without its owner skipped (node {:08X}, owner {:08X}, object {:08X}, vtable "
                "{:08X}; scene {:08X}, list cursor {:08X}, {} left; Core of Light #183)",
                r25.u32, owner, object, vtable, r28.u32, r22.u32, int32_t(r24.u32));
  }
  return true;
}
