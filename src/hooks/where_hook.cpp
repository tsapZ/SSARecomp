// Where the player is, for problem reports (skylanders-portal dev/where.h): read at the start of
// the game's per-frame state update sub_8280A008, on its main thread, where no object is half
// changed.
//
// The level manager, a static object at 0x82CA3700, keeps the current level's hash at +12: the
// CRC-32 (zlib's) of its name as the level table on the disc (rom\gamedata.lxb) spells it,
// "Level_014" -> 9D0BA2B5; the main menu is "FrontEnd". The game's state at 0x82AA602C is 2 while
// it plays (1 once a level is asked for, 0 while one loads). Player 1 is the first node of the
// player list at 0x82AB9C94 (circular, node +4 the next; node +8 a weak pointer: the object, then
// its count block, whose +4 is the use count); the object's +0x22C is its position (x, y, z, z up),
// the one the game's own Lua player_obj(0).position() returns. Found 2026-10-28 with a search for
// the Lua position's three floats behind that list, before and after a teleport.

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <regex>
#include <span>
#include <vector>
#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "dev/where.h"
#include "hooks/extras.h"
#include "hooks/free_camera_hook.h"
#include "hooks/gather_hook.h"
#include "hooks/seller_hook.h"
#include "hooks/gem_mark_hook.h"
#include "hooks/where_hook.h"
#include "portal/save_medals.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/run_rules.h"
#include "portal/save_stars.h"
#include "portal_rex/soul_gems.h"

