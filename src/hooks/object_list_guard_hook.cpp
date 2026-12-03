// A guard against a crash that came up about 40 s into a new game in one run of three
// (2026-10-25, resolution scale 1; SSARecomp #32 has the same caller under RenderDoc): a read of
// guest 0x00000004 in sub_822895E0, called from sub_82631098 with r3 = 0.
//
// sub_822895E0 walks a list of game objects from the node in r3: the list's sentinel is the object
// at 0x82B5FAAC, a per-frame budget sits at 0x82BA92F0 (+12 the limit, +20 the count so far), the
// node to resume from at 0x82BB4F54 and the node being run at 0x82BB4F50; it calls the node's
// fourth virtual function and leaves 0x82BB4F50 for its caller. sub_82631098 passes it a manager's
// member (lwz r3,840(r31) at 0x82631280, the same for +844 further on), which can still be 0, and
// the walk's first lwz r3,4(r3) then reads guest 0x4. Its callers then run every node from
// 0x82BB4F50 on until the sentinel (0x82631294-0x826312B0).
//
// With r3 = 0 the hook returns at once (nothing to walk) and puts the sentinel into 0x82BB4F50,
// so the caller's loop ends right away too: after a full pass it holds the sentinel anyway, and the
// guard keeps it so on the first frames, before the game ever wrote it. sub_82289530, which goes
// on with the walk from 0x82BB4F50, gets the same guard (NullResumeNodeHook, 2026-11-12): with the
// list not made yet, the sentinel's own next is 0.
//
// The crash of #32 itself (a read of guest 0x368, seen under RenderDoc and again 2026-10-25 with
// an HD texture pack, both times when the game ran slowly): sub_82631098 runs a node of the same
// tree, the one in the global 0x82BB4F4C (lwz r31,20300(r27) at 0x826310C0), and calls
// sub_826326B8 first, which reads that node's +872 (0x368). With the global 0 there is no node to
// run, and the second hook returns at its start, before anything is changed (its counter at
// 0x82BB4FA8 is raised only after that).
//
// A third case of the same walk (Core of Light #76, a player's report of 2026-11-12, 0.5.0-beta.6,
// Level_021, a minute after the level loaded): sub_829B71D0, run for a node of the tree, calls the
// sixth virtual function of the node's member at +240. That member was already freed: its first
// word, the vtable, was a heap address (45249480) and the slot read from it 0x18C, so the call went
// to guest 0x18C ("Call to invalid or unregistered function"). DanglingMemberHook skips the call
// when the member or its vtable isn't in the game's image.
//
// A fourth case (2026-12-03 01:32, the night test round's arena sweep, PvP_Level_001 unloading for
// PvP_Level_002 with the portal prompt for player 2 still open; 1 of ~9300 logs): the node itself
// was freed. sub_82631098's four loops run every node from 0x82BB4F50 on (loc_82631294 for the list
// at +840, loc_82631328 for +844, loc_826313EC for +848, loc_826314B0 for +852: lwz r11,0(r3);
// lwz r10,8(r11); mtctr r10; bctrl; bl 0x82289530; the arena repro crashed in the +852 one),
// and the node in r3 (4677BFD0) had a heap address as its vtable (4677DCB0), whose third slot held
// 0x84: "Call to invalid or unregistered function at guest address 0x00000084", r29 = the sentinel,
// two DanglingMemberHook warnings right before it. DanglingNodeSkipHook (before the first lwz)
// skips such a node's call when its next (+4) still leads somewhere a walk can go (the sentinel,
// or a node with its vtable in the image): the loop's own bl 0x82289530 then steps on from it.
// DanglingNodeEndHook (one instruction later, reached only when the skip hook let a dead node
// through) ends the walk for this frame: the sentinel into 0x82BB4F50, and the jump to the loop's
// check (lwz r3,20304(r28); cmplw r3,r29) leaves the loop, as after a full pass.

#include <atomic>
#include <cstdint>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {

constexpr uint32_t kListSentinel = 0x82B5FAAC;
constexpr uint32_t kCurrentNode = 0x82BB4F50;
constexpr uint32_t kCurrentTreeNode = 0x82BB4F4C;
// The game's image: every vtable of a live guest object is in it.
constexpr uint32_t kImageStart = 0x82000000;
constexpr uint32_t kImageEnd = 0x83000000;

}  // namespace

// At the start of sub_822895E0 (return_on_true): true when there is no list to walk.
bool NullObjectListHook(PPCRegister& r3) {
  if (r3.u32 != 0) return false;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  rex::memory::store_and_swap<uint32_t>(base + kCurrentNode, kListSentinel);
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object list: sub_822895E0 was given no list (r3 = 0); skipped this frame (SSARecomp #32)");
  }
  return true;
}

// At the start of sub_82289530 (return_on_true): true when there is no list to go on with.
// sub_82289530 goes on with the walk from the node in 0x82BB4F50: it reads that node's next (+4)
// and walks on until the sentinel. In the first frames the sentinel can be in 0x82BB4F50 (put
// there by NullObjectListHook) while the list isn't made yet and the sentinel's own next is still
// 0: the walk then reads guest 0x4 (2026-11-12, a dev kit run, 36 s in on the title screen, right
// after NullObjectListHook's warnings; call chain sub_82289530 <- sub_82631098). Nothing to go on
// with: the sentinel stays in 0x82BB4F50, so the caller's loop ends at once.
bool NullResumeNodeHook(PPCRegister& r3) {
  (void)r3;  // the node comes from the global, not an argument
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t node = rex::memory::load_and_swap<uint32_t>(base + kCurrentNode);
  if (node != 0 && rex::memory::load_and_swap<uint32_t>(base + node + 4) != 0) return false;
  rex::memory::store_and_swap<uint32_t>(base + kCurrentNode, kListSentinel);
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object list: sub_82289530 found no list to go on with (node {:08X}); skipped this frame "
                "(SSARecomp #32)", node);
  }
  return true;
}

