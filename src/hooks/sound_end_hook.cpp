// The end of a sound no longer writes into memory that belongs to something else (SSARecomp #86, crashes in Heroic Challenges).
//
// Read in the recompiled code: sub_828659C0 starts a sound that belongs to an object. It takes a block of 32 bytes from the
// small block pool for it (+0 the sound's event, +4 the object, +8 the number of this playing, +24 its length) and gives the
// sound system (Audiokinetic Wwise) the block's address, to be called back with: sub_828657E0(kind, info), info +0 the block,
// +4 the object, +8 the playing, +12 the event. Kind 1, the sound has ended: block +8 = 0. Kind 8: block +24 = the length.
// But sub_82156830 gives the block back to the pool, when the owner of the sound goes away, without telling the sound system.
// Ends the sound after that, the 0 goes into whatever got the block next. Seen 2026-12-29 while Heroic Challenge 14 was
// started again and again: a tree node's parent and the method pointer of a character's AI, both at +8 of a block of 32
// bytes; the next call through that pointer was the crash. The original game does the same, it only gets there more rarely.
//
// So the block has to be the one the sound was started with: same event, same object, and for the end the same playing.
// Safe: a sound that is still wanted passes this, and nobody reads the block of one that isn't.

#include <atomic>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "hooks/extra_seats.h"
#include "hooks/sound_end_hook.h"

#if defined(SKYLANDERS_DEVKIT)
REXCVAR_DEFINE_BOOL(sound_end_check, true, "Extras", "Test: false lets a sound's end write into a block given back, as in the game");
#endif

namespace {

using ssarecomp::guest::Load;

constexpr uint32_t kEnded = 1, kLength = 8;

// The block's page may have gone back to the system in the meantime.
bool Readable(uint32_t address) {
  auto* kernel = rex::system::kernel_state();
  auto* heap = kernel ? kernel->memory()->LookupHeap(address) : nullptr;
  rex::memory::HeapAllocationInfo info;
  return heap && heap->QueryRegionInfo(address, &info) && (info.state & rex::memory::kMemoryAllocationCommit) &&
         (info.protect & rex::memory::kMemoryProtectRead);
}

}  // namespace

// Asked by the call back's one hook, in loop_sound_hook.cpp: whether this call must not write.
bool ssarecomp::SoundBlockGone(uint8_t* base, uint32_t kind, uint32_t info) {
  if (kind != kEnded && kind != kLength) return false;
  const uint32_t block = Load(base, info);
  if (Readable(block) && Load(base, block) == Load(base, info + 12) && Load(base, block + 4) == Load(base, info + 4) &&
      (kind == kLength || Load(base, block + 8) == Load(base, info + 8))) {
    return false;
  }
  static std::atomic<uint32_t> late{0};
  const uint32_t n = ++late;
  if (n <= 20 || n % 100 == 0) {
    REXLOG_INFO("Sounds: number {} that ended (kind {}) after its block {:08X} was given back", n, kind, block);
  }
#if defined(SKYLANDERS_DEVKIT)
  if (!REXCVAR_GET(sound_end_check)) return false;
#endif
  return true;
}
