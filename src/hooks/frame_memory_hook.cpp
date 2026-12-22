// The per-frame memory gets more room (Core of Light #251: a crash in Oilspill Island, 4 min 40 into
// the level, on three threads within 15 ms).
//
// The game has two pools for what lives one frame only (pointers 0x82BB4F60 and 0x82BB4F64, made by
// sub_8262D780 with 4 MB each) and takes them in turn (sub_82631A20). About 25 copies of one small
// function hand memory out by moving 0x82BB4F68 on, and none of them looks at the end. Right behind
// the second pool lie the job worker's block and the job lists: a frame that takes too much writes over
// them, and the worker reads a broken pointer while the main thread calls a number. That was the
// report's picture; with pools of 640 KB the game does the same on the title screen (2026-12-17).
//
// What made that frame so big is open: all 28 story levels stay under 1.3 MB. So each pool gets 16 MB
// (only the pages a frame really uses cost memory), and the log says it when a frame takes more than the
// game's own pool held.

#include <cstdint>

#include <rex/logging.h>
#include <rex/ppc/context.h>

namespace {

constexpr uint32_t kGamesOwnPool = 4u << 20;
constexpr uint32_t kPool = 16u << 20;
// More than any frame can take: at the first call the game's pointer is still 0, and 0 minus the pool's address
// came out as 3 GB. That stayed the most ever seen, so no later frame was ever logged (up to 0.11.0-beta.7).
constexpr uint32_t kNotASize = 256u << 20;

}  // namespace

// sub_8287DBC0 at 0x8287DBE4 (li r3,0, right after lis r4,64): r4 the size of each pool.
void FrameMemorySizeHook(PPCRegister& r4) {
  if (r4.u32 == kGamesOwnPool) r4.u64 = kPool;
}

// sub_82631A20 at 0x82631A74: r8 what the frame that just ended took, in bytes. Main thread only.
void FrameMemoryUsedHook(PPCRegister& r8) {
  static uint32_t most = kGamesOwnPool;
  static int logged = 0;
  if (r8.u32 <= most || r8.u32 >= kNotASize || logged >= 8) return;
  most = r8.u32;
  ++logged;
  REXLOG_WARN("Frame memory: one frame took {} KB; the game's own pool held {} KB, ours {} KB", r8.u32 >> 10,
              kGamesOwnPool >> 10, kPool >> 10);
}
