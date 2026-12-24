// Stars the original game never gives, or hardly ever (Spyro's Adventure).
//
// sub_82763990 works out a level's goals from a block of numbers (r3; the level being played has its own at 0x82C7CC30,
// the levels in the menus get theirs from the save): one bit per goal in +108 / +112, and the Completion star (0x100)
// when all four are there: 0x10 areas (+88 >= +40), 0x20 enemies (+76 >= +36), 0x40 a run without a death (+84), 0x80
// the time (+4 <= +48).
//
// 1. Enemies (SSARecomp #67). Two adventure pack levels ask for more enemies than they have: Empire of Ice (Level_003)
//    for 59 and Quicksilver Vault (Level_039) for 78. The save keeps the most enemies defeated in one run (BBBFD050):
//    finished saves of two players have 77 in Quicksilver Vault, both the same number, and 57 in Empire of Ice. Players
//    reached the goal only with Sonic Boom, whose hatchlings count when they are defeated. EnemyGoalHook gives the
//    compare those numbers as the goal. A level is known by its three goals together (enemies, areas, time), which are
//    read here anyway; the numbers in memory and in the save stay as they are, so a save that has 57 or 77 gets its
//    star at once.
//
// 2. Areas (Core of Light #189). Dragon's Peak (Level_046) has 6 areas and asks for 6 while it is played, so its own
//    result shows three stars; the chapter list gets a goal of 8 from the game's data and never shows the third. It is
//    the only level where the two differ (all 26 compared in a finished save, 2026-12-23). AreaGoalHook gives the
//    compare the 6. As above, a save that has them gets its star at once.
//
// 3. No death. +84 is the stored "a run without a death" (53AB42F3). The level's
//    end (sub_82765908) sets it when the run's count of deaths (0x82C7CC80, A09B3D46) is 0. The death handler
//    (sub_826E09B0) raises that count for the players, but also for characters the game itself plays on the players'
//    side (sub_82206618: the control component at +396 is of kind 1, a player, or of kind 2, the game's, with the byte
//    at +4 set). DeathCountHook counts those others, and RunDeathsHook takes them off again before the level's end
//    looks: only a player's own death costs the star. Both log what they saw. A player's death is one of an object in
//    the game's list of players (0x82AB9C94), whose control component has the player's number at +0x1C. The kind alone
//    didn't tell it: it read 0 for the players in every log (2026-12-23).
//
// 4. The same place tells the portal menu and a Nuzlocke run that a player's Skylander fell, at the moment it does: a
//    Skylander swapped before its fall is over never brings the game's "needs to rest" screen. Only where the game will
//    ask for that rest: AsksForRest reads what the game itself looks at when the fall is over (sub_827E8D08).

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "dev/where.h"
#include "portal/run_logic.h"
#include "portal_rex/portal_menu.h"

bool FourPlayers();  // extra_players_hook.cpp: a fourth figure can play (control user 2)

namespace {

struct EnemyGoal {
  uint32_t asked, areas, seconds;  // what the level asks for
  uint32_t reachable;
};
constexpr EnemyGoal kEnemyGoals[] = {
    {59, 7, 731, 57},  // Level_003, Empire of Ice
    {78, 5, 403, 77},  // Level_039, Quicksilver Vault
};

// Dragon's Peak's three goals in the chapter list, and the areas it has.
constexpr uint32_t kPeakEnemies = 105, kPeakAreas = 8, kPeakSeconds = 1016, kPeakAreasReachable = 6;

constexpr uint32_t kRunDeaths = 0x82C7CC80;
constexpr uint32_t kControlComponent = 396;
constexpr uint32_t kPlayerKind = 1;
constexpr uint32_t kControlUser = 0x1C;
constexpr uint32_t kPlayerList = 0x82AB9C94;  // a ring of nodes: next at +4, the player's object at +8
constexpr uint32_t kImageStart = 0x82000000;
constexpr uint32_t kImageEnd = 0x83000000;

// What sub_827E8D08 looks at, once the fall's animation is over, before it asks for a rest.
constexpr uint32_t kRules = 0x82C5E2E0;           // the rules of the game being played (sub_827169D8)
constexpr uint32_t kRulesMode = kRules + 4;       // above 1: a battle between the players
constexpr uint32_t kRulesDuel = kRules + 1436;    // a byte, set by a level (sub_82733290): the players against each other
constexpr uint32_t kPlaceKind = 0x82CA3700 + 20;  // the place's kind, next to the level's name (+12)
constexpr uint32_t kPlaceWithoutRest = 0xD73C549B;

// Deaths in this run that were no player's.
std::atomic<uint32_t> g_other_deaths{0};

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }

uint32_t Load(uint32_t address) { return rex::memory::load_and_swap<uint32_t>(Base() + address); }

