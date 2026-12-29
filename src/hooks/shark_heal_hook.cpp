// The sharks of Leviathan Lagoon's boss fight heal players 3 and 4 too (Core of Light #356).
//
// Who jumps through the open mouth of a big wave shark without being bitten gets a moment of slow motion and 11 health.
// Each of these sharks (WaveMonsterBody_MESH in Level_006, the only level with them) has one lux::SpyroGameSpeedModifier
// (vtable 0x820AFFC8) and one lux::SpyroHealthModifier per player, for the player indices 0 and 1 only. So nobody looked
// whether player 3 or 4 dodged. Read in the level's data and the recompiled code 2026-12-28:
//
// - sub_829A8928(modifier, dt), its update, finds the player with the index at +224 (sub_82821220). While he is within +44
//   (2.55) of the shark it is on (+229), the time at +60 runs and the game is slowed down (sub_82929C90, a list whose
//   entries are found by the shark and the word at +232). After +56 (0.3 s) the message at +104 goes out, to
//   "heal_player_2" for index 1, and the time starts again. Outside, sub_829A8548(modifier) ends all of that.
// - sub_829A8880(modifier, message) hears whom the shark hurt. Is it the player with that index, sub_829A8660 marks it (+230
//   until he is away, +228 for good) and the wave breaks.
// - The health modifier gets its message at once, in the same call, and finds its player by sub_82821220 as well.
//
// So the one for index 1 runs once more for each extra player in play: he is looked up in player 2's place
// (PlayerLookupScope), with his own +60, +229 and +230 and his own word at +232, which is only compared in that list. All
// four are put back after each call. +228 stays shared: a broken wave is broken for everybody.
// Safe: with two players nothing here runs, and nothing but these fields is written. An extra player's slow motion is ended
// by the game's own function when he leaves the game or the shark goes away (sub_829A8718, the destructor).

#include <cstdint>
#include <unordered_map>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"

extern "C" {
void __imp__sub_829A8928(PPCContext& __restrict ctx, uint8_t* base);  // update(modifier, dt)
void __imp__sub_829A8880(PPCContext& __restrict ctx, uint8_t* base);  // somebody was hurt(modifier, message)
void __imp__sub_829A8718(PPCContext& __restrict ctx, uint8_t* base);  // the destructor's body(modifier)
void sub_829A8548(PPCContext& __restrict ctx, uint8_t* base);         // the player is away(modifier)
}

namespace {

using namespace ssarecomp::guest;  // Load, Store, LoadF, StoreF, GuestCalls

constexpr uint32_t kTime = 60, kPlayerIndex = 224, kBroken = 228, kOn = 229, kBitten = 230, kSlowId = 232;
constexpr uint32_t kHealth = 688;  // a player's

// What a modifier keeps for one player.
struct Dodge {
  float time = 0.0f;
  uint8_t on = 0, bitten = 0;
};
struct Shark {
  Dodge extra[ssarecomp::kExtraSlots];
};
// By the modifier's address, from its first update beside an extra player to its destructor: the level spawns whole rows of
// sharks, each a copy with its own. The game's object updates and destructors all run one after another in its frame (see
// cannon_seats_hook.cpp, "Threads"), so nothing is locked.
std::unordered_map<uint32_t, Shark> g_sharks;

Shark* Find(uint32_t modifier) {
  const auto it = g_sharks.find(modifier);
  return it == g_sharks.end() ? nullptr : &it->second;
}

// While one lives, the modifier's fields are the extra player's, and player 2's lookups find him.
class AsExtra {
 public:
  AsExtra(uint8_t* base, uint32_t modifier, Dodge& dodge, int slot)
      : base_(base), at_(modifier), dodge_(dodge), id_(Load(base, modifier + kSlowId)), him_(0, ssarecomp::kExtraSlotUser[slot]) {
    Swap();
    Store(base, at_ + kSlowId, id_ ^ (0x5A000000u + (uint32_t(slot) << 16)));
  }
  ~AsExtra() {
    Swap();
    Store(base_, at_ + kSlowId, id_);
  }
  AsExtra(const AsExtra&) = delete;
  AsExtra& operator=(const AsExtra&) = delete;

