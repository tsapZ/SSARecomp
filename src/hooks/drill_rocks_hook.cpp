// Drill Sergeant digs through the rocks of Heroic Challenges 9 and 11 too (SSARecomp, themuffin_god on Discord).
//
// A rock that needs a pickaxe has a lux::DamageTrigger (vtable 0x820AC71C) that breaks it. sub_82998780(trigger, hit) takes
// a hit when one of its kinds of damage is in the word at +80 or its effect is in the word at +84. The pickaxe and the Earth
// Skylanders bring the kinds (0x00110000). Drill Sergeant's rockets and drills bring the effect 0x200 instead (the damage map
// in his own file), and the rocks of Molekin Mine, two more chapters and two Heroic Challenges list it. Only the 96
// rocks of Heroic Challenges 9 and 11 have an empty effect word, so there he hits them for nothing.
//
// Read in the disc's levels 2026-12-30: exactly these kinds with an empty effect are on those 96 rocks and on nothing else in
// the game, so the two words are enough to know one. Safe: only that empty word is filled in, with the value the other
// rocks have from the disc.

#include <cstdint>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

extern "C" void __imp__sub_82998780(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr uint32_t kKinds = 80, kEffect = 84;
constexpr uint32_t kRockKinds = 0x00110000, kDrillEffect = 0x200;

}  // namespace

REX_HOOK_RAW(sub_82998780) {
  const uint32_t trigger = ctx.r3.u32;
  if (rex::memory::load_and_swap<uint32_t>(base + trigger + kKinds) == kRockKinds &&
      rex::memory::load_and_swap<uint32_t>(base + trigger + kEffect) == 0) {
    rex::memory::store_and_swap<uint32_t>(base + trigger + kEffect, kDrillEffect);
  }
  __imp__sub_82998780(ctx, base);
}
