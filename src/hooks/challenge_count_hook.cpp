// A Heroic Challenge that counts defeated enemies can get stuck (Chompy Chomp-Down at 88 of 100, a player's report of
// 2026-12-25).
//
// lux::GroupDead watches a group of enemies. Its update (sub_827B82A8) has two ways to work: most of them say once that
// everybody of the group is defeated, and two in the whole game report each defeat to a counter: the ones of Chompy
// Chomp-Down (Challenge_Level_000) and Challenge_Level_015. Both ways end the same: as soon as nobody of the group is alive,
// the object takes itself off the list of things that get updated, for good. In Chompy Chomp-Down 9 of the 105 enemies are
// there from the start and 96 come out of barrels when a barrel breaks. Whoever defeats everybody who is out, with barrels
// still left, stops the counter, and the challenge can't be finished any more. The original does the same.
//
// The hook sits at 0x827B83D8, the start of "take myself off" in the branch for each defeat only, and leaves it out. The
// counter then goes on for the length of the level, as it does anyway while a single enemy is alive; the goal's own
// object (CountTrigger) acts once, when its number is reached.

#include <cstdint>

#include <rex/logging.h>
#include <rex/ppc/context.h>

// r28 = the defeats of the group so far, all told by now. True: stay on the list.
bool ChallengeCountGoesOn(PPCRegister& r28) {
  static uint32_t s_told = 0;
  if (r28.u32 != s_told) {
    s_told = r28.u32;
    REXLOG_INFO("Challenge: nobody of the counted enemies is left after {} defeats, the count goes on", r28.u32);
  }
  return true;
}