 private:
  void Swap() {
    const Dodge other{LoadF(base_, at_ + kTime), base_[at_ + kOn], base_[at_ + kBitten]};
    StoreF(base_, at_ + kTime, dodge_.time);
    base_[at_ + kOn] = dodge_.on;
    base_[at_ + kBitten] = dodge_.bitten;
    dodge_ = other;
  }

  uint8_t* base_;
  uint32_t at_;
  Dodge& dodge_;
  uint32_t id_;
  ssarecomp::PlayerLookupScope him_;
};

}  // namespace

REX_HOOK_RAW(sub_829A8928) {
  const uint32_t modifier = ctx.r3.u32;
  const double dt = ctx.f1.f64;
  const bool ours = ssarecomp::ExtraPlayersOn() && Load(base, modifier + kPlayerIndex) == 1;
  __imp__sub_829A8928(ctx, base);
  if (!ours) return;
  Shark* shark = Find(modifier);
  for (int s = 0; s < ssarecomp::kExtraSlots; ++s) {
    const uint32_t player = ssarecomp::ExtraPlayerInPlay(base, s);
    if (!player) {
      if (!shark || !shark->extra[s].on) continue;
      AsExtra as(base, modifier, shark->extra[s], s);
      GuestCalls call(ctx, base);
      call(sub_829A8548, modifier);
      continue;
    }
    if (!shark) shark = &g_sharks[modifier];
    const float before = LoadF(base, player + kHealth);
    {
      AsExtra as(base, modifier, shark->extra[s], s);
      GuestCalls call(ctx, base);
      call.WithFloat(__imp__sub_829A8928, modifier, dt);
    }
    const float after = LoadF(base, player + kHealth);
    if (after != before) REXLOG_INFO("Shark: player {} dodged it, health {} -> {}", s + 3, before, after);
  }
}

REX_HOOK_RAW(sub_829A8880) {
  const uint32_t modifier = ctx.r3.u32, message = ctx.r4.u32;
  const bool ours = ssarecomp::ExtraPlayersOn() && Load(base, modifier + kPlayerIndex) == 1;
  __imp__sub_829A8880(ctx, base);
  Shark* const shark = ours ? Find(modifier) : nullptr;
  if (!shark) return;
  for (int s = 0; s < ssarecomp::kExtraSlots && !base[modifier + kBroken]; ++s) {
    if (!ssarecomp::ExtraPlayerInPlay(base, s)) continue;
    GuestCalls call(ctx, base);
    {
      AsExtra as(base, modifier, shark->extra[s], s);
      call(__imp__sub_829A8880, modifier, message);
    }
    if (!base[modifier + kBroken]) continue;
    REXLOG_INFO("Shark: it bit player {}, the wave breaks", s + 3);
    // The modifier isn't updated any more now: player 2's slow motion has to end here.
    if (base[modifier + kOn]) call(sub_829A8548, modifier);
  }
  if (!base[modifier + kBroken]) return;
  // And the extra players' too, whoever was bitten.
  for (int s = 0; s < ssarecomp::kExtraSlots; ++s) {
    if (!shark->extra[s].on) continue;
    GuestCalls call(ctx, base);
    AsExtra as(base, modifier, shark->extra[s], s);
    call(sub_829A8548, modifier);
  }
}

REX_HOOK_RAW(sub_829A8718) {
  const uint32_t modifier = ctx.r3.u32;
  if (Shark* const shark = Find(modifier)) {
    for (int s = 0; s < ssarecomp::kExtraSlots; ++s) {
      if (!shark->extra[s].on) continue;
      AsExtra as(base, modifier, shark->extra[s], s);
      GuestCalls call(ctx, base);
      call(sub_829A8548, modifier);
    }
    g_sharks.erase(modifier);
  }
  __imp__sub_829A8718(ctx, base);
}
