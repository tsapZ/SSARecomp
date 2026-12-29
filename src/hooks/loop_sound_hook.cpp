// SSARecomp #82: an attack sound that loops goes on after the attack until the level ends (Cynder's breath, Zap's goo, Voodood).
//
// Read in the recompiled code: sub_828659C0 makes a lux::Sound (+0 event id, +8 playing id, +12 the entity it follows) and
// sub_828658F0 posts it. The sound manager's list (+56; node +4 next, +8 sound, +12 control block with its strong count at +4)
// holds one reference, the one who plays the sound the other. A loop stops only with sub_82581F00(playing id, 160 ms, curve 4)
// from that owner's handle. Nothing in the game looks for a loop whose owner is gone.
//
// The players' case never came up in our own runs (over 300 loops, with and without long frames), so this does two things: it
// ends a loop in each of the three ways one can be left behind, with the game's own stop, and says in the log which way it was.
//   1. A sound player (sub_827FE6E8) or a character (sub_828238A0) starts its loop again over the handle of the one that plays.
//   2. Only the manager's list holds the loop any more, and nobody stopped it.
//   3. It was stopped, and four seconds later it still plays (the game's stops take up to about two and a half).
// Only the events below are touched. In our runs none of the three ever happened to a loop the game still wanted.

#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "hooks/sound_end_hook.h"

#if defined(SKYLANDERS_DEVKIT)
REXCVAR_DEFINE_INT32(loop_sound_lose, 0, "Extras", "Test: every n-th stop of a looping sound is lost");
#endif

namespace {

using Clock = std::chrono::steady_clock;

struct LoopEvent {
  uint32_t id;
  const char* name;
};
// The events of the Skylanders whose sound loops without an end, from their sound banks.
constexpr LoopEvent kLoops[] = {
    {0xFE08D85C, "Voodood's trip wire"},   {0xF1BA313A, "Voodood's axe"},       {0x99540360, "Cynder's lightning"},
    {0xCC9D8C2F, "Zap's shocked trail"},   {0xF5E77A99, "Zap's slime wave"},    {0x128B304C, "Zap's wave"},
    {0x384DFC77, "Spyro's big fireball"},  {0xEA417C10, "Spyro's charge"},      {0xEFF2650D, "Spyro's charge with horns"},
};
constexpr int kUnownedScans = 6;  // half a second each
constexpr auto kStopTakes = std::chrono::seconds(4);

struct Live {
  const char* name = nullptr;
  uint32_t sound = 0;
  Clock::time_point stopped_at{};  // zero: nobody stopped it
  int unowned_scans = 0;
  int tries = 0;
};

std::mutex g_mutex;               // the end callback comes on the sound thread; never held while the game's code runs
std::map<uint32_t, Live> g_live;  // playing id -> the loop
int g_lines = 0;

uint32_t Word(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
bool Heap(uint32_t a) { return a >= 0x40000000 && a < 0x80000000; }

const char* LoopName(uint32_t event) {
  for (const LoopEvent& e : kLoops) {
    if (e.id == event) return e.name;
  }
  return nullptr;
}

// The playing id of the loop a handle (pointer, control block) holds, 0 when it holds none.
uint32_t HeldLoop(uint8_t* base, uint32_t handle) {
  const uint32_t sound = Word(base, handle);
  if (!Heap(sound) || !LoopName(Word(base, sound))) return 0;
  return Word(base, sound + 8);
}

}  // namespace

extern "C" void __imp__sub_82581F00(PPCContext& __restrict ctx, uint8_t* base);

namespace {

// The game's own stop, with the fade every owner uses (sub_827FC200).
void Stop(PPCContext& ctx, uint8_t* base, uint32_t id, const char* why) {
  {
    std::lock_guard lock(g_mutex);
    const auto it = g_live.find(id);
    if (it == g_live.end()) return;
    it->second.stopped_at = Clock::now();
    if (++g_lines <= 40) REXLOG_INFO("Loop sound: {} {}, stopped", it->second.name, why);
  }
  const PPCContext saved = ctx;
  ctx.r3.u64 = id;
  ctx.r4.u64 = 160;
  ctx.r5.u64 = 4;
  __imp__sub_82581F00(ctx, base);
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);  // the FP mode on the host too, not only its cached copy
}

}  // namespace