// The kind of an object's control component: its second virtual function is only "li r3,<kind>; blr". 0 when it isn't
// (then the death counts as before).
uint32_t ControlKind(uint32_t object) {
  const uint32_t component = Load(object + kControlComponent);
  if (component == 0) return 0;
  const uint32_t vtable = Load(component);
  if (vtable < kImageStart || vtable >= kImageEnd) return 0;
  const uint32_t function = Load(vtable + 4);
  if (function < kImageStart || function >= kImageEnd) return 0;
  const uint32_t code = Load(function);
  if ((code >> 16) != 0x3860 || Load(function + 4) != 0x4E800020) return 0;
  return code & 0xFFFF;
}

// Whether the game asks for a rest after a fall, so that the Skylander is out until it has rested. Where it doesn't, the
// fall costs the Skylander nothing, and a Nuzlocke run must not lose it.
bool AsksForRest() {
  return Load(kRulesMode) <= 1 && Base()[kRulesDuel] == 0 && Load(kPlaceKind) != kPlaceWithoutRest;
}

bool HeapPointer(uint32_t address) { return address >= 0x40000000 && address < 0x80000000 && (address & 3) == 0; }

// Whose object it is: 0 and 1 are players 1 and 2, 3 and 2 the third and fourth (extra_players_hook.cpp); -1 for one
// that is no player's. The portal menu counts its players the same way, by their controller.
int PlayerOf(uint32_t object) {
  uint32_t node = Load(kPlayerList + 4);
  for (int k = 0; k < 16 && node != kPlayerList && HeapPointer(node); ++k) {
    if (Load(node + 8) == object) {
      const uint32_t control = Load(object + kControlComponent);
      const uint32_t user = HeapPointer(control) ? Load(control + kControlUser) : ~0u;
      return user < 4 ? int(user) : -1;
    }
    node = Load(node + 4);
  }
  return -1;
}

}  // namespace

// Before the compare of the enemies (r11) with the goal (r10), r3 the level's block.
void EnemyGoalHook(PPCRegister& r3, PPCRegister& r10) {
  for (const EnemyGoal& goal : kEnemyGoals) {
    if (r10.u32 != goal.asked) continue;
    if (Load(r3.u32 + 40) != goal.areas || Load(r3.u32 + 48) != goal.seconds) continue;
    r10.u64 = goal.reachable;
    return;
  }
}

// Before the compare of the areas found (r11) with the goal (r10), r3 the level's block.
void AreaGoalHook(PPCRegister& r3, PPCRegister& r10) {
  if (r10.u32 != kPeakAreas || Load(r3.u32 + 36) != kPeakEnemies || Load(r3.u32 + 48) != kPeakSeconds) return;
  r10.u64 = kPeakAreasReachable;
}

// In the death handler, on the way that counts against "No Lives Lost"; r31 the one who died.
void DeathCountHook(PPCRegister& r31) {
  const uint32_t before = Load(kRunDeaths);
  if (before == 0) g_other_deaths = 0;  // the first of this run
  const uint32_t kind = ControlKind(r31.u32);
  const int user = PlayerOf(r31.u32);
  const bool other = user < 0 && kind != kPlayerKind;
  if (other) ++g_other_deaths;
  REXLOG_INFO("Level goals: death {} of this run, {} (user {}, kind {}, object {:08X}, class {:08X})", before + 1,
              other ? "not a player's, it won't count" : "a player's", user, kind, r31.u32, Load(r31.u32));
  // User 2 is the companion's unless a fourth player can play. In a battle arena everybody falls all the time. A Heroic
  // Challenge (Challenge_Level_001 and on) is for one player (the hub's script turns two away), and his fall ends it: the
  // level's MissionEndTriggeer opens the menu Challenge_End, with no rest asked. The game's own rules ask for none in
  // other places too (AsksForRest).
  const std::string level = skylanders::dev::CurrentLevel();
  const bool rests = !skylanders::portal::run::IsVersusLevel(level) && !level.starts_with("Challenge_Level") && AsksForRest();
  if (user >= 0 && !rests) REXLOG_INFO("Level goals: the game asks for no rest here, the Skylander isn't lost");
  // The menu puts the next Skylander on up to 800 ms after it took the last one off, and that one may still fall then.
  if (user >= 0 && (user != 2 || FourPlayers()) && rests) {
    skylanders::PlayerSkylanderTired(uint32_t(user), std::chrono::milliseconds(1500));
  }
}

// At the level's end, before the test of the run's deaths (r11).
void RunDeathsHook(PPCRegister& r11) {
  const int32_t deaths = r11.s32;
  const int32_t others = static_cast<int32_t>(g_other_deaths.load());
  if (deaths > 0 && others > 0) r11.s64 = deaths > others ? deaths - others : 0;
  REXLOG_INFO("Level goals: the level ends with {} deaths, {} of them not a player's", deaths, deaths > 0 ? others : 0);
}
