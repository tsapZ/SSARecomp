// What other hooks may ask about players 3 and 4 (extra_players_hook.cpp).

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace ssarecomp {

constexpr int kExtraSlots = 2;                            // slot 0 is player 3, slot 1 player 4
constexpr uint32_t kExtraSlotUser[kExtraSlots] = {3, 2};  // his control user, the index sub_82821220 finds him by

// extra_players is on (read once, as in extra_players_hook.cpp).
bool ExtraPlayersOn();

// The slot's player object while he plays: given, in the world and not resting. Else 0.
uint32_t ExtraPlayerInPlay(uint8_t* base, int slot);

// The player object with a control user (player 1's 0, player 2's 1), as sub_82821220 finds him. 0 without one.
uint32_t PlayerWithUser(uint8_t* base, uint32_t user);

// scene_players_hook.cpp: whether the slot's player gets a place in a scene that starts or runs: chosen, not resting, not
// in the cannon or on a ride, and not Persephone's upgrade scene.
bool SceneTakesExtra(int slot);

// Part 48's hold on an extra player who had no floor ends (a scene takes him).
void EndSceneFloor(PPCContext& ctx, uint8_t* base, int slot);

// scene_players_hook.cpp: whether a scene of the game's moves the slot's player now, and forgetting it (no level runs).
bool InScenePlace(uint8_t* base, int slot);
void ForgetScenePlaces();

// While one lives, this thread's lookups of the game's players 0 and 1 (sub_82821220) find the players with these
// control users instead; kNobody finds none. The end of the scope puts back what was there before.
class PlayerLookupScope {
 public:
  static constexpr uint32_t kNobody = 31;  // sub_828210D8 compares it with each player's user (0..3): no match
  PlayerLookupScope(uint32_t instead_of_0, uint32_t instead_of_1);
  ~PlayerLookupScope();
  PlayerLookupScope(const PlayerLookupScope&) = delete;
  PlayerLookupScope& operator=(const PlayerLookupScope&) = delete;

 private:
  bool was_on_;
  uint32_t was_[2];
};

}  // namespace ssarecomp