// At the start of sub_82631098 (return_on_true): true when the node to run (0x82BB4F4C) is 0.
bool NullTreeNodeHook(PPCRegister& r3) {
  (void)r3;  // the node comes from the global, not an argument
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (rex::memory::load_and_swap<uint32_t>(base + kCurrentTreeNode) != 0) return false;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object tree: sub_82631098 found no node at 0x82BB4F4C; skipped this frame (SSARecomp #32)");
  }
  return true;
}

// At the start of sub_829B71D0 (return_on_true): true when its object's member at +240 is gone. The
// function calls that member's sixth virtual function (lwz r3,240(r3); lwz r11,0(r3); lwz r10,24(r11);
// bctrl) and then hands the object on (sub_82269B90 or sub_8226A5D0 by the answer). A member whose
// vtable word isn't in the image was freed (or never made): skipping the function for this frame
// leaves the object alone instead of calling into garbage.
bool DanglingMemberHook(PPCRegister& r3) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t member = r3.u32 ? rex::memory::load_and_swap<uint32_t>(base + r3.u32 + 240) : 0;
  const uint32_t vtable = member ? rex::memory::load_and_swap<uint32_t>(base + member) : 0;
  if (vtable >= kImageStart && vtable < kImageEnd) return false;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object tree: an event handler's object {:08X} has a member {:08X} without a vtable ({:08X}); "
                "skipped (Core of Light #76, SSARecomp #32's family)", r3.u32, member, vtable);
  }
  return true;
}

namespace {

bool InImage(uint32_t value) { return value >= kImageStart && value < kImageEnd; }

// Whether the guest word at `address` can be read: a committed, readable page. QueryProtect alone said yes for a page
// that was reserved but never committed (its protection is the one asked for; 2026-12-03 review). Asked only for a
// dead node: its fields are freed memory and may point anywhere.
bool Readable(uint32_t address) {
  if (address == 0 || (address & 3) != 0) return false;
  rex::memory::BaseHeap* heap = rex::system::kernel_state()->memory()->LookupHeap(address);
  rex::memory::HeapAllocationInfo info{};
  return heap && heap->QueryRegionInfo(address, &info) && (info.state & rex::memory::kMemoryAllocationCommit) != 0 &&
         (info.protect & rex::memory::kMemoryProtectRead) != 0;
}

// A node the walk can step onto: the sentinel, or a readable node with its vtable in the image.
bool WalkableNode(uint8_t* base, uint32_t node) {
  if (node == kListSentinel) return true;
  return Readable(node) && Readable(node + 4) && InImage(rex::memory::load_and_swap<uint32_t>(base + node));
}

// A dead node's next (+4) still leads somewhere the walk can go. sub_82289530, which the skip jumps to, steps onto the
// next node and then calls the fourth virtual function of the node after it (lwz r10,4(r11); ... lwz r7,12(r8); bctr),
// so both have to be walkable (2026-12-03 review: one freed in the same unload would only move the crash there).
bool NextUsable(uint8_t* base, uint32_t node) {
  if (!Readable(node + 4)) return false;
  const uint32_t next = rex::memory::load_and_swap<uint32_t>(base + node + 4);
  if (!WalkableNode(base, next)) return false;
  return next == kListSentinel || WalkableNode(base, rex::memory::load_and_swap<uint32_t>(base + next + 4));
}

// The node drawn just before (0x82BB4F58) is copied by sub_82289530 from 0x82BB4F54.
constexpr uint32_t kResumeNode = 0x82BB4F54;

}  // namespace

// At the start of each of sub_82631098's four loops (loc_82631294, loc_82631328, loc_826313EC, loc_826314B0;
// jump_address_on_true: the loop's bl 0x82289530): true when the node in r3 is dead (its vtable word isn't in the
// image) and its next still usable: the node's call is skipped and the walk steps on. 0x82BB4F54 goes to 0 first, so
// the next node doesn't see the dead one as the node drawn before it: sub_82157540 compares that node's +12 (its
// geometry, often still there in freed memory) and would skip its vertex setup (2026-12-03 review). Live nodes cost
// one load and a compare.
bool DanglingNodeSkipHook(PPCRegister& r3) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t vtable = rex::memory::load_and_swap<uint32_t>(base + r3.u32);
  if (InImage(vtable) || !NextUsable(base, r3.u32)) return false;
  rex::memory::store_and_swap<uint32_t>(base + kResumeNode, 0);
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object tree: an update node {:08X} without a vtable ({:08X}); skipped it, the walk goes on "
                "(SSARecomp #32's family, 2026-12-03)", r3.u32, vtable);
  }
  return true;
}

// One instruction later (jump_address_on_true: the loop's check): true when the node is dead and the skip hook found
// no usable next. The walk ends for this frame: the sentinel into 0x82BB4F50 ends the loop at its check.
bool DanglingNodeEndHook(PPCRegister& r3) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t vtable = rex::memory::load_and_swap<uint32_t>(base + r3.u32);
  if (InImage(vtable)) return false;
  rex::memory::store_and_swap<uint32_t>(base + kCurrentNode, kListSentinel);
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("Object tree: an update node {:08X} without a vtable ({:08X}) and no way on; ended the walk for this "
                "frame (SSARecomp #32's family, 2026-12-03)", r3.u32, vtable);
  }
  return true;
}
