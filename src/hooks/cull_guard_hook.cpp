// A guard against a crash in the scene's cull pass (Core of Light #183, a player's report of 2026-12-11, 0.10.0-beta.4,
// Level_Hub with three players, about a minute after player 3 swapped his figure): a read of guest 0x8 in
// sub_8292C6A0, called from sub_82903200 <- sub_82857360 (the scene's render submission).
//
// sub_82903200 walks the render groups in the list at 0x82AA65F4 and hands each group's scene to sub_8292C6A0 with
// r7 = -1. That pass walks the scene's nodes (8-byte entries from [[scene + 16] + 4]) in one of two loops, by the
// flag bits of its r5 argument: loc_8292CC10 (cursor r22, node r25; bounds tested with vmsum4fp / vcmpgefp, then
// sub_8292C500) and loc_8292CCB8 (cursor r26, node r29; the vector test only). Both count r24 down and, for a node in
// view, call the fourth virtual function of [[node + 48] + 8] (lwz r6,48(node); lwz r3,8(r6); lwz r11,0(r3);
// lwz r10,12(r11); bctrl), then add the node's +140 to a total r23 that the pass hands on. Found 2026-12-12 by
// compiling the release build's generated file with line tables (debug/kit/host_to_guest.py): the report's host
// offset 0x201A is the first loop's `lwz r3,8(r6)` with r6 = 0, and its registers agree (r6 = 0, r5 = r25 = the node,
// r22 the cursor 8 bytes past its entry).
//
// The hooks run before that load in each loop (0x8292CC8C, 0x8292CD18): a node with no owner at +48, an owner with
// no object at +8, or an object whose vtable isn't in the game's image is skipped to the loop's next node
// (0x8292CCA8, 0x8292CD34), as a node out of view is. Such a node has nothing the pass could draw; the call would read
// guest memory near 0 or jump through garbage. A skipped node also leaves r23 alone, as one out of view does. With a
// live owner and object they return false and change nothing.
//
// The pointers are read only where guest memory can be read: the virtual heap and the image directly (the game's own
// heap keeps freed blocks committed, so a stale pointer there reads stale words, never an unmapped page), any other
// address only after the heap's commit check (rare: the check takes the heap's lock, so it stays off the common path).
// A code review on 2026-12-12 asked for both: the second loop, and no read through an unmapped page.
//
// Not reproduced in six kit runs of the report's case (route ssa_p3_leash_crash: player 3 swaps Trigger Happy for Sonic
// Boom, then walks to the leash in every direction); with the first hook in three of them it never fired, and the hub
// ran 185.5-187.6 FPS uncapped with it against 185.7 without (route ssa_cull_fps). A skipped node is logged (three
// times at most) with what the next look needs.

#include <atomic>
#include <cstdint>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

namespace {
constexpr uint32_t kImageStart = 0x82000000;
constexpr uint32_t kImageEnd = 0x83000000;

// The 4 bytes at `address`, or 0 when they can't be read.
uint32_t GuestWord(rex::memory::Memory* memory, uint8_t* base, uint32_t address) {
  if ((address & 3) != 0 || address < 0x10000) return 0;
  const bool heap = address >= 0x40000000u && address < 0x80000000u;
  const bool image = address >= kImageStart && address < kImageEnd;
  if (!heap && !image) {
    rex::memory::BaseHeap* region = memory->LookupHeap(address);
    rex::memory::HeapAllocationInfo info{};
    if (!region || !region->QueryRegionInfo(address, &info) || !(info.state & rex::memory::kMemoryAllocationCommit) ||
        !(info.protect & rex::memory::kMemoryProtectRead)) {
      return 0;
    }
  }
  return rex::memory::load_and_swap<uint32_t>(base + address);
}

// True (skip the node) when its owner, the owner's object or the object's vtable is missing.
bool SkipNode(uint32_t node, uint32_t owner, const char* loop, uint32_t cursor, uint32_t left, uint32_t scene) {
  rex::memory::Memory* memory = rex::system::kernel_state()->memory();
  uint8_t* base = memory->virtual_membase();
  const uint32_t object = owner ? GuestWord(memory, base, owner + 8) : 0;
  const uint32_t vtable = object ? GuestWord(memory, base, object) : 0;
  if (vtable >= kImageStart && vtable < kImageEnd) return false;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Scene: a node in view without its owner skipped ({} loop; node {:08X}, owner {:08X}, object {:08X}, "
                "vtable {:08X}; scene {:08X}, list cursor {:08X}, {} left; Core of Light #183)",
                loop, node, owner, object, vtable, scene, cursor, int32_t(left));
  }
  return true;
}
}  // namespace

// sub_8292C6A0's first loop, before lwz r3,8(r6) at 0x8292CC8C (jump_address_on_true 0x8292CCA8).
bool CullNodeGuard(PPCRegister& r6, PPCRegister& r22, PPCRegister& r24, PPCRegister& r25, PPCRegister& r28) {
  return SkipNode(r25.u32, r6.u32, "first", r22.u32, r24.u32, r28.u32);
}

// Its second loop, before lwz r3,8(r6) at 0x8292CD18 (jump_address_on_true 0x8292CD34).
bool CullNodeGuard2(PPCRegister& r6, PPCRegister& r26, PPCRegister& r24, PPCRegister& r29, PPCRegister& r28) {
  return SkipNode(r29.u32, r6.u32, "second", r26.u32, r24.u32, r28.u32);
}