namespace {

constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12;
constexpr uint32_t kGameState = 0x82AA602C;
constexpr uint32_t kPlayers = 0x82AB9C94;
constexpr uint32_t kPosition = 0x22C;

std::unordered_map<uint32_t, std::string> g_names;  // level hash -> name, set before the game runs

uint32_t Load32(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
float LoadFloat(uint8_t* base, uint32_t address) {
  const uint32_t bits = Load32(base, address);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}
bool HeapPointer(uint32_t v) { return v >= 0x40000000 && v < 0x80000000; }

uint32_t Crc32(const std::string& s) {
  uint32_t crc = 0xFFFFFFFFu;
  for (unsigned char c : s) {
    crc ^= c;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// Player 1's object, or 0 when the level has none (yet).
uint32_t PlayerOne(uint8_t* base) {
  const uint32_t node = Load32(base, kPlayers + 4);
  if (node == kPlayers || !HeapPointer(node)) return 0;
  const uint32_t object = Load32(base, node + 8), counts = Load32(base, node + 12);
  if (!HeapPointer(object) || !HeapPointer(counts) || Load32(base, counts + 4) == 0) return 0;
  return object;
}

// The Soul Gem movies (skylanders-portal soul_gems.h): movies\<name>.bik, one per Skylander
// (chopchop.bik, legendarybash.bik). Only the catalog's names count, so the logos, the legal
// notes and the story movies (sl_sc*, sky_800_moment_*) are left out.
std::string SoulGemOf(std::string_view path) {
  if (!skylanders::InFolder(path, "movies")) return {};
  const std::string_view stem = skylanders::FileStem(path, ".bik");
  return stem.empty() ? std::string() : skylanders::SkylanderNamed(stem);
}

// Which Soul Gems lie in which story level (toy ids; read from the gems' models and texts in the levels' mission.str,
// 2026-11-16, and again 2026-12-24): 32 gems in 26 levels, six levels with two. The first reading missed Zap, Bash,
// Drobot and Boomer, whose models have an underscore in the name; the game itself counts 32 ("You collected all 32
// Skylanders' Soul Gems").
struct GemLevel {
  const char* level;
  int toys[2];
};
constexpr GemLevel kGemLevels[] = {
    {"Level_000", {11, 32}}, {"Level_001", {7, -1}},  {"Level_002", {19, 29}}, {"Level_003", {15, -1}},
    {"Level_006", {12, -1}}, {"Level_008", {5, -1}},  {"Level_009", {25, -1}}, {"Level_010", {18, -1}},
    {"Level_014", {13, 22}}, {"Level_017", {26, -1}}, {"Level_018", {1, -1}},  {"Level_019", {3, 4}},
    {"Level_021", {27, -1}}, {"Level_023", {16, -1}}, {"Level_024", {9, -1}},  {"Level_025", {17, -1}},
    {"Level_026", {2, -1}},  {"Level_027", {30, -1}}, {"Level_032", {0, -1}},  {"Level_034", {21, 20}},
    {"Level_036", {31, -1}}, {"Level_037", {6, 10}},  {"Level_038", {14, -1}}, {"Level_039", {23, -1}},
    {"Level_040", {24, -1}}, {"Level_046", {8, -1}},
};

// The Soul Gem taken last in this session, by its toy id (SoulGemTakenHook, the game thread); -1: none yet.
std::atomic<int> g_gem_taken{-1};

std::filesystem::path g_user_data;  // set before the game runs

// The slot saves: <user data>\<profile>\415608AB\00000001\<slot>\SLOT.DAT. Runs on the lib's watcher thread:
// nothing here may throw (a range-for's ++ on a directory_iterator does when the walk fails), so increment(ec).
std::vector<std::filesystem::path> SlotFiles() {
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for (std::filesystem::directory_iterator p(g_user_data, ec), end; !ec && p != end; p.increment(ec)) {
    const auto slots = p->path() / "415608AB" / "00000001";
    std::error_code ec2;
    for (std::filesystem::directory_iterator s(slots, ec2), send; !ec2 && s != send; s.increment(ec2)) {
      std::error_code ec3;
      const auto file = s->path() / "SLOT.DAT";
      if (std::filesystem::is_regular_file(file, ec3)) out.push_back(file);
    }
  }
  return out;
}

// The story levels (the 22 chapters, without the adventure packs), for
// the run's first-finish rewards: the run spreads the locked Skylanders over these.
std::vector<std::string> g_story_levels;  // set before the game runs
// The adventure packs (game_text.cpp's level ids 300-303: Dragon's Peak, Empire of Ice, Pirate Seas,
// Darklight Crypt) count when finished, but aren't story levels: a player without the pack would
// never finish them, and the last story level would free only part of the rest.
const std::vector<std::string> kAdventurePacks = {"Level_046", "Level_003", "Level_008", "Level_036"};

// A run counts a level the first time it is finished in the run, whatever the save says: with only the save's flag below a
// Nuzlocke run on a finished save never got a new Skylander (2026-12-23). The game's level end reports it (LevelEndedHook);
// the save's flag stays for a level that ends some other way, and is quiet about one the hook has just reported.
std::atomic<uint32_t> g_ended_level{0};  // its name's hash
// Some levels note their result while there is still a way to go: Stormy Stronghold when the pylons are down, before the
// Air Source is taken (a player's report, 2026-12-26). So it counts when the level is left. Game thread.
std::mutex g_level_done_mutex;  // the game's thread and, at the end, the window's
std::string g_level_done;  // ended, and still in it; "": none

bool Finishable(const std::string& level) {
  return std::find(g_story_levels.begin(), g_story_levels.end(), level) != g_story_levels.end() ||
         std::find(kAdventurePacks.begin(), kAdventurePacks.end(), level) != kAdventurePacks.end();
}

// Whether the game is in the level with that name's hash right now (the lib's watcher thread; it only reads a word).
bool StillIn(uint32_t level) {
  auto* kernel = rex::system::kernel_state();
  if (!kernel) return false;
  uint8_t* base = kernel->memory()->virtual_membase();
  return Load32(base, kGameState) == 2 && Load32(base, kCurrentLevel) == level;
}

// The Skylanders whose Soul Gem the newer save has and the older hasn't (portal/save_medals.h): a level's
// "champion upgrade medal" going up. A level with two gems and one new medal: the save doesn't say which, so the
// one the game has just handed out (SoulGemTakenHook), else the first of the two not found yet in this session.
std::vector<std::string> GemFinds(std::span<const uint8_t> before, std::span<const uint8_t> after) {
  using namespace skylanders::portal;
  std::vector<std::string> out;
  // A first finish: the level's group gets "levelcleared01" = 1 (the save right after the level ends).
  static const uint32_t kCleared = NameCrc32("levelcleared01");
  std::vector<std::string> finishable = g_story_levels;
  finishable.insert(finishable.end(), kAdventurePacks.begin(), kAdventurePacks.end());
  for (const std::string& level : finishable) {
    const uint32_t key = NameCrc32(level);
    if (g_ended_level != key && GroupItem(after, key, kCleared) > GroupItem(before, key, kCleared)) {
      if (StillIn(key) || StillIn(NameCrc32(level + "b"))) {  // a chapter of two parts counts as the first
        REXLOG_INFO("Level finished (the save): {}, counts when it is left", level);
        std::lock_guard lock(g_level_done_mutex);
        g_level_done = level;
        continue;
      }
      REXLOG_INFO("Level finished (the save): {}", level);
      skylanders::LevelFinished(level);
    }
  }
  const std::vector<std::string> seen = skylanders::SoulGemsSeen();
  for (const GemLevel& l : kGemLevels) {
    const uint32_t key = NameCrc32(l.level);
    const uint32_t was = GroupItem(before, key, kSsaSoulGemItem), now = GroupItem(after, key, kSsaSoulGemItem);
    if (now <= was) continue;
    uint32_t left = now - was;
    const int taken = g_gem_taken.load();
    const bool known = left < 2 && l.toys[1] >= 0 && (taken == l.toys[0] || taken == l.toys[1]);
    for (const int toy : l.toys) {
      if (toy < 0 || left == 0 || (known && toy != taken)) continue;
      std::string name = skylanders::SkylanderWithId(static_cast<uint16_t>(toy));
      if (name.empty()) continue;
      if (!known && l.toys[1] >= 0 && now - was < 2 && std::find(seen.begin(), seen.end(), name) != seen.end()) continue;
      REXLOG_INFO("Soul Gem in the save: {} ({})", name, l.level);
      out.push_back(std::move(name));
      --left;
    }
  }
  return out;
}

// The game's Soul Gem Skylanders in its level order, for Core of Light's overview (CoL #214).
std::vector<std::string> AllGems() {
  std::vector<std::string> out;
  for (const GemLevel& l : kGemLevels) {
    for (const int toy : l.toys) {
      if (toy < 0) continue;
      std::string name = skylanders::SkylanderWithId(static_cast<uint16_t>(toy));
      if (!name.empty()) out.push_back(std::move(name));
    }
  }
  return out;
}

// Which gem of a level with two: "UPGRADE_Lv12" = 1 in the save's group for the whole game, the number the Skylander's
// toy id (the names stand in the levels' files). In five finished saves the flag was missing for four gems the levels'
// counts have: Lv08 twice (Level_046), Lv16 (Level_023) and Lv29 (Level_002); it was never there for a gem that isn't
// counted. So the count stays what decides whether one was found, and in Level_002, the only one of these levels with two
// gems, the flag isn't asked (GemsInSave).
bool GemFlag(std::span<const uint8_t> slot, int toy) {
  char name[16];
  std::snprintf(name, sizeof(name), "UPGRADE_Lv%02d", toy);
  return skylanders::portal::GroupItem(slot, skylanders::portal::NameCrc32("SpyroGlobalLevelGameDataSet"),
                                       skylanders::portal::NameCrc32(name)) != 0;
}

// The Soul Gems a slot holds, with no side effects (Core of Light's cache, CoL #214): per level its count of the
// Soul Gem item (portal/save_medals.h). A level with two gems and one found: "A|B" when GemFlag can't say which, and
// always in Level_002, where a flag was missing once.
std::optional<std::vector<std::string>> GemsInSave(const std::filesystem::path&, std::span<const uint8_t> slot) {
  using namespace skylanders::portal;
  std::vector<std::string> out;
  for (const GemLevel& l : kGemLevels) {
    const uint32_t count = GroupItem(slot, NameCrc32(l.level), kSsaSoulGemItem);
    if (count == 0) continue;
    const std::string a = l.toys[0] >= 0 ? skylanders::SkylanderWithId(static_cast<uint16_t>(l.toys[0])) : "";
    const std::string b = l.toys[1] >= 0 ? skylanders::SkylanderWithId(static_cast<uint16_t>(l.toys[1])) : "";
    if (a.empty()) continue;
    if (b.empty()) {
      out.push_back(a);
    } else if (count >= 2) {
      out.push_back(a);
      out.push_back(b);
    } else {
      const bool has_a = GemFlag(slot, l.toys[0]), has_b = GemFlag(slot, l.toys[1]);
      const bool unsure = has_a == has_b || std::string_view(l.level) == "Level_002";
      out.push_back(unsure ? a + "|" + b : has_a ? a : b);
    }
  }
  return out;
}

}  // namespace

namespace ssarecomp {

void CountLevelAtClosing() {
  std::string level;
  {
    std::lock_guard lock(g_level_done_mutex);
    level.swap(g_level_done);
  }
  if (level.empty()) return;
  REXLOG_INFO("Level finished: {}, the game is closed in it", level);
  skylanders::LevelFinished(level);
}

bool InLevel(uint8_t* base) {
  static const uint32_t front_end = Crc32("FrontEnd");
  return Load32(base, kGameState) == 2 && Load32(base, kCurrentLevel) != front_end;
}

void InstallWhere(const std::filesystem::path& game_data_root, const std::filesystem::path& user_data_root) {
  std::ifstream in(game_data_root / "gamedata.lxb", std::ios::binary);
  const std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  static const std::regex name(R"((?:Level_(?:\d{3}b?|Hub)|Challenge_Level_\d{3}|PvP_Level_\d{3}))");
  for (auto it = std::sregex_iterator(data.begin(), data.end(), name); it != std::sregex_iterator(); ++it) {
    g_names.emplace(Crc32(it->str()), it->str());
  }
  g_names.emplace(Crc32("FrontEnd"), "FrontEnd");
  REXLOG_INFO("Level names for the Where lines: {}", g_names.size());
  skylanders::WatchSoulGems(&SoulGemOf);
  g_user_data = user_data_root;
  // The 22 chapters: the levels with a Soul Gem, without the adventure packs. gamedata.lxb names 14 more that nobody can
  // finish (Level_004, 005, 007 and so on), and a story with those in it never ends.
  for (const GemLevel& gem : kGemLevels) {
    const std::string level(gem.level);
    if (std::find(kAdventurePacks.begin(), kAdventurePacks.end(), level) != kAdventurePacks.end()) continue;
    if (std::find(g_story_levels.begin(), g_story_levels.end(), level) == g_story_levels.end()) g_story_levels.push_back(level);
  }
  std::sort(g_story_levels.begin(), g_story_levels.end());
  skylanders::run::SetStoryLevels(g_story_levels);
  // Core of Light's Soul Gem overview reads this file beside the SDK's achievements\ (CoL #214).
  skylanders::CacheSoulGems(user_data_root / "soul_gems" / "415608AB.txt", AllGems(), &GemsInSave);
  // The stars of a run's levels come from the save (portal/save_stars.h).
  skylanders::WatchStarSaves(&skylanders::portal::SpyroStars);
  skylanders::WatchSoulGemSaves(&SlotFiles, &GemFinds);
}

}  // namespace ssarecomp

// A collectible is handed out (0x8276C770, config/default.toml): r25 points at its item's name and kind, both CRC-32. A
// Soul Gem is a "champion upgrade medal" named UPGRADE_Lv and the Skylander's toy id in two digits.
void SoulGemTakenHook(PPCRegister& r25) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  ssarecomp::GemMessageOver(base);  // the find before this one was another
  if (Load32(base, r25.u32 + 4) != skylanders::portal::kSsaSoulGemItem) return;
  const uint32_t item = Load32(base, r25.u32);
  for (int toy = 0; toy < 33; ++toy) {
    if (item != Crc32(fmt::format("UPGRADE_Lv{:02}", toy))) continue;
    g_gem_taken = toy;
    ssarecomp::GemTaken(base, toy);  // the message that opens next
    REXLOG_INFO("Soul Gem taken: {}", skylanders::SkylanderWithId(static_cast<uint16_t>(toy)));
    return;
  }
}

// The key of the picture in the message about it (0x8276C9BC, config/default.toml).
void SoulGemPictureHook(PPCRegister& r27) { r27.u64 = ssarecomp::GemPicture(r27.u32); }

// A level was finished (0x8276DA98, config/default.toml): r30 its name's hash. The Lair of Kaos' chapter has two parts,
// Level_010 and Level_010b: the first one's end is only the way into the second, and the second counts as Level_010, as
// in the game itself.
void LevelEndedHook(PPCRegister& r30) {
  const auto it = g_names.find(r30.u32);
  if (it == g_names.end()) return;
  std::string level = it->second;
  if (g_names.contains(Crc32(level + "b"))) return;
  if (level.ends_with('b')) level.pop_back();
  if (!Finishable(level)) return;
  g_ended_level = Crc32(level);
  REXLOG_INFO("Level finished: {}, counts when it is left", level);
  std::lock_guard lock(g_level_done_mutex);
  g_level_done = level;
}

extern "C" void __imp__sub_8280A008(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_8280A008) {
  // The free camera: the game camera's own transform back before its camera logic runs
  // (free_camera_hook.cpp).
  ssarecomp::FreeCameraFrameStart(base);
  if (Load32(base, kGameState) == 2) {
    const uint32_t hash = Load32(base, kCurrentLevel);
    static std::string unknown;
    const auto it = g_names.find(hash);
    if (it == g_names.end()) unknown = fmt::format("level {:08X}", hash);
    const std::string& level = it != g_names.end() ? it->second : unknown;
    float x = 0, y = 0, z = 0;
    if (const uint32_t player = PlayerOne(base)) {
      x = LoadFloat(base, player + kPosition);
      y = LoadFloat(base, player + kPosition + 4);
      z = LoadFloat(base, player + kPosition + 8);
    }
    // A Skylander that is not in the level yet stands at 0 0 0 for a few frames.
    skylanders::dev::ReportPlace(level, x != 0 || y != 0 || z != 0, x, y, z);
    // The Extras page's cheats, at the same safe point of the frame (extras.cpp).
    ssarecomp::ApplyExtras(base);
  }
  // Random Soul Gems (run_gem_random): a question mark in this level's gems (gem_mark_hook.cpp).
  ssarecomp::GemMarkFrame(ctx, base);
  // Gather: the players to the one who pressed gather_buttons (gather_hook.cpp). Every frame, so a press outside play
  // (a level loading) is dropped there instead of running in the next level's first frame (code review 2026-12-06).
  ssarecomp::GatherFrame(ctx, base);
  // The shop character in the hub (seller_hook.cpp); every frame too, so it notices when the hub is left.
  ssarecomp::SellerFrame(ctx, base);
#if defined(SKYLANDERS_DEVKIT)
  // The developer kit (a private test build only) does its per-frame work here as well.
  DevKitFrame(ctx, base);
#endif
  __imp__sub_8280A008(ctx, base);
}

// The same level once more, for what a run counts per level (dev::LevelStartedAgain).
//
// sub_82809E40 (r3 the level manager, 0x82CA3700) makes a level change that was asked for: only the per-frame state update
// above calls it, once a change. The manager's +16 is the level asked for (sub_82808620 puts its hash there), +12 still the one
// being left, so the same hash in both is the level started again (sub_826BCAD8 and sub_826BCC40 ask for the present level so).
// BAC0AE75 is no level. A fall alone, a swap and a join ask for none: in 218 logs of the developer kit the game loaded the level
// it was in only twice, both in long random walks. Found 2026-12-26 from the kit's level command. Only looks; it counts when the
// old level is gone, so a fall of its last moment stays in it.
extern "C" void __imp__sub_82809E40(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_82809E40) {
  constexpr uint32_t kNoLevel = 0xBAC0AE75;
  const uint32_t now = Load32(base, ctx.r3.u32 + 12), next = Load32(base, ctx.r3.u32 + 16);
  __imp__sub_82809E40(ctx, base);
  if (next == kNoLevel) return;
  const auto name = [](uint32_t hash) {
    const auto it = g_names.find(hash);
    return it != g_names.end() ? it->second : fmt::format("level {:08X}", hash);
  };
  REXLOG_INFO("Level start: {} asked for, the level was {}", name(next), name(now));
  if (next == now) skylanders::dev::LevelStartedAgain("asked for once more");
  // Started again from the pause menu after its result: that end doesn't count, the next one does.
  std::lock_guard lock(g_level_done_mutex);
  if (!g_level_done.empty() && next != now) {
    REXLOG_INFO("Level finished: {} is left", g_level_done);
    skylanders::LevelFinished(g_level_done);
  }
  g_level_done.clear();
}
