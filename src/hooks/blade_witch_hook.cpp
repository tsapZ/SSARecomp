// A Blade Witch pushed out of the arena comes back (SSARecomp #88): without that the fight never ends.
//
// Her shield is only down while she attacks, and she attacks every five seconds, but only somebody she sees. Pushed behind a
// fence or off the platform she sees nobody any more. She doesn't walk back by herself either: she stands there with the
// shield up, and in a fight that has to be won the level can't go on. So it is in the original game too. Seen in Treetop
// Terrace 2026-12-28 (dev kit run ssa_blade_witch): put behind the arena's fence she did nothing for a minute, except one
// attack in the moment the player was in sight; put back to her old place she attacked again after a second.
//
// Read in the recompiled code: lux AIBehaviorAttackRanged (vtable 0x820B2D64), sub_826F6370(behaviour, brain) says how much
// she wants to attack now (0: nobody in sight, or the last attack was just now), sub_826F63E0(behaviour, brain) begins an
// attack. brain +0 is the AI's object, its +12 the character; a character's +12 is its entity (its place at +52), +284 its
// attributes (the name as text at +20: ElfFar, ElfFar2).
//
// So her place is kept at each attack. No attack for kStuck seconds, standing still, and away from that place: she is put
// back there, a little above the floor, as she stood when she could last attack.
// Safe: only for characters of this name that attacked before; her place is all that is written, in her own AI's update. A
// witch who just doesn't see anybody (the player hides) hasn't been moved and stays where she is.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "hooks/extra_seats.h"

#if defined(SKYLANDERS_DEVKIT)
REXCVAR_DEFINE_BOOL(blade_witch_back, true, "Extras", "Test: false leaves a Blade Witch outside the arena, as in the game");
#endif

extern "C" {
void __imp__sub_826F6370(PPCContext& __restrict ctx, uint8_t* base);  // how much it wants to attack(behaviour, brain)
void __imp__sub_826F63E0(PPCContext& __restrict ctx, uint8_t* base);  // begin the attack(behaviour, brain)
void __imp__sub_8282AB90(PPCContext& __restrict ctx, uint8_t* base);  // lux::Character's constructor
}

namespace {

using namespace ssarecomp::guest;  // Load, Store, LoadF, StoreF

constexpr uint32_t kEntity = 12, kAttributes = 284, kNameText = 20, kPlace = 52;
constexpr double kStuck = 10.0;      // two attacks missed; a player saw her come back by herself after 10 to 20 seconds
constexpr float kMoved = 3.0f;       // about her own width: turning and small pushes on the spot don't count
constexpr double kLook = 0.5;         // standing still is seen over half a second, the same at every frame rate
constexpr float kStill = 0.25f;      // in that time
constexpr float kAboveFloor = 0.5f;  // she falls the rest, as after a push

struct Place {
  float x = 0, y = 0, z = 0;
};
struct Witch {
  Place attacked, last;
  double waited = 0, looked = 0;  // without an attack; since `last` was taken
  std::chrono::steady_clock::time_point seen;
};
// By the character's address, from its first attack until another character is made there. The AI's updates and the
// constructors run one after another in the game's frame, so nothing is locked.
std::unordered_map<uint32_t, Witch> g_witches;

uint32_t CharacterOf(uint8_t* base, uint32_t brain) {
  const uint32_t ai = Load(base, brain);
  return ai ? Load(base, ai + 12) : 0;
}

bool IsWitch(uint8_t* base, uint32_t character) {
  const uint32_t attributes = Load(base, character + kAttributes);
  return attributes && std::memcmp(base + attributes + kNameText, "ElfFar", 6) == 0;
}

Place PlaceOf(uint8_t* base, uint32_t entity) {
  return {LoadF(base, entity + kPlace), LoadF(base, entity + kPlace + 4), LoadF(base, entity + kPlace + 8)};
}

float Apart(const Place& a, const Place& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

}  // namespace

REX_HOOK_RAW(sub_826F63E0) {
  const uint32_t character = CharacterOf(base, ctx.r4.u32);
  if (character && IsWitch(base, character)) {
    if (const uint32_t entity = Load(base, character + kEntity)) {
      Witch& witch = g_witches[character];
      witch.attacked = witch.last = PlaceOf(base, entity);
      witch.waited = witch.looked = 0;
      witch.seen = std::chrono::steady_clock::now();
    }
  }
  __imp__sub_826F63E0(ctx, base);
}

REX_HOOK_RAW(sub_826F6370) {
  const uint32_t character = g_witches.empty() ? 0 : CharacterOf(base, ctx.r4.u32);
  __imp__sub_826F6370(ctx, base);
  if (!character) return;
  const auto it = g_witches.find(character);
  if (it == g_witches.end()) return;
  Witch& witch = it->second;
  const uint32_t entity = Load(base, character + kEntity);
  if (!entity) return;
  const auto now = std::chrono::steady_clock::now();
  // The pause menu and a loading screen don't count.
  const double passed = std::min(std::chrono::duration<double>(now - witch.seen).count(), 0.25);
  witch.waited += passed;
  witch.looked += passed;
  witch.seen = now;
  const Place here = PlaceOf(base, entity);
  if (witch.looked >= kLook) {
    if (Apart(here, witch.last) > kStill) witch.waited = 0;
    witch.last = here;
    witch.looked = 0;
  }
  if (witch.waited < kStuck || Apart(here, witch.attacked) < kMoved) return;
#if defined(SKYLANDERS_DEVKIT)
  if (!REXCVAR_GET(blade_witch_back)) return;
#endif
  REXLOG_INFO("Blade Witch: stuck at {:.1f} {:.1f} {:.1f}, back to {:.1f} {:.1f} {:.1f}", here.x, here.y, here.z,
              witch.attacked.x, witch.attacked.y, witch.attacked.z);
  StoreF(base, entity + kPlace, witch.attacked.x);
  StoreF(base, entity + kPlace + 4, witch.attacked.y);
  StoreF(base, entity + kPlace + 8, witch.attacked.z + kAboveFloor);
  witch.waited = 0;
}

REX_HOOK_RAW(sub_8282AB90) {
  if (!g_witches.empty()) g_witches.erase(ctx.r3.u32);
  __imp__sub_8282AB90(ctx, base);
}