extern "C" void __imp__sub_828658F0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_828658F0) {
  const uint32_t sound = ctx.r3.u32;
  const char* name = LoopName(Word(base, sound));
  __imp__sub_828658F0(ctx, base);
  if (!name) return;
  if (const uint32_t id = Word(base, sound + 8)) {
    std::lock_guard lock(g_mutex);
    Live live;
    live.name = name;
    live.sound = sound;
    g_live[id] = live;
  }
}

REX_HOOK_RAW(sub_82581F00) {
  [[maybe_unused]] bool loop = false;
  {
    std::lock_guard lock(g_mutex);
    if (!g_live.empty()) {
      if (const auto it = g_live.find(ctx.r3.u32); it != g_live.end()) {
        it->second.stopped_at = Clock::now();
        loop = true;
      }
    }
  }
#if defined(SKYLANDERS_DEVKIT)
  static int stops = 0;
  if (const int n = REXCVAR_GET(loop_sound_lose); loop && n > 0 && ++stops % n == 0) {
    REXLOG_INFO("Loop sound: test, the stop of id {} is lost", ctx.r3.u32);
    return;
  }
#endif
  __imp__sub_82581F00(ctx, base);
}

// Wwise's callback on the sound thread, type 1 = the sound is over. The info: +8 the playing id.
extern "C" void __imp__sub_828657E0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_828657E0) {
  if (ctx.r3.u32 == 1) {
    const uint32_t id = Word(base, ctx.r4.u32 + 8);
    std::lock_guard lock(g_mutex);
    g_live.erase(id);
  }
  if (ssarecomp::SoundBlockGone(base, ctx.r3.u32, ctx.r4.u32)) return;
  __imp__sub_828657E0(ctx, base);
}

// lux::SoundPlayer starts: its handle at +72 is overwritten.
extern "C" void __imp__sub_827FE6E8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827FE6E8) {
  if (const uint32_t held = HeldLoop(base, ctx.r3.u32 + 72)) Stop(ctx, base, held, "was started again over itself");
  __imp__sub_827FE6E8(ctx, base);
}

// A character is shown: its own loop starts anew and its handle at +632 is overwritten.
extern "C" void __imp__sub_828238A0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_828238A0) {
  if (const uint32_t held = HeldLoop(base, ctx.r3.u32 + 632)) Stop(ctx, base, held, "was started again by its Skylander");
  __imp__sub_828238A0(ctx, base);
}

// The sound manager's update, once a frame on the game thread.
extern "C" void __imp__sub_82865868(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82865868) {
  static Clock::time_point next{};
  const auto now = Clock::now();
  if (now >= next) {
    next = now + std::chrono::milliseconds(500);
    std::vector<uint32_t> unowned, late;
    {
      std::lock_guard lock(g_mutex);
      if (!g_live.empty()) {
        const uint32_t end = ctx.r3.u32 + 56;
        int guard = 0;
        for (uint32_t node = Word(base, end + 4); node != end && Heap(node) && ++guard < 2000; node = Word(base, node + 4)) {
          const uint32_t sound = Word(base, node + 8), control = Word(base, node + 12);
          if (!Heap(sound) || !Heap(control)) continue;
          const auto it = g_live.find(Word(base, sound + 8));
          if (it == g_live.end() || it->second.sound != sound) continue;
          Live& live = it->second;
          live.unowned_scans = Word(base, control + 4) == 1 ? live.unowned_scans + 1 : 0;
          if (live.stopped_at == Clock::time_point{} && live.unowned_scans >= kUnownedScans) unowned.push_back(it->first);
        }
        for (auto it = g_live.begin(); it != g_live.end();) {
          Live& live = it->second;
          if (live.stopped_at != Clock::time_point{} && now - live.stopped_at > kStopTakes) {
            if (++live.tries > 3) {
              if (++g_lines <= 40) REXLOG_WARN("Loop sound: {} doesn't end after four stops", live.name);
              it = g_live.erase(it);
              continue;
            }
            late.push_back(it->first);
          }
          ++it;
        }
      }
    }
    for (const uint32_t id : unowned) Stop(ctx, base, id, "has no owner any more");
    for (const uint32_t id : late) Stop(ctx, base, id, "still played after its stop");
  }
  __imp__sub_82865868(ctx, base);
}
