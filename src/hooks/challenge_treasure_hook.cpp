// Heroic Challenges 6 and 11 can't be finished on a save that already has a certain story level's
// legendary treasure (Core of Light #178, a player's report of 2026-12-01: at the end of Challenge 6's
// timed path the mask that ends the challenge isn't there).
//
// The mask is one of the game's collection pickups (entity type SpyroCollectionLegendaryTreasure; the
// class is lux::SpyroCollectionPickupItem by its RTTI, vtable 0x820AF5B4, made by sub_82768190 through
// four factory thunks, sub_82768918..30, and the hat class runs the same function). Each keeps the save
// flag it stands for at +448 and its category at +452 (zlib CRC-32 of the name; "legendary treasure" is
// 0x1E9C73DC). When the object becomes active, sub_82768728 (the vtable's fifth function) asks
// sub_82763FC0 whether that flag is set in the save and, if it is, removes the object at once: a
// treasure collected before isn't shown again.
//
// The two challenges' masks carry the flag of a story level's legendary treasure: Challenge_Level_005
// (Challenge 6) has LEGEND_Lv39, Quicksilver Vault's, and Challenge_Level_010 has LEGEND_Lv10 (the dev
// kit's strm_grep.py over all 32 challenge archives; no other challenge has a story level's flag). So
// once that level's treasure was picked up, the mask is removed as soon as it appears and the challenge
// can't end. Found by bisecting the reporter's save (only LEGEND_Lv39 at 0 brings the mask back) and
// reading the flag out of the challenge's own data.
//
// The hook sits right after the call (0x82768754, clrlwi r11,r3,24 reads its answer) and answers "not
// collected" for a legendary treasure while a challenge level plays, so the mask stays. Nothing else
// changes: the save keeps the flag, the story level's own treasure stays collected, and picking the mask
// up sets a flag that is already set. Treasure chests and the story levels go through untouched.

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string_view>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {

// The level manager's current level: zlib CRC-32 of its name as the level table spells it (where_hook.cpp).
constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12;
constexpr uint32_t kKindOffset = 452;
constexpr uint32_t kFlagOffset = 448;
constexpr int kChallenges = 32;

constexpr uint32_t Crc32(std::string_view s) {
  uint32_t crc = 0xFFFFFFFFu;
  for (unsigned char c : s) {
    crc ^= c;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

constexpr uint32_t kLegendaryTreasure = Crc32("legendary treasure");
static_assert(kLegendaryTreasure == 0x1E9C73DCu);

// Challenge_Level_000 to Challenge_Level_031, the game's 32 Heroic Challenges.
const std::array<uint32_t, kChallenges>& ChallengeLevels() {
  static const std::array<uint32_t, kChallenges> levels = [] {
    std::array<uint32_t, kChallenges> out{};
    char name[32];
    for (int i = 0; i < kChallenges; ++i) {
      std::snprintf(name, sizeof(name), "Challenge_Level_%03d", i);
      out[i] = Crc32(name);
    }
    return out;
  }();
  return levels;
}

}  // namespace

// At 0x82768754 in sub_82768728, right after "is this flag set in the save" (r3); r31 is the collection
// object (the function has just read its +448, so +452 is readable too).
void ChallengeTreasureHook(PPCRegister& r3, PPCRegister& r31) {
  if ((r3.u32 & 0xFF) == 0) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t level = rex::memory::load_and_swap<uint32_t>(base + kCurrentLevel);
  bool challenge = false;
  for (uint32_t c : ChallengeLevels()) challenge = challenge || c == level;
  if (!challenge) return;
  const uint32_t object = r31.u32;
  if (object < 0x10000u) return;
  if (rex::memory::load_and_swap<uint32_t>(base + object + kKindOffset) != kLegendaryTreasure) return;
  r3.u64 = 0;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 4) {
    REXLOG_INFO("Challenge: its legendary treasure carries a story level's flag ({:08X}, set in this save); "
                "shown anyway so the challenge can end (Core of Light #178)",
                rex::memory::load_and_swap<uint32_t>(base + object + kFlagOffset));
  }
}
