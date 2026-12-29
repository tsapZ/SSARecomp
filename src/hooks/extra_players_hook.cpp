// A third player (Core of Light #183; experimental, off by default: extra_players). Spyro's Adventure knows two players
// (the game's numbers 0 and 1) and the companion (2); a third character figure on the portal is "too many Skylanders".
// With extra_players on, that figure plays as the game's player 3, with the third controller. Every table behind a
// player is two wide (some three: the companion), so player 3's reads and writes land in other fields; the layers
// below give player 3 places of its own, one per table, and do the hand-over the game has no slot for.
//
// Found in the scratch experiments 3-81 (2026-12-01..04; the notes are in the maintainer's research log
// ssa-4-players.md): each layer was a crash, a stuck state machine or a wrong value, fixed one at a time and checked
// with three players in the Ruins, in Shattered Island, across level changes, and with the third figure taken off and
// put back. Player 4 is not here yet: its spawn falls back to player 3.
//
//  1. The session's player -> pad table, session[(player + 10) * 4] (+40/+44 for players 0/1, +48 the companion):
//     player 3's reads (+52) hit a state field; 32 read sites (config, ExtraPlayersPadRead_*) answer pad 3.
//  2. The character manager (0x82C59660) keeps two 32-byte per-pad records (+17120 + 32 * pad) and a byte per pad
//     (+17184 + pad): pad 3's land in other fields. The 20 places that compute such an address (config,
//     ExtraPlayersMgr_*) get records of our own for pads 3..5; its two reset loops (setup and teardown, bound 2) reset
//     ours too.
//  3. sub_827EE4B8 (is this pad an active player?) answers pads 0/1 from bits and pad 2 (the companion) always; pad 3
//     fell through to "no" and player 3's state machine waited forever: pad 3 is active while player 3 has a character.
//  4. The spawn manager (0x82C58DB0) keeps the two players' character hashes at +0/+4 (+8 a state, +12.. the join
//     matrix): player 3's write overwrote the matrix and its eight reads took a matrix float as a character (one
//     crashed reading +16 of no node). They go to slots of our own.
// 4b. The spawn manager's player names (+157 + 32 * player): player 3's overlapped a handle at +264, which the next
//     level reset released (a crash in the 3-player soak). Nine name addresses go to a names block of our own.
//  5. The session copies a word and the character per player into two-wide arrays (+32 + 4p, +184 + 4p): player 3's
//     overwrote player 2's pad entry (+44). They go to our block.
//  6. The spawn queue (spawn manager +124): player 3's node carried the players' names where its matrix belongs (its
//     queuer copies from a two-wide source), and after a level load the last level's place; it gets player 1's matrix
//     (2 units beside it), and waits while there is no player 1 yet (a spawn during the load crashed).
//  7. The pad poll (sub_828989E0) reads a user only while its byte at 0x82B80828 + user is set; sub_827F6218 sets
//     bytes 0..1 and clears 2..3 every frame: user 3 (player 3's control) is set after it.
//  8. The hand-over (the portal manager's update, sub_8264A2D0): a character figure that got no player slot (both
//     taken) is given to player 3 with the game's own give, sub_827E2768; when the figure leaves, player 3 is deleted
//     (as the world bounds check deletes); after a level load (no player 3 for 3 s) it is given and queued again.
// 50. A fifth toy beside four players, a magic item or an adventure pack: the portal manager has four toy records, so it
//     gets a manager of ours, on which the game's own update runs too.
//
// Every hook returns at once with extra_players off; then nothing differs from the game.

#include <algorithm>
#include <chrono>
#include <atomic>
#include <mutex>
#include <vector>
#include <cstdint>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "game/game_text.h"
#include "game/portal_prompt_watch.h"
#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"
#include "hooks/extras.h"
#include "hooks/gather_hook.h"
#include "portal_rex/extra_player_hud.h"
#include "portal_rex/network_pad.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/portal_menu_input.h"
#include "alchemy/xenos_dxt.h"
#include "portal/player_ring.h"

REXCVAR_DECLARE(bool, ultrawide_fov);
REXCVAR_DECLARE(bool, ultrawide_hud);

REXCVAR_DEFINE_BOOL(extra_players, false, "Gameplay",
                    "Experimental: a third Skylander figure on the portal plays as player 3, with the third "
                    "controller and a small panel of its own above player 1's HUD");
// The four-player work (research/ssa-4p-code-map.md): with extra_players on, a fourth figure can join as player 4. A dev
// kit setting while it was built (2026-12-08/09); a settings row since its kit runs passed (join, walk, leave, level
// load, needs-rest of players 3 and 4, Gather from each, the 3-player runs unchanged; 2026-12-09).
REXCVAR_DEFINE_BOOL(extra_players_four, false, "Gameplay",
                    "Experimental, with extra_players: a fourth Skylander figure on the portal plays as player 4, with "
                    "the fourth controller and a panel above player 2's HUD");

namespace {

// Read once, at the first hook: switched while the game runs, every redirect stopped at once while player 3's data still
// sat in the game's per-player tables (code review 2026-12-04). The settings page asks for a restart.
bool On() {
  static const bool on = REXCVAR_GET(extra_players);
  return on;
}

// The extra players a figure can be given to: player 3, and player 4 with extra_players_four (its settings row asks for a
// restart, as extra_players'); with it off, player 4's slot runs nowhere. Read at first use, after the command line
// (as On()).
int PlayableExtras() {
  static const int n = (On() && REXCVAR_GET(extra_players_four)) ? 2 : 1;
  return n;
}

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }

// The level manager's current level hash (where_hook.cpp: zlib's CRC-32 of the name as rom\gamedata.lxb spells it).
constexpr uint32_t kCurrentLevelHash = 0x82CA3700 + 12;
// The game's state word: 2 while it runs, 1 once a level is asked for, 0 while one loads (the dev kit logs every
// change of it next to the level hash; seen at every level change and chapter restart there). Read only.
constexpr uint32_t kGameState = 0x82AA602C;
// Counts the changes of "the level that runs" (the level hash in state 2, else 0), seen once a frame by the extra
// players' update: a chapter restart loads the same level again (new materials, same hash), and this still changes.
// What is made from one level's objects (player 3's ring material) is made again when it does.
std::atomic<uint32_t> g_level_runs{0};

// A zeroed guest block of `size` bytes in the system heap, made on first use and kept for the whole run; `fresh` says
// whether this call made it (for a block that needs more than zeros).
uint32_t LazyBlock(uint32_t& block, uint32_t size, bool* fresh = nullptr) {
  if (fresh) *fresh = false;
  if (block) return block;
  const uint32_t made = rex::system::kernel_state()->memory()->SystemHeapAlloc(size);
  if (!made) return 0;
  std::memset(Base() + made, 0, size);
  block = made;
  if (fresh) *fresh = true;
  return block;
}

// A word from the heap or the image, else 0: 0x80000000..0xBFFFFFFF is partly unmapped, and a character hash read as an
// address there crashed the game in the experiments.
uint32_t Word(uint8_t* base, uint32_t address) {
  const bool heap = address >= 0x40000000 && address < 0x80000000;
  const bool image = address >= 0x82000000 && address < 0x83000000;
  if (!heap && !image) return 0;
  return rex::memory::load_and_swap<uint32_t>(base + address);
}

float WordFloat(uint8_t* base, uint32_t address) {
  const uint32_t bits = Word(base, address);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

bool HeapPointer(uint32_t v) { return v >= 0x40000000u && v < 0x80000000u; }

constexpr uint32_t kPlayerList = 0x82AB9C94;  // nodes: +4 the next, +8 the player object (sub_828210D8 walks it)

// The player list's n-th object (0 = player 1), or 0.
uint32_t PlayerObject(uint8_t* base, int n) {
  uint32_t node = rex::memory::load_and_swap<uint32_t>(base + kPlayerList + 4);
  for (int k = 0; k < n && node != kPlayerList && HeapPointer(node); ++k) node = Word(base, node + 4);
  return (node != kPlayerList && HeapPointer(node)) ? Word(base, node + 8) : 0;
}

// The player object a user (pad) plays, or 0: each object's control component (object +396) keeps its user at +0x1C
// (player 1: 0, player 2: 1, player 3: 3; experiments 52/53). By the list's order instead, a swap of player 1 or 2 put
// their new object after player 3 (code review 2026-12-04).
uint32_t PlayerOfUser(uint8_t* base, uint32_t user) {
  uint32_t node = rex::memory::load_and_swap<uint32_t>(base + kPlayerList + 4);
  for (int k = 0; k < 16 && node != kPlayerList && HeapPointer(node); ++k) {
    const uint32_t object = Word(base, node + 8);
    const uint32_t control = HeapPointer(object) ? Word(base, object + 396) : 0;
    if (HeapPointer(control) && Word(base, control + 0x1C) == user) return object;
    node = Word(base, node + 4);
  }
  return 0;
}

// ---- 1. The session's player -> pad table -------------------------------------------------------------------------
constexpr uint32_t kSession = 0x82C569B0;

uint32_t ExtraPad(uint32_t player);  // 9.: player 3..5's word of the pad table in our block (pad 3 for player 3)

void PadRead(uint32_t player, PPCRegister& pad, PPCRegister& table, uint32_t site) {
  (void)site;
  if (!On() || table.u32 != kSession || player < 3 || player > 5) return;
  pad.u64 = ExtraPad(player);
}

// ---- 2. The character manager's per-pad records -------------------------------------------------------------------
constexpr uint32_t kMgr = 0x82C59660;
constexpr uint32_t kRecords = 17120;
constexpr uint32_t kBytes = 17184;
constexpr uint32_t kCurrentPad = 17116;
constexpr uint32_t kFirstExtraPad = 2;
constexpr uint32_t kExtraPads = 4;  // pads 2 (player 4's, 3.), 3 (player 3's), 4, 5
uint32_t g_block = 0;               // kExtraPads records of 32 bytes, then 8 pad bytes (index = pad)
// The first pad of ours: 3 with player 3 alone (pad 2 then stays the game's, as it was), 2 while a fourth figure can
// play (his pad, see kExtraUser). With the setting on, pad 2 is ours from the start, also before anyone plays as player
// 4: no player of the game uses pad 2, and handing it over only when he joins would switch the game's record for a pad
// it may hold mid-level.
uint32_t FirstOwnPad() { return PlayableExtras() > 1 ? 2 : 3; }

uint32_t Block(uint8_t* base) {
  bool fresh = false;
  const uint32_t block = LazyBlock(g_block, kExtraPads * 32 + 8, &fresh);
  if (!block || !fresh) return block;
  for (uint32_t i = 0; i < kExtraPads; ++i) {  // set up as sub_8220FBF0 sets up the game's two
    const uint32_t r = block + 32 * i;
    rex::memory::store_and_swap<uint32_t>(base + r + 0, r);  // list 1 empty (points at itself)
    rex::memory::store_and_swap<uint32_t>(base + r + 4, r);
    rex::memory::store_and_swap<uint32_t>(base + r + 12, r + 12);  // list 2 empty
    rex::memory::store_and_swap<uint32_t>(base + r + 16, r + 12);
    rex::memory::store_and_swap<uint32_t>(base + r + 28, 0xFFFFFFFFu);  // as sub_828F3FD0's reset leaves it
  }
  REXLOG_INFO("Extra players: records for pads {}..{} at {:08X}", FirstOwnPad(), kFirstExtraPad + kExtraPads - 1, block);
  return g_block;
}

// kind: 0 rec (the base is the record), 1 off (mgr + 32 * pad), 2 byte (mgr + pad, a and b in any order); 3..5 the
// same with the pad from the manager's current pad (+17116), a = the manager.
void MgrBase(int kind, PPCRegister& a, PPCRegister& b, PPCRegister& out, uint32_t site) {
  (void)site;
  if (!On()) return;
  uint8_t* base = Base();
  uint32_t mgr = 0, pad = 0;
  if (kind == 0 || kind == 1) {
    mgr = b.u32, pad = a.u32;
  } else if (kind == 2) {
    if (a.u32 == kMgr) mgr = a.u32, pad = b.u32;
    else if (b.u32 == kMgr) mgr = b.u32, pad = a.u32;
  } else {
    mgr = a.u32;
    if (mgr == kMgr) pad = rex::memory::load_and_swap<uint32_t>(base + kMgr + kCurrentPad);
  }
  if (mgr != kMgr || pad < FirstOwnPad() || pad >= kFirstExtraPad + kExtraPads) return;
  const uint32_t block = Block(base);
  if (!block) return;
  const uint32_t rec = block + 32 * (pad - kFirstExtraPad);
  switch (kind % 3) {
    case 0: out.u64 = rec; break;
    case 1: out.u64 = rec - kRecords; break;
    default: out.u64 = block + kExtraPads * 32 + pad - kBytes; break;
  }
}

}  // namespace

#include "extra_players_pad_sites.inc"
#include "extra_players_mgr_sites.inc"

// The manager's setup (sub_828F5670) and teardown at a level change (sub_828F4B58) reset the two pads' records in
// loops with the bound 2; ours get the same reset through the game's own sub_828F3FD0(mgr, pad) (its base
// computations are hooked above, so it lands in our records), so no stale node outlives a level.
extern "C" void __imp__sub_828F4B58(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_828F5670(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_828F3FD0(PPCContext& __restrict ctx, uint8_t* base);  // reset(mgr, pad)

namespace {
void ResetExtraPads(PPCContext& __restrict ctx, uint8_t* base) {
  if (!On() || !g_block || ctx.r3.u32 != kMgr) return;
  const uint64_t r1 = ctx.r1.u64, r3 = ctx.r3.u64, r4 = ctx.r4.u64;
  ctx.r1.u64 = r1 - 512;  // the calls' frames below the caller's
  for (uint32_t pad = FirstOwnPad(); pad < kFirstExtraPad + kExtraPads; ++pad) {
    ctx.r3.u64 = kMgr;
    ctx.r4.u64 = pad;
    sub_828F3FD0(ctx, base);
  }
  ctx.r1.u64 = r1, ctx.r3.u64 = r3, ctx.r4.u64 = r4;
}
}  // namespace

REX_HOOK_RAW(sub_828F4B58) {
  ResetExtraPads(ctx, base);
  __imp__sub_828F4B58(ctx, base);
}

REX_HOOK_RAW(sub_828F5670) {
  const uint64_t self = ctx.r3.u64;  // the manager on entry, the return value after
  __imp__sub_828F5670(ctx, base);
  const uint64_t ret = ctx.r3.u64;
  ctx.r3.u64 = self;
  ResetExtraPads(ctx, base);
  ctx.r3.u64 = ret;
}

// ---- 4. The spawn manager's character slots (declared before 3, which asks them) ----------------------------------
namespace {
constexpr uint32_t kSpawnMgr = 0x82C58DB0;
uint32_t g_hash_block = 0;  // players 3..5's character hashes, then a scratch word
bool g_hold_next = false;   // 6.: the next player >= 3 character check reads 0 (a held spawn node)
// The extra players' own state, one ExtraPlayer each: slot 0 is player 3 (control user 3), slot 1 player 4 (control
// user 2, pad word and player index 4: kExtraUser / kExtraPlayer, research/ssa-4p-code-map.md). Each field was a player 3 global until 2026-12-09; the numbers
// name the part that sets it.
// 48.: what keeps him from sinking out of the level in a scene (SceneFloor).
struct SceneFloorState {
  uint32_t object = 0;       // the player this is about
  float place[3] = {};       // where he belongs, and where he was a frame ago
  float last[3] = {};
  bool start = false;        // the place is the one the level's start gave him
  int falls = 0;             // how often he sank from it
  bool held = false;         // held still until the scene is over (HoldStill, extra_seats.cpp)
  bool asked = false;        // the next big step is our own put-back
  std::chrono::steady_clock::time_point asked_at{}, over_since{};
};

struct ExtraPlayer {
  // 8.: set right before his give, cleared when his figure leaves; atomic: the render-state hook (the ring's matrix)
  // reads it on another thread (code review 2026-12-05).
  std::atomic<bool> player{false};
  // 18.: his Skylander is out of health; he is out of the world until it leaves. Atomic: the level start's spawn
  // (31.) reads it and may run off the main thread (code review 2026-12-10).
  std::atomic<bool> resting{false};
  uint32_t rest_level = 0;   // 18.: the level he rests in (a new level brings him back)
  bool rest_reload = false;  // 18.: a load seen while he rests (the same level reloaded: a chapter restart)
  std::chrono::steady_clock::time_point rest_load_at{};  // 18.: the last frame of that load
  uint32_t given_character = 0;  // 18.: the character of his last give
  uint16_t hud_toy = 0;          // his figure id (its picture on our HUD panel), set at the give
  std::atomic<uint32_t> saver{0};  // 28.: his save object, for his live gold and XP (see where it is captured)
  std::atomic<int32_t> gold{-1};   // the gold UpdateExtraHud last read for his panel (28.), -1 none
  std::atomic<uint32_t> hud_frames{0};          // UpdateExtraHud's calls
  std::atomic<uint32_t> scene_ring_frame{0};    // hud_frames + 1 when the ring was last drawn in the scene, 0 = never
  std::atomic<bool> scene_ring_game_look{false};  // that ring was the game's own look (its texture names him)
  bool present = false;  // his object is in the player list now
  std::chrono::steady_clock::time_point present_since{};  // since when it is (19.: a target for the leash 1.5 s after)
  bool coop_pending = false;  // 20.: he is apart from both others and the game's co-op teleport is due
  std::chrono::steady_clock::time_point gone_since{};  // since when he isn't (by time: frames were 0.6 s uncapped)
  std::chrono::steady_clock::time_point again_at{};    // the last give after a level load
  bool seen = false;  // he has been in the world since his last give
  std::chrono::steady_clock::time_point fresh_give_at{};  // the last fresh give (a join), for its retry while he never came
  int fresh_retries = 0;  // retries of that give so far
  std::chrono::steady_clock::time_point join_idle_since{};  // since when no join of his is under way (ExtraJoinIdle)
  bool joined = false;  // 21.: he pressed A: a figure of his comes in without it until he leaves with B
  std::chrono::steady_clock::time_point leaves_until{};  // 21.: he chose "Leave the game" in the portal menu
  bool joined_here = false;  // 40.: joined with a controller of this PC
  std::chrono::steady_clock::time_point pad_gone_since{};  // 40.: since when that controller is gone
  std::chrono::steady_clock::time_point join_hint_at{};  // the last "press A to join" hint
  uint16_t presses = 0;  // his controller's new presses this frame (taken once a frame)
  uint32_t ring_pixels = 0;   // physical address of his ring's pixels (made once)
  uint32_t ring_objects = 0;  // material copy, list, record and texture object copy (filled again each level)
  uint32_t ring_run = 0, ring_material = 0;
  std::chrono::steady_clock::time_point ring_next_try{};  // a failed ring material is tried again a second later
  bool rest_screen_ended = false;  // 18.: the "needs a rest" screen was ended for him once
  std::chrono::steady_clock::time_point apart_since{}, coop_teleport_sent{};  // 20.: the co-op teleport
  std::chrono::steady_clock::time_point cut_apart_since{}, cut_follow_sent{};  // the follow after a cutscene
  bool cut_followed = false;  // 29c.: moved in this scene, and the time since it is over
  float cut_first_at[3] = {};  // 29d.: where player 1 stands in the scene, and since when
  std::chrono::steady_clock::time_point cut_first_since{};
  std::chrono::steady_clock::time_point no_line_until{};  // 14.: his line waits for the move after a scene
  std::chrono::steady_clock::time_point cut_over_since{};
  // 31./29b.: when the level's start spawned him (steady_clock ticks, 0 none; set there, maybe off the main thread),
  // and since when play has run on after it (no cutscene, player 1 not held).
  std::atomic<int64_t> start_spawn_ticks{0};
  std::chrono::steady_clock::time_point start_played_since{};
  // 35.: when the level's start spawned him, for the check that he doesn't stand inside another player (ticks as
  // above, 0 none), and since when he does.
  std::atomic<int64_t> stack_check_ticks{0};
  std::chrono::steady_clock::time_point stacked_since{};
  // 35.: the arm the frame hook last saw (a new one starts its own times), and since when he plays on free without
  // standing inside anyone (frame hook only).
  int64_t stack_seen_arm = 0;
  std::chrono::steady_clock::time_point stack_free_since{};
  // 48.: where the level's start put him (written before start_spawn_ticks, on its thread), and his floor in scenes.
  std::atomic<float> start_place[3] = {};
  SceneFloorState floor;
};
constexpr int kExtras = 2;
ExtraPlayer g_extras[kExtras];
// Each extra player's player index: the game's session, spawn queue, character slots and events take it, and it is
// the number the screen shows (player 3, player 4).
constexpr uint32_t kExtraPlayer[kExtras] = {3, 4};
// 47.: the control user who bought the last upgrade, -1 for none (sub_82204058()'s object 0x82C56AF8 + 832).
constexpr uint32_t kUpgradeBuyer = 0x82C56E38;
// His control user: the user his control component (object +396, +0x1C) answers with, so PlayerOfUser, the game's
// sub_82821220 and his pad (0x82BC8DE8 + 252 * user, the controller of that port) go by it, and the needs-rest screen
// (session +72). Player 3's is 3; player 4's is 2: the game keeps four pad states, and no player of its own uses the
// third (players 1 and 2 are on 0 and 1, its join swaps ports instead, 30.). His pad word (session block +36) is his
// index 4 all the same: the join hands it to the spawn request, where 2 is the companion's (3b.).
constexpr uint32_t kExtraUser[kExtras] = {3, 2};
// The index the game's toy lookups get for him (13.): the searches' "not found" hands it to them.
constexpr uint32_t kLookupIndex[kExtras] = {2, 4};
// The extra slot whose control user that is, -1 for none.
int SlotOfUser(uint32_t user) {
  for (int slot = 0; slot < kExtras; ++slot) {
    if (kExtraUser[slot] == user) return slot;
  }
  return -1;
}
bool AnyExtra() { return g_extras[0].player || g_extras[1].player; }
// An extra player in the world and not resting (the parts that skip a resting one).
bool AnyExtraPlaying() {
  return (g_extras[0].player && !g_extras[0].resting) || (g_extras[1].player && !g_extras[1].resting);
}
// Each extra player's controller (the lib's input user) is his control user's port: player 3 the fourth (30.),
// player 4 the third. The game's pad state (0x82BC8DE8 + 252 * n, four of them) his buttons are in: his user's.
uint32_t ExtraPadIndex(int slot, int user) { return user >= 0 && user < 4 ? uint32_t(user) : kExtraUser[slot]; }

uint32_t HashBlock(uint8_t* base) {
  (void)base;
  return LazyBlock(g_hash_block, 32);
}

uint32_t ExtraCharacter(uint8_t* base, uint32_t player) {
  if (!g_hash_block || player < 3 || player > 5) return 0;
  return rex::memory::load_and_swap<uint32_t>(base + g_hash_block + 4 * (player - 3));
}

void SetExtraCharacter(uint32_t player, uint32_t hash) {
  if (player < 3 || player > 5) return;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (block) rex::memory::store_and_swap<uint32_t>(base + block + 4 * (player - 3), hash);
}
}  // namespace

// The one write (sub_827F3378 0x827F340C stwx r10,r9,r30): a player >= 3's hash goes to our slot; the store itself
// writes a scratch word, so +12 stays the join matrix.
void ExtraPlayersHashWrite(PPCRegister& value, PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (!block) return;
  rex::memory::store_and_swap<uint32_t>(base + block + (index.u32 - 12), value.u32);
  index.u64 = uint32_t(block + 12 - kSpawnMgr);
}

// Six reads (five in sub_827F2A68, one in sub_827F3378), after the load: a player >= 3's hash from our slot.
void ExtraPlayersHashRead(PPCRegister& dest, PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return;
  if (g_hold_next) {  // 6.: a held spawn node is skipped this time (left in the queue)
    g_hold_next = false;
    dest.u64 = 0;
    return;
  }
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (block) dest.u64 = rex::memory::load_and_swap<uint32_t>(base + block + (index.u32 - 12));
}

// Layer 10: sub_827F38F8 (a player's new character; the old one goes to the unload list at +108) reads a player's
// hash six times more with its index register kept for later (r26 = 4 * player): after each load, a player >= 3's
// from our slot. Without it player 3's "old character" was the join matrix's first float at +12, put on the unload
// list, and unloading that at the next story level change broke the game (CoL #183, 2026-12-04, run ssa3p_t3).
void ExtraPlayersHashLoad(PPCRegister& dest, PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (block) dest.u64 = rex::memory::load_and_swap<uint32_t>(base + block + (index.u32 - 12));
}

// SSA #68: the hats player 3 tried on piled up in the character window and stayed on the screen after it closed. The
// window's Skylander is found by a key made of the player's index and the character's hash. Putting a hat on
// (sub_8276DC08) takes that hash from the Skylander itself (+348); taking the old one off first (sub_827695A8) takes it
// from the spawn manager's table, two players wide, so for player 3 it was the join matrix and nothing was found. For
// players 3 and 4 both take it from the Skylander now. entity: the Skylander; index: 4 * its player.
void ExtraPlayersHatOffHash(PPCRegister& hash, PPCRegister& index, PPCRegister& entity) {
  if (!On() || index.u32 < 8 || index.u32 >= 24 || entity.u32 == 0) return;
  hash.u64 = rex::memory::load_and_swap<uint32_t>(Base() + entity.u32 + 348);
}

// Player 4's model in the arrival scene and on his page had no hat, though he wore it in the level (CoL #183, seen with
// four players 2026-12-24). The character window finds a player's model by "_<player>" and his character's hash. The game
// makes it at his join under his player INDEX, 4 (sub_827E5078 -> sub_828F7CC0), but three functions take the number
// from the Skylander, and that is his control user, 2: a hat put on (sub_828F79C0, from sub_8276DC08), a hat taken off
// (sub_828F50B8, from sub_827695A8) and the look of a bought upgrade (sub_828F6260, r28 at 0x828F63F4). They found no model
// and did nothing. For players 1 to 3 both numbers are the same. 2 becomes 4 there while a fourth player can play. Safe:
// 2 is the companion's window otherwise, and he wears no hat and buys no upgrades; the per-player records behind 4 are
// ours (MgrBase), the ones sub_828F7CC0 fills for him; and sub_82821220 finds player 4 for 4 as for 2.
void ExtraPlayersWindowPlayer(PPCRegister& player) {
  if (PlayableExtras() > 1 && player.u32 == kExtraUser[1]) player.u64 = kExtraPlayer[1];
}
extern "C" void __imp__sub_828F79C0(PPCContext& __restrict ctx, uint8_t* base);  // a hat on(window, player, hash, hat)
extern "C" void __imp__sub_828F50B8(PPCContext& __restrict ctx, uint8_t* base);  // a hat off(window, player, hash)
REX_HOOK_RAW(sub_828F79C0) {
  ExtraPlayersWindowPlayer(ctx.r4);
  __imp__sub_828F79C0(ctx, base);
}
REX_HOOK_RAW(sub_828F50B8) {
  ExtraPlayersWindowPlayer(ctx.r4);
  __imp__sub_828F50B8(ctx, base);
}

// The stats page's two reads of the menu owner's character (sub_826D3880 826D46FC / 826D4720, manager + 4 * owner):
// the owner is a pad, so player 4's pad 2 becomes his index 4 first (as OwnerPadToIndex does for the names; index 2
// is the companion's word, never a menu owner), then players 3+ read from our slot. The index register is used again
// after the load, so the mapping goes to a copy. CoL #183 (2026-12-14): player 3's preview was empty.
namespace {
// A menu owner (a pad) as the player index the game's per-player data is under: player 4's pad 2 (his control user)
// is his index 4 while he plays; any other pad is its own index.
uint32_t OwnerIndex(uint32_t pad) {
  for (int slot = 0; slot < kExtras; ++slot) {
    if (kExtraUser[slot] != kExtraPlayer[slot] && g_extras[slot].player && pad == kExtraUser[slot]) {
      return kExtraPlayer[slot];
    }
  }
  return pad;
}
}  // namespace
void ExtraPlayersOwnerHashRead(PPCRegister& dest, PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr) return;
  PPCRegister player = index;
  player.u64 = 4 * OwnerIndex(index.u32 / 4);
  ExtraPlayersHashLoad(dest, player, manager);
}
// The stats page's preview (sub_828F7CC0) and its name (sub_828F34E0) get the menu owner: the game made each player's
// preview at his join under his player index, so player 4's pad 2 becomes his 4 there. CoL #183 (2026-12-14): player
// 4's preview was empty (2 is also the companion's own preview).
void ExtraPlayersStatsOwnerIndex(PPCRegister& owner) {
  if (On()) owner.u64 = OwnerIndex(owner.u32);
}
// ... and its two stores (r31 = 0: the player's character cleared) and sub_827F2E40's (a player's character set):
// before the store, a player >= 3's value into our slot and the store skipped (true), so +12 stays the join matrix.
bool ExtraPlayersHashStore(PPCRegister& value, PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return false;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (!block) return false;
  rex::memory::store_and_swap<uint32_t>(base + block + (index.u32 - 12), value.u32);
  return true;
}

// The seventh read (sub_827F2758 0x827F28AC lwzx r9,r9,r26): its destination is its index register, so this one runs
// before the load and points the index at our slot.
void ExtraPlayersHashReadBefore(PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (block) index.u64 = uint32_t(block + (index.u32 - 12) - kSpawnMgr);
}

// ---- 4b. The spawn manager's player names -----------------------------------------------------------------------------
// Each player's name at spawn manager + 157 + 32 * player (players 0/1, the companion at +221, also a scratch buffer
// for a decorated name); player 3's (+253..+284) overlaps the handle at +264, which the next level reset releases
// (sub_828090D8 -> sub_82954ED0: a crash reading the 'object' 8B4121C9 + 0x28, 2 of 2 soak runs in Shattered Island,
// none with the setting off; a route watch on +264 caught the name copies). Nine places compute a name's address
// (sub_827F24D8 x5, sub_827F2758 x2, sub_827EC8A8 x2); after each, an address in player 3..5's names goes to ours.
namespace {
uint32_t g_names = 0;  // three 32-byte names (players 3..5)
uint32_t NamesBlock(uint8_t* base) {
  (void)base;
  return LazyBlock(g_names, 96);
}
// The name slot (0..2 for players 3..5) an address in the spawn manager starts, or -1.
int ExtraNameSlot(uint32_t address) {
  const int64_t off = int64_t(address) - int64_t(kSpawnMgr) - 157;
  if (off < 96 || off >= 96 + 96 || off % 32 != 0) return -1;
  return int(off / 32) - 3;
}
}  // namespace

// sub_827F24D8's five "addi rD,r11,157" (r11 = manager + 32 * player), after the instruction: rD is the name's address.
// A name the game can show: no control characters (UTF-8 letters like the German names' umlauts are fine), ended
// within `max` bytes. The float data seen (0E 41 34 33 ...) fails both.
bool IsNameText(const uint8_t* p, int max) {
  for (int i = 0; i < max; ++i) {
    if (p[i] == 0) return true;
    if (p[i] < 0x20 || p[i] == 0x7F) return false;
  }
  return false;
}

// Every read of our slot finds a name of at most 29 characters: sub_827F24D8 builds quote + name + quote in the
// 32-byte scratch at +221, and a longer one ran over the handle at +264 every frame (2026-12-04, runs ssa3p_w3b). A slot
// that isn't text reads as empty.
void SafeNameSlot(uint8_t* base, uint32_t slot_address) {
  base[slot_address + 29] = 0;
  if (!IsNameText(base + slot_address, 30)) base[slot_address] = 0;
}

void ExtraPlayersNameBase(PPCRegister& name) {
  if (!On()) return;
  const int slot = ExtraNameSlot(name.u32);
  if (slot < 0) return;
  uint8_t* base = Base();
  const uint32_t block = NamesBlock(base);
  if (!block) return;
  SafeNameSlot(base, block + 32 * uint32_t(slot));
  name.u64 = block + 32 * uint32_t(slot);
}

// The four name copy loops (r10 = 32 * player - source + manager + 157, then stbx r9,r10,r11 with r11 = the source):
// after the addi, the destination r10 + r11 in player 3..5's names goes to ours.
// A source that isn't a name (a player 3 copy took 47 bytes of float data, 2026-12-04) copies an empty one instead:
// the copy then starts at the block's last byte, always 0 (slot 2 is ended at 29 by SafeNameSlot).
void ExtraPlayersNameCopy(PPCRegister& dest, PPCRegister& source) {
  if (!On()) return;
  const int slot = ExtraNameSlot(dest.u32 + source.u32);
  if (slot < 0) return;
  uint8_t* base = Base();
  const uint32_t block = NamesBlock(base);
  if (!block) return;
  if (!IsNameText(base + source.u32, 30)) {
    static std::atomic<bool> warned{false};
    if (!warned.exchange(true)) {
      REXLOG_WARN("Extra players: a name copy for player {} from {:08X} isn't text; the name stays empty", slot + 3,
                  source.u32);
    }
    base[block + 95] = 0;
    source.u64 = block + 95;
  }
  dest.u64 = uint32_t(block + 32 * uint32_t(slot) - source.u32);
}

// ---- 3. Pad 3 is an active player while player 3 is there -----------------------------------------------------------
// (From right before the give on: the state machine may ask during the give, before player 3's character slot is set.)
// Player 4's pad word is 4 (3b.), so the state machine asks for 4. The game's own answer for 2 (the companion) stays.
extern "C" void __imp__sub_827EE4B8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827EE4B8) {
  if (On() && ctx.r4.u32 == 3 && (g_extras[0].player || ExtraCharacter(base, 3) != 0)) {
    ctx.r3.u64 = 1;
    return;
  }
  if (ctx.r4.u32 == kExtraPlayer[1] && PlayableExtras() > 1 && (g_extras[1].player || ExtraCharacter(base, 4) != 0)) {
    ctx.r3.u64 = 1;  // player 4's pad word
    return;
  }
  __imp__sub_827EE4B8(ctx, base);
}

// ---- 3b. Player 4's control user ------------------------------------------------------------------------------------
// The join state machine (sub_827E9780 at 0x827EA9B8) reads the joining player's pad word and hands it both to "pad
// active" (3.) and to the spawn request sub_827F38F8(manager, pad word, character), which takes it as the spawn index
// and sends 2 down the companion's path (sub_827F7480): with pad word 2 player 4 never spawned (kit run
// chain_4p_spawn, 2026-12-09). So his pad word is his index 4. His control user is 2 all the same (kExtraUser): the
// factory sub_826EF920 makes every player's control (vtable 0x820B331C) with user 0, then the spawn (sub_8282AB90) calls
// sub_8281F158(object, object +388) once, which hands the object's player number to the control's slot 16, its user
// (+0x1C; kit TEMP DIAG: 0, 1, 3 and 4 for the four players). For 4 that becomes 2 here, only while he can play.
extern "C" void __imp__sub_8281F158(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_8281F158) {
  if (On() && PlayableExtras() > 1 && ctx.r4.u32 == kExtraPlayer[1]) ctx.r4.u64 = kExtraUser[1];
  __imp__sub_8281F158(ctx, base);
}

// ---- 5. The session's two-wide word and character arrays ----------------------------------------------------------
// sub_827E5078 at 0x827E5D5C, for player p (r30) of the session (r31): 4 bytes from *(session + 28) + 8 into
// session + 32 + 4p (r11, byte by byte) and the character (r27) into session + 184 + 4p (stwx r27,r7,r31). Before
// 0x827E5D78 (both addresses computed) a player >= 3 writes into our block instead.
namespace {
// Players 3..5's words of the session's per-player tables (session + 4 * (player + K)), four words per table: K=8 (+32)
// at +0, K=46 (+184) at +16 (layer 5), K=10 (+40, the pad table) at +32, K=17 (+68) at +48, K=58 (+232) at +64.
uint32_t g_session_block = 0;
// The pad table's word for player 3 starts as pad 3 (layer 1's answer before): loads read it, stores change it.
void SeedSessionBlock(uint8_t* base, uint32_t block) {
  rex::memory::store_and_swap<uint32_t>(base + block + 32, 3);
  // Player 4's: 4, his index (3b.), only while he can play (else 0 as before; code review 2026-12-09).
  if (PlayableExtras() > 1) rex::memory::store_and_swap<uint32_t>(base + block + 36, kExtraPlayer[1]);
}
uint32_t SessionBlock(uint8_t* base) {
  bool fresh = false;
  const uint32_t block = LazyBlock(g_session_block, 80, &fresh);
  if (block && fresh) SeedSessionBlock(base, block);
  return block;
}

uint32_t ExtraPad(uint32_t player) {
  uint8_t* base = Base();
  const uint32_t block = SessionBlock(base);
  return block ? rex::memory::load_and_swap<uint32_t>(base + block + 32 + 4 * (player - 3)) : player;
}
}  // namespace
void ExtraPlayersSessionWrite(PPCRegister& dest_a, PPCRegister& index_b, PPCRegister& player, PPCRegister& session) {
  if (!On() || player.u32 < 3 || player.u32 > 5) return;
  const uint32_t block = SessionBlock(Base());
  if (!block) return;
  dest_a.u64 = block + 4 * (player.u32 - 3);
  index_b.u64 = uint32_t(block + 16 + 4 * (player.u32 - 3) - session.u32);
}

// ---- 9. The session's other per-player tables ----------------------------------------------------------------------
// The session (0x82C569B0) keeps per-player words at session + 4 * (player + K) for players 0..2: K=8 (+32), K=10 (+40,
// the pad table), K=17 (+68), K=46 (+184), K=58 (+232, the give's character, sub_827E2768). Layers 1 and 5 took the
// sites found first; kit/indexed_sites.py (2026-12-04) found 33 more in the session's functions. For player 3 they
// landed on the next fields: the give stored player 3's character over +244, pad table stores hit the give state at
// +52. A join and leave of player 3 in the hub was enough for a crash two level changes later (run ssa3p_r6; the
// snapshot diff ssa3p_trace showed those fields changed for good). Each site: a player 3..5 of the session uses our
// block (the slot of its table); anything else (another object, players 0..2) runs as the game wrote it.
namespace {
uint32_t SessionTableSlot(uint32_t k) {
  switch (k) {
    case 8: return 0;
    case 46: return 16;
    case 10: return 32;
    case 17: return 48;
    default: return 64;  // 58
  }
}
// The player an indexed access (index register = 4 * (player + K), the other one the session) is for, or -1.
int SessionTablePlayer(uint32_t k, uint32_t a, uint32_t b) {
  uint32_t index;
  if (a == kSession) index = b;
  else if (b == kSession) index = a;
  else return -1;
  if (index % 4 != 0 || index / 4 < k) return -1;
  const uint32_t player = index / 4 - k;
  return player >= 3 && player <= 5 ? int(player) : -1;
}
void SessionTableLog(uint32_t site, uint32_t k, int player, const char* what) {
  // One line per site (the first time it runs for a player 3..5): which of the census's sites the game really uses.
  // Lock-free: these hooks run every frame while player 3 plays (code review 2026-12-04).
  static std::atomic<uint32_t> seen[64] = {};
  for (auto& slot : seen) {
    uint32_t value = slot.load(std::memory_order_relaxed);
    if (value == site) return;
    if (value == 0) {
      if (slot.compare_exchange_strong(value, site)) {
        REXLOG_INFO("Extra players: session table +{} {} for player {} at {:08X} went to our block", 4 * k, what,
                    player, site);
        return;
      }
      if (value == site) return;
    }
  }
}
uint32_t SessionTableAddress(uint32_t k, int player) {
  const uint32_t block = SessionBlock(Base());
  return block ? block + SessionTableSlot(k) + 4 * uint32_t(player - 3) : 0;
}
}  // namespace

// lwzx d,a,b on a session table: player 3..5's word from our block (the pad table's starts as pad 3 for player 3,
// SeedSessionBlock), then the load is skipped.
bool SessionLoad(uint32_t k, PPCRegister& d, PPCRegister& a, PPCRegister& b, uint32_t site) {
  if (!On()) return false;
  const int player = SessionTablePlayer(k, a.u32, b.u32);
  if (player < 0) return false;
  const uint32_t address = SessionTableAddress(k, player);
  if (!address) return false;
  d.u64 = rex::memory::load_and_swap<uint32_t>(Base() + address);
  SessionTableLog(site, k, player, "load");
  return true;
}

// stwx v,a,b on a session table: player 3..5's word into our block, the store skipped.
bool SessionStore(uint32_t k, PPCRegister& v, PPCRegister& a, PPCRegister& b, uint32_t site) {
  if (!On()) return false;
  const int player = SessionTablePlayer(k, a.u32, b.u32);
  if (player < 0) return false;
  const uint32_t address = SessionTableAddress(k, player);
  if (!address) return false;
  rex::memory::store_and_swap<uint32_t>(Base() + address, v.u32);
  SessionTableLog(site, k, player, "store");
  return true;
}

// add dest,index,object (after it): the address of player 3..5's word moves to our block.
void SessionAdd(uint32_t k, PPCRegister& dest, PPCRegister& object, uint32_t site) {
  if (!On() || object.u32 != kSession) return;
  const int player = SessionTablePlayer(k, dest.u32 - kSession, kSession);
  if (player < 0) return;
  const uint32_t address = SessionTableAddress(k, player);
  if (!address) return;
  dest.u64 = address;
  SessionTableLog(site, k, player, "address");
}

#include "extra_players_session_sites.inc"

// ---- 6. The spawn queue's node for player 3 ------------------------------------------------------------------------
namespace {
// Player 1's current 3x4 matrix (its entity, object +12, +16..+60: the rotation, then the place at +52) into guest
// memory at dst (12 words), the place 2 units over in x; for player 4 (player index 4) also 2 over in y, so he doesn't
// come on player 3's spot. False without a player 1 (or with no sane place).
bool PlayerOneMatrix(uint8_t* base, uint32_t dst, uint32_t player) {
  uint32_t object = PlayerOfUser(base, 0);
  if (!object) object = PlayerObject(base, 0);
  const uint32_t entity = object ? Word(base, object + 12) : 0;
  if (!HeapPointer(entity)) return false;
  std::memcpy(base + dst, base + entity + 16, 48);
  float x = WordFloat(base, dst + 36), y = WordFloat(base, dst + 40);
  if (!(x > -100000.f && x < 100000.f) || !(y > -100000.f && y < 100000.f)) return false;
  auto put = [&](uint32_t at, float value) {
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    rex::memory::store_and_swap<uint32_t>(base + at, bits);
  };
  put(dst + 36, x + 2.f);
  if (player == 4) put(dst + 40, y + 2.f);
  return true;
}
}  // namespace

// sub_827F3378 walks the queue (node +4 the next, +8 the player, +12..+56 the 3x4 spawn matrix, +60 a byte) and spawns
// each player with its node's matrix. Before a node is used (0x827F34B4 lwz r4,8(r31)): a player >= 3 gets player 1's
// matrix; without a player 1 yet (a level still loading) the node waits for a later frame.
void ExtraPlayersSpawnNodeFix(PPCRegister& node, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || !HeapPointer(node.u32)) return;
  uint8_t* base = Base();
  const uint32_t player = rex::memory::load_and_swap<uint32_t>(base + node.u32 + 8);
  if (player < 3 || player > 5) return;
  if (!PlayerOneMatrix(base, node.u32 + 12, player)) g_hold_next = true;
}

// ---- 11. The spawn manager's per-player matrices ------------------------------------------------------------------
// manager + 12 + 48 * player holds each player's 3x4 spawn matrix, room for players 0 and 1; player 3's landed at
// +156..+203 over player 0's and 1's names, which then turned the decorated name into a run over +264 (2026-12-04,
// route watch ssa3p_w4). After each of the seven "add base, 48 * player, manager": a player 3..5's base goes to our
// block, where the game's displacements (+12..+59) find that player's own matrix.
namespace {
uint32_t g_matrices = 0;  // 12 bytes of room, then three 48-byte matrices (players 3..5)
uint32_t MatrixBlock(uint8_t* base) {
  (void)base;
  return LazyBlock(g_matrices, 12 + 3 * 48);
}
}  // namespace

void ExtraPlayersMatrixBase(PPCRegister& matrix, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr) return;
  const uint32_t off = matrix.u32 - kSpawnMgr;
  if (off % 48 != 0 || off / 48 < 3 || off / 48 > 5) return;
  const uint32_t block = MatrixBlock(Base());
  if (block) matrix.u64 = block + 48 * (off / 48 - 3);
}

// ---- 7. User 3 in the pad poll --------------------------------------------------------------------------------------
extern "C" void __imp__sub_827F6218(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827F6218) {
  __imp__sub_827F6218(ctx, base);
  if (On() && ExtraCharacter(base, 3) != 0) base[0x82B8082Bu] = 1;
  if (PlayableExtras() > 1 && ExtraCharacter(base, 4) != 0) base[0x82B8082Au] = 1;  // player 4's pad 2
}

// ---- 8. The hand-over ------------------------------------------------------------------------------------------------
extern "C" void __imp__sub_8264A2D0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82643DA0(PPCContext& __restrict ctx, uint8_t* base);  // character by toy id: (out, id)
extern "C" void sub_82205D18(PPCContext& __restrict ctx, uint8_t* base);  // the session object
extern "C" void sub_827E2768(PPCContext& __restrict ctx, uint8_t* base);  // give(session, player, character)
extern "C" void sub_827F3080(PPCContext& __restrict ctx, uint8_t* base);  // queue a spawn(manager, player, matrix*, 0, 0)
extern "C" void sub_82856AA8(PPCContext& __restrict ctx, uint8_t* base);  // the object manager
extern "C" void sub_82855DE8(PPCContext& __restrict ctx, uint8_t* base);  // queue a deletion(manager, &object)
namespace {
using HandClock = std::chrono::steady_clock;
uint32_t g_given[4] = {};           // the portal manager's toy records given to an extra player (one each)
int g_given_slot[4] = {};           // whose: the extra slot (0 player 3, 1 player 4) of each given record
uint32_t g_settled_level = 0;       // the level hash running (state 2) since g_settled_since, 0 while not running
HandClock::time_point g_settled_since{};
uint32_t g_settled_frames = 0;      // frames since then (the hook runs once a frame)
// (moved into struct ExtraPlayer above part 4: hud_toy)

// Player 3's panel (lib extra_player_hud.h: the game's HUD has two players): the figure's picture and the health as
// the game's own Lua player_health reads it (sub_82938A08: health at the player object +688, the maximum +476 * +484;
// found 2026-12-04 from its natives table entry, and the same numbers as player_health(0/1/3) for all three players
// in a kit run, ssa_hud_diag). Every portal manager update while player 3 is in the world.
// Whether the game shows its HUD now: a byte of its HUD menu object (lux::UIHUDMenu, a global at 0x82C577B4, found by
// its RTTI vtable 0x820B851C whose update runs every frame) at +0x1C, 1 while playing and 0 in the pause menu (kit
// snapshots playing / paused / playing / paused, debug/kit/toggle_diff.py: the only clean byte, 2026-12-04). Read only.
constexpr uint32_t kHudShown = 0x82C577B4 + 0x1C;
// That byte stays 1 in cutscenes (a kit picture 2026-12-05: Hugo's talk at a level's start, the game's HUD gone, the
// panel still there). The game's own "in a cutscene": the byte the Lua native Game_InCinematic returns (sub_82244558:
// 0x82BB49F6 != 0), the same one sub_827F0540 hides the players' lines and markers by. Read only.
constexpr uint32_t kInCinematic = 0x82BB49F6;
// Nor while the game hides the players' panels for a part of its own, like Perilous Pastures' gate cannon (kit run
// ssa_l021, 2026-12-05: players 1 and 2's panels gone, player 3's still drawn over the cannon view). The HUD menu
// object's byte +0x85: the one word of the object that changed when player 1 got into the cannon (+0x84 01000000 ->
// 01010000, runs/l021_hud_diff.py in kit run ssa_l021b; the cannon's own state +0x3C went 2 -> 9 with it). Read only.
constexpr uint32_t kHudPlayersHidden = 0x82C577B4 + 0x85;
// Nor does it drop for the figure sequence (the game asking a player for a Skylander, then bringing one in), where the
// game's HUD makes way for the portal screen (Toadbros2000 on #183, 2026-12-05: the panel stayed during the magic
// moment): portal_prompt_watch's poll of the game's prompt object (its mode not 0), an atomic read.

// Player 3's save object (13.: captured where its load step maps him to index 2), for his live gold and XP: the
// object's stats at +52 (XP) and +60 (gold), each a typed value at the stat +12 as sub_8220C988 reads it (1 / 4 an
// integer at +4, 2 a float at +4, 9 a pointer at +4 to an integer, 10 one to a float). Used only while the object
// still remembers player 3's toy serial (+132), so a freed one from before a level load is never read.
// (moved into struct ExtraPlayer above part 4: saver, gold)
constexpr uint32_t kHudGoldLatch = 1066;  // a HUD's byte: panel 0's gold text is set (28.); panel 1's is the next

int32_t StatValue(uint8_t* base, uint32_t stat) {
  if (!HeapPointer(stat)) return -1;
  const uint32_t at = stat + 12;
  switch (Word(base, at)) {
    case 1:
    case 4:
      return int32_t(Word(base, at + 4));
    case 2:
      return int32_t(WordFloat(base, at + 4));
    case 9: {
      const uint32_t p = Word(base, at + 4);
      return HeapPointer(p) ? int32_t(Word(base, p)) : -1;
    }
    case 10: {
      const uint32_t p = Word(base, at + 4);
      return HeapPointer(p) ? int32_t(WordFloat(base, p)) : -1;
    }
    default:
      return -1;  // not known: the panel leaves that part out rather than show 0 (code review 2026-12-05)
  }
}

// Spyro's Adventure's level for an XP total: levels 1-10 at 0, 1000, 2200, 3800, 6000, 9000, 13000, 18200, 24800,
// 33000 (the figure stats' table; Chop Chop's 9914 XP is the level 6 the game's HUD shows).
int SsaLevel(int32_t xp) {
  static constexpr int32_t kXp[10] = {0, 1000, 2200, 3800, 6000, 9000, 13000, 18200, 24800, 33000};
  int level = 1;
  for (int i = 1; i < 10; ++i) {
    if (xp >= kXp[i]) level = i + 1;
  }
  return level;
}

// Player 3's ring: the game's rings for players 1 and 2 are scene instances of its models player01_icon /
// player02_icon (PlayerIdentifier_%d_Instance, looked up for two players in sub_827F15F8 and placed every frame by
// sub_827F0540), and it has none for a third. The lib's panel draws one instead (extra_player_hud.h): his position
// projected with the main scene's view x projection, a ring of about the game's size on the ground (the z axis is up).
// The matrix: sub_826340A0 derives a render state's matrices from its view; the main scene's (name pointer 0x820A9AB0
// "Transformers2 - Main scene" at +0x310, as free_camera_hook.cpp finds it) keeps view x projection at +432, row
// vectors (a kit run 2026-12-05 with the matrices and the players' positions logged: +432 put players 1 and 2's
// positions where the pictures show their rings; it equals the view at +368 times the projection at +48). Kept after
// each derivation; read by UpdateExtraHud on the game thread too.
constexpr uint32_t kMainSceneName = 0x820A9AB0;
constexpr uint32_t kSceneNameOffset = 0x310;
constexpr uint32_t kViewProjection = 432;
// The game's P1 / P2 ring's radius in world units: 0.9 matched the width of player 2's ring in a 1080p kit picture
// (about 100 pixels across at the hub's camera distance, debug/kit/ring_size.py).
constexpr float kRingRadius = 0.9f;
// The scene ring's height above the player's origin (+60 is up: the line measures distance on +52/+56). Kit runs
// ssa_ring_* (2026-12-06): at 0.05 the ring sank into the ground (only a short arc showed), at 0.3 it lies on it.
constexpr float kRingLift = 0.3f;

// Section 14 draws the ring in the scene (DrawExtraRingInScene), where rocks and feet hide it as they hide the game's
// own rings. While it did so lately the lib adds only the "P3" badge; when it didn't (the game skipped its line pass,
// the dynamic mesh had no room) the lib's overlay ring stands in.
// Counted in HUD updates (frames), not time: a pause or a long frame mustn't bring the overlay ring back (code review
// 2026-12-06).
// (moved into struct ExtraPlayer above part 4: hud_frames, scene_ring_frame, scene_ring_game_look)
constexpr uint32_t kSceneRingFrames = 8;
bool SceneRingLately(int slot) {
  const ExtraPlayer& extra = g_extras[slot];
  const uint32_t at = extra.scene_ring_frame.load(std::memory_order_relaxed);
  return at != 0 && extra.hud_frames.load(std::memory_order_relaxed) + 1 - at <= kSceneRingFrames;
}
std::mutex g_view_mutex;
float g_view_projection[16] = {};
bool g_have_view = false;

// The matrix is kept only while player 3 can be in the world; when he leaves (or rests, or the session resets) it is
// forgotten, so his first frame back doesn't project the ring with an old scene's camera (code review 2026-12-05).
void ForgetView() {
  std::lock_guard lock(g_view_mutex);
  g_have_view = false;
}
// When one extra player leaves or rests while the other plays on, the matrix stays for the other's ring.
void ForgetViewUnlessOther(int slot) {
  if (!g_extras[1 - slot].player) ForgetView();
}

// Where each user's Skylander is on the screen, for the swap wheel over it (Core of Light #280): worked out here, on
// the game's thread, from the main scene's matrix and the player object's position; read by the lib on the UI thread.
// Only while the wheel has a button.
struct ScreenSpot {
  float x = 0, y = 0;
  HandClock::time_point at{};
};
std::mutex g_spots_mutex;
ScreenSpot g_spots[4];
// Above the origin at the feet: a Skylander is about two of the ring's radius high, the bigger ones a little more.
constexpr float kOverHead = 2.4f;

void KeepSpots(uint8_t* base, const float m[16]) {
  const auto now = HandClock::now();
  for (uint32_t user = 0; user < 4; ++user) {
    const uint32_t player = PlayerOfUser(base, user);
    const uint32_t entity = player ? Word(base, player + 12) : 0;
    if (!HeapPointer(entity)) continue;
    const float x = WordFloat(base, entity + 52), y = WordFloat(base, entity + 56);
    const float z = WordFloat(base, entity + 60) + kOverHead;
    const float w = x * m[3] + y * m[7] + z * m[11] + m[15];
    if (!(w > 0.01f)) continue;
    const float sx = 0.5f + 0.5f * (x * m[0] + y * m[4] + z * m[8] + m[12]) / w;
    const float sy = 0.5f - 0.5f * (x * m[1] + y * m[5] + z * m[9] + m[13]) / w;
    if (!(sx >= 0 && sx <= 1 && sy >= -0.5f && sy <= 1)) continue;  // not in view (NaN too)
    std::lock_guard lock(g_spots_mutex);
    g_spots[user] = {sx, sy, now};
  }
}

extern "C" void __imp__sub_826340A0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_826340A0) {
  const uint32_t state = ctx.r3.u32;
  __imp__sub_826340A0(ctx, base);
  // A few render states a frame; only the main scene's matrix is kept, and only while an extra player can be in the
  // world.
  const bool extra = On() && AnyExtra();
  static thread_local uint32_t checks = 0;
  static thread_local bool wheel = false;
  if (checks++ % 256 == 0) wheel = !REXCVAR_GET(portal_swap_wheel_buttons).empty() || !REXCVAR_GET(portal_swap_wheel_beside_buttons).empty();
  if (!(extra || wheel) || !HeapPointer(state) || Word(base, state + kSceneNameOffset) != kMainSceneName) return;
  float m[16];
  for (uint32_t k = 0; k < 16; ++k) m[k] = WordFloat(base, state + kViewProjection + 4 * k);
  if (wheel) KeepSpots(base, m);
  if (!extra) return;
  std::lock_guard lock(g_view_mutex);
  std::memcpy(g_view_projection, m, sizeof m);
  g_have_view = true;
}

// The ring's centre and two radius ends on the screen (0..1 across and down), false when the matrix isn't known yet
// or a point is behind the camera.
bool ThirdRing(uint8_t* base, uint32_t third, skylanders::ExtraPlayerHud& hud) {
  const uint32_t entity = Word(base, third + 12);
  if (!HeapPointer(entity)) return false;
  float m[16];
  {
    std::lock_guard lock(g_view_mutex);
    if (!g_have_view) return false;
    std::memcpy(m, g_view_projection, sizeof m);
  }
  const float x = WordFloat(base, entity + 52), y = WordFloat(base, entity + 56), z = WordFloat(base, entity + 60);
  auto project = [&](float px, float py, float pz, float out[2]) {
    const float cx = px * m[0] + py * m[4] + pz * m[8] + m[12];
    const float cy = px * m[1] + py * m[5] + pz * m[9] + m[13];
    const float cw = px * m[3] + py * m[7] + pz * m[11] + m[15];
    if (!(cw > 0.01f)) return false;
    out[0] = 0.5f + 0.5f * cx / cw;
    out[1] = 0.5f - 0.5f * cy / cw;
    return std::isfinite(out[0]) && std::isfinite(out[1]);
  };
  // At the scene ring's height, so the lib's badge sits on its front (code review 2026-12-06).
  const float h = z + kRingLift;
  return project(x, y, h, hud.ring_centre) && project(x + kRingRadius, y, h, hud.ring_a) &&
         project(x, y + kRingRadius, h, hud.ring_b);
}

bool GameHudForThird();  // 22.: the game's own HUD shows player 3's panel, the lib draws only his ring (badge)

uint32_t ExtraRecord(int slot);  // 13.: the toy record given to that extra player, or 0

// 33. A level change's fade (kit n51 2026-12-10, runs/n51_fade_p3.png): player 3's "P3" badge was bright in a black
// picture taken as the next level came in (the game's state 2 at +0 ms; 90-110 ms later the scene was already ~60 %
// bright in two other runs). The badge kept full strength through the load, as nothing cleared it, while the game's
// own HUD was still dark. The game state reads 1 only at a level request (kit logs of that day: 2, then 1 for about
// 0.2 s, 2 again through the exit fade, 0 at the unload, 2 in the new level), so from a 1 (or a 0: a load that came
// another way) until the new level has run 0.3 s the extra HUD is cleared; the lib then fades it in over 0.2 s,
// after the scene.
// Advanced once a frame by the portal manager's update (sub_8264A2D0) before its loop over the extra players, so both
// panels see one phase (code review 2026-12-11: it ran inside UpdateExtraHud, once per extra player). The unload is a
// 0 seen by this update (kit fade7b/fade8: every load). Two other signs were tried and dropped: another level hash
// (fade8: it changed 0.3 s before the 0 in a level change and 8 s before it on the way into an arena, where the panel
// would have come back) and a gap between two updates (never fired; one slow frame in an exit fade would count).
// A 1 is a request only while playing: an arena sets one 0.02 s after it has loaded with no load after it (still in
// the 0.3 s fade-in, which ends only on a 2), and the title sets one 15 ms after its 0 (during a load; its own 0 comes
// later). debug/kit/state1_to_unload.py over 963 SSA kit runs: those are the only 1s with no 0 after them or inside a
// load, and a real request came 1.08 s after an arrival at the earliest. A request with no 0 within 20 s lets go
// again: those runs gave 1.4 s from the request to the 0 in the median and 8.5 s at most (the way into an arena stays
// in state 2 for 8.3 s, where the first fix's 5 s gave the panel back; no request was dropped in them). The clock is
// the hook's own per-frame one, so this adds a word read a frame.
std::atomic<bool> g_leaving_level{false};

void AdvanceLevelChange(uint8_t* base, HandClock::time_point now) {
  enum Phase { kPlaying, kRequested, kUnloaded, kFadingIn };
  static Phase phase = kPlaying;
  static HandClock::time_point since;
  static int told = 0;
  const uint32_t state = Word(base, kGameState);
  const char* how = nullptr;
  if (state == 1) {
    if (phase == kPlaying) {
      since = now;
      phase = kRequested;
    }
  } else if (state == 0) {
    if (phase == kRequested) how = "state 0";
    phase = kUnloaded;
  } else if (state == 2 && phase == kRequested && now - since > std::chrono::seconds(20)) {
    phase = kPlaying;
    REXLOG_INFO("Extra players: a level request with no load for 20 s; the extra HUD shows again");
  }
  if (state == 2 && phase == kUnloaded) {
    phase = kFadingIn;
    since = now;
  } else if (state == 2 && phase == kFadingIn && now - since > std::chrono::milliseconds(300)) {
    phase = kPlaying;
  }
  if (how) {  // the upgrade scene's buyer (47.) is the hub's: nobody by the time another level has a "Player2" scene
    const uint32_t buyer = Word(Base(), kUpgradeBuyer);
    if (buyer == 2 || buyer == 3) rex::memory::store_and_swap<uint32_t>(Base() + kUpgradeBuyer, 0xFFFFFFFFu);
  }
  if (how && told < 5) {  // how the unload was seen, for the first level changes of a run
    ++told;
    REXLOG_INFO("Extra players: level change, the unload seen by {}", how);
  }
  g_leaving_level.store(phase != kPlaying, std::memory_order_relaxed);
}

// An extra player's panel (slot 0 player 3, 1 player 4); `third` is his object, 0 while he isn't in the world.
void UpdateExtraHud(uint8_t* base, uint32_t mgr, int slot, uint32_t third) {
  ExtraPlayer& extra = g_extras[slot];
  const int number = int(kExtraPlayer[slot]);  // the lib's player number (3 or 4)
  // The panel's lock only on a change while there's nothing to show: this runs every frame, mostly without a player 3
  // (code review 2026-12-05, the hot-path rule).
  static bool shown_by_slot[kExtras] = {};
  static skylanders::ExtraPlayerHud last_by_slot[kExtras];  // his panel as last shown, for while he rests (18.)
  bool& shown = shown_by_slot[slot];
  skylanders::ExtraPlayerHud& last = last_by_slot[slot];
  const bool resting = !third && extra.resting;
  // Nor on a ride: the game takes its own two panels away there without kHudPlayersHidden (kit run ssa_p4_walker,
  // 2026-12-24: the panels of players 3 and 4 over the Lava Walker's health bar).
  if ((!third && !resting) || base[kHudShown] == 0 || base[kInCinematic] != 0 || base[kHudPlayersHidden] != 0 ||
      ssarecomp::AnySeat() || ssarecomp::PortalPromptActive() ||
      g_leaving_level.load(std::memory_order_relaxed)) {  // 33.
    if (shown) skylanders::ClearExtraPlayerHud(number);
    shown = false;
    return;
  }
  shown = true;
  if (resting) {  // 18.: his panel stays, with no health and no ring, until his figure leaves
    skylanders::ExtraPlayerHud hud = last;
    hud.health = 0.0f;
    hud.ring = false;
    skylanders::SetExtraPlayerHud(number, hud);
    return;
  }
  skylanders::ExtraPlayerHud hud;
  hud.figure_id = extra.hud_toy;
  hud.health = WordFloat(base, third + 688);
  hud.max_health = WordFloat(base, third + 476) * WordFloat(base, third + 484);
  // Gold and level from his save object, if it's his: the serial it remembers is his toy's (its first four bytes at
  // mgr + 356 + 32 n read little-endian, as the save compares them).
  const uint32_t saver = extra.saver.load(std::memory_order_relaxed);
  const uint32_t rec = ExtraRecord(slot);
  if (rec >= mgr + 4 && (rec - mgr - 4) % 88 == 0) {
    const uint8_t* serial = base + mgr + 356 + 32 * ((rec - mgr - 4) / 88);
    const uint32_t mine = uint32_t(serial[0]) | (uint32_t(serial[1]) << 8) | (uint32_t(serial[2]) << 16) |
                          (uint32_t(serial[3]) << 24);
    // The panel's nickname from his own figure (the figure's first four bytes, the same order), not the first of
    // its kind on the portal: with player 2 on the same Skylander that was player 2's (CoL #183, 2026-12-07).
    hud.serial = mine;
    if (HeapPointer(saver) && Word(base, saver + 132) == mine) {
      const int32_t gold = StatValue(base, Word(base, saver + 60));
      const int32_t xp = StatValue(base, Word(base, saver + 52));
      if (gold >= 0) hud.gold = gold;
      if (xp >= 0) hud.level = SsaLevel(xp);
    }
  }
  // ultrawide_hook.cpp keeps the game's HUD in the middle 16:9 of a wider window: the panel goes with it.
  // Without ultrawide_fov the whole picture is 16:9 with black bars, so the HUD is in the middle 16:9 too (code review
  // 2026-12-05: the panel sat out in the bar).
  hud.hud_in_middle_16_9 = !REXCVAR_GET(ultrawide_fov) || REXCVAR_GET(ultrawide_hud);
  extra.hud_frames.fetch_add(1, std::memory_order_relaxed);
  hud.ring = ThirdRing(base, third, hud);
  // The ring drawn in the scene lately: as the band, the lib adds the "P3" badge; in the game's own look the texture
  // has its own "P3" and nothing comes from the lib.
  const bool scene_ring = SceneRingLately(slot);
  if (scene_ring && extra.scene_ring_game_look.load(std::memory_order_relaxed)) hud.ring = false;
  hud.ring_badge_only = scene_ring;
  hud.ring_in_middle_16_9 = !REXCVAR_GET(ultrawide_fov);  // the 3D picture itself is 16:9 then
  // 22.: the game's own second HUD shows the extra players' panels (player 3's page 1, player 4's page 2).
  hud.panel = !GameHudForThird();
  last = hud;
  extra.gold.store(hud.gold, std::memory_order_relaxed);
  skylanders::SetExtraPlayerHud(number, hud);
}
// (moved into struct ExtraPlayer above part 4: present, present_since)
// 19. (the leash): the switch margin, player 3's settle time, and each mover's last target by his user index.
constexpr float kLeashSwitch = 1.5f;  // in ground units; the leash itself starts at about 24.7 (kit run ssa_hold3)
constexpr uint32_t kLeashTuning = 0x82C4DAA8;  // sub_826EC840: lis r9,-32059; addi r8,r9,-9560; lfs f0,380(r8)
constexpr auto kThirdSettle = std::chrono::milliseconds(1500);
int g_leash_target[5] = {-1, -1, -1, -1, -1};  // by user 0..4
// (moved into struct ExtraPlayer above part 4: coop_pending, gone_since, again_at, seen, fresh_give_at, fresh_retries, join_idle_since)
// 21. (the hand-over, below): player 3 joins with A on his controller, as player 2 does on the game's screen, and
// leaves with B while no figure of his is on the portal, as player 2 leaves on the game's "place a Skylander" screen
// (Toadbros2000, Core of Light #183). The game reads user 3's controller only while player 3 is in (7.), so his
// presses come from the portal menu's input layer (TakeUserPresses), which sees every controller.
// (moved into struct ExtraPlayer above part 4: joined)
uint32_t g_join_wait_rec = 0;            // the toy record whose figure waits for his A (0: none)
// (moved into struct ExtraPlayer above part 4: join_hint_at, presses)

// An extra player's object: the one his user plays. For player 3 else the list's third object if neither player 1 nor
// 2 plays it (nor player 4's user, while a fourth figure can play: also in the frames after he left, while his deleted
// object is still in the list; code review 2026-12-09).
uint32_t ExtraObject(uint8_t* base, int slot) {
  if (const uint32_t object = PlayerOfUser(base, kExtraUser[slot])) return object;
  if (slot != 0) return 0;
  const uint32_t third = PlayerObject(base, 2);
  if (!third || PlayerOfUser(base, 0) == third || PlayerOfUser(base, 1) == third) return 0;
  if (PlayableExtras() > 1 && PlayerOfUser(base, kExtraUser[1]) == third) return 0;
  return third;
}

// ---- 39. The cannon view: players 3 and 4 can't be hurt ------------------------------------------------------------
// The cannon parts have two seats (lux::SpyroCannonBody makes a dummy for player 1 and one for player 2, sub_82777518
// 827776E0). Players 3 and 4 shoot too by cannon_seats_hook.cpp, but their Skylanders stay where they stood: outside
// the picture, where they lost one Skylander after another (Discord
// auraoflucario991, 2026-12-20). While the game shows the cannon view (kHudPlayersHidden) their health is full at every
// frame's start: the hurt function (sub_828279A0) kills inside the hit, so keeping only what he came with would still
// let a weak one fall. When the view ends he gets back what he came with, so the cannon heals nobody. Players 1 and 2 are
// left alone.
struct CannonView {
  uint32_t object = 0;  // whose health is held; 0: the view is off or he is not in the world
  float came_with = 0.0f;
};
CannonView g_cannon_view[kExtras];

void HoldHealthInCannonView(uint8_t* base, int slot, uint32_t object) {
  CannonView& view = g_cannon_view[slot];
  float now = 0.0f, full = 0.0f;
  // Another object, a load or his leaving: nothing to give back, the held one is gone or new with its own health.
  if (!object || Word(base, kGameState) != 2 || (view.object && view.object != object)) view.object = 0;
  if (!object || Word(base, kGameState) != 2 || !ssarecomp::ReadSkylanderHealth(base, object, now, full)) return;
  if (base[kHudPlayersHidden] == 0) {
    if (view.object) {
      if (now > view.came_with) ssarecomp::WriteSkylanderHealth(base, object, view.came_with);
      REXLOG_INFO("Extra players: the cannon view is over, player {} has {:.0f} health again", kExtraPlayer[slot],
                  std::min(now, view.came_with));
      view.object = 0;
    }
    return;
  }
  if (!view.object) {
    if (now <= 0.0f || now > full) return;  // already falling: his rest takes its way; or not set up yet
    view = {object, now};
    REXLOG_INFO("Extra players: cannon view, player {} came with {:.0f} of {:.0f} health and can't lose it",
                kExtraPlayer[slot], now, full);
  }
  if (now > 0.0f && now < full) ssarecomp::WriteSkylanderHealth(base, object, full);
}

// An extra player's object deleted as the world bounds check deletes an object (sub_82842F08: sub_82856AA8() for the
// object manager, sub_82855DE8(manager, &object + 12)); it leaves the player list as player 2 does when its figure goes.
void DeleteExtra(PPCContext& __restrict ctx, uint8_t* base, int slot) {
  const uint32_t third = ExtraObject(base, slot);
  if (!third) return;
  const uint64_t r1 = ctx.r1.u64;
  ctx.r1.u64 = r1 - 512;
  sub_82856AA8(ctx, base);
  ctx.r4.u64 = third + 12;
  sub_82855DE8(ctx, base);
  ctx.r1.u64 = r1;
}

// ---- 13. Player 3's figure: loaded from and saved to his own toy --------------------------------------------------
// A character's figure data is loaded when it's made (sub_8275B3B0, its save object's load: XP, gold, upgrades and the
// toy's serial at +132) and saved by its timer (sub_8275AC68 from sub_8275D370). Both find the character's player by
// searching the session's player -> pad table (session +40) for the character's control user, two entries wide, and
// take index 0 when it isn't there; then they fetch that player's toy by index (sub_82645800 its serial, sub_826456D8
// its save data, sub_82645620 the write mark, sub_82649D58 the write; all 0..1 only, from the slot at manager +5032 +
// 4 * index). For player 3 (control user 3) that was player 1's toy: player 3 played with player 1's level and gold,
// and his saves stopped at the serial check (found 2026-12-04 with a write watch on a portal slot's state; mapping only
// the save wrote Chop Chop's XP and gold into Eruptor). Here user 3 is player index 2 at every search's "not found"
// (13 in all: 7 in the loading, 5 in the saving, 1 in sub_82766FF8; the list at the hooks below), and the five
// lookups run for index 2 with player 3's given record in slot 0 for the
// call's length (as index 0), so the game's own code does the rest with the right toy.
constexpr uint32_t kThirdUser = 3;  // player 3's control user (PlayerOfUser)

uint32_t ExtraRecord(int slot) {
  for (uint32_t k = 0; k < 4; ++k) {
    if (g_given[k] && g_given_slot[k] == slot) return g_given[k];
  }
  return 0;
}

// Player 3 is searched as index 2, player 4 as index 4 (kLookupIndex): the searches' callers only hand the index to
// the five toy lookups below, which take it back as the extra slot. Not 3 for player 4: sub_827E2768 (the join) hands
// its player index straight to sub_82645800, and 3 is player 3's there; 4 is player 4's own join too. Any index was
// read safe in sub_8275B3B0 and sub_8275AC68 (research/ssa-4p-code-map.md, design notes), and in the other four
// (2026-12-09): sub_8275A8C8, sub_8275D370, sub_8275BEC8 and sub_82766FF8 hand it only to the hooked lookups below
// (82645800, 826456D8, 82649F30) and set the register anew after them. Player 4's control user 2 must not be in the
// session's table the searches walk (session +40, two entries): it held 0 and 1 in every run so far, the game's join
// swaps the pad states' ports instead (30.).
bool ExtraIndex(PPCRegister& r31, bool load, uint32_t site) {
  if (!On() || !AnyExtra()) return false;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (r31.u32 != kExtraUser[slot] || !g_extras[slot].player) continue;
    static std::atomic<bool> told_load[kExtras] = {}, told_save[kExtras] = {};
    if (!(load ? told_load : told_save)[slot].exchange(true)) {
      REXLOG_INFO("Extra players: player {}'s figure {} his own toy", kExtraPlayer[slot],
                  load ? "loaded from" : "saved to");
    }
    r31.u64 = kLookupIndex[slot];
    return true;  // past "mr r31,r25" (index 0)
  }
  static std::atomic<bool> told{false};
  if (!told.exchange(true)) {
    REXLOG_INFO("Extra players: a figure {} found no player for control user {} (at {:08X})", load ? "load" : "save",
                r31.u32, site);
  }
  return false;
}

// Which extra slot a toy lookup's player index asks for (kLookupIndex: 2 player 3, 4 player 4), -1 when none of ours.
int LookupSlot(uint32_t index) {
  if (index < 2 || !On()) return -1;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (kLookupIndex[slot] == index) return g_extras[slot].player ? slot : -1;
  }
  return -1;
}

// A lookup by player index run for kLookupIndex: that extra player's given record in slot 0 (manager +5032) and index
// 0, then slot 0 gets its own record back. All on the game thread (the load, the save and the portal manager's update
// run there).
void WithExtraInSlot0(PPCContext& ctx, uint8_t* base, void (*imp)(PPCContext&, uint8_t*), int extra_slot) {
  const uint32_t rec = ExtraRecord(extra_slot);
  if (!rec) {
    ctx.r3.u64 = 0;  // what the lookups return for an empty slot
    return;
  }
  const uint32_t slot = ctx.r3.u32 + 5032;
  const uint32_t own = Word(base, slot);
  rex::memory::store_and_swap<uint32_t>(base + slot, rec);
  ctx.r4.u64 = 0;
  imp(ctx, base);
  rex::memory::store_and_swap<uint32_t>(base + slot, own);
}
}  // namespace

// The searches' "not found" (index 0): sub_8275B3B0's five, sub_8275AC68's three, then the save object's others and
// sub_82766FF8's below (13.). All searches of this shape that feed a toy lookup, found 2026-12-05 by every
// "cmpwi cr6,rX,2" with one of the five lookups right after it; sub_8225EBA0 / EC90 look for an empty player slot
// instead (another question), sub_827E2768 takes the player's number directly.
bool ExtraPlayersLoadIndex_8275B448(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275B448); }
bool ExtraPlayersLoadIndex_8275B504(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275B504); }
bool ExtraPlayersLoadIndex_8275BC94(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275BC94); }
bool ExtraPlayersLoadIndex_8275BD48(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275BD48); }
bool ExtraPlayersLoadIndex_8275BE1C(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275BE1C); }
bool ExtraPlayersSaveIndex_8275AD00(PPCRegister& r31) { return ExtraIndex(r31, false, 0x8275AD00); }
bool ExtraPlayersSaveIndex_8275ADAC(PPCRegister& r31) { return ExtraIndex(r31, false, 0x8275ADAC); }
bool ExtraPlayersSaveIndex_8275B0EC(PPCRegister& r31) { return ExtraIndex(r31, false, 0x8275B0EC); }
// The save object's other searches: its load step (sub_8275A8C8: until it finishes, +204 stays 0 and the save timer
// never runs), the save timer itself (sub_8275D370) and sub_8275BEC8.
// 8275A960 also keeps the extra player's save object (r29, the load step's this) for his panel's gold and level.
bool ExtraPlayersLoadIndex_8275A960(PPCRegister& r31, PPCRegister& r29) {
  if (!ExtraIndex(r31, true, 0x8275A960)) return false;
  const int slot = LookupSlot(r31.u32);  // ExtraIndex set his kLookupIndex
  if (slot >= 0) g_extras[slot].saver.store(r29.u32, std::memory_order_relaxed);
  return true;
}
bool ExtraPlayersLoadIndex_8275AA0C(PPCRegister& r31) { return ExtraIndex(r31, true, 0x8275AA0C); }
bool ExtraPlayersSaveIndex_8275D65C(PPCRegister& r30) { return ExtraIndex(r30, false, 0x8275D65C); }
bool ExtraPlayersSaveIndex_8275BF48(PPCRegister& r29) { return ExtraIndex(r29, false, 0x8275BF48); }
// 82767090 "li r31,0": sub_82766FF8's search (then the toy's serial record, bytes 20-27, into the character's stats;
// found by the code review 2026-12-05).
bool ExtraPlayersLoadIndex_82767090(PPCRegister& r31) { return ExtraIndex(r31, true, 0x82767090); }

// The five toy lookups by player index (13.): index 2 with player 3's toy.
extern "C" void __imp__sub_82645800(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82645800) {
  if (const int slot = LookupSlot(ctx.r4.u32); slot >= 0) {
    WithExtraInSlot0(ctx, base, __imp__sub_82645800, slot);
  } else {
    __imp__sub_82645800(ctx, base);
  }
}
extern "C" void __imp__sub_826456D8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_826456D8) {
  if (const int slot = LookupSlot(ctx.r4.u32); slot >= 0) {
    WithExtraInSlot0(ctx, base, __imp__sub_826456D8, slot);
  } else {
    __imp__sub_826456D8(ctx, base);
  }
}
extern "C" void __imp__sub_82645620(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82645620) {
  if (const int slot = LookupSlot(ctx.r4.u32); slot >= 0) {
    WithExtraInSlot0(ctx, base, __imp__sub_82645620, slot);
  } else {
    __imp__sub_82645620(ctx, base);
  }
}
extern "C" void __imp__sub_82649F30(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82649F30) {
  if (const int slot = LookupSlot(ctx.r4.u32); slot >= 0) {
    WithExtraInSlot0(ctx, base, __imp__sub_82649F30, slot);
  } else {
    __imp__sub_82649F30(ctx, base);
  }
}
extern "C" void __imp__sub_82649D58(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82649D58) {
  if (const int slot = LookupSlot(ctx.r4.u32); slot >= 0) {
    WithExtraInSlot0(ctx, base, __imp__sub_82649D58, slot);
  } else {
    __imp__sub_82649D58(ctx, base);
  }
}

// ---- 14. Player 3's line on the ground ------------------------------------------------------------------------------
// The game draws a line on the ground between the two players every frame (the owner: "the lines beneath the player
// when they go too far apart"): sub_827EEA08, from the player manager's frame (sub_827F3060), takes players 0 and 1
// by sub_82821220(out, index) (the player whose index is that, see UserIndex) and draws a band of the asset
// PlayerDistanceLine.PlayerLinkLine (0x82BB49EC) between them (sub_82903290, the vertices written into its buffers).
// Player 3 had none (2026-12-04). While he is in the world it runs a second time, with index 0 read as player 3's
// index and 1 as the nearer player's: a remap in sub_82821220 that is only on during that call (the first call and
// every other caller see the indices unchanged). Found 2026-12-05: the asset ID is read only there; the
// PlayerLink_%d_Instance instances of sub_827F15F8 can't be had for a third player (the line manager's template table
// holds one entry per player, used up by the game's own spawn).
namespace {
// The remap of sub_82821220 below (14. and 15.): thread-local, so another thread's calls stay unchanged.
thread_local bool g_line_remap = false;
thread_local uint32_t g_line_index[2] = {0, 1};

// The index sub_82821220(out, index) finds a player by: sub_828210D8 walks the player list and compares it with each
// object's control component (object +396) vtable[13], the user at +0x1C (player 1: 0, player 2: 1, player 3: 3), not
// the list position (a remap to list position 2 found nobody: kit 2026-12-05, Flynn's trigger never saw player 3). -1
// without one.
int UserIndex(uint8_t* base, uint32_t object) {
  const uint32_t control = HeapPointer(object) ? Word(base, object + 396) : 0;
  return HeapPointer(control) ? int(Word(base, control + 0x1C)) : -1;
}

// Two players' distance on the ground, squared: the line function measures +52/+56 of their transforms (+60 is up).
float GroundDistanceSq(uint8_t* base, uint32_t a, uint32_t b) {
  const uint32_t ta = Word(base, a + 12), tb = Word(base, b + 12);
  if (!HeapPointer(ta) || !HeapPointer(tb)) return 3.4e38f;
  const float dx = WordFloat(base, ta + 52) - WordFloat(base, tb + 52);
  const float dy = WordFloat(base, ta + 56) - WordFloat(base, tb + 56);
  return dx * dx + dy * dy;
}

// The remap for the length of one guest call, put back as it was afterwards (also when the call is left early).
struct RemapScope {
  bool was;
  uint32_t was0, was1;
  RemapScope(uint32_t index0, uint32_t index1) : was(g_line_remap), was0(g_line_index[0]), was1(g_line_index[1]) {
    g_line_index[0] = index0;
    g_line_index[1] = index1;
    g_line_remap = true;
  }
  ~RemapScope() {
    g_line_remap = was;
    g_line_index[0] = was0;
    g_line_index[1] = was1;
  }
  RemapScope(const RemapScope&) = delete;
  RemapScope& operator=(const RemapScope&) = delete;
};

// The loops 'for i < 2' over the game's player indices that run on for the extra players (16., 17.): the smallest index
// at or past `from` of an extra player in the world, -1 when none. Their index is their object's control user
// (UserIndex: player 3's 3, player 4's 2).
int NextExtraIndex(uint8_t* base, uint32_t from, bool skip_resting) {
  int best = -1;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].player || (skip_resting && g_extras[slot].resting)) continue;
    const uint32_t object = ExtraObject(base, slot);
    const int index = object ? UserIndex(base, object) : -1;
    if (index >= 2 && uint32_t(index) >= from && (best < 0 || index < best)) best = index;
  }
  return best;
}

// 14.: the fade the line function's passes handed on so far (the largest), and whether an extra player's pass runs now.
float g_first_fade = 0.0f;
thread_local bool g_line_second = false;
}  // namespace

extern "C" void __imp__sub_82821220(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82821220) {
  if (g_line_remap && ctx.r4.u32 < 2) ctx.r4.u64 = g_line_index[ctx.r4.u32];
  // Player 4's pad word (4, 3b.) as an index: the join state machine looks the joining player up by it right after
  // the spawn request; his object answers with his control user 2. The game's own lookups ask for 0..3 only.
  if (ctx.r4.u32 == kExtraPlayer[1] && On() && PlayableExtras() > 1) ctx.r4.u64 = kExtraUser[1];
  __imp__sub_82821220(ctx, base);
}

// ---- 15. Player 3 uses the game's button triggers -------------------------------------------------------------------
// lux::ActionButtonTrigger (vtable 820AE734: the cannon at level 1's gate, levers, ...) is a small state machine in
// sub_8278AFD0(this, dt) (state +192, the next one +196). Its four loops 'for i < 2' take the player list's first two
// entries by sub_82821220: state 2 waits for the nearest within +116 (-1: none needed), states 3 and 5 for the nearest
// within +112 (triggers for everyone, +128 set: the farthest) and then show the prompt (state 4), state 4 for one of
// them within +112 who presses the action button (sub_8281F378(player): player +396 -> his pad; mask 0x82C4DB80, Y),
// state 6 fires. Player 3 (list position 2) was in none of them (#183). While he is in the world the logic runs with
// player 3 in place of the farther of players 1 and 2 when he is nearer than that one (for everyone's triggers in
// states 3 and 5: in place of the nearer when he is farther), by the remap above, on only during the call. Kit
// 2026-12-05: with player 1 by Flynn the hub's talk trigger (452DF150, +116 -1) went 3 -> 4, his Y 4 -> 6 (the talk).
// With players 3 and 4 the same rule picks two of all players there (2026-12-09, four-player work): the nearest two,
// the farthest two for everyone's triggers, for the press two in range with one who presses first; with player 3
// alone that is the choice above.
// The trigger's position as the game reads it, sub_8214D680(out, this) (its node +12 / +20 -> the world matrix's
// translation), on a scratch frame; ctx is restored after it.
extern "C" void __imp__sub_8278AFD0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_8214D680(PPCContext& __restrict ctx, uint8_t* base);  // a node's world position(out, object)
REX_HOOK_RAW(sub_8278AFD0) {
  const uint32_t self = ctx.r3.u32;
  // One call runs one state: a pending change (+196) is made first (sub_8278ACE8 at the logic's start), then the
  // switch runs that state and at most queues the next one in +196.
  struct Candidate {
    uint32_t object;
    int index;   // the game's index (0, 1) or the extra player's user index
    int slot;    // -1 for players 1 and 2, else the extra slot
    float d2 = 0.0f;
    bool in_range = false, presses = false;
  };
  Candidate cand[2 + kExtras];
  int count = 0, extras = 0;
  uint32_t state = 0;
  if (On() && AnyExtra()) {
    const uint32_t pending = Word(base, self + 196);
    state = pending ? pending : Word(base, self + 192);
  }
  if (state >= 2 && state <= 5 && HeapPointer(Word(base, self + 12))) {
    for (int s = 0; s < kExtras; ++s) {
      if (!g_extras[s].player) continue;
      const uint32_t object = ExtraObject(base, s);
      const int index = object ? UserIndex(base, object) : -1;
      if (index < 2 || !HeapPointer(Word(base, object + 12))) continue;  // not there, or the game sees him itself
      cand[2 + extras++] = Candidate{object, index, s};
    }
  }
  if (extras == 0) {  // no extra player, or a state without the loops
    __imp__sub_8278AFD0(ctx, base);
    return;
  }
  // The game's indices 0 and 1 first (its loop skips an index that finds nobody), then the extra players.
  for (int i = 0; i < 2; ++i) {
    if (const uint32_t object = PlayerOfUser(base, uint32_t(i))) cand[count++] = Candidate{object, i, -1};
  }
  for (int k = 0; k < extras; ++k) cand[count++] = cand[2 + k];
  // The two the game's loops look at: with two players there, both; else the two its state asks for: the nearest two
  // (states 2, 3, 5: the nearest within range counts), for triggers for everyone (+128) in states 3 and 5 the two
  // farthest (the farther must be in range: so all must come), and for the press (state 4) two in range, one who
  // presses Y this frame first (his pad's pressed buttons at +148 of 0x82BC8DE8 + 252 * pad, the mask at 0x82C4DB80; no
  // input while his +424 has 0x80, as in sub_8281F378), so players 1 and 2 keep theirs otherwise. Ties keep the game's.
  int pick[2] = {0, 1};
  if (count > 2) {
    float at[3];
    {
      const PPCContext saved = ctx;
      const uint32_t out = ctx.r1.u32 - 256;
      ctx.r1.u64 = ctx.r1.u64 - 512;
      ctx.r4.u64 = self;
      ctx.r3.u64 = out;
      sub_8214D680(ctx, base);
      for (int k = 0; k < 3; ++k) at[k] = WordFloat(base, out + 4 * k);
      ctx = saved;
      ctx.fpscr.restoreGuestBits(saved.fpscr.csr);  // the FP mode on the host too, not only its cached copy
    }
    const float radius = WordFloat(base, self + 112), r2 = radius * radius;
    for (int k = 0; k < count; ++k) {
      Candidate& c = cand[k];
      const uint32_t t = Word(base, c.object + 12);
      if (HeapPointer(t)) {
        const float dx = WordFloat(base, t + 52) - at[0], dy = WordFloat(base, t + 56) - at[1],
                    dz = WordFloat(base, t + 60) - at[2];
        c.d2 = dx * dx + dy * dy + dz * dz;
      } else {
        c.d2 = 3.4e38f;
      }
      c.in_range = c.d2 <= r2;
      if (c.slot >= 0 && state == 4) {
        const uint32_t pad = 0x82BC8DE8u + 252u * ExtraPadIndex(c.slot, c.index);
        c.presses = (Word(base, c.object + 424) & 0x80) == 0 && (Word(base, pad + 148) & Word(base, 0x82C4DB80)) != 0;
      }
    }
    const bool farthest = base[self + 128] != 0 && (state == 3 || state == 5);
    // Better first; candidates keep their order on a tie (the game's two before the extra players).
    auto better = [&](const Candidate& a, const Candidate& b) {
      if (state == 4) {
        const bool pa = a.in_range && a.presses, pb = b.in_range && b.presses;
        if (pa != pb) return pa;
        if (a.in_range != b.in_range) return a.in_range;
        const bool ga = a.slot < 0, gb = b.slot < 0;  // the game's own players keep their places, the nearer first
        if (ga != gb) return ga;
        return a.d2 < b.d2;
      }
      return farthest ? a.d2 > b.d2 : a.d2 < b.d2;
    };
    int order[2 + kExtras];
    for (int k = 0; k < count; ++k) order[k] = k;
    std::stable_sort(order, order + count, [&](int a, int b) { return better(cand[a], cand[b]); });
    pick[0] = order[0];
    pick[1] = order[1];
  }
  // Each picked player at the game's index he would have: players 1 and 2 at their own, an extra player at a free one
  // (with nobody else there, one extra player takes index 0 and 1 finds nobody, as the game's loop skips it).
  const int picks = count < 2 ? count : 2;
  uint32_t mapped[2] = {0, 1};
  bool used[2] = {false, false};
  for (int p = 0; p < picks; ++p) {
    if (cand[pick[p]].slot < 0) used[cand[pick[p]].index] = true;
  }
  bool any_extra = false;
  for (int p = 0; p < picks; ++p) {
    const int k = pick[p];
    if (cand[k].slot < 0) continue;
    const int free_index = !used[0] ? 0 : 1;
    used[free_index] = true;
    mapped[free_index] = uint32_t(cand[k].index);
    any_extra = true;
  }
  if (!any_extra) {  // the game's two are the right ones
    __imp__sub_8278AFD0(ctx, base);
    return;
  }
  static std::atomic<bool> told{false};
  if (!told.exchange(true)) {
    REXLOG_INFO("Extra players: an extra player counted at a button trigger (indices {} and {})", mapped[0], mapped[1]);
  }
  RemapScope remap(mapped[0], mapped[1]);
  __imp__sub_8278AFD0(ctx, base);
}

// Player 3's ring in the scene (Core of Light #183: the lib's overlay ring drew over rocks and feet), with the
// dynamic mesh the line function draws its band with (research notes, "PLAYER 3'S RING IN THE
// SCENE"): sub_82903290(mesh, material [0x82BB49EC], 19 = the line's vertex format, vertices, indices, 0) begins it;
// per vertex the colour (4 floats) and uv (2 floats) go to [[mesh + 112] + 132] and [[mesh + 112] + 120] plus the
// slot at mesh + 124, then sub_82147EB0(mesh, &xyz) takes the position and moves on; the u16 indices go to
// [mesh + 128], 2 * [mesh + 160] bytes apart, and [mesh + 128] past them; sub_82903910(mesh) hands it on. The game's
// line writes white (1,1,1,fade) and leaves the colour to its green texture; so does the ring (kit run ssa_ring_white:
// player 3's own green only darkened it). Called from
// the line function's hook once its own pass is drawn; nothing is drawn in cutscenes or while the game hides the
// players' panels. Kit runs ssa_ring_* (2026-12-06): at 0.05 above the origin the ring sank into the ground (only a
// short arc showed), at kRingLift it lies on it, hidden by rocks and feet in front of it.
extern "C" void sub_82903290(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82147EB0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82903910(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_8262C720(PPCContext& __restrict ctx, uint8_t* base);  // a material by its name hash
namespace {
constexpr uint32_t kLineMaterial = 0x82BB49EC;
constexpr int kRingSegments = 24;
constexpr float kRingBand = 0.24f;  // the band's width in world units, inward from kRingRadius

void PutWord(uint8_t* base, uint32_t address, uint32_t value) { rex::memory::store_and_swap<uint32_t>(base + address, value); }
void PutFloat(uint8_t* base, uint32_t address, float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  PutWord(base, address, bits);
}

// A loaded material by its name hash: sub_8262C720(name object) searches the package tables' skip lists, sorted by the
// material's +4 = its name hash and compared by that hash only (research p3-hud-from-game.md, "materials by name"), so
// {an empty text, hash} finds it. Found once per level run (g_level_runs: the level's materials are new each time it
// loads); a miss is asked again at the next try.
uint32_t g_ringmat_block = 0, g_ringmat_run = 0, g_ringmat = 0;
uint32_t RingMaterialByHash(PPCContext& __restrict ctx, uint8_t* base, uint32_t hash, uint32_t run) {
  if (run == g_ringmat_run && g_ringmat) return g_ringmat;
  const uint32_t block = LazyBlock(g_ringmat_block, 16);
  if (!block) return 0;
  rex::memory::store_and_swap<uint32_t>(base + block + 0, block + 8);  // the name's text: empty (block + 8 is zero)
  rex::memory::store_and_swap<uint32_t>(base + block + 4, hash);
  const uint64_t r3 = ctx.r3.u64;
  ctx.r3.u64 = block;
  sub_8262C720(ctx, base);
  g_ringmat = HeapPointer(ctx.r3.u32) ? ctx.r3.u32 : 0;
  ctx.r3.u64 = r3;
  g_ringmat_run = run;
  return g_ringmat;
}

// Player 3's ring the way the game draws players 1 and 2's (Core of Light #183, owner 2026-12-08: the ring under player
// 3 should look like theirs). Player 1's ring is the level instance PlayerIdentifier_0_Instance of the model
// player01_icon with the material playeridentifiermtl_0 (name hash F701AF30) and the texture icon_p1_01 (128 x 128
// DXT5, tiled, one level). Kit runs 2026-12-09: drawn on one square with uv 0..1 that material shows player 1's ring in
// the game's look and size (ssa_ring_hash_quad); its layout (ring_mat_dump.py, ring_tex_find2.py): +0x20 the count of
// its 16-byte parameter records, +0x24 a pointer to them (+0x40 of the material itself), +0x34 a list {count 1,
// records} of 24-byte sampler records {name hash C5D22A50, 0, 0, texture object, 0, 1}. The texture object has the D3D
// header at +0x14 (sub_8213A428 hands texture + 20 to the sampler setter) and so its fetch constant at +0x30; the
// objects stand 0x120 apart. Its base address is in the 0xA0000000 view of physical memory (0xB7FF8000 there).
// Player 3's copy: the material with +0x24 at the copy's own records and +0x34 at a list and record of our own that
// name a copy of the texture object, whose fetch constant points at player 3's pixels. Those are player 1's, read from
// guest memory at run time, made player 3's by the lib (MakePlayerRing: blue, "P3" in round strokes, the glow rebuilt)
// and written back as tiled DXT5 into a block of physical memory (the GPU reads textures there; the fetch constant
// takes the block's physical address). No picture of the game is in the code. 0 when
// anything doesn't look as expected; the line material's band stands in then.
constexpr uint32_t kRingMaterialP1 = 0xF701AF30;
constexpr uint32_t kTexFetch = 0x30;   // the D3D header at +0x14, its fetch constant at +0x1C
constexpr uint32_t kTexObject = 0x120; // the texture objects' size (41CBD9B0, the next at 41CBDAD0)
constexpr uint32_t kRingSize = 128;
constexpr uint32_t kRingBytes = kRingSize / 4 * kRingSize / 4 * 16;  // DXT5, 32 x 32 blocks
constexpr uint32_t kMaxRecords = 64;
// (moved into struct ExtraPlayer above part 4: ring_pixels, ring_objects, ring_run, ring_material)

uint32_t ExtraRingMaterial(PPCContext& __restrict ctx, uint8_t* base, int slot) {
  ExtraPlayer& extra = g_extras[slot];
  // Only while a level runs: during a load the old level's objects go away, and the copy points at some of them.
  if (Word(base, kGameState) != 2) return 0;
  // Made once per level run; before the first one is counted (run 0, extra.ring_run's start) the band stands in.
  const uint32_t run = g_level_runs.load(std::memory_order_relaxed);
  if (run == extra.ring_run) return extra.ring_material;
  // Only a made material ends the tries of a level run; a failed one is tried again a second later (code review
  // 2026-12-09: one miss right after a load kept the band for the whole level). Until then the band stands in.
  const HandClock::time_point now = HandClock::now();
  if (now < extra.ring_next_try) return 0;
  extra.ring_next_try = now + std::chrono::seconds(1);
  const uint32_t p1 = RingMaterialByHash(ctx, base, kRingMaterialP1, run);
  if (!HeapPointer(p1)) return 0;
  const uint32_t count = Word(base, p1 + 0x20);
  const uint32_t list = Word(base, p1 + 0x34);
  if (count == 0 || count > kMaxRecords || Word(base, p1 + 0x24) != p1 + 0x40 || !HeapPointer(list) ||
      Word(base, list) != 1) {
    return 0;
  }
  const uint32_t records = Word(base, list + 4);
  if (!HeapPointer(records)) return 0;
  const uint32_t tex = Word(base, records + 12);
  if (!HeapPointer(tex)) return 0;
  // The fetch constant: a texture (type 2), DXT4_5 (0x14), endian 1 (8in16, what DecodeXenosDxt / EncodeXenosDxt5
  // read and write), 128 x 128.
  const uint32_t fc = tex + kTexFetch;
  const uint32_t w0 = Word(base, fc), w1 = Word(base, fc + 4), w2 = Word(base, fc + 8);
  if ((w0 & 3) != 2 || (w1 & 0x3F) != 0x14 || ((w1 >> 6) & 3) != 1 ||
      w2 != ((kRingSize - 1) | ((kRingSize - 1) << 13))) {
    return 0;
  }
  const bool tiled = (w0 >> 31) != 0;
  auto* memory = rex::system::kernel_state()->memory();
  if (!extra.ring_pixels) {
    const uint8_t* src = memory->TranslatePhysical(w1 & 0xFFFFF000u);
    const auto p1_image = skylanders::alchemy::DecodeXenosDxt(src, kRingBytes, kRingSize, kRingSize,
                                                              skylanders::alchemy::Dxt::kDxt5, tiled);
    if (!p1_image) return 0;
    const auto p3 = skylanders::portal::MakePlayerRing(
        skylanders::portal::RingImage{int(kRingSize), int(kRingSize), p1_image->pixels}, int(kExtraPlayer[slot]));
    if (!p3) {
      static bool told = false;  // tried again every second: said once
      if (!told) REXLOG_WARN("Extra players: player 1's ring texture doesn't look like a ring; player {} keeps the band",
                             kExtraPlayer[slot]);
      told = true;
      return 0;
    }
    const std::vector<uint8_t> bytes = skylanders::alchemy::EncodeXenosDxt5(
        skylanders::alchemy::RgbaImage{p3->width, p3->height, p3->rgba}, tiled);
    if (bytes.size() < kRingBytes) return 0;
    const uint32_t block = memory->SystemHeapAlloc(uint32_t(bytes.size()), 4096, rex::memory::kSystemHeapPhysical);
    if (!block) return 0;
    // The fetch constant's base is a physical address. The block comes from the 0xE0000000 view, which stands 0x1000
    // off its physical pages (PhysicalHeap::GetPhysicalAddress; masking alone pointed one page low, into another
    // block: kit 2026-12-09, the ring drawn in pieces): the heap is asked.
    const uint32_t physical = memory->GetPhysicalAddress(block);
    if (physical == UINT32_MAX) {
      memory->SystemHeapFree(block);
      return 0;
    }
    std::memcpy(memory->TranslatePhysical(physical), bytes.data(), bytes.size());
    extra.ring_pixels = physical;
    REXLOG_INFO("Extra players: player {}'s ring made from player 1's (texture {:08X}, physical {:08X})",
                kExtraPlayer[slot], block, physical);
  }
  // The material copy, then the list {1, record}, the record, the texture object copy (16-aligned each).
  const uint32_t list_at = 0x40 + 16 * kMaxRecords, record_at = list_at + 16, tex_at = record_at + 32;
  if (!LazyBlock(extra.ring_objects, tex_at + kTexObject)) return 0;
  const uint32_t mat = extra.ring_objects, mylist = mat + list_at, myrecord = mat + record_at, mytex = mat + tex_at;
  std::memcpy(base + mat, base + p1, 0x40 + 16 * count);
  std::memcpy(base + myrecord, base + records, 24);
  std::memcpy(base + mytex, base + tex, kTexObject);
  // A content hash of its own. The draw item (sub_8285C540) takes the material as set up already when the item drawn
  // before it has the same shader hash (+0x14) and content hash (+0x1C), and sub_828519B0 keys its recorded draws with
  // the content hash: with player 1's hash, two of the rings 1, 3 and 4 drawn one after the other both showed the
  // first one's texture, changing with who stands behind whom (Core of Light #183). Nothing else reads the word but
  // the sort key of opaque draws, and the rings aren't opaque.
  PutWord(base, mat + 0x1C, Word(base, p1 + 0x1C) ^ (0x52494E00u + uint32_t(kExtraPlayer[slot])));
  PutWord(base, mat + 0x24, mat + 0x40);
  PutWord(base, mat + 0x34, mylist);
  PutWord(base, mylist, 1);
  PutWord(base, mylist + 4, myrecord);
  PutWord(base, myrecord + 12, mytex);
  // Base address -> our pixels; one level (mip_max_level 0, no mip address), as player 1's has.
  PutWord(base, mytex + kTexFetch + 4, (w1 & 0xFFFu) | (extra.ring_pixels & 0xFFFFF000u));
  PutWord(base, mytex + kTexFetch + 16, Word(base, fc + 16) & ~(0xFu << 6));
  PutWord(base, mytex + kTexFetch + 20, Word(base, fc + 20) & 0xFFFu);
  extra.ring_material = mat;
  extra.ring_run = run;
  REXLOG_INFO("Extra players: player {}'s ring material {:08X} (from {:08X}, texture object {:08X})", kExtraPlayer[slot],
              mat, p1, tex);
  return mat;
}

void DrawExtraRingInScene(PPCContext& __restrict ctx, uint8_t* base, int slot, uint32_t third) {
  ExtraPlayer& extra = g_extras[slot];
  // Hidden whenever player 3's panel is (UpdateExtraHud): the HUD off, a cutscene, the players' panels hidden, the
  // portal prompt (code review 2026-12-06). Not in a level change's fade (33.): this ring is part of the scene, so the
  // game's fade darkens it as it does players 1 and 2's rings (kit fade5/fade6 2026-12-11: no sample at 120 or more in
  // the dark frames with it drawn); hiding it would take only player 3's ring away there.
  // And not around one who sits hidden in the cannon or on a ride (extra_seats.cpp).
  if (base[kHudShown] == 0 || base[kInCinematic] != 0 || base[kHudPlayersHidden] != 0 ||
      ssarecomp::HasSeat(third) || ssarecomp::PortalPromptActive()) {
    return;
  }
  const uint32_t entity = Word(base, third + 12);
  // The game's own look first (player 1's ring material with player 3's texture, ExtraRingMaterial), one square with
  // the texture's whole 0..1 as the game's ring model has; the line material's band when that isn't possible.
  const uint32_t game_look = ExtraRingMaterial(ctx, base, slot);
  const bool quad = game_look != 0;
  const uint32_t material = quad ? game_look : Word(base, kLineMaterial);
  if (!HeapPointer(entity) || material == 0) return;
  const float cx = WordFloat(base, entity + 52), cy = WordFloat(base, entity + 56), cz = WordFloat(base, entity + 60);
  // The square's two axes, as the game builds its own "P1"/"P2" ring (PlayerIdentifier_%d_Instance, table 0x82C4D8C4;
  // sub_827F0540 at 0x827F0D74..0x827F0EC8): the first is the camera's first row reversed, crossed with the player's
  // up; the second is the up crossed with the first. So the ring stays square to the camera whichever way its
  // Skylander faces. Kit run arrival2 (2026-12-10, a TEMP DIAG): player 2's own rows turned with him while his ring
  // didn't; the earlier code here took the Skylander's rows and turned player 3's label with him.
  // The game takes the camera's second row instead when the first is within about 18 degrees of the up
  // (|dot| > 0.95, 0x827F0DC8), and the camera from sub_82856AA8()'s 0x82C7CD20 + 1108: the object at +0 when +20 > 0
  // and +16 bit 0 (0x827F0A94..). Our square lies flat, so the up is world z and the first axis is (-c.y, c.x) of the
  // camera row c, made one long. The second is it turned a quarter to the left, as there (up x first).
  // The row is measured against its own length (the game's rows are unit rows, so its 0.95 means the same). The
  // camera object is a heap object (the game checks only non-zero; every kit run's logged axes followed the camera,
  // so the heap range test passed there) and it is read only through that test. Without a usable camera each player
  // keeps his last axes, world x and y before the first (code review 2026-12-10).
  // This function runs from one hook in the game's scene draw (one thread), so its statics need no lock.
  static float kept[kExtras][2] = {{1.0f, 0.0f}, {1.0f, 0.0f}};
  float* const ax = kept[slot];
  {
    constexpr uint32_t kCameraSlot = 0x82C7CD20u + 1108u;
    const uint32_t camera = Word(base, kCameraSlot);
    if (int32_t(Word(base, kCameraSlot + 20)) > 0 && (Word(base, kCameraSlot + 16) & 1u) != 0 &&
        HeapPointer(camera)) {
      float c[2][3];
      for (int r = 0; r < 2; ++r)
        for (int i = 0; i < 3; ++i) c[r][i] = WordFloat(base, camera + 16 + 12 * r + 4 * i);
      const float len0 = std::sqrt(c[0][0] * c[0][0] + c[0][1] * c[0][1] + c[0][2] * c[0][2]);
      const float* row = std::fabs(c[0][2]) > 0.95f * len0 ? c[1] : c[0];
      const float x = -row[1], y = row[0];
      const float len = std::sqrt(x * x + y * y);
      if (len > 1e-3f && len < 2.0f) ax[0] = x / len, ax[1] = y / len;  // a NaN fails here too
    }
  }
  const float ay[2] = {-ax[1], ax[0]};
  // Logged when the axes turn by more than about 6 degrees, at most 12 times per player: a run's log shows that they
  // follow the camera only, not the Skylander's facing (code review 2026-12-10).
  static float told_x[kExtras] = {}, told_y[kExtras] = {};
  static int told[kExtras] = {};
  if (told[slot] < 12 && (told[slot] == 0 || ax[0] * told_x[slot] + ax[1] * told_y[slot] < 0.995f)) {
    ++told[slot];
    told_x[slot] = ax[0], told_y[slot] = ax[1];
    REXLOG_INFO("Extra players: player {}'s ring in the scene ({}, material {:08X}, at {:.1f} {:.1f} {:.1f}, first "
                "axis {:.2f} {:.2f})",
                kExtraPlayer[slot], quad ? "the game's look" : "band", material, cx, cy, cz, ax[0], ax[1]);
  }
  const uint64_t r1 = ctx.r1.u64;
  const uint32_t frame = uint32_t((r1 - 1024) & ~uint64_t(15));
  const uint32_t mesh = frame + 512, pos = frame + 896;  // above the calls' own frames, below the caller's
  ctx.r1.u64 = frame;
  ctx.r3.u64 = mesh;
  ctx.r4.u64 = material;
  ctx.r5.u64 = 19;
  ctx.r6.u64 = quad ? 4 : 2 * (kRingSegments + 1);
  ctx.r7.u64 = quad ? 6 : 6 * kRingSegments;
  ctx.r8.u64 = 0;
  sub_82903290(ctx, base);
  // No room (the begin's failure path: flag +156 and vertex buffer +116 zeroed, a fallback descriptor at +112): no
  // vertices, the end skips such a mesh itself, and no timestamp, so the lib's own ring stands in.
  if (base[mesh + 156] == 0 || Word(base, mesh + 116) == 0) {
    ctx.r3.u64 = mesh;
    sub_82903910(ctx, base);
    ctx.r1.u64 = r1;
    return;
  }
  const uint32_t desc = Word(base, mesh + 112);
  // White, as the game's line and rings write it: the texture brings the colour (kit run ssa_ring_white).
  const auto vertex = [&](float x, float y, float u, float v) {
    const uint32_t slot = Word(base, mesh + 124);
    const uint32_t colour = Word(base, desc + 132) + slot, uv = Word(base, desc + 120) + slot;
    PutFloat(base, colour + 0, 1.0f);
    PutFloat(base, colour + 4, 1.0f);
    PutFloat(base, colour + 8, 1.0f);
    PutFloat(base, colour + 12, 1.0f);
    PutFloat(base, uv + 0, u);
    PutFloat(base, uv + 4, v);
    PutFloat(base, pos + 0, x);
    PutFloat(base, pos + 4, y);
    PutFloat(base, pos + 8, cz + kRingLift);
    ctx.r3.u64 = mesh;
    ctx.r4.u64 = pos;
    sub_82147EB0(ctx, base);
  };
  const uint32_t stride = 2 * Word(base, mesh + 160);
  uint32_t at = 0;
  const auto index = [&](uint16_t i) {
    rex::memory::store_and_swap<uint16_t>(base + at, i);
    at += stride;
  };
  if (quad) {
    // One square under the player, the texture's whole 0..1 (kit run ssa_ring_hash_quad: player 1's material drawn so
    // matched his own ring's look and size at kRingRadius). With the game's axes (above) the first points to the
    // screen's left and the second toward the camera (the camera's first row points into the screen: kit run
    // arrival2, the turn steps' moves against it), and the game's "P1"/"P2" lies on the camera's side, reading left to
    // right. So u runs against the first axis and v along the second: the label (the texture's bottom) lies toward
    // the camera. The other way round it lay behind the Skylander, upside down (kit run ringcam 2026-12-10); with v
    // along +y of the Skylander's rows it was a mirror image (CoL #183 picture, 2026-12-10).
    const auto corner = [&](float a, float b, float u, float v) {
      vertex(cx + a * ax[0] + b * ay[0], cy + a * ax[1] + b * ay[1], u, v);
    };
    corner(-kRingRadius, -kRingRadius, 1.0f, 0.0f);
    corner(kRingRadius, -kRingRadius, 0.0f, 0.0f);
    corner(-kRingRadius, kRingRadius, 1.0f, 1.0f);
    corner(kRingRadius, kRingRadius, 0.0f, 1.0f);
    at = Word(base, mesh + 128);
    for (const uint16_t i : {0, 1, 2, 2, 1, 3}) index(i);
  } else {
    // kRingSegments + 1 columns: the last is the first again with u = 1, so the closing segment isn't the whole
    // texture backwards (code review 2026-12-06). Around the same axes as the square, so both looks turn alike (code
    // review 2026-12-10).
    for (int k = 0; k <= kRingSegments; ++k) {
      const float t = 6.2831853f * float(k) / float(kRingSegments);
      const float c = std::cos(t), s = std::sin(t);
      for (int edge = 0; edge < 2; ++edge) {
        const float r = edge ? kRingRadius : kRingRadius - kRingBand;
        vertex(cx + r * (c * ax[0] + s * ay[0]), cy + r * (c * ax[1] + s * ay[1]), float(k) / float(kRingSegments),
               float(edge));
      }
    }
    at = Word(base, mesh + 128);
    for (int k = 0; k < kRingSegments; ++k) {
      const uint16_t i0 = uint16_t(2 * k), o0 = uint16_t(2 * k + 1);
      const uint16_t i1 = uint16_t(2 * (k + 1)), o1 = uint16_t(i1 + 1);
      for (const uint16_t i : {i0, i1, o0, o0, i1, o1}) index(i);
    }
  }
  PutWord(base, mesh + 128, at);
  ctx.r3.u64 = mesh;
  sub_82903910(ctx, base);
  ctx.r1.u64 = r1;
  extra.scene_ring_game_look.store(quad, std::memory_order_relaxed);
  extra.scene_ring_frame.store(extra.hud_frames.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}
}  // namespace

extern "C" void __imp__sub_827EEA08(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827EEA08) {
  const uint64_t self = ctx.r3.u64;
  __imp__sub_827EEA08(ctx, base);
  if (!On() || !AnyExtra()) return;
  const uint64_t saved_r3 = ctx.r3.u64;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].player) continue;
    const uint32_t third = ExtraObject(base, slot);
    const uint32_t one = PlayerOfUser(base, 0), two = PlayerOfUser(base, 1);
    if (!third || (!one && !two)) continue;
    // In a scene the game draws no line: sub_827F0540 calls sub_827EBA50(hide) at 0x827F15E0 with the cutscene byte
    // (kInCinematic) or a held player, that stores hide at 0x82BB49E8, and the line function leaves at once while it is
    // set (0x827EEA84), here too. But the byte goes back when the scene is over, and an extra player whom the scene left
    // behind is only brought over half a second later (29c.): for that time his line ran right across the picture to
    // where he still stood (kit run ssa_p4_openings_d, 2026-12-24). So no line for him until that is settled
    // (cut_followed, cleared in AfterScene) and the move has come (no_line_until: it is made in the next frame); one
    // pass less, nothing else changes.
    if (g_extras[slot].cut_followed || std::chrono::steady_clock::now() < g_extras[slot].no_line_until) {
      DrawExtraRingInScene(ctx, base, slot, third);
      continue;
    }
    const uint32_t nearer =
        !two ? one : !one ? two : GroundDistanceSq(base, third, one) <= GroundDistanceSq(base, third, two) ? one : two;
    const int i3 = UserIndex(base, third), in = UserIndex(base, nearer);
    if (i3 < 0 || in < 0) continue;
    static std::atomic<bool> told[kExtras] = {};
    if (!told[slot].exchange(true)) {
      REXLOG_INFO("Extra players: player {}'s line on the ground (index {} to {})", kExtraPlayer[slot], i3, in);
    }
    {
      RemapScope remap{uint32_t(i3), uint32_t(in)};
      g_line_second = true;
      ctx.r3.u64 = self;
      __imp__sub_827EEA08(ctx, base);
      g_line_second = false;
    }
    DrawExtraRingInScene(ctx, base, slot, third);
  }
  ctx.r3.u64 = saved_r3;
}

// 16. (Toadbros2000's list, CoL #183): the pause and the stats menu. The HUD's input poll sub_826D8448 loops over the
// pads: r24 = 0x82BC8DE8 + 148 + 252 * pad (its pressed buttons), r23 = the pad, up to base + 652 (0x826D89CC addi
// r10,r11,652), so pads 0 and 1. For each pad sub_82821220(out, pad) finds the player with that user index (player 3's
// is 3, his control component's +0x1C) and skips the pad when there is none; Start (the mask at 0x82C4DBA0, 0x10) then
// makes the pad the menu's owner (+8800), Back (0x82C4DBA4, 0x20) opens that player's stats. With player 3 in, the
// bound goes up by two pads: pad 2 finds no player and is skipped like an empty pad, pad 3 is player 3's. The owner's
// readers look the player up by sub_82821220 too, or go through the spawn manager reads layer 4 already gives player 3
// (sub_827F24D8, sub_827F2758). Runs before the cmpw at 0x826D89D0, after the addi set the bound.
// Player 4's pad 2 is inside the two pads too; with any extra player in (code review 2026-12-09: on player 3 alone,
// player 4 lost the menus once player 3 left).
void ExtraPlayersPausePads(PPCRegister& bound) {
  if (On() && AnyExtra()) bound.u32 += 2 * 252;
}

// The menu owner's name (code review 2026-12-09, four players): six places pass the owner above to the spawn manager's
// name functions as a PLAYER INDEX: sub_826CED18 and sub_826CCE58 to sub_827F24D8 (the stats page's name, and the one
// it shows while you rename), sub_826D0340 and sub_8275BEC8 to sub_827F2758 (a nickname cleared), sub_826D59B8 twice
// to sub_827EC8A8 (a rename stored). Found with debug/kit/field_readers.py over every read of sub_82204058() + 8800:
// the other 26 pass it to sub_82821220 (a player by his control user: player 4 found on 2) or compare it with 0 and
// 1. For players 1 to 3 the pad and the index are the same number. Player 4's pad is 2 (control user 2, the third
// controller) and his index 4; index 2 is the companion's name at +221, the scratch the decorated name is built in,
// so the stats page's sub_827F24D8 would have copied that buffer onto itself. At these six calls (by return address)
// the pad of an extra player whose pad and index differ becomes his index, only while he plays.
namespace {
bool OwnerNameCall(uint32_t lr) {
  switch (lr) {
    case 0x826CEDA0:  // sub_826CED18 -> sub_827F24D8
    case 0x826CCE7C:  // sub_826CCE58 -> sub_827F24D8
    case 0x826D0488:  // sub_826D0340 -> sub_827F2758
    case 0x8275C3D8:  // sub_8275BEC8 -> sub_827F2758
    case 0x826D5AB0:  // sub_826D59B8 -> sub_827EC8A8
    case 0x826D5B2C:  // sub_826D59B8 -> sub_827EC8A8
      return true;
    default:
      return false;
  }
}

void OwnerPadToIndex(PPCContext& ctx) {
  if (!On() || !OwnerNameCall(uint32_t(ctx.lr))) return;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (kExtraUser[slot] != kExtraPlayer[slot] && g_extras[slot].player && ctx.r4.u32 == kExtraUser[slot]) {
      ctx.r4.u64 = kExtraPlayer[slot];
      return;
    }
  }
}
}  // namespace

extern "C" void __imp__sub_827F2758(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827F2758) {
  OwnerPadToIndex(ctx);
  __imp__sub_827F2758(ctx, base);
}
extern "C" void __imp__sub_827EC8A8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827EC8A8) {
  OwnerPadToIndex(ctx);
  __imp__sub_827EC8A8(ctx, base);
}

// Back opens the stats only while no player is busy: the loop at loc_826D8828 takes the players by sub_82821220(r31) for
// r31 < 2 and refuses when one's component at +400 (its +24 -> +8) is one of five types (the hashes in r15, r19..r22).
// Player 3 wasn't looked at, so he could open the stats where players 1 and 2 can't (code review 2026-12-05). With him
// in, the loop runs once more for his index (runs before the cmpwi at 0x826D88F8, after the increment; true goes back
// to 0x826D8828). r31 is written again before its next read (mr r31,r14 before the loop, addi r31,r30,424 after
// it), so its end value doesn't matter.
bool ExtraPlayersBusyCheck(PPCRegister& r31) {
  if (r31.u32 < 2 || !On() || !AnyExtra()) return false;
  const int next = NextExtraIndex(Base(), r31.u32, false);
  if (next < 0) return false;
  r31.u64 = uint32_t(next);
  return true;
}

// When the menu opens (0x826D8C4C..0x826D8C98) the game calls sub_82824068(player) for players 0 and 1 (it goes through
// the player's +824 list and stops the entries of type 0x5C528214 by sub_826632C0); player 3 got nothing (code review
// 2026-12-05). After the second call (returning to 0x826D8C9C) it runs for him too, or after the first (returning to
// 0x826D8C70) when there is no player 2: the game skips the second call then (beq to loc_826D8C9C when
// sub_82821220(1) finds nobody; second code review 2026-12-05). Other callers (the menu's close, sub_826DA320, for its
// owner) stay as they are.
extern "C" void __imp__sub_82824068(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82824068) {
  const uint32_t lr = uint32_t(ctx.lr);
  const bool at_open = lr == 0x826D8C9C || (lr == 0x826D8C70 && PlayerOfUser(base, 1) == 0);
  __imp__sub_82824068(ctx, base);
  if (!at_open || !On() || !AnyExtra()) return;
  const uint64_t saved_r3 = ctx.r3.u64;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].player) continue;
    const uint32_t third = ExtraObject(base, slot);
    if (!third || UserIndex(base, third) < 2) continue;
    ctx.r3.u64 = third;
    __imp__sub_82824068(ctx, base);
  }
  ctx.r3.u64 = saved_r3;
}

// The line function ends (loc_827EF01C, which every path reaches) by handing its fade f18 to the shared line effects
// at 0x82C4D8D4 (+0 and +8, sub_82145DB0(effect, f18)): 0 up to the player's +412 distance, rising to 1 at +416
// (827EEBF8..827EEC18). The last pass's value wins, so player 3's pass would decide it for players 1 and 2 too: the
// first pass's value is kept here and the second pass hands on the larger one (code review 2026-12-05). Changes only
// f18, which the tail reads for those two calls and nothing after.
void ExtraPlayersLineFade(PPCRegister& f18) {
  if (!g_line_second) {
    g_first_fade = float(f18.f64);
  } else if (g_first_fade > float(f18.f64)) {
    f18.f64 = g_first_fade;
  } else {
    g_first_fade = float(f18.f64);  // the largest so far, for the next extra player's pass
  }
}

// ---- 17. Player 3 picks up keys and opens locks -------------------------------------------------------------------
// (Toadbros2000's list, CoL #183.) The carried items, lux::SpyroPickupItemBase and its kinds (the key, bomb, hammer,
// oil can, rocket), ask sub_8272FD38(item) who takes them: index 0, then 1 (sub_82821220), each when his ground distance
// to the item less his radius (sub_82240100) is under the item's +80 and the height difference under 6 (0x820A5F00);
// -1 for nobody. Its five callers store the answer as the item's holder (+124, the key's state machine sub_82732A58 at
// 0x82732C1C), and every later read hands the holder to sub_82821220 again (sub_8272FBF0, sub_8272FC80, the holder's
// item list at his +768), so a holder of 3 is player 3. When neither of the two takes it, the check runs once more with
// both indices read as player 3's (the remap of 14.), and its 0 becomes his index: players 1 and 2 still go first.
extern "C" void __imp__sub_8272FD38(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_8272FD38) {
  const uint64_t item = ctx.r3.u64;
  __imp__sub_8272FD38(ctx, base);
  if (ctx.r3.s32 != -1 || !On() || !AnyExtra()) return;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].player) continue;
    const uint32_t third = ExtraObject(base, slot);
    const int i3 = third ? UserIndex(base, third) : -1;
    if (i3 < 2) continue;  // not there, or the game's own check already saw him
    {
      RemapScope remap{uint32_t(i3), uint32_t(i3)};
      ctx.r3.u64 = item;
      __imp__sub_8272FD38(ctx, base);
    }
    if (ctx.r3.s32 == 0 || ctx.r3.s32 == 1) {
      static std::atomic<bool> told[kExtras] = {};
      if (!told[slot].exchange(true)) REXLOG_INFO("Extra players: player {} picked up an item", kExtraPlayer[slot]);
      ctx.r3.u64 = uint32_t(i3);
      return;
    }
  }
  ctx.r3.u64 = uint64_t(int64_t(-1));  // nobody, as the game's own check said
}

// The lock side: lux::SpyroKeyReactor (vtable 820B0A64, its update sub_82730B18 in slot 2) loops 'for r28 < 2' over the
// player indices while it has no key (its +84 empty, its user +120 -1): the player in range (sub_8272F518(this, r28),
// sub_82821220 again) whose item list (+768) holds a fitting key (the key's +336 against the lock's +116, then
// sub_8272F478) becomes its user (+120 = r28, 0x82730DE4) and the key goes in. Player 3 was never asked. With him in
// the world the loop goes on from index 2 to his index once (runs before the cmpwi at 0x82730E30, after the increment;
// true goes back to the loop's start at 0x82730B4C), then ends as the game's does; the rest of the update reads +120
// through sub_8272F518 / sub_82821220 too. His index comes from the same lookup as the pickup's holder above (code
// review 2026-12-05: a fixed 3 would miss a player 3 found with another control user).
bool ExtraPlayersKeyLock(PPCRegister& r28) {
  if (r28.u32 < 2 || !On() || !AnyExtra()) return false;
  const int next = NextExtraIndex(Base(), r28.u32, false);
  if (next < 0) return false;
  r28.u64 = uint32_t(next);
  return true;
}

// The arenas (Battle Mode) are made for two players: player 3 sits them out (Toadbros2000 on #183, 2026-12-05: there
// he came in after the two players were announced, could hit only player 2 and walked on invisible after his death).
// The level manager's current level hash (0x82CA3700 + 12, where_hook.cpp: zlib's CRC-32 of the name as rom\gamedata.lxb
// spells it) against the nine arenas there, PvP_Level_001..010 without 005 (hashes from Python's zlib.crc32). Read only.
constexpr uint32_t kArenaHashes[] = {0xEF5B26D3, 0x76527769, 0x015547FF, 0x9F31D25C, 0x713FB370,
                                     0x063883E6, 0x96879E77, 0xE180AEE1, 0x81472704};

bool InArena(uint8_t* base) {
  const uint32_t level = Word(base, kCurrentLevelHash);
  for (uint32_t hash : kArenaHashes) {
    if (level == hash) return true;
  }
  return false;
}

// For the gather button (gather_hook.cpp): an extra player given and not left, and a session screen up (a join or a
// needs-rest screen: session +52 not 0, as ExtraJoinIdle reads it).
bool ThirdPlayerIn() { return AnyExtra(); }
bool FourPlayers() { return PlayableExtras() > 1; }
bool SessionScreenUp(uint8_t* base) { return Word(base, kSession + 52) != 0; }

// The main menu has no player 3 either: Battle Mode's figure screen is part of it. Its level hash is that of
// "FrontEnd" (zlib.crc32 0x0D2A3A2A, the name where_hook.cpp gives it). SSA #60 (p1vanfs, 2026-12-05, 0.9.0-beta.2):
// back from a story level to the main menu, the "again after a level load" give below came after the hash had changed
// to the FrontEnd (his log: the give 7 s before the first FrontEnd Where line), then Battle Mode with three figures
// stayed black with player 3's HUD up, and after his figure was lifted and put back there (a fresh give in the menu)
// the game crashed spawning him: sub_827F2758(obj, player index) looks the player's start up in the level manager's
// list (0x82CA3700 +40 / +44, a node whose +20 is obj's word for that index) and, with none there, reads +16 of a null
// fallback (the read of 0x10). No give there, as in the arenas; the next level gives him again. Read only.
constexpr uint32_t kFrontEndHash = 0x0D2A3A2A;

bool InFrontEnd(uint8_t* base) { return Word(base, kCurrentLevelHash) == kFrontEndHash; }

// The portal manager's update as the game has it, then its toy records (mgr + 4 + 88 * n, the holder's first word the
// state: 1 / 3 on the portal) looked at: only while both player slots (+5032 / +5036) hold toys on the portal, a
// character toy without a slot (its waiting field mgr + 5060 + 4 * n is 32) is given to player 3.
// 18. (below): the game's "this Skylander needs a rest" screen for user 3 (session +52 = 4, +72 = 3) ends in
// sub_827E9780 on a "toy removed" event of a player whose pad is 3. The portal manager (sub_8264A2D0) queues such an
// event for players 0 and 1 when the toy in their slot leaves, with sub_827E24E8(session, player, character, &the toy's
// 4 bytes); the slots are two, so player 3's figure leaving queued none (a write watch on the session's event list
// across his removal saw no write, across player 2's the queue from there, run ssa_evprobe1 2026-12-05). This queues
// it for player index 3 while that screen is up, and only then; the screen's reads of the pad and per-player tables
// for player index 3 are already ours (827EB028, 827EB034, 827EB05C, 827EB084), so the game's own code ends it.
extern "C" void sub_827E24E8(PPCContext& __restrict ctx, uint8_t* base);  // queue a portal event (see above)

// No join of player 3 under way: no session screen (+52 0), no portal prompt, no event of user 3 waiting in the
// session's list (head the session itself, node +4 next, +8 user: sub_827E2768 walks it so), no spawn of user 3 in the
// spawn manager's queue (kSpawnMgr +124, the same node layout: sub_827F3080). Not +72 (the screen's user, -1 for
// none): sub_827E9780 puts +52 back to 0 on several paths but +72 back to -1 on one only (code review on 25459f7), so
// it can stay set after a screen. A join as the game does it (kit
// run ssa_join_a, 2026-12-06, with a temporary log): the give, the prompt 0.03 s later, the screen (+52 1, then 2, then 0) 0.4 s
// later, a queue node of user 3 for 0.1 s, player 3 in the world 0.5 s after the give.
// The same for player 4 (slot 1): his player index 4 in the nodes.
bool ExtraJoinIdle(uint8_t* base, int slot) {
  if (Word(base, kSession + 52) != 0) return false;
  if (ssarecomp::PortalPromptActive()) return false;
  const uint32_t user = kExtraPlayer[slot];  // node +8: the player index (sub_827E2768's r4, sub_827F3080's)
  auto has_user = [&](uint32_t head) {
    uint32_t node = Word(base, head + 4);
    for (int i = 0; i < 64 && node && node != head; ++i, node = Word(base, node + 4)) {
      if (Word(base, node + 8) == user) return true;
    }
    return false;
  };
  return !has_user(kSession) && !has_user(kSpawnMgr + 124);
}
// The screen's player (+72) is his pad word, as the game's join hands it on (sub_827E9780's r31): 3 for player 3,
// 4 for player 4 (3., his control user is 2). Kit run ssa_p4_death 2026-12-09 14:11: player 4's tired figure put
// back on brought the screen with +72 = 4, and a comparison with his control user left it up for good.
bool ExtraRestScreenUp(uint8_t* base, int slot) {
  return Word(base, kSession + 52) == 4 && Word(base, kSession + 72) == kExtraPlayer[slot];
}
void QueueExtraRemoved(PPCContext& __restrict ctx, uint8_t* base, uint32_t mgr, uint32_t n, int slot) {
  if (!ExtraRestScreenUp(base, slot)) return;
  const uint64_t old_r1 = ctx.r1.u64;
  const uint32_t buf = ctx.r1.u32 - 256;
  ctx.r1.u64 = old_r1 - 512;
  // The toy's first serial bytes, as a toy's event carries (the screen's own code only compares them between events).
  if (n < 4) {
    std::memcpy(base + buf, base + mgr + 356 + 32 * n, 4);
  } else {
    std::memset(base + buf, 0, 4);
  }
  ctx.r3.u64 = kSession;
  ctx.r4.u64 = kExtraPlayer[slot];  // his player index (1.: player 3's is 3)
  ctx.r5.u64 = g_extras[slot].given_character;
  ctx.r6.u64 = buf;
  sub_827E24E8(ctx, base);
  ctx.r1.u64 = old_r1;
  REXLOG_INFO("Extra players: player {}'s figure left during his needs-rest screen; its removal goes to the game",
              kExtraPlayer[slot]);
}

// 18. (below): the screen also comes when a Skylander that rests in this level is put back on for player 3
// (sub_827E5078: its health is 0 when it spawns), and there its B "Leave" dropped player 2 instead (a kit run
// 2026-12-05: session +36, player 2's slot, went to 0 at player 3's B). So it never stays up for user 3: the frame it
// comes, the removal event ends it through the game's own code, and player 3 rests as after his death (his figure
// must leave before one joins again). Once per screen: the event waits a frame in the queue.
// (moved into struct ExtraPlayer above part 4: rest_screen_ended)
void EndExtraRestScreen(PPCContext& __restrict ctx, uint8_t* base, uint32_t mgr, int slot) {
  ExtraPlayer& extra = g_extras[slot];
  const bool up = ExtraRestScreenUp(base, slot);
  if (!up) {
    extra.rest_screen_ended = false;
    return;
  }
  if (extra.rest_screen_ended || !extra.player) return;
  extra.rest_screen_ended = true;
  uint32_t n = 4;
  for (uint32_t k = 0; k < 4; ++k) {
    if (g_given[k] && g_given_slot[k] == slot) n = k;
  }
  QueueExtraRemoved(ctx, base, mgr, n, slot);
  extra.resting = true;
  extra.rest_level = Word(base, kCurrentLevelHash);
  extra.rest_reload = false;
  DeleteExtra(ctx, base, slot);
  ForgetViewUnlessOther(slot);
  REXLOG_INFO("Extra players: the game's needs-rest screen for player {} ended at once; he rests until his figure "
              "leaves", kExtraPlayer[slot]);
}

// 30. The game reads each player slot's pad (its four pad states, 252 bytes each at 0x82BC8DE8, sub_828989E0) from
// the controller port in the state's +4 (sub_82854A20 hands it to XInputGetState). Its own join of player 2 takes A
// from any controller and, from port 3 (player 3's controller), swaps the ports of slots 1 and 3: slot 3, player 3, then read the
// second controller, while the lib still counted the fourth as player 3's (his A to join, B to leave, the gather
// button, the menus); player 3's figure moved with the second controller and his gather pulled everyone to player 2
// (CoL #183; kit runs ssa_p3_join_swap_base and _diag with a temporary log of the pad states, 2026-12-09: pad 4's A
// showed in slot 1's state, pad 2's in slot 3's; the session's pad table kept 0 1 2). When port 3 and another slot's
// port have changed places, the ports go back and the controllers of the two users change places in the lib's input
// map instead (as the Players screen moves them): the one who pressed A stays player 2, the other controller is
// player 3's, and the game, the lib and player 3's code agree on it. Any other order of the ports is left alone.
// The read (sub_82854A20) takes the port from +4 at each call, for the state, the capabilities and the call at
// +188 (sub_82853F40); the session's pad table stayed 0 1 2 through the join. The swap's own frame still read the
// old ports (the pads are read before this hook). Player 4's pad 2 the same while a fourth figure can play (the
// join swaps slots 1 and 2 for an A from port 2, player 4's controller); the other slot must then be the game's own, 0 or 1
// (2 and 3 are both extra players').
constexpr uint32_t kGamePads = 0x82BC8DE8;
constexpr uint32_t kGamePadSize = 252;
constexpr uint32_t kGamePadPort = 4;
// An extra player's place is taken: he is in the world, given, joined (his figure may be off), or out of health.
bool ExtraTaken(uint8_t* base, int slot) {
  const ExtraPlayer& extra = g_extras[slot];
  return extra.player || extra.joined || extra.resting || PlayerOfUser(base, kExtraUser[slot]) != 0;
}

// ---- 40. Players 3 and 4 join as player 2 does ---------------------------------------------------------------------
// Until 2026-12-24 a third figure had to be on the portal first: the game showed "too many Skylanders" and player 3
// pressed A there, which reads as an error (the owner). Now a line on his side says so while a controller of this PC
// plays as his user, players 1 and 2 are in the world and play goes on: his A makes him joined (21.) before any figure is
// there and opens the portal menu for him (not with a real portal, there he puts his toy on). A joined player's figure is
// given without the wait for A. B without a figure leaves again (21.), and a figure put on without this A waits for it as
// before. Player 4's line comes once player 3 is in, or when nobody plays as player 3. A co-op guest keeps his own way in.
// The line is the game's own (UpdateJoinSigns in part 22); the lib draws one only when the second HUD couldn't be made.
enum class JoinSign { kNone, kPress, kPlace };  // "press A to join", "put a Skylander on the portal"
struct JoinWish {
  JoinSign sign = JoinSign::kNone;
  HandClock::time_point at{};  // the last frame JoinLines asked for it
};
JoinWish g_join_wish[kExtras];  // main thread: JoinLines and the HUD's update
namespace {
bool GameHudWorks(int slot);  // part 22: the second HUD and its line are there or can still be made
}  // namespace
void JoinLines(uint8_t* base, const uint32_t (&objects)[kExtras], int playable, bool settled, HandClock::time_point now) {
  static HandClock::time_point looked{};
  static bool here[kExtras] = {};  // a controller of this PC plays as him, looked up twice a second
  if (now - looked > std::chrono::milliseconds(500)) {
    looked = now;
    for (int s = 0; s < kExtras; ++s) here[s] = skylanders::menu_input::LocalDeviceOfUser(kExtraUser[s]);
  }
  // Joined, but his controller is gone and nothing of his is there: after 5 s his place is free again. Nobody could
  // press B for him, and the next figure would come in with nobody to steer it.
  for (int slot = 0; slot < kExtras; ++slot) {
    ExtraPlayer& extra = g_extras[slot];
    extra.joined_here = extra.joined && (extra.joined_here || here[slot]);
    if (!extra.joined_here || here[slot] || objects[slot] || extra.player || extra.resting || ExtraRecord(slot) != 0) {
      extra.pad_gone_since = now;
    } else if (now - extra.pad_gone_since > std::chrono::seconds(5)) {
      extra.joined = extra.joined_here = false;
      REXLOG_INFO("Extra players: player {}'s controller is gone and no figure of his is there; his place is free",
                  kExtraPlayer[slot]);
    }
  }
  // An A in a menu is the menu's; and a figure picked there takes a moment to come: A then opened the menu again.
  static HandClock::time_point menu_at{};
  if (skylanders::menu_input::MenuOpen()) {
    menu_at = now;
    return;
  }
  if (!settled || Word(base, kGameState) != 2 || InArena(base) || InFrontEnd(base) || base[kInCinematic] != 0 ||
      base[kHudShown] == 0 || base[kHudPlayersHidden] != 0 || ssarecomp::PortalPromptActive() ||
      !PlayerOfUser(base, 0) || !PlayerOfUser(base, 1)) {
    return;
  }
  // The "this Skylander needs to rest" screen of player 1 or 2 (+52 = 4, not in PortalPromptActive's +56): the game hides
  // its own line there too (sub_827EB1D8, with these three values), and the A belongs to that screen.
  if (SessionScreenUp(base) || Word(base, kSession + 60) == 2 || Word(base, kSession + 60) == 3) {
    return;
  }
  for (int slot = 0; slot < playable; ++slot) {
    ExtraPlayer& extra = g_extras[slot];
    if (!here[slot] || objects[slot] || extra.player || extra.resting || ExtraRecord(slot) != 0) continue;
    if (slot > 0 && here[0] && !ExtraTaken(base, 0)) continue;
    if (extra.joined && now - menu_at < std::chrono::seconds(3)) continue;
    if ((extra.presses & rex::input::X_INPUT_GAMEPAD_A) != 0) {
      if (!extra.joined) {
        REXLOG_INFO("Extra players: player {} pressed A to join, no figure of his on the portal yet", kExtraPlayer[slot]);
      }
      extra.joined = true;
      skylanders::AutoOpenPortalMenu(kExtraUser[slot]);
    }
    // Joined without a figure: A opens the menu once more, the same words; with a real portal the figure goes on by hand.
    g_join_wish[slot] = {
        extra.joined && !skylanders::PortalMenuOpensByItself() ? JoinSign::kPlace : JoinSign::kPress, now};
    if (!GameHudWorks(slot)) {
      skylanders::ShowExtraPlayerJoinLine(int(kExtraPlayer[slot]), extra.joined ? skylanders::ExtraJoinLine::kChoose
                                                                                : skylanders::ExtraJoinLine::kPressA);
    }
  }
}

// The guests the game sees now (SetGuestHomesLive's bits), kept through a level load; a new session starts with 0x3.
constexpr uint32_t kTwoPlayersLive = 0x3u;  // users 0 and 1
uint32_t g_guests_live = kTwoPlayersLive;

void KeepExtraPort(uint8_t* base, uint32_t user, uint32_t game_slots) {
  uint32_t ports[4];
  for (uint32_t s = 0; s < 4; ++s) ports[s] = Word(base, kGamePads + kGamePadSize * s + kGamePadPort);
  if (ports[user] == user) return;
  const uint32_t other = ports[user];
  if (other >= game_slots || ports[other] != user) {
    // Before the game sets its pad states up they read 0 0 0 0: only an order of all four ports gets a line.
    uint32_t seen = 0;
    for (const uint32_t port : ports) seen |= port < 4 ? 1u << port : 0x10u;
    static uint32_t logged = 0xFFFFFFFFu;
    const uint32_t key = ports[0] | ports[1] << 8 | ports[2] << 16 | ports[3] << 24;
    if (seen == 0xFu && key != logged) {
      logged = key;
      REXLOG_INFO("Extra players: the game's controller ports are {} {} {} {}; not a swap with an extra player's, left "
                  "alone",
                  ports[0], ports[1], ports[2], ports[3]);
    }
    return;
  }
  // Controllers only: the keyboard keeps its player (keyboard_player), and so do the co-op guests' network pads
  // (skylanders-portal network_pad.cpp, one per guest: players 2, 3 and 4). A device moved to its own connection slot
  // follows that slot again (nullopt), as on the Players screen. 2026-12-14: only the first guest's pad ("NPAD") was
  // left out; the second guest's (player 3) was swapped to player 2 and back 13 times at the join screen, and its A
  // never reached player 3's join.
  // With a guest on either of the two users no controller moves at all: the press was the guest's, or the other place is
  // a guest's. Half of the swap gave the host's player 2 controller to player 3 (code review 2026-12-17).
  std::vector<skylanders::menu_input::ConnectedDevice> to_other, to_third;
  bool guest_there = false;
  for (const skylanders::menu_input::ConnectedDevice& device : skylanders::menu_input::ConnectedDevices()) {
    if (device.guest && (device.user == user || device.user == other)) guest_there = true;
    if (device.keyboard || device.guest) continue;
    if (device.user == user) to_other.push_back(device);
    else if (device.user == other) to_third.push_back(device);
  }
  if (guest_there) {
    to_other.clear();
    to_third.clear();
  }
  auto move = [](const skylanders::menu_input::ConnectedDevice& device, uint32_t user) {
    skylanders::menu_input::SetDevicePlayer(device.id,
                                            device.natural_user == user ? std::optional<uint32_t>() : user);
  };
  for (const skylanders::menu_input::ConnectedDevice& device : to_other) move(device, other);
  for (const skylanders::menu_input::ConnectedDevice& device : to_third) move(device, user);
  rex::memory::store_and_swap<uint32_t>(base + kGamePads + kGamePadSize * other + kGamePadPort, other);
  rex::memory::store_and_swap<uint32_t>(base + kGamePads + kGamePadSize * user + kGamePadPort, user);
  // The A that made the game swap is still counted for the user its controller had then (TakeUserPresses): thrown
  // away for both users, so player 3's code doesn't take player 2's join press for his (code review).
  skylanders::menu_input::TakeUserPresses(user);
  skylanders::menu_input::TakeUserPresses(other);
  const int slot = SlotOfUser(user);
  const uint32_t number = slot >= 0 ? kExtraPlayer[slot] : user + 1;
  // Once per 10 s for the same swap: a co-op guest as player 3 pressing A while player 2 hasn't joined makes the game
  // hand player 2 port 3 on every press, and with the guest pads left where they are nothing moves (2026-12-14, two
  // guests: 352 lines in 90 s).
  static uint64_t last_key = ~0ull;
  static std::chrono::steady_clock::time_point last_said{};
  static int repeats = 0;
  const uint64_t key = uint64_t(other) | uint64_t(user) << 8 | uint64_t(to_other.size()) << 16 |
                       uint64_t(to_third.size()) << 24;
  const auto now = std::chrono::steady_clock::now();
  if (key == last_key && now - last_said < std::chrono::seconds(10)) {
    ++repeats;
    return;
  }
  REXLOG_INFO("Extra players: the game gave player {} player {}'s controller port {}; the controllers changed places "
              "instead ({} to player {}, {} to player {}), player {} keeps port {}{}", other + 1, number, user,
              to_other.size(), other + 1, to_third.size(), number, number, user,
              repeats ? fmt::format(" ({} more times since the last line)", repeats) : std::string());
  last_key = key;
  last_said = now;
  repeats = 0;
}
void KeepExtraPorts(uint8_t* base) {
  if (PlayableExtras() > 1) {
    KeepExtraPort(base, kExtraUser[0], 2);
    KeepExtraPort(base, kExtraUser[1], 2);
  } else {
    KeepExtraPort(base, kThirdUser, kThirdUser);  // as it was: slots 0..2 the partner
  }
}

// ---- 34. The join screen watch -------------------------------------------------------------------------------------
// Core of Light #238 (2026-12-12, SSA 0.10.0-beta.5): player 4 joined in Shattered Island and the game stayed on his
// summon screen for good, though his figure was loaded and he was in the world; 27 kit runs with the report's steps,
// characters, prompts, timing and presses never hung, so where it stops is unknown. The session's join state machine
// (sub_827E9780 on +52, sub_827E3168 on +60, +56 a step of its own; the event it works on at +28, the screen's player
// at +72; research ssa-4-players.md) goes through in about a second and rests with +52, +56 and +60 all 0 (kit dumps
// 2026-12-13). This says once when those words have stood still for 10 s with one of them not 0, with what a report
// needs to find the stuck step, and again when they move on. Not an error by itself: the needs-rest screen (+52 4)
// and a player's "place a Skylander" wait stand still as long as nobody acts (+56 2 while player 2 is asked for one:
// kit run ssa_watch_1, one line after 10 s, "went on" when his figure came). Read only, once a frame.
namespace {
struct JoinWatch {
  uint32_t words[4] = {};  // +52, +56, +60, +72 as they last changed
  HandClock::time_point since{};
  bool told = false;
};
JoinWatch g_join_watch;

// The nodes of a list as the session's event list and the spawn queue keep them (head, node +4 next, +8 player), as
// "player:player:...", at most eight.
std::string ListPlayers(uint8_t* base, uint32_t head) {
  std::string out;
  uint32_t node = Word(base, head + 4);
  for (int i = 0; i < 8 && HeapPointer(node) && node != head; ++i, node = Word(base, node + 4)) {
    out += (out.empty() ? "" : ":") + std::to_string(int32_t(Word(base, node + 8)));
  }
  return out.empty() ? std::string("none") : out;
}
}  // namespace

void WatchJoinScreen(uint8_t* base, int playable, HandClock::time_point now) {
  JoinWatch& w = g_join_watch;
  const uint32_t words[4] = {Word(base, kSession + 52), Word(base, kSession + 56), Word(base, kSession + 60),
                             Word(base, kSession + 72)};
  if (std::memcmp(words, w.words, sizeof(words)) != 0) {
    if (w.told) {
      REXLOG_INFO("Extra players: the join screen went on after {} s (+52 {}, +56 {}, +60 {})",
                  std::chrono::duration_cast<std::chrono::seconds>(now - w.since).count(), words[0], words[1],
                  words[2]);
    }
    std::memcpy(w.words, words, sizeof(words));
    w.since = now;
    w.told = false;
    return;
  }
  if (w.told || (words[0] == 0 && words[1] == 0 && words[2] == 0) || now - w.since < std::chrono::seconds(10)) return;
  w.told = true;
  // The event it works on: its player and character. +28 points at a node's record, not the node (node + 8: kit dump
  // 468D8270 for the node 468D8268, ssa_p4lr_1), which sub_827E2768 (the give) fills as +0 player (its r4),
  // +4 character (r5), +8 a word of the player's object, +12 0; sub_827E3168 reads the player at +0 (cmpwi 2).
  const uint32_t event = Word(base, kSession + 28);
  std::string current = "none";
  if (HeapPointer(event)) {
    current = fmt::format("player {} character {:08X}", int32_t(Word(base, event)), Word(base, event + 4));
  }
  std::string extras;
  for (int slot = 0; slot < playable; ++slot) {
    const ExtraPlayer& extra = g_extras[slot];
    extras += fmt::format("; player {}: {}{}{}{}, give retries {}", kExtraPlayer[slot],
                          extra.player ? "given" : "not given",
                          ExtraObject(base, slot) ? ", in the world" : ", not in the world",
                          extra.joined ? ", joined" : "", extra.resting ? ", resting" : "", extra.fresh_retries);
  }
  REXLOG_INFO("Extra players: the join screen has stood still for 10 s: +52 {}, +56 {}, +60 {}, +72 {}, its event "
              "{}, events waiting {}, spawns queued {}, portal prompt {}{}",
              words[0], words[1], words[2], int32_t(words[3]), current, ListPlayers(base, kSession),
              ListPlayers(base, kSpawnMgr + 124), ssarecomp::PortalPromptActive() ? "up" : "none", extras);
}

// ---- 50. A fifth toy: a magic item or an adventure pack beside four players ------------------------------------------
// The portal manager (0x82C5E980, sub_82643FF0 sets it up) has four toy records, and four Skylanders fill them. The
// portal's driver knows 16 toys (0x82C4EFB4, 1060 bytes each: +0 its state, 3 for the one poll it arrives in, then 1,
// 2 for the one it leaves in, then 0; +8 the driver's own work on it, 1 or 2 while it goes on), but the manager's
// update looks for a free record only in the poll of the arrival: a fifth toy was never seen at all.
// Here it gets a manager of its own in our memory, laid out as the game's, and the game's own update (sub_8264A2D0)
// runs on that too: it reads the toy, finds out what it is and, for the item slot (+5040), hands it to the session as
// player number 2, as always. Only record 0 of it is used. Both its player slots (+5032 / +5036) name that same record, so
// they are never free and no Skylander can become player 1 or 2 from there. The game's +5040 then points at our record:
// a second item is "too many" as ever, and the two functions that read the item from its record (sub_82645788 its
// serial, sub_826454E0 what it is) run on our manager. They, sub_82645278 (compares the pointer only) and the update
// are all that read +5040 (every access with that offset in the code, 2026-12-26).
// What is written to a figure doesn't change: a write starts from a player slot of the game's manager (sub_82645620,
// sub_82649D58, sub_82649F30, 13.) and takes record, toy and data from that one record's number. The players' records are
// never moved or copied, and nothing calls those three with our manager: an item is only read, as in the game.
// The item can be there first (three players and the item, then the fourth figure): then the item's record moves to our
// manager, once it is at rest, and the fourth figure gets the free place by being shown to the game as just arrived.
// A Skylander as the fifth figure waits in our manager without a word, as it did unseen until now, and goes over the
// same way when a place gets free.
// Only while a fourth figure can play and four places are taken; with two or three players nothing here runs but a look
// at the four records. The portal's own thread (sub_8264ABB8: poll, then the update, under the manager's lock) does all
// of it; only the two reading functions come from the main thread as well.
extern "C" void __imp__sub_82645788(PPCContext& __restrict ctx, uint8_t* base);  // the item's serial (manager)
extern "C" void __imp__sub_826454E0(PPCContext& __restrict ctx, uint8_t* base);  // which item it is (manager)
extern "C" void sub_82643BE8(PPCContext& __restrict ctx, uint8_t* base);  // item, pack or sidekick by toy id: (out, id)
namespace {
constexpr uint32_t kPortalMgr = 0x82C5E980;
constexpr uint32_t kPortalMgrSize = 5080;
constexpr uint32_t kMgrRecords = 4, kRecordSize = 88;                          // + 88 * n, the toy records
constexpr uint32_t kMgrSerials = 356, kSerialSize = 32;                        // + 32 * n
constexpr uint32_t kMgrData = 484, kDataSize = 112;                            // + 112 * n
constexpr uint32_t kMgrMore = 932, kMoreSize = 1024;                           // + 1024 * n
constexpr uint32_t kMgrMarks = 5028, kMgrSlots = 5032, kMgrItem = 5040;        // a byte per record; two words; one
constexpr uint32_t kMgrItemSerial = 5052, kMgrWaiting = 5060;                  // 4 bytes; a word per record
constexpr uint32_t kDriverToys = 0x82C4EFB4, kDriverToySize = 1060, kDriverToyCount = 16;
constexpr uint32_t kToyHere = 1, kToyArrives = 3;  // a driver toy's state (+0)
// What the update gives a new record to do (li r28,35 at 0x8264AA20): read its two parts (1, 2), then find a place (32).
constexpr uint32_t kNewToy = 35;

// Our manager, 0 until a fourth figure can play and the block is there. Word() doesn't read it (its heap is lower).
std::atomic<uint32_t> g_fifth_mgr{0};

uint32_t GetWord(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }

bool ToyPresent(uint8_t* base, uint32_t toy) {
  const uint32_t state = Word(base, toy);
  return state == kToyHere || state == kToyArrives;
}

// Nothing of the driver's under way for this record: it can be moved or dropped.
bool RecordAtRest(uint8_t* base, uint32_t record) {
  const uint32_t work = Word(base, GetWord(base, record) + 8);
  return base[record + 29] == 0 && work != 1 && work != 2;
}

// A record as the update makes it for a new toy (0x8264AAB8), without the toy.
void EmptyRecord(uint8_t* base, uint32_t record) {
  std::memset(base + record, 0, kRecordSize);
  PutWord(base, record + 40, 0xFFFFFFFFu);
}

void EmptyFifth(uint8_t* base, uint32_t fifth) {
  std::memset(base + fifth, 0, kPortalMgrSize);
  EmptyRecord(base, fifth + kMgrRecords);
}

// A toy into record 0 of our manager, with both player slots on it (see above).
void SeatFifth(uint8_t* base, uint32_t fifth, uint32_t toy) {
  const uint32_t record = fifth + kMgrRecords;
  EmptyFifth(base, fifth);
  PutWord(base, record, toy);
  PutWord(base, fifth + kMgrSlots, record);
  PutWord(base, fifth + kMgrSlots + 4, record);
  PutWord(base, fifth + kMgrWaiting, kNewToy);
}

// The item in the game's record n, read and handed over, goes to our manager with all its data, so the game goes on with
// the same item. Its two pointers into the manager (+12, +24, where a read puts its data) go along. The game's item
// pointer changes only when our side is complete: the main thread asks which item it is without the lock.
void MoveItemToFifth(uint8_t* base, uint32_t mgr, uint32_t fifth, uint32_t n) {
  const uint32_t from = mgr + kMgrRecords + kRecordSize * n, record = fifth + kMgrRecords;
  SeatFifth(base, fifth, GetWord(base, from));
  std::memcpy(base + record, base + from, kRecordSize);
  auto part = [&](uint32_t start, uint32_t size) {
    const uint32_t old = mgr + start + size * n;
    std::memcpy(base + fifth + start, base + old, size);
    for (const uint32_t at : {record + 12, record + 24}) {
      const uint32_t pointer = GetWord(base, at);
      if (pointer >= old && pointer < old + size) PutWord(base, at, fifth + start + (pointer - old));
    }
  };
  part(kMgrSerials, kSerialSize);
  part(kMgrData, kDataSize);
  part(kMgrMore, kMoreSize);
  std::memcpy(base + fifth + kMgrItemSerial, base + mgr + kMgrItemSerial, 4);
  base[fifth + kMgrMarks] = base[mgr + kMgrMarks + n];
  PutWord(base, fifth + kMgrWaiting, 0);
  PutWord(base, fifth + kMgrItem, record);
  std::atomic_thread_fence(std::memory_order_release);
  PutWord(base, mgr + kMgrItem, record);
  EmptyRecord(base, from);
  PutWord(base, mgr + kMgrWaiting + 4 * n, 0);
  base[mgr + kMgrMarks + n] = 0;
}

// The fifth toy was the item and left: the event the game's update queues when the toy in its item slot does
// (0x8264A468..0x8264A4B4), with sub_827E24E8(session, 2, the item, &its serial's first 4 bytes).
void QueueFifthItemRemoved(PPCContext& __restrict ctx, uint8_t* base, uint32_t fifth) {
  const uint64_t old_r1 = ctx.r1.u64;
  const uint32_t buf = ctx.r1.u32 - 256;
  ctx.r1.u64 = old_r1 - 512;
  PutWord(base, buf, 0);
  ctx.r3.u64 = buf;
  ctx.r4.u64 = (uint32_t(base[fifth + kMgrSerials + 17]) << 8) | base[fifth + kMgrSerials + 16];
  sub_82643BE8(ctx, base);
  ctx.r3.u64 = kSession;
  ctx.r4.u64 = 2;
  ctx.r5.u64 = GetWord(base, buf);
  ctx.r6.u64 = fifth + kMgrItemSerial;
  sub_827E24E8(ctx, base);
  ctx.r1.u64 = old_r1;
}

// Before the game's update, right after the poll: the fifth toy that left, and who gets a place.
void FifthToyBefore(PPCContext& __restrict ctx, uint8_t* base, uint32_t mgr) {
  if (PlayableExtras() < 2 || mgr != kPortalMgr) return;
  uint32_t fifth = g_fifth_mgr.load(std::memory_order_acquire);
  if (!fifth) {
    static uint32_t block = 0;
    fifth = LazyBlock(block, kPortalMgrSize);
    if (!fifth) return;
    EmptyFifth(base, fifth);
    g_fifth_mgr.store(fifth, std::memory_order_release);
  }
  const uint32_t record = fifth + kMgrRecords;
  uint32_t toy = GetWord(base, record);
  if (toy && !ToyPresent(base, toy)) {
    if (GetWord(base, fifth + kMgrItem)) {
      const uint64_t saved_r3 = ctx.r3.u64;
      QueueFifthItemRemoved(ctx, base, fifth);
      ctx.r3.u64 = saved_r3;
      // Before the game's update: that would look for the leaving toy's data in its own records.
      if (GetWord(base, mgr + kMgrItem) == record) PutWord(base, mgr + kMgrItem, 0);
      REXLOG_INFO("Extra players: the item beside four players left the portal");
    }
    EmptyFifth(base, fifth);
    toy = 0;
  }
  // The game's four places. A toy shown as just arrived goes into the first empty one, also one the update empties in the
  // same call. The hand-over below takes a leaving player's figure out of g_given only after that, and another toy in
  // that record would then be his: so nothing moves while a toy is leaving or an empty record is still somebody's.
  int place = -1, other = -1, players = 0;
  bool leaving = false;
  uint32_t holders[4] = {};
  for (uint32_t n = 0; n < 4; ++n) {
    const uint32_t rec = mgr + kMgrRecords + kRecordSize * n;
    holders[n] = Word(base, rec);
    if (!holders[n]) {
      if (g_given[n]) leaving = true;
      if (place < 0) place = int(n);
    } else if (!ToyPresent(base, holders[n])) {
      leaving = true;
    } else if (g_given[n] || rec == Word(base, mgr + kMgrSlots) || rec == Word(base, mgr + kMgrSlots + 4)) {
      ++players;
    } else {
      other = int(n);
    }
  }
  if (leaving) return;
  const bool item_seated = toy && GetWord(base, fifth + kMgrItem) != 0;
  // Four players no longer: a Skylander waiting with us goes over to the game as a toy that just arrived.
  if (toy && !item_seated && place >= 0 && Word(base, toy) == kToyHere && RecordAtRest(base, record)) {
    EmptyFifth(base, fifth);
    PutWord(base, toy, kToyArrives);
    REXLOG_INFO("Extra players: a place is free again, the toy that waited goes to the game");
    return;
  }
  // The first toy on the portal that has no record: only one that arrived with every place taken.
  uint32_t loose = 0;
  for (uint32_t k = 0; k < kDriverToyCount && !loose; ++k) {
    const uint32_t at = kDriverToys + kDriverToySize * k;
    const bool held = at == toy || std::find(std::begin(holders), std::end(holders), at) != std::end(holders);
    if (!held && Word(base, at) == kToyHere) loose = at;
  }
  if (!loose) return;
  if (toy) {
    if (item_seated && place >= 0) PutWord(base, loose, kToyArrives);  // a player changed his figure, the new one on first
    return;
  }
  if (players == 4) {
    SeatFifth(base, fifth, loose);
    REXLOG_INFO("Extra players: a fifth toy is on the portal beside four players");
    return;
  }
  if (players != 3 || other < 0) return;
  const uint32_t rec = mgr + kMgrRecords + kRecordSize * uint32_t(other);
  if (Word(base, mgr + kMgrItem) != rec || Word(base, holders[other]) != kToyHere || Word(base, rec + 4) != 0 ||
      Word(base, mgr + kMgrWaiting + 4 * uint32_t(other)) != 0 || !RecordAtRest(base, rec)) {
    return;  // not the item, or it is still being read
  }
  MoveItemToFifth(base, mgr, fifth, uint32_t(other));
  PutWord(base, loose, kToyArrives);
  REXLOG_INFO("Extra players: the item makes room for a fourth figure");
}

// After it: the game's update once more, on our manager. Not in a poll in which a toy arrives (the update puts one into
// every free record it sees, ours too; the next poll is 12 ms on), and not while the game has an item of its own.
void FifthToyAfter(PPCContext& __restrict ctx, uint8_t* base, uint32_t mgr) {
  const uint32_t fifth = g_fifth_mgr.load(std::memory_order_acquire);
  if (!fifth || mgr != kPortalMgr) return;
  const uint32_t record = fifth + kMgrRecords;
  const uint32_t toy = GetWord(base, record);
  if (!toy || Word(base, toy) != kToyHere) return;
  for (uint32_t k = 0; k < kDriverToyCount; ++k) {
    if (Word(base, kDriverToys + kDriverToySize * k) == kToyArrives) return;
  }
  const uint32_t item = Word(base, mgr + kMgrItem);
  if (item && item != record) return;
  const uint64_t saved_r3 = ctx.r3.u64;
  ctx.r3.u64 = fifth;
  __imp__sub_8264A2D0(ctx, base);
  ctx.r3.u64 = saved_r3;
  if (!item && GetWord(base, fifth + kMgrItem) == record) {
    PutWord(base, mgr + kMgrItem, record);
    REXLOG_INFO("Extra players: toy {} is the item beside four players",
                (uint32_t(base[fifth + kMgrSerials + 17]) << 8) | base[fifth + kMgrSerials + 16]);
  }
}

// Our manager while the game's item is there: its +5040 names our record, or is still 0 in the update that hands the
// item over (the session asks for the serial within that call). 0: the game's own.
uint32_t ItemManager(uint8_t* base, uint32_t mgr) {
  if (mgr != kPortalMgr) return 0;
  const uint32_t fifth = g_fifth_mgr.load(std::memory_order_acquire);
  if (!fifth) return 0;
  const uint32_t item = GetWord(base, mgr + kMgrItem), record = fifth + kMgrRecords;
  return item == record || (item == 0 && GetWord(base, fifth + kMgrItem) == record) ? fifth : 0;
}
}  // namespace

REX_HOOK_RAW(sub_82645788) {
  if (const uint32_t fifth = ItemManager(base, ctx.r3.u32)) ctx.r3.u64 = fifth;
  __imp__sub_82645788(ctx, base);
}
REX_HOOK_RAW(sub_826454E0) {
  const uint32_t mgr = ctx.r3.u32;
  const uint32_t fifth = ItemManager(base, mgr);
  if (fifth) ctx.r3.u64 = fifth;
  __imp__sub_826454E0(ctx, base);
  // After a level load the main thread asks once (sub_827F8280, without the lock) and takes 0 for "no item": not for one
  // that moved over while it looked.
  if (!fifth && ctx.r3.u32 == 0) {
    if (const uint32_t moved = ItemManager(base, mgr)) {
      ctx.r3.u64 = moved;
      __imp__sub_826454E0(ctx, base);
    }
  }
}

// ---- 51. A real toy that is player 3's or 4's ----------------------------------------------------------------------
// The manager's update gives a Skylander that arrives to the first of its two player slots that is free, whoever put
// it on: while the game asked player 2 for one, the toy player 4 had asked for from the guest's menu became player 2's
// (laptop run figwishssa_2, 2026-12-28). At the place where it takes the slot (0x8264A5FC) such a toy is left alone:
// it stays marked as waiting (32), as with both slots taken, and the hand-over (8.) gives it to its owner. Only for
// an extra player who joined and has no figure now, and never where the hand-over doesn't run (arenas, main menu). The
// hand-over also waits for player 1 and player 2 to have a figure. When one of them doesn't come (he left the game), the toy
// waits kToyWaits and then takes the free place, as without this: the wrong player's, but nobody waits for ever.
namespace {
constexpr std::chrono::seconds kToyWaits{20};
struct WaitingToy {
  uint32_t toy = 0;
  HandClock::time_point since{}, last{};
  bool gone_on = false;
};
WaitingToy g_waiting_toy;

int RealToySlot(uint32_t toy) {
  const std::optional<uint32_t> owner = skylanders::RealToyOwner(uint16_t(toy));
  for (int s = 0; owner && s < PlayableExtras(); ++s) {
    if (kExtraUser[s] == *owner) return g_extras[s].joined && ExtraRecord(s) == 0 ? s : -1;
  }
  return -1;
}
}  // namespace
bool ExtraPlayersOwnToy(PPCRegister& toy_high) {
  uint8_t* const base = Base();
  if (!On() || InArena(base) || InFrontEnd(base)) return false;
  const uint32_t toy = (uint32_t(base[toy_high.u32]) << 8) | base[toy_high.u32 - 1];
  if (RealToySlot(toy) < 0) return false;
  WaitingToy& w = g_waiting_toy;
  const HandClock::time_point now = HandClock::now();
  // Asked every frame while it waits with a place free; a pause in that is a new wait.
  if (w.toy != toy || now - w.last > std::chrono::seconds(1)) w = {toy, now, now, false};
  w.last = now;
  if (now - w.since < kToyWaits) return true;
  if (!w.gone_on) {
    w.gone_on = true;
    REXLOG_INFO("Extra players: the real toy {} waited {} s for player 1 or 2; it takes their free place", toy,
                kToyWaits.count());
  }
  return false;
}

REX_HOOK_RAW(sub_8264A2D0) {
  const uint32_t mgr = ctx.r3.u32;
  FifthToyBefore(ctx, base, mgr);  // 50.
  __imp__sub_8264A2D0(ctx, base);
  if (!On()) return;
  FifthToyAfter(ctx, base, mgr);  // 50.
  const uint64_t saved_r3 = ctx.r3.u64;
  const HandClock::time_point now = HandClock::now();
  const int playable = PlayableExtras();
  AdvanceLevelChange(base, now);  // 33.: once a frame, before the panels
  WatchJoinScreen(base, playable, now);  // 34.: a log line when the join screen stands still
  // 21.: taken every frame, so a press from long before a join is due doesn't count then.
  KeepExtraPorts(base);  // 30.: before the extra players' presses are taken
  // A co-op guest for player 3 or 4 (skylanders-portal network_pad.cpp, users 3 and 2) reaches the game once the
  // player before his is in, or he is: the game's join of player 2 takes A from any controller, and a guest there for
  // player 3 started player 2's join on whoever had player 2's controller (code review 2026-12-14). Player 2's guest
  // (user 1) always; the host's own controllers aren't guests and stay as they are. "In" also without an object in the
  // world (ExtraTaken): player 3 out of health kept player 4's guest from joining, and a guest whose figure was off
  // could not leave with B (code review 2026-12-17). While a level loads nobody has an object: who was live stays so,
  // or a button held into the level did nothing until let go and pressed again.
  {
    uint32_t live = kTwoPlayersLive;
    if (PlayerOfUser(base, 1) || ExtraTaken(base, 0)) live |= 1u << kExtraUser[0];
    if (playable > 1 && (ExtraTaken(base, 0) || ExtraTaken(base, 1))) live |= 1u << kExtraUser[1];
    if (Word(base, kGameState) != 2) live |= g_guests_live;
    g_guests_live = live;
    skylanders::menu_input::SetGuestHomesLive(live);
  }
  for (int slot = 0; slot < playable; ++slot) {
    g_extras[slot].presses = skylanders::menu_input::TakeUserPresses(kExtraUser[slot]);
  }
  // How long the same level has run (state 2): a first give waits for 2 s and 120 frames of it (below; the window
  // before a load was about 1 s at 60 FPS, and the game may count it in frames, code review 2026-12-05). Before the
  // early returns, so every frame of a load or a level change resets it.
  const uint32_t level_now = Word(base, kGameState) == 2 ? Word(base, kCurrentLevelHash) : 0;
  if (level_now != g_settled_level) {
    g_settled_level = level_now;
    g_level_runs.fetch_add(1, std::memory_order_relaxed);
    g_settled_since = now;
    g_settled_frames = 0;
  } else if (g_settled_frames < 1000) {
    ++g_settled_frames;
  }
  const bool settled = level_now != 0 && g_settled_frames >= 120 && now - g_settled_since > std::chrono::seconds(2);
  auto present = [&](uint32_t record) {
    const uint32_t holder = record ? Word(base, record) : 0;
    const uint32_t state = holder ? Word(base, holder) : 0;
    return state == 1 || state == 3;
  };
  auto leave = [&](uint32_t n) {  // an extra player's figure (record n, his) left the portal
    const int slot = g_given_slot[n];
    ExtraPlayer& extra = g_extras[slot];
    const uint32_t number = kExtraPlayer[slot];
    // Not a second removal event while the screen we ended still shows (its event waits a frame in the queue).
    if (!extra.rest_screen_ended) QueueExtraRemoved(ctx, base, mgr, n, slot);
    g_given[n] = 0;
    DeleteExtra(ctx, base, slot);
    SetExtraCharacter(number, 0);
    ForgetViewUnlessOther(slot);
    extra.seen = false;
    extra.player = false;
    extra.resting = false;
    extra.rest_reload = false;
    extra.fresh_give_at = HandClock::time_point{};
    extra.fresh_retries = 0;
    extra.start_spawn_ticks.store(0);  // 29b.: no wait from an earlier level start
    extra.start_played_since = {};
    extra.stack_check_ticks.store(0);  // 35.
    extra.stacked_since = {};
    REXLOG_INFO("Extra players: player {}'s figure left the portal; player {} leaves", number, number);
    // 21.: still joined: his next figure comes in without A, or B leaves.
    if (extra.joined) {
      skylanders::PostPortalToast("Player {}: put a Skylander on the portal, or press B to leave.",
                                  "Spieler {}: Setze einen Skylander auf das Portal oder dr\xC3\xBC"
                                  "cke B zum Verlassen.", {std::to_string(number)});
    }
  };
  uint32_t objects[kExtras] = {};  // each extra player's object this frame, 0 while he isn't in the world
  for (int slot = 0; slot < playable; ++slot) {
    ExtraPlayer& extra = g_extras[slot];
    const uint32_t number = kExtraPlayer[slot];
    const uint32_t object = ExtraObject(base, slot);  // once a frame (code review 2026-12-05: it walks the player list)
    objects[slot] = object;
    const bool in_world = object != 0;
    if (!in_world && extra.present) extra.gone_since = now;
    if (in_world && !extra.present) extra.present_since = now;
    extra.present = in_world;
    // A fresh give's retry (below) waits for 2 s in a row with no join of his under way (code review on 25459f7: a
    // frame between the game taking his event and showing its prompt would pass ExtraJoinIdle once); a load breaks it.
    // Looked at only while such a give waits for him.
    if (extra.fresh_give_at == HandClock::time_point{} || extra.seen || Word(base, kGameState) != 2 ||
        !ExtraJoinIdle(base, slot)) {
      extra.join_idle_since = now;
    }
    // 18.: a reload of the same level (a chapter restart) keeps the level hash, so a load seen while he rests ends the
    // rest too (code review 2026-12-05), 3 s after its last frame: right after the load starts the old level's player
    // 1 is still there, and a give then was lost and came twice (kit run ssa_reload1: the state goes 1, 2 with the old
    // level for about a second, 0, then 2).
    if (extra.resting && Word(base, kGameState) != 2) {
      extra.rest_reload = true;
      extra.rest_load_at = now;
    }
    EndExtraRestScreen(ctx, base, mgr, slot);
    UpdateExtraHud(base, mgr, slot, object);
    // Only while he is his: a figure just lifted leaves its deleted object in the list for a few frames (below).
    HoldHealthInCannonView(base, slot, extra.player && !extra.resting ? object : 0);
    // "Seen" only while a figure is his: right after its figure left, the deleted player stays in the list for a few
    // frames, and a "seen" from then made the next give look like one after a level load (a second give and spawn,
    // 2026-12-04 port test: players 1 and 2 were gone after it).
    if (in_world && ExtraRecord(slot) != 0) {
      extra.seen = true;
      extra.fresh_give_at = HandClock::time_point{};  // he came: no retry of that give (code review on 25459f7)
      extra.fresh_retries = 0;
    }
    // His figure leaving counts while he is in the world, even with a player slot empty (player 2 lifted first: that
    // went unseen, code review 2026-12-04); at a level load he isn't in the list yet, so the records the game hasn't
    // filled yet don't count as a leave. While he rests he isn't in the world either; then it counts while the game
    // runs (state 2), so his figure lifted with a player slot empty isn't missed (code review 2026-12-05), and only in
    // a settled level: his rest lasts into the next level now (below), whose first running frames come before the game
    // fills the toy records again (code review 2026-12-05 on 78e57b0).
    if (in_world || (extra.resting && settled)) {
      for (uint32_t n = 0; n < 4; ++n) {
        if (g_given[n] && g_given_slot[n] == slot && !present(mgr + 4 + 88 * n)) leave(n);
      }
    }
    // 21.: joined with no figure of his given (it left, or he was never given in this level) and not in the world: B
    // on his controller leaves; his next figure waits for A again. A co-op guest who is gone can't press it any more, and
    // still joined he got the next figure that came, another guest's (code review 2026-12-17).
    const bool guest_gone = extra.joined && skylanders::CoopGuestGone(kExtraUser[slot]);
    // The menu's "Leave the game" is no press of his here, and his figure takes a moment to leave: it counts for 5 s.
    if (skylanders::menu_input::TakeUserLeaves(kExtraUser[slot])) extra.leaves_until = now + std::chrono::seconds(5);
    if (extra.joined && ExtraRecord(slot) == 0 && !extra.player &&
        (guest_gone || now < extra.leaves_until || (extra.presses & rex::input::X_INPUT_GAMEPAD_B) != 0)) {
      extra.joined = false;
      extra.leaves_until = HandClock::time_point{};
      skylanders::PostPortalToast("Player {} left the game.", "Spieler {} hat das Spiel verlassen.",
                                  {std::to_string(number)});
      REXLOG_INFO("Extra players: player {} {} with no figure of his on the portal; he left the game", number,
                  guest_gone ? "is a co-op guest who is gone," : "pressed B");
    }
  }
  JoinLines(base, objects, playable, settled, now);  // 40.
  const uint32_t p1_rec = Word(base, mgr + 5032), p2_rec = Word(base, mgr + 5036);
  // Gives only while both player slots hold toys on the portal (as tested): at a level load the slots and records are
  // looked at before the game fills them.
  if (!present(p1_rec) || !present(p2_rec)) return;
  // No player 3 in arena battles (above), and nothing while a level loads: the hash can still be the old level's while
  // the old player 1 is in the list, and a give then went into the unload (code review 2026-12-05 on SSA #60; the
  // arenas' load had the same, see `again` below). In the main menu (above) his figure leaving still counts, there
  // with no player 3 in the world (DeletePlayerThree does nothing then), but nobody is given (code review: else his
  // flags stayed set in the menu after his figure left).
  if (InArena(base) || Word(base, kGameState) != 2) return;
  const bool menu = InFrontEnd(base);
  bool join_looked = false;  // 21.: one figure at a time waits for his A (the first one), so the wait stays on it
  for (uint32_t n = 0; n < 4; ++n) {
    const uint32_t rec = mgr + 4 + 88 * n;
    if (!present(rec)) {
      if (g_given[n]) leave(n);
      if (g_join_wait_rec == rec) g_join_wait_rec = 0;
      continue;
    }
    if (menu) continue;
    if (rec == p1_rec || rec == p2_rec || Word(base, rec + 4) != 0) continue;
    // Whose: the extra player it was given to, else one who joined and has no figure now (he was asked for one; code
    // review 2026-12-09: it went to player 3's free slot and waited for his A), else the first one with no figure of
    // his (player 3 first). With every extra player given one it stays "too many" as in the game.
    int slot = g_given[n] ? g_given_slot[n] : -1;
    if (slot < 0) slot = RealToySlot((uint32_t(base[mgr + 373 + 32 * n]) << 8) | base[mgr + 372 + 32 * n]);  // 51.
    for (int s = 0; s < playable && slot < 0; ++s) {
      if (ExtraRecord(s) == 0 && g_extras[s].joined) slot = s;
    }
    for (int s = 0; s < playable && slot < 0; ++s) {
      if (ExtraRecord(s) == 0) slot = s;
    }
    if (slot < 0) continue;
    ExtraPlayer& extra = g_extras[slot];
    const uint32_t number = kExtraPlayer[slot];
    const bool in_world = objects[slot] != 0;
    // 18.: a resting player 3 comes back when his figure leaves (leave() above) or in a new level. His rest ends once
    // that level has settled and player 1 is in it, give or not (the give below can follow in the same frame): ended
    // at once, it ended in the second before a new level's load, and from then on his figure lifted with a player
    // slot empty went unseen (code review 2026-12-05; player 1 can take ~10 s after a chapter's load, ssa61_chapter6).
    if (extra.resting) {
      const bool reloaded = extra.rest_reload && now - extra.rest_load_at > std::chrono::seconds(3);
      if (Word(base, kCurrentLevelHash) == extra.rest_level && !reloaded) continue;
      if (!settled || PlayerOfUser(base, 0) == 0) continue;
      extra.resting = false;
      extra.rest_reload = false;
    }
    const uint32_t field = Word(base, mgr + 5060 + 4 * n);
    // After a level load the game spawns two players; the toy waits for nothing (no 32). Player 3 is given and queued
    // again once it has been gone 3 s after it was in the world; once more only after it was seen again, or as a retry
    // 15 s after the last one (a queued node may wait for player 1: two gives then queued two, code review 2026-12-04).
    const bool gone_long = !in_world && now - extra.gone_since > std::chrono::seconds(3);
    const bool retry = extra.again_at != HandClock::time_point{} && now - extra.again_at > std::chrono::seconds(15);
    // And only with player 1 in the world: back from an arena battle (player 3 long gone) the give came the moment the
    // level hash changed, in the middle of the load, and that spawn was lost until the retry (kit run ssa_arena1).
    // And, as a first give, only in a settled level: in the second before a new level's load the old player 1 is still
    // in the list, and a resting player 3 (seen before his rest, gone long) was given into the unload there (code
    // review 2026-12-05; back only with the 15 s retry).
    const bool again = g_given[n] && gone_long && (extra.seen || retry) && PlayerOfUser(base, 0) != 0 && settled;
    // A first give only once the level has run 2 s and 120 frames: a figure put on in the main menu waits there
    // (above) and was given the moment the story asked for the hub (hash already the hub's, state still 2 for about
    // a second before the load), and the game's join flow went into the load: no player 3 in the hub, no retry (kit
    // runs ssa60_menujoin3/4, 2026-12-05; with the rule: menujoin5). The same holds for a chapter restart's second
    // with the old level.
    // A first give the game's join flow never took (it went into a load: kit run ssa_join_b, 2026-12-06, with the
    // join call left out once, player 3 never came and nothing retried) is given once more as a join, 15 s after the
    // last try, at most three times, in a settled level with player 1 in it and no join of player 3 under way
    // (ExtraJoinIdle, for 2 s in a row). A slow join isn't doubled by it: a join waiting as an event, as its screen
    // or as a queued spawn keeps the retry back; the join call also drops a waiting event of the same user, character
    // and toy itself while +72 is -1 (sub_827E2768), and the spawn queue keeps one node per user (sub_827F3080).
    const bool fresh_due = g_given[n] && !extra.seen && !in_world && extra.fresh_give_at != HandClock::time_point{} &&
                           now - extra.fresh_give_at > std::chrono::seconds(15);
    if (fresh_due && extra.fresh_retries >= 3) {  // said once, so a player's log shows it (code review on 25459f7)
      REXLOG_WARN("Extra players: player {} didn't come after three more tries; lift his figure and put it back",
                  number);
      extra.fresh_give_at = HandClock::time_point{};
    }
    const bool fresh_retry = fresh_due && extra.fresh_retries < 3 && settled && PlayerOfUser(base, 0) != 0 &&
                             now - extra.join_idle_since > std::chrono::seconds(2);
    if (!again && !fresh_retry && (g_given[n] || field != 32 || !settled)) continue;
    const uint32_t variant = (uint32_t(base[mgr + 375 + 32 * n]) << 8) | base[mgr + 374 + 32 * n];
    const uint32_t toy = (uint32_t(base[mgr + 373 + 32 * n]) << 8) | base[mgr + 372 + 32 * n];
    // Only Skylanders join: a magic item (toys 200-207) or an adventure pack (300-304) passes through the game's
    // "too many" bit 32 for a moment too, and waited for player 4's A with its toast (kit run ssa_p4_magic 4p14,
    // 2026-12-09: Ghost Swords with three players). Legendaries (404-430) and sidekicks (505+) are Skylanders.
    if (variant != 0 || (toy >= 200 && toy < 400)) continue;
    // 21.: a first give waits for his A, as player 2's join waits on the game's "too many Skylanders" screen (which the
    // game shows meanwhile: for it his figure is one too many). Not after a level load or as a retry: he joined then
    // already; and not once he joined, until he leaves with B (above).
    if (!again && !fresh_retry && !extra.joined) {
      if (join_looked) continue;
      join_looked = true;
      const bool pressed = g_join_wait_rec == rec && (extra.presses & rex::input::X_INPUT_GAMEPAD_A) != 0;
      if (g_join_wait_rec != rec) {
        g_join_wait_rec = rec;
        extra.join_hint_at = HandClock::time_point{};
        REXLOG_INFO("Extra players: a {} Skylander is on the portal; it waits for player {}'s A",
                    number == 3 ? "third" : "fourth", number);
      }
      if (!pressed) {
        if (now - extra.join_hint_at > std::chrono::seconds(6)) {
          skylanders::PostPortalToast("Player {}: press A to join.", "Spieler {}: Dr\xC3\xBC"
                                      "cke A zum Mitspielen.", {std::to_string(number)});
          extra.join_hint_at = now;
        }
        continue;
      }
      extra.joined = true;
      g_join_wait_rec = 0;
      REXLOG_INFO("Extra players: player {} pressed A to join", number);
    }
    // Guest calls on a stack below the caller's: a scratch area at old r1 - 256, their frames below r1 - 512.
    const uint64_t old_r1 = ctx.r1.u64;
    const uint32_t buf = ctx.r1.u32 - 256;
    ctx.r1.u64 = old_r1 - 512;
    rex::memory::store_and_swap<uint32_t>(base + buf, 0);
    rex::memory::store_and_swap<uint32_t>(base + buf + 4, 0);
    ctx.r3.u64 = buf;
    ctx.r4.u64 = toy;
    sub_82643DA0(ctx, base);  // the character to 0(r3)
    const uint32_t character = Word(base, buf);
    sub_82205D18(ctx, base);
    const uint32_t session = ctx.r3.u32;
    if (!character && fresh_retry) {
      // The record gave no character this time: still a try, or this would run every frame and never warn (code review
      // on the next41 branch).
      extra.fresh_give_at = now;
      ++extra.fresh_retries;
    }
    if (character) {
      extra.player = true;
      // A fresh join: player 3's character slot empty, the game's own flow fills it when it spawns player 3. Its
      // sub_827F38F8 (layer 10) reads the old character there, and the same one as the new means "nothing to do":
      // set beforehand, player 3 never spawned (2026-12-04 soak with layer 10). After a level load this code queues
      // the spawn itself, and the spawn's reads need the character in the slot.
      if (!again) SetExtraCharacter(number, 0);
      // Before the join: its toy lookup for player 4's index (LookupSlot) reads his record from here (code review
      // 2026-12-09: set after it, a fresh join's lookup answered "empty", and the join's drop of a waiting toy event of
      // his compared the character instead of the toy).
      g_given[n] = rec;
      g_given_slot[n] = slot;
      ctx.r3.u64 = session;
      ctx.r4.u64 = number;
      ctx.r5.u64 = character;
      sub_827E2768(ctx, base);
      // As the game's own hand-over: the toy no longer waits for a slot.
      rex::memory::store_and_swap<uint32_t>(base + mgr + 5060 + 4 * n, field & ~32u);
      if (again) SetExtraCharacter(number, character);
      extra.hud_toy = uint16_t(toy);
      extra.given_character = character;
      extra.seen = false;  // counts from this give on
      extra.gone_since = now;
      if (!again) extra.again_at = HandClock::time_point{};
      extra.fresh_give_at = again ? HandClock::time_point{} : now;
      extra.fresh_retries = fresh_retry ? extra.fresh_retries + 1 : 0;
      if (again) {
        extra.again_at = now;
        if (PlayerOneMatrix(base, buf + 64, number)) {  // queued as the join flow does (no flag: a node in the queue)
          ctx.r3.u64 = kSpawnMgr;
          ctx.r4.u64 = number;
          ctx.r5.u64 = buf + 64;
          ctx.r6.u64 = 0;
          ctx.r7.u64 = 0;
          sub_827F3080(ctx, base);
        }
      }
      const uint8_t* sn = base + mgr + 356 + 32 * n;  // his toy's serial, as UpdateExtraHud passes it to the panel
      REXLOG_INFO("Extra players: toy {} (serial {:08X}) plays as player {} (character {:08X}){}", toy,
                  uint32_t(sn[0]) | uint32_t(sn[1]) << 8 | uint32_t(sn[2]) << 16 | uint32_t(sn[3]) << 24, number,
                  character,
                  again         ? ", again after a level load"
                  : fresh_retry ? fmt::format(", once more ({}): he never came into the world", extra.fresh_retries)
                                : std::string());
    }
    ctx.r1.u64 = old_r1;
  }
  ctx.r3.u64 = saved_r3;
}

// ---- 18. Player 3 rests when his Skylander is out of health -------------------------------------------------------
// A Skylander out of health dies (sub_82827788, called by the hurt function sub_828279A0 once a hit takes the health
// under its limit), and after the death animation its state machine (sub_826E0D40) calls sub_827E8D08(session, user):
// the "this Skylander needs a rest, please remove it from the Portal of Power" screen for that user (session +52 = 4,
// +72 = the user, shown as "Player <user + 1>"), Y restarts the chapter, B leaves. sub_827E9780 ends that screen only
// on a "toy removed" event (+12 = 1) of player 0 or 1 whose pad (session +40 + 4 * player) is that user, so for user 3
// it never ended: with player 3 out of health the game stayed on "Player 4: ..." for good (Toadbros2000, Core of Light
// #183; reproduced 2026-12-05 in a kit run that called the death from a test hook: his figure off the portal and B on
// his pad changed nothing). Player 3 gets no screen: after his death animation he leaves the world as when his figure
// leaves, his panel stays with no health, and he is given again once his figure was taken off and a Skylander put on
// (the same one too), or in a new level. Players 1 and 2 keep the game's screen; the call is only skipped for user 3.
// Player 4 the same: sub_826E0D40 passes the dying player's control user, his 2 (kit run ssa_p4_death 2026-12-09: the
// line below came for player 4); the re-placement screen's +72 is his pad word 4 instead (ExtraRestScreenUp).
extern "C" void __imp__sub_827E8D08(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827E8D08) {
  int slot = -1;
  if (On()) {
    for (int s = 0; s < kExtras; ++s) {
      if (ctx.r4.u32 == kExtraUser[s] && g_extras[s].player) slot = s;
    }
  }
  if (slot < 0) {
    __imp__sub_827E8D08(ctx, base);
    return;
  }
  ExtraPlayer& extra = g_extras[slot];
  // Once per death: a second call while he rests does nothing (code review 2026-12-05: each would queue another
  // deletion of the same object).
  if (extra.resting) return;
  extra.resting = true;
  extra.rest_level = Word(base, kCurrentLevelHash);
  extra.rest_reload = false;
  DeleteExtra(ctx, base, slot);
  ForgetViewUnlessOther(slot);
  REXLOG_INFO("Extra players: player {}'s Skylander is out of health; he rests until his figure leaves the portal",
              kExtraPlayer[slot]);
  // He gets no screen of the game's, so a word of ours: without it his Skylander was simply gone.
  skylanders::PostPortalToast("Player {}: your Skylander needs a rest. Put another one on the portal.",
                              "Spieler {}: Dein Skylander braucht eine Pause. Stell einen anderen aufs Portal.",
                              {std::to_string(kExtraPlayer[slot])}, 6.0f);
}

// ---- 12. The session's full reset -----------------------------------------------------------------------------------
// sub_827E0700(session) empties the give queue, sets the pad table to 0/1/2, clears +24..+68 and lets the give's handle
// go: the game's per-player state of a new session (its callers sub_82808F90 / sub_82718CB0; not a level change: a
// watch on +40 across one saw no write, run ssa_session_reset_probe). Ours goes with it, or a new session started with
// player 3's old give state, names and toy records (code review 2026-12-04). The character manager's records have
// their own reset (2.).
extern "C" void __imp__sub_827E0700(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827E0700) {
  const uint32_t session = ctx.r3.u32;
  __imp__sub_827E0700(ctx, base);
  if (!On() || session != kSession) return;
  auto clear = [&](uint32_t block, uint32_t size) {
    if (block) std::memset(base + block, 0, size);
  };
  clear(g_hash_block, 32);
  clear(g_names, 96);
  clear(g_matrices, 12 + 3 * 48);
  if (g_session_block) {
    clear(g_session_block, 80);
    SeedSessionBlock(base, g_session_block);
  }
  for (uint32_t& given : g_given) given = 0;
  g_guests_live = kTwoPlayersLive;
  for (ExtraPlayer& extra : g_extras) {
    extra.player = false;
    extra.resting = false;
    extra.rest_reload = false;
    extra.rest_screen_ended = false;
    extra.given_character = 0;
    extra.seen = false;
    extra.present = false;
    extra.again_at = {};
    extra.fresh_give_at = {};
    extra.fresh_retries = 0;
    extra.joined = false;  // 21.: a new session, a new join (as player 2's)
    extra.start_spawn_ticks.store(0);  // 29b.
    extra.start_played_since = {};
    extra.stack_check_ticks.store(0);  // 35.
    extra.stacked_since = {};
  }
  ForgetView();
  g_hold_next = false;
  g_join_wait_rec = 0;
  for (int& target : g_leash_target) target = -1;
  REXLOG_INFO("Extra players: a new session; the extra players' state cleared");
}

// ---- 19. The co-op leash ---------------------------------------------------------------------------------------------
// The game holds two players together in their move code (sub_826EC840, from the player update via sub_82820530): it
// takes "the other player" as player(0), or player(1) when the one moving is player 0 (sub_82821220 with li r4,0 at
// 0x826ED04C, li r4,1 at 0x826ED0A0), checks two state bits on both (+424 0x40000000, +428 bit 0), and past a ground
// distance from him (tuning 0x82C4DAA8 + 380, full at + 384) bends the mover's velocity back towards him
// (sub_82146E08). Found 2026-12-05: a read watch on player 2's x read it at sub_826EC840 only while he was the other
// player (run ssa_limit4), and the kit's distance runs held player 3 24.7 from player 1 while nobody was held by
// player 3 (Toadbros2000, Core of Light #183: "no distance limit"). Runs before 0x826ED054 (addi r3,r1,296, right
// before the first lookup): with player 3 in, the lookup's index becomes the farthest other player that is there and
// without those two bits, so every player is held towards the one farthest from him and the group stays together.
// Safe: with players 1 and 2 alone (or player 3 resting) r4 stays 0; the game's own lookup takes the index, so the
// handle is counted as before (sub_82821220 finds a player by the user index of his control, +396 vfunc +52, so 3 is
// player 3); the lookup of player(1) after it runs only when the first one gave the mover himself, never here.
// Code review 2026-12-05: only a player moving is changed (UserIndex 0, 1 or 3; sub_826EC840 is reached through a
// vtable, so another object with this move code keeps the game's own target); player 3 counts as a target only from
// 1.5 s after he came into the player list (a give or the one after a level load: placed by then, not still at the
// old level's spot); and each mover keeps his last target until another is farther by kLeashSwitch, so with two
// players at about the same distance the pull doesn't change sides every frame (its smoothing at +912 builds up).
void ExtraPlayersLeashOther(PPCRegister& index, PPCRegister& self) {
  if (!On() || !AnyExtraPlaying()) return;
  uint8_t* base = Base();
  const uint32_t mover = self.u32;
  const int mover_user = HeapPointer(mover) ? UserIndex(base, mover) : -1;
  // An extra player's user only while he is in (code review 2026-12-09: user 2, player 4's, would else take another
  // object's move with three players).
  const int mover_slot = mover_user >= 0 ? SlotOfUser(uint32_t(mover_user)) : -1;
  if (mover_user != 0 && mover_user != 1 && !(mover_slot >= 0 && g_extras[mover_slot].player)) return;
  const auto now = HandClock::now();
  const float leash_start = WordFloat(base, kLeashTuning + 380);
  int best = -1, kept = -1;
  float best_d2 = -1.f, kept_d2 = -1.f;
  for (const uint32_t user : {0u, 1u, kExtraUser[0], kExtraUser[1]}) {
    if (user != 0 && user != 1) {
      const int slot = SlotOfUser(user);
      if (slot < 0) continue;
      const ExtraPlayer& extra = g_extras[slot];
      if (!extra.player || extra.resting) continue;
      if (!extra.present || now - extra.present_since < kThirdSettle) continue;
      // 20.: an extra player the game moved away from (a teleporter, a skipped talk) holds nobody while the co-op
      // teleport below is due; else players 1 and 2 would be pulled towards a spot they can't reach.
      if (extra.coop_pending) continue;
    }
    const uint32_t object = PlayerOfUser(base, user);
    if (!HeapPointer(object) || object == mover) continue;
    if ((Word(base, object + 424) & 0x40000000u) || (Word(base, object + 428) & 1u)) continue;
    const float d2 = GroundDistanceSq(base, mover, object);
    if (d2 >= 1e38f) continue;  // a transform missing (his or the mover's)
    if (int(user) == g_leash_target[mover_user]) {
      kept = int(user);
      kept_d2 = d2;
    }
    if (d2 > best_d2) {
      best_d2 = d2;
      best = int(user);
    }
  }
  // The old target stays only while he pulls (past the leash start, the float the move code compares the distance with:
  // fsqrts, fcmpu, ble 0x826ED1D0) and nobody is farther by the margin: while he doesn't pull, a switch changes nothing,
  // and a margin then left the group 0.7 wider than the leash (kit run ssa_hold4 case C: player 3 kept player 2 from
  // the start and stood 25.6 from player 1).
  if (kept >= 0 && best != kept && std::sqrt(kept_d2) > leash_start &&
      std::sqrt(best_d2) < std::sqrt(kept_d2) + kLeashSwitch) {
    best = kept;
  }
  g_leash_target[mover_user] = best;
  if (best >= 0) index.u64 = uint32_t(best);
}

// ---- 19b. The leash around the group's middle ------------------------------------------------------------------------
// The owner (2026-12-09): with players 1 and 2 close, players 3 and 4 could walk to the screen's corner. The camera
// aims at the middle of all players from a fixed distance (kit run ssa_cam_p3walk: its look-at is the mean of all
// three in every phase, the eye 18.9 from it, no zoom), so the game's leash, which keeps two players within L of each
// other, keeps each within L/2 of the aim. Part 19 holds a player within L of the farthest other: with players 1 and 2
// together that let player 3 stand 2L/3 from the aim (four players: 3L/4). The move code loads the mover's ground
// position (f31/f30) and the other's (f29/f28) right before 0x826ED168 and uses the other's only as mover - other,
// for the leash test (tuning +380/+384) and the pull's direction. Runs there: with three or more players counted, the
// other's position becomes the mover's mirror through their middle C (2C - M), so the game's own test holds him
// within L/2 of C and pulls him straight towards it. Counted like part 19's targets: players 1 and 2, an extra player
// in, not resting, settled after his give and not due for the co-op teleport (20.); nobody the game's leash skips
// (+424 0x40000000, +428 bit 0). The mover must be one of them, so other objects with this move code keep the game's
// result. Two players: C is their midpoint and 2C - M the other player, so the hook returns before changing anything.
void ExtraPlayersLeashCentre(PPCRegister& r17, PPCRegister& f28, PPCRegister& f29, PPCRegister& f30,
                             PPCRegister& f31) {
  if (!On() || !AnyExtraPlaying()) return;
  uint8_t* base = Base();
  const uint32_t mover = r17.u32;
  if (!HeapPointer(mover)) return;
  const auto now = HandClock::now();
  double sx = 0.0, sy = 0.0;
  int count = 0;
  bool mover_counted = false;
  for (const uint32_t user : {0u, 1u, kExtraUser[0], kExtraUser[1]}) {
    if (user != 0 && user != 1) {
      const int slot = SlotOfUser(user);
      if (slot < 0) continue;
      const ExtraPlayer& extra = g_extras[slot];
      if (!extra.player || extra.resting || extra.coop_pending) continue;
      if (!extra.present || now - extra.present_since < kThirdSettle) continue;
    }
    const uint32_t object = PlayerOfUser(base, user);
    if (!HeapPointer(object)) continue;
    if ((Word(base, object + 424) & 0x40000000u) || (Word(base, object + 428) & 1u)) continue;
    const uint32_t transform = Word(base, object + 12);
    if (!HeapPointer(transform)) continue;
    sx += WordFloat(base, transform + 52);
    sy += WordFloat(base, transform + 56);
    ++count;
    if (object == mover) mover_counted = true;
  }
  if (count < 3 || !mover_counted) return;
  f29.f64 = double(float(2.0 * sx / count - f31.f64));
  f28.f64 = double(float(2.0 * sy / count - f30.f64));
}

// ---- 20. The co-op teleport for player 3 -----------------------------------------------------------------------------
// The game's teleporters and its moves after a skipped talk take players 1 and 2 along, and player 3 stayed in the old
// section (Core of Light #183: Shattered Island's Chompy pit talk, the teleporter behind the Water gate). The game
// brings a player who got away from the other one over with its co-op teleport state. Its co-op update sub_827EF120
// (players 0 and 1 only, sub_82821220(0/1) at its start) returns at once while session +56 is set; it needs both
// players there, its state checks to pass (sub_828084C0(sub_82808C60()) false, sub_82204058() +4 bit 0 clear) and
// neither player with +424 bit 0x40000000 or +428 bit 0. They are apart when the ground distance is past the full
// leash (tuning 0x82C4DAA8 + 384) plus 0.5 (0x820A5E40 + 140), or the height difference past 15 (0x820A5E40 + 944),
// or in a third height test on their ground points (0x820A5E40 + 1524, through ref-counted handles: left out here,
// the height test covers a fall). Then it sends one of them state event 0xE23ED288 (sub_82205E20(player, 0xE23ED288,
// 0, 1) at 0x827F04BC) if his +408 block has byte +1082 set or his +424 bit 0x00400000; the engine component
// SpyroCoopTeleport (name 0x820AFC58, handler sub_82755660) sends the same event. After that update, the same for
// player 3: apart from both others by that test for 0.5 s, placed, not resting, not in an arena, a cutscene or while
// the game hides the players' panels: the event, at most every 3 s. The game's own state does the move.
// Found 2026-12-05 by reading those functions (research notes, "PLAYER 3 LEFT BEHIND"); kit runs ssa_cooptp1/2 (hub):
// player 3 put 60 units away stood 4.5 from the others 0.8 s after the event, both sides; leash cases unchanged.
// Code review 2026-12-05: the game's own test and state checks instead of a guessed distance; the leash lets go of
// player 3 only while the event is due (19.); he himself stays held towards the others until it comes (0.5 s).
// Safe: with player 3 off or near the others nothing differs; the game's own call, the way it sends it. sub_827EF120
// returns nothing (its caller sub_82826618 goes to its epilogue after it), so no register needs to come back.
extern "C" void __imp__sub_827EF120(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82205E20(PPCContext& __restrict ctx, uint8_t* base);  // a state event(object, hash, 0, 1)
extern "C" void sub_82808C60(PPCContext& __restrict ctx, uint8_t* base);  // the object sub_828084C0 asks
extern "C" void sub_828084C0(PPCContext& __restrict ctx, uint8_t* base);  // (that object): true = co-op waits
extern "C" void sub_82204058(PPCContext& __restrict ctx, uint8_t* base);  // an object whose +4 bit 0 holds co-op
namespace {
constexpr uint32_t kCoopTeleportState = 0xE23ED288;
constexpr uint32_t kCoopConstants = 0x820A5E40;  // the update's r16 (addi r16,r11,24128)
constexpr auto kApartFor = std::chrono::milliseconds(500);
constexpr auto kCoopTeleportGap = std::chrono::seconds(3);
// (moved into struct ExtraPlayer above part 4: apart_since, coop_teleport_sent)

bool HeldBack(uint8_t* base, uint32_t player) {
  return (Word(base, player + 424) & 0x40000000u) != 0 || (Word(base, player + 428) & 1u) != 0;
}

// The update's distance and height test for two players (0x827F0228..0x827F02DC).
bool Apart(uint8_t* base, uint32_t a, uint32_t b) {
  const uint32_t ta = Word(base, a + 12), tb = Word(base, b + 12);
  if (!HeapPointer(ta) || !HeapPointer(tb)) return false;
  const float dx = WordFloat(base, tb + 52) - WordFloat(base, ta + 52);
  const float dy = WordFloat(base, tb + 56) - WordFloat(base, ta + 56);
  const float dz = WordFloat(base, tb + 60) - WordFloat(base, ta + 60);
  const float ground = WordFloat(base, kLeashTuning + 384) + WordFloat(base, kCoopConstants + 140);
  return std::sqrt(dx * dx + dy * dy) > ground || std::fabs(dz) > WordFloat(base, kCoopConstants + 944);
}

// The update's check before it sends the event (0x827F0494..0x827F04B8).
bool MayCoopTeleport(uint8_t* base, uint32_t player) {
  const uint32_t data = Word(base, player + 408);
  if (!HeapPointer(data)) return false;
  return base[data + 1082] != 0 || (Word(base, player + 424) & 0x00400000u) != 0;
}

// The update's state checks (0x827EF154 session +56, 0x827F01EC..0x827F0210), through the game's own functions.
bool CoopStateAllows(PPCContext& __restrict ctx, uint8_t* base) {
  sub_82205D18(ctx, base);
  if (Word(base, ctx.r3.u32 + 56) != 0) return false;
  sub_82808C60(ctx, base);
  sub_828084C0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0) return false;
  sub_82204058(ctx, base);
  return (Word(base, ctx.r3.u32 + 4) & 1u) == 0;
}

// 29. In a cutscene the co-op teleport stays off (the game's own does too), and a level's opening one moves players 1
// and 2 on without player 3 (CoL #183: chapter 4, he came a couple of seconds late and fell into the void). Kit run
// ssa_p3_fall_ssa-3p (2026-12-09): at Shattered Island's start players 1/2 stood at a spot before the start, player 3
// was placed beside it 2 s after the load, 9 s in the game moved them about 100 units on during Hugo's talk, and he
// stayed and sank out of the level (z 0.7 to -34 in 30 s). Holding his spawn during the cutscene instead kept the game
// in its portal effect (the opening waits for the queued spawns). So: apart from both (the same test as above) for
// 0.5 s in a cutscene, he is put by player 1 (between players 1 and 2 when they stand close) through the game's Lua
// like Gather (gather_hook.cpp), at most every 3 s; not in an arena or the front end, nor while the game holds him.
// A held-back player 1 or 2 counts as near, as in the co-op teleport below (his place may be a placeholder then).
// Player 1 is always there in a level, so player 3 follows him.
// (moved into struct ExtraPlayer above part 4: cut_apart_since, cut_follow_sent)

// Further from another player than 29c. allows (below).
constexpr float kLeftOverGround = 10.0f, kLeftOverHeight = 4.0f;
bool FurtherThan(uint8_t* base, uint32_t a, uint32_t b, float ground, float height) {
  const uint32_t ta = Word(base, a + 12), tb = Word(base, b + 12);
  if (!HeapPointer(ta) || !HeapPointer(tb)) return false;
  return std::hypot(WordFloat(base, tb + 52) - WordFloat(base, ta + 52), WordFloat(base, tb + 56) - WordFloat(base, ta + 56)) >
             ground ||
         std::fabs(WordFloat(base, tb + 60) - WordFloat(base, ta + 60)) > height;
}

// 29d. The scene moves player 1 on again while it runs. Kit run ssa_p4_openings_d (2026-12-24, Level_032): part 29 had
// put both extra players beside player 1 at the first place, 3 apart; then the scene took him on to its last place, 28.2
// from player 4 and 25.7 from player 3. The leash is 26.5, so player 4 came along and player 3 stood alone until the scene
// was over, 11 s later. So once part 29 has moved somebody in this scene, both count as brought along (cut_followed), and
// for them the shorter distances of 29c. are enough as soon as player 1 has stood still for kFirstStillFor (while the
// scene walks him the leash alone counts, or they would jump after him all the way). Both may go in the same frame:
// gather_hook.cpp places one after the other, each on the spot farthest from the others where they stand by then.
// Not for a player who is held because there is no floor (48.): he waits for the end of the scene.
constexpr auto kFirstStillFor = std::chrono::milliseconds(500);
constexpr float kFirstStill = 0.5f;

// Whether player 1 has stood still (within kFirstStill) for kFirstStillFor; asked every frame of a scene.
bool FirstSettled(uint8_t* base, ExtraPlayer& extra, uint32_t first, HandClock::time_point now) {
  const uint32_t node = Word(base, first + 12);
  if (!HeapPointer(node)) return false;
  const float at[3] = {WordFloat(base, node + 52), WordFloat(base, node + 56), WordFloat(base, node + 60)};
  const float moved = std::hypot(at[0] - extra.cut_first_at[0], at[1] - extra.cut_first_at[1], at[2] - extra.cut_first_at[2]);
  if (extra.cut_first_since == HandClock::time_point{} || !(moved < kFirstStill)) {
    for (int k = 0; k < 3; ++k) extra.cut_first_at[k] = at[k];
    extra.cut_first_since = now;
  }
  return now - extra.cut_first_since >= kFirstStillFor;
}

void CutsceneFollow(uint8_t* base, int slot, uint32_t third, HandClock::time_point now) {
  ExtraPlayer& extra = g_extras[slot];
  const uint32_t first = PlayerOfUser(base, 0);
  if (InArena(base) || InFrontEnd(base) || HeldBack(base, third) || !HeapPointer(first) || first == third ||
      HeldBack(base, first)) {
    extra.cut_apart_since = {};
    extra.cut_first_since = {};
    return;
  }
  const bool settled = FirstSettled(base, extra, first, now) && extra.cut_followed && !extra.floor.held;  // 29d.
  const auto left = [&](uint32_t other) {
    return Apart(base, third, other) || (settled && FurtherThan(base, third, other, kLeftOverGround, kLeftOverHeight));
  };
  const uint32_t second = PlayerOfUser(base, 1);
  if (!left(first) || (HeapPointer(second) && second != third && (HeldBack(base, second) || !left(second)))) {
    extra.cut_apart_since = {};
    return;
  }
  if (extra.cut_apart_since == HandClock::time_point{}) extra.cut_apart_since = now;
  if (now - extra.cut_apart_since < kApartFor || now - extra.cut_follow_sent < kCoopTeleportGap) return;
  extra.cut_follow_sent = now;
  // 29c., 29d.: for the other one too, who may stand just inside the leash; not while he waits for player 1 at the
  // level's real start (29b.).
  for (int other = 0; other < kExtras; ++other) {
    ExtraPlayer& each = g_extras[other];
    if (other == slot || (each.player && each.present && !each.resting && each.start_spawn_ticks.load() == 0)) {
      each.cut_followed = true;
    }
  }
  REXLOG_INFO("Extra players: a cutscene left player {} behind; asking to move him to player 1", kExtraPlayer[slot]);
  ssarecomp::RequestExtraToFirst(kExtraUser[slot]);
}
// 29c. The follow puts him where player 1 stands in the middle of the scene, and the scene may move player 1 on once more
// before it ends, less far than the leash. Kit run ssa_p4_openings_b (2026-12-24): after the opening of Level_032 player 3
// stood 25.7 away and 8 higher than player 1, player 4 beside him; nothing brought him over. So once, when a scene in
// which part 29 moved him has been over for kLeftOverAfter and players 1 and 2 are free: when he is more than
// kLeftOverGround or kLeftOverHeight from both, he goes to player 1 again. That is before anybody has walked off far.
// The co-op teleport (20.) waits its 3 s after that: beyond the leash both came in the same frame, and the teleport, which
// knows one place for everybody, put players 3 and 4 into each other (kit run ssa_p4_openings_c, 2026-12-24, Level_002).
constexpr auto kLeftOverAfter = std::chrono::milliseconds(500);

void AfterScene(uint8_t* base, int slot, uint32_t third, bool cut, HandClock::time_point now) {
  ExtraPlayer& extra = g_extras[slot];
  const uint32_t first = PlayerOfUser(base, 0), second = PlayerOfUser(base, 1);
  const auto here = [&](uint32_t player) { return HeapPointer(player) && player != third; };
  // In a scene, or somebody still held: later.
  if (cut || !here(first) || HeldBack(base, first) || HeldBack(base, third) || (here(second) && HeldBack(base, second)) ||
      !ssarecomp::ExtraMovesTaken(base)) {
    extra.cut_over_since = {};
    return;
  }
  if (extra.cut_over_since == HandClock::time_point{}) extra.cut_over_since = now;
  if (now - extra.cut_over_since < kLeftOverAfter) return;
  extra.cut_followed = false;
  extra.cut_over_since = {};
  if (!FurtherThan(base, third, first, kLeftOverGround, kLeftOverHeight)) return;
  if (here(second) && !FurtherThan(base, third, second, kLeftOverGround, kLeftOverHeight)) return;
  REXLOG_INFO("Extra players: the scene is over and player {} is not beside player 1; asking to move him there",
              kExtraPlayer[slot]);
  extra.coop_teleport_sent = now;
  extra.no_line_until = now + std::chrono::milliseconds(250);  // 14.
  ssarecomp::RequestExtraToFirst(kExtraUser[slot]);
}

// 29b. But not when the level's start spawned him (31.): he then stands at the level's real start, while a level's
// opening parks players 1/2 somewhere else and moves them to the start when it ends (or is skipped). Kit run lsreg
// (2026-12-10, Shattered Island): 1.8 s after the load player 3 stood at 90.0 -43.3 10.6, players 1/2 parked at 9.3
// 2.6 0.7; part 29 then "followed" him to player 1, where nothing holds him, and he fell to z -147 while the game moved
// players 1/2 to 87.6 -47.9 beside where he had stood. So after that spawn part 29 waits until player 1, not held,
// stands near him (the co-op teleport's own distance and height test). The wait also ends once play has run on for
// 5 s (no cutscene, player 1 not held: the opening is over, he may have walked off meanwhile, and a later cutscene
// gets the follow again; code review 2026-12-10), and 90 s after the spawn at the latest (an opening watched to its
// end, or a spawn that never brought him in). With no opening it ends at once.
constexpr auto kWaitForFirst = std::chrono::seconds(90);
constexpr auto kPlayedOn = std::chrono::seconds(5);

// Whether part 29 still waits for player 1 after the level start's spawn (29b.); ends the wait as said above.
bool WaitingForFirst(uint8_t* base, ExtraPlayer& extra, uint32_t third, bool cut, HandClock::time_point now) {
  const int64_t at = extra.start_spawn_ticks.load();
  if (at == 0) return false;
  const uint32_t first = PlayerOfUser(base, 0);
  const bool first_free = HeapPointer(first) && first != third && !HeldBack(base, first);
  if (!cut && first_free) {
    if (extra.start_played_since == HandClock::time_point{}) extra.start_played_since = now;
  } else {
    extra.start_played_since = {};
  }
  const bool done = now.time_since_epoch().count() - at >= HandClock::duration(kWaitForFirst).count() ||
                    (first_free && HeapPointer(third) && !Apart(base, third, first)) ||
                    (extra.start_played_since != HandClock::time_point{} && now - extra.start_played_since >= kPlayedOn);
  if (!done) return true;
  extra.start_spawn_ticks.store(0);
  extra.start_played_since = {};
  return false;
}

// 35. The level's start (31.) spawns players 3 and 4 by the game's one-place loop, which builds every player's matrix
// from the same spawn point (sub_8281EEA8 at 0x8281F0F8: sub_8213F118 on the spawn manager's +12/+20 each pass), so
// player 4 stood inside player 3 (kit run p4gate on fix/p4-spawn-spot, 2026-12-15, Shattered Island: both at 90.0
// -43.3 10.6 40 s after the load, CoL #183). Players 1 and 2 are left to the game. So for 3 minutes after that spawn,
// outside cutscenes and not held, an extra player who stands within 0.6 of player 1 or 2 (player 4 also of player 3)
// and within 1 in height for 1 s steps aside once (gather_hook.cpp: of eight spots 1.5 round his place the one
// farthest from the others, through the game's Lua like Gather). Only after a level's start: the check ends after 5 s
// of free play (kPlayedOn, as 29b.) without standing inside anyone, so players who walk into each other later are left
// alone (code review 2026-12-15: armed for the whole 3 minutes, a later meeting on a bridge moved him). A new level
// start's arm starts its own times (the frame hook sees the arm change: the spawn's thread may be another), and the
// check ends only the arm it saw (compare_exchange), so a fresh one written meanwhile stays.
constexpr auto kStackCheckFor = std::chrono::minutes(3);
constexpr auto kStackedFor = std::chrono::seconds(1);

bool Stacked(uint8_t* base, uint32_t a, uint32_t b) {
  const uint32_t ta = Word(base, a + 12), tb = Word(base, b + 12);
  if (!HeapPointer(ta) || !HeapPointer(tb)) return false;
  const float dx = WordFloat(base, tb + 52) - WordFloat(base, ta + 52);
  const float dy = WordFloat(base, tb + 56) - WordFloat(base, ta + 56);
  const float dz = WordFloat(base, tb + 60) - WordFloat(base, ta + 60);
  return dx * dx + dy * dy < 0.36f && std::fabs(dz) < 1.0f;
}

void StartStackCheck(uint8_t* base, int slot, uint32_t third, bool cut, HandClock::time_point now) {
  ExtraPlayer& extra = g_extras[slot];
  int64_t at = extra.stack_check_ticks.load();
  if (at != extra.stack_seen_arm) {
    extra.stack_seen_arm = at;
    extra.stacked_since = {};
    extra.stack_free_since = {};
  }
  if (at == 0) return;
  if (now.time_since_epoch().count() - at >= HandClock::duration(kStackCheckFor).count()) {
    extra.stack_check_ticks.compare_exchange_strong(at, 0);
    return;
  }
  const bool free = HeapPointer(third) && !cut && !HeldBack(base, third) && !InArena(base) && !InFrontEnd(base);
  bool stacked = false;
  if (free) {
    for (const uint32_t user : {0u, 1u, 3u}) {  // players 1, 2 and 3 (player 3 skips himself)
      if (user == kExtraUser[slot]) continue;
      const uint32_t other = PlayerOfUser(base, user);
      if (HeapPointer(other) && other != third && Stacked(base, third, other)) stacked = true;
    }
  }
  if (!stacked) {
    extra.stacked_since = {};
    if (!free) {
      extra.stack_free_since = {};
    } else {
      if (extra.stack_free_since == HandClock::time_point{}) extra.stack_free_since = now;
      if (now - extra.stack_free_since >= kPlayedOn) extra.stack_check_ticks.compare_exchange_strong(at, 0);
    }
    return;
  }
  extra.stack_free_since = {};
  if (extra.stacked_since == HandClock::time_point{}) extra.stacked_since = now;
  if (now - extra.stacked_since < kStackedFor) return;
  if (!extra.stack_check_ticks.compare_exchange_strong(at, 0)) return;  // a new level start's arm came meanwhile
  REXLOG_INFO("Extra players: player {} stands inside another player after the level's start; asking him to step aside",
              kExtraPlayer[slot]);
  ssarecomp::RequestExtraAside(kExtraUser[slot]);
}
}  // namespace

// ---- 48. Players 3 and 4 don't sink out of the level in a scene ------------------------------------------------------
// A scene holds players 1 and 2 with a dummy each (lux::CinemaCharacterDummy), which takes them out of the physics;
// nobody holds players 3 and 4. Mostly they simply stand where they are, but not where there is no floor under them. Kit
// run ssa_p4_catapult (2026-12-24, Empire of Ice): the level's start put both on its start point at -22.4 26.1 6.19, where
// everybody stands at 6.2 after the opening; through the whole opening they sank there at about 2.8 a second, to -180
// (slowly, for the scene takes their speed away again and again). Kit run ssa_p4_dragon (Dragon's Peak): beside player 1's
// place in a scene, from -107 to -147. Which of the two reasons it was in Empire of Ice, a start point a hair under the
// floor (players 1 and 2 never stand on it there: the opening has them) or a floor that isn't there yet, the log says now:
// - once somebody is lower than his place by kSunkAtStart (at a level's start) or kSunkInScene, he goes back to it, half
//   a unit higher. A start point lies up to 1.1 over the floor in the levels measured. If that was all, he stands now.
// - if he sinks again there is no floor: he is held there the way a ride holds him, but drawn (HoldStill, extra_seats.cpp),
//   until the scene is over and player 1 is free; then he goes to player 1, as after a ride. Out of the physics alone
//   (sub_82822688) was not enough: kit runs ssa_p4_openings_a and _b (2026-12-24, 26 levels) had three levels without a
//   floor there (003, 037 and 010b, there twice), and he fell on, faster every second although he was put back
//   twice a second (8.6, 17.6, 25.3 ... 83 under his place), out of the world: his own movement (+400, +408) still ran, and
//   with it his speed. The cinema flag (0x200 in +424) leaves it out and takes the speed away.
// - 010b also showed a scene that ended under a screen which takes no moves: he was let go and fell. So he is held on until
//   the move to player 1 will be made (ExtraMovesTaken).
// His place is where the level's start put him, or where he stood when the scene began; a step to the side or up, or
// somebody moving him (more than kMovedAtOnce in one frame), makes the new spot his place.
// Safe: only in a scene or in the wait after the level's start (29b.), only an extra player who has sunk already; players 1
// and 2 are never touched. A seat goes first and takes the hold over.
namespace {
constexpr float kSunkAtStart = 2.0f, kSunkInScene = 5.0f, kSunkWhileHeld = 0.5f, kMovedAtOnce = 3.0f;
constexpr auto kPutBackGap = std::chrono::milliseconds(500);     // the move comes with the next frame
constexpr auto kSceneOverFor = std::chrono::milliseconds(300);   // between two scenes he stays held
constexpr auto kHeldAfterScene = std::chrono::seconds(10);       // and at most so long for player 1
constexpr uint32_t kNodeInCinema = 8;

// This state begins anew; a player it held is let go where he is.
void ForgetFloor(PPCContext& __restrict ctx, uint8_t* base, int slot) {
  SceneFloorState& floor = g_extras[slot].floor;
  if (floor.held) {
    ssarecomp::guest::GuestCalls call(ctx, base);
    ssarecomp::EndHold(call, base, slot);
  }
  floor = {};
}

void SceneFloor(PPCContext& __restrict ctx, uint8_t* base, int slot, uint32_t third, bool cut, bool waiting,
                HandClock::time_point now) {
  ExtraPlayer& extra = g_extras[slot];
  SceneFloorState& floor = extra.floor;
  const uint32_t node = HeapPointer(third) ? Word(base, third + 12) : 0;
  if (!HeapPointer(node) || InArena(base) || InFrontEnd(base)) {
    ForgetFloor(ctx, base, slot);
    return;
  }
  if (ssarecomp::HasSeat(third)) {
    ssarecomp::guest::GuestCalls call(ctx, base);
    if (floor.object == third && ssarecomp::StillHeld(slot, third)) {
      ssarecomp::HoldStill(call, base, slot, third);
    } else {
      floor = {};
    }
    return;
  }
  const float at[3] = {WordFloat(base, node + 52), WordFloat(base, node + 56), WordFloat(base, node + 60)};
  const auto here = [&] {
    for (int k = 0; k < 3; ++k) floor.place[k] = at[k];
  };
  if (floor.object != third) {
    ForgetFloor(ctx, base, slot);
    floor.object = third;
    here();
    for (int k = 0; k < 3; ++k) floor.last[k] = at[k];
    if (waiting) {  // he has perhaps sunk already: the place the level's start gave him
      const float x = extra.start_place[0].load(), y = extra.start_place[1].load(), z = extra.start_place[2].load();
      if (std::hypot(at[0] - x, at[1] - y) < 1.0f && z > at[2]) {
        floor.place[2] = z;
        floor.start = true;
      }
    }
  }
  const float step = std::hypot(at[0] - floor.last[0], at[1] - floor.last[1], at[2] - floor.last[2]);
  for (int k = 0; k < 3; ++k) floor.last[k] = at[k];
  const uint32_t first = PlayerOfUser(base, 0);
  const uint32_t first_node = HeapPointer(first) && first != third ? Word(base, first + 12) : 0;
  const bool first_free =
      HeapPointer(first_node) && !HeldBack(base, first) && (Word(base, first_node + 96) & kNodeInCinema) == 0;
  if (!cut && !waiting) {
    if (!floor.held) {
      here();
      floor.start = false;
      floor.falls = 0;
      return;
    }
    if (floor.over_since == HandClock::time_point{}) floor.over_since = now;
    const auto over = now - floor.over_since;
    if (over >= kSceneOverFor && (first_free || over >= kHeldAfterScene) && ssarecomp::ExtraMovesTaken(base)) {
      REXLOG_INFO("Extra players: the scene is over, player {} is free again and goes to player 1", kExtraPlayer[slot]);
      ForgetFloor(ctx, base, slot);
      ssarecomp::RequestExtraToFirst(kExtraUser[slot]);
      return;
    }
  } else {
    floor.over_since = {};
  }
  if (step > kMovedAtOnce) {
    if (!floor.asked) {  // not by us
      here();
      floor.start = false;
      floor.falls = 0;
    }
    floor.asked = false;
  } else if (at[2] > floor.place[2] || std::hypot(at[0] - floor.place[0], at[1] - floor.place[1]) > 1.0f) {
    here();
  }
  const float sunk = floor.place[2] - at[2];
  const float allowed = floor.held ? kSunkWhileHeld : floor.start && !(first_free && !cut) ? kSunkAtStart : kSunkInScene;
  if (sunk > allowed && now - floor.asked_at >= kPutBackGap) {
    floor.asked_at = now;
    if (!floor.held && ++floor.falls >= 2) floor.held = true;
    floor.asked = sunk > kMovedAtOnce;  // the way back counts as a move then
    ssarecomp::RequestExtraToPlace(kExtraUser[slot], floor.place[0], floor.place[1],
                                   floor.place[2] + (floor.held ? 0.0f : 0.5f));
    REXLOG_INFO("Extra players: player {} sank {:.1f} under his place {:.1f} {:.1f} {:.1f} {}; {}", kExtraPlayer[slot], sunk,
                floor.place[0], floor.place[1], floor.place[2], floor.start ? "at the level's start" : "in a scene",
                floor.held ? "no floor there, held until the scene is over" : "back to it");
  }
  if (floor.held) {
    ssarecomp::guest::GuestCalls call(ctx, base);
    ssarecomp::HoldStill(call, base, slot, third);
  }
}
}  // namespace

REX_HOOK_RAW(sub_827EF120) {
  __imp__sub_827EF120(ctx, base);
  const auto now = HandClock::now();
  const bool cut = base[kInCinematic] != 0;
  for (int slot = 0; slot < kExtras; ++slot) {
    ExtraPlayer& extra = g_extras[slot];
    const uint32_t number = kExtraPlayer[slot];
    extra.coop_pending = false;
    if (!On() || !extra.player || extra.resting) {
      extra.cut_apart_since = {};  // 29.: his 0.5 s start anew once he is back
      extra.cut_followed = false;  // 29c.
      ForgetFloor(ctx, base, slot);  // 48.
      continue;
    }
    if (!cut) extra.cut_first_since = {};  // 29d.
    // A scene of the game's walks him along (scene_players_hook.cpp): nothing to bring over and no floor to miss.
    if (ssarecomp::InScenePlace(base, slot)) {
      extra.cut_apart_since = {};
      extra.cut_over_since = {};
      extra.apart_since = {};
      continue;
    }
    // 48., from his first frame in the level on: he sinks at once.
    SceneFloor(ctx, base, slot, PlayerOfUser(base, kExtraUser[slot]), cut, extra.start_spawn_ticks.load() != 0, now);
    if (!extra.present || now - extra.present_since < kThirdSettle) {
      extra.cut_apart_since = {};
      continue;
    }
    const uint32_t third = PlayerOfUser(base, kExtraUser[slot]);
    const bool waiting = WaitingForFirst(base, extra, third, cut, now);  // 29b.
    // In the cannon or on a ride (extra_seats.cpp): he is held where he is, however far the ride takes player 1, and is
    // brought to him at its end. The teleport's state would take him out of the hold.
    if (ssarecomp::HasSeat(third)) {
      extra.cut_apart_since = {};
      extra.apart_since = {};
      continue;
    }
    if (HeapPointer(third) && cut && !waiting) {
      CutsceneFollow(base, slot, third, now);  // 29.
    } else {
      extra.cut_apart_since = {};
    }
    if (extra.cut_followed && !extra.floor.held && HeapPointer(third)) AfterScene(base, slot, third, cut, now);  // 29c.
    StartStackCheck(base, slot, third, cut, now);  // 35.
    if (!HeapPointer(third) || cut || base[kHudPlayersHidden] != 0 || InArena(base) ||
        InFrontEnd(base) || HeldBack(base, third) || extra.floor.held) {
      extra.apart_since = {};
      continue;
    }
    int others = 0;
    bool apart = true;
    for (const uint32_t user : {0u, 1u}) {
      const uint32_t other = PlayerOfUser(base, user);
      if (!HeapPointer(other) || other == third) continue;
      ++others;
      if (HeldBack(base, other) || !Apart(base, third, other)) apart = false;
    }
    if (others == 0 || !apart) {
      extra.apart_since = {};
      continue;
    }
    if (extra.apart_since == HandClock::time_point{}) extra.apart_since = now;
    if (!MayCoopTeleport(base, third) || !CoopStateAllows(ctx, base)) continue;
    extra.coop_pending = true;
    if (now - extra.apart_since < kApartFor || now - extra.coop_teleport_sent < kCoopTeleportGap) continue;
    extra.coop_teleport_sent = now;
    REXLOG_INFO("Extra players: player {} got away from the others; the game's co-op teleport brings him over", number);
    ctx.r3.u64 = third;
    ctx.r4.u64 = kCoopTeleportState;
    ctx.r5.u64 = 0;
    ctx.r6.u64 = 1;
    sub_82205E20(ctx, base);
  }
}

// ---- 49. A place of his own after the co-op teleport -----------------------------------------------------------------
// The co-op teleport (20.) ends in the state StateWaitJoin (vtable 0x820B41B4: enter sub_826DEE58, update sub_826DFBD8 at
// +24, done sub_826DE3E8 at +40, which reads its byte +289). Its update looks for the place, one try a frame, around the
// other player: the first of players 1 and 2 who isn't himself, so player 1 for players 2, 3 and 4. It waits while that one
// jumps or is held, takes a respawn point when he stands near one (+276 on the ground, +280 in height; sub_827EC090), and
// else goes round him: 5 units (0x820A5E40 + 300) from him at the angle +284, which starts at 0 and grows by 10 degrees
// (+ 1364) a try. A place counts when nothing is in the way from him to it (the game's ray sub_82847AC8 with a radius of
// 0.5) and there is floor under it, at most 3.8 lower (the ray straight down); in the first turn that floor also has to
// pass sub_826E9490's check for his figure. sub_826EA740 puts him there and +289 becomes 1. Whether somebody stands there
// already it doesn't ask: with two players nobody can. Players 3 and 4 were sent in the same frame and both got the first
// angle, 4.7 from player 1 (kit run ssa_p4_cannon4, 2026-12-24, both at -112.9 131.7).
// So with an extra player in the game: when the update has found a place and somebody stands within kRoom of it, the found
// byte goes back to 0 and the angle one step on, and the game's own next try, with its own tests, comes in the next frame;
// for those tries the respawn point is left out (its distance made negative during the call), as it is one place. A later
// place also has to be as high as the first one (kSameHeight). If the turn ends without one, he goes back to the first
// angle and stays there: then it is as before, about a second later at the most (35 frames).
// Safe: he is hidden and held in this state, and every place is one the game itself found and put him on; no place is made
// up here. The done byte is only read after the update (sub_826EE790 calls +24, then the ways out of the state). The state
// that puts him on a place kept from before (+288) is left alone. Without players 3 and 4 the update runs as it is.
// Found by reading sub_826DFBD8 (2026-12-24).
extern "C" void __imp__sub_826DFBD8(PPCContext& __restrict ctx, uint8_t* base);
namespace {
constexpr float kRoom = 2.0f;        // the neighbours on the circle that far apart: 30 degrees, 2.6
constexpr float kRoomHeight = 3.0f;  // somebody a floor higher or lower doesn't stand there
constexpr float kSameHeight = 1.0f;
constexpr auto kSpotForgotten = std::chrono::seconds(5);  // a search that never ended (a level change)

struct JoinSpot {
  HandClock::time_point seen{};
  int tries = 0;        // places found and left again
  bool take = false;    // the turn is over: whatever is found now stands
  float angle = 0;      // the first place's
  float height = 0;
};
JoinSpot g_join_spots[4];  // by user

// Another player within kRoom of a place. One who is still looking himself doesn't count: the game puts him on every place
// it tries, so he only seems to stand there. With player 2 beside the first place, players 3 and 4 both looked on in the
// same frames, 10 degrees (0.9) apart, and each found every place taken by the other, all the way round; then both went back to
// the first one, inside each other (kit run ssa_p4_teleport, 2026-12-24, beside the cannon in Level_021). The first to find
// a place stands on it from then on and the other goes on from there.
constexpr auto kStillLooking = std::chrono::milliseconds(250);  // a try comes every frame

bool PlaceTaken(uint8_t* base, uint32_t player, float x, float y, float z) {
  const auto now = HandClock::now();
  for (const uint32_t user : {0u, 1u, 2u, 3u}) {
    const JoinSpot& his = g_join_spots[user];
    if (his.tries && !his.take && now - his.seen < kStillLooking) continue;
    const uint32_t other = PlayerOfUser(base, user);
    const uint32_t node = HeapPointer(other) && other != player ? Word(base, other + 12) : 0;
    if (!HeapPointer(node)) continue;
    if (std::hypot(WordFloat(base, node + 52) - x, WordFloat(base, node + 56) - y) < kRoom &&
        std::fabs(WordFloat(base, node + 60) - z) < kRoomHeight) {
      return true;
    }
  }
  return false;
}
}  // namespace

REX_HOOK_RAW(sub_826DFBD8) {
  using ssarecomp::guest::Store;
  using ssarecomp::guest::StoreF;
  const uint32_t state = ctx.r3.u32, machine = ctx.r5.u32;  // r5: the player's state machine (his +400)
  uint32_t user = 4, player = 0;
  if (On() && AnyExtraPlaying() && HeapPointer(state) && base[state + 288] == 0 && base[state + 289] == 0) {
    for (uint32_t u = 0; u < 4 && user == 4; ++u) {
      const uint32_t object = PlayerOfUser(base, u);
      if (HeapPointer(object) && Word(base, object + 400) == machine) user = u, player = object;
    }
  }
  const uint32_t data = player ? Word(base, player + 408) : 0;
  const uint32_t node = HeapPointer(data) ? Word(base, data + 32) : 0;  // what sub_826EA740 writes his place to
  if (!HeapPointer(node)) {
    __imp__sub_826DFBD8(ctx, base);
    return;
  }
  const float turn = WordFloat(base, kCoopConstants + 128), step = WordFloat(base, kCoopConstants + 1364);
  const uint32_t number = user == 3 ? 3 : user == 2 ? 4 : user + 1;
  JoinSpot& spot = g_join_spots[user];
  const auto now = HandClock::now();
  // The state's start sets the angle to 0; a search of ours is past it, unless it ended at the first place.
  if (now - spot.seen > kSpotForgotten || (!spot.take && WordFloat(base, state + 284) == 0.0f)) spot = {};
  spot.seen = now;
  if (spot.tries && !spot.take && WordFloat(base, state + 284) > turn - step / 2) {
    spot.take = true;
    StoreF(base, state + 284, spot.angle);
    REXLOG_INFO("Extra players: no free place for player {} around the other one; he goes where the game puts him", number);
  }
  const bool again = spot.tries && !spot.take;
  const uint32_t near_point = Word(base, state + 276);
  if (again) StoreF(base, state + 276, -1.0f);
  __imp__sub_826DFBD8(ctx, base);
  if (again) Store(base, state + 276, near_point);
  if (base[state + 289] == 0) return;  // nothing found in this try
  const float x = WordFloat(base, node + 52), y = WordFloat(base, node + 56), z = WordFloat(base, node + 60);
  const float angle = WordFloat(base, state + 284);
  const bool good = !PlaceTaken(base, player, x, y, z) && (!spot.tries || std::fabs(z - spot.height) <= kSameHeight);
  // Past the first turn the game takes any floor, without that check: nothing to choose there.
  if (good || spot.take || (!spot.tries && angle > turn - step / 2)) {
    if (good && spot.tries) {
      REXLOG_INFO("Extra players: somebody stood where player {} would arrive; the game's {}. place, {:.1f} {:.1f} {:.1f}, "
                  "is free", number, spot.tries + 1, x, y, z);
    }
    spot = {};
    return;
  }
  if (!spot.tries) spot.angle = angle, spot.height = z;
  ++spot.tries;
  base[state + 289] = 0;
  StoreF(base, state + 284, angle + step);
}

// ---- 22. Player 3's panel from the game's own HUD ---------------------------------------------------------------
// The owner's wish (2026-12-08: "obv from the game, would look much more natural"): player 3's panel is one of the
// game's own HUD, above player 1's, in place of the lib's drawn one (which keeps only his ring badge). Found 2026-12-08
// (research/p3-hud-from-game.md):
// - The UI system (0x82C590B0, from sub_8220CB68) keeps nine scene records at +368 + 4 * id. The HUD (UIHUDMenu at
//   0x82C577B4, vtable 0x820B851C) is menu 0 with record 0. The UI pass sub_826828C0 (main thread) calls
//   sub_826807F0(record) for each record with +5 set; it calls sub_82680460(page) for each page with +37 set, which
//   draws the page's items with sub_82255C78(item, page): item +768 (its matrix, rows) times the page's matrix at +48
//   when page +43 is set. The render thread reads the items later, so one item can't show two players in one frame
//   (refilling the HUD for player 3 between two draws crashed the render thread at once).
// - So a second HUD with items of its own. The scene loader sub_82684878(ui, id, flag) makes the record of each UI file
//   whose id (sub_828793E0, the call returning to 0x8268495C) is that id; the HUD's file has id 0. Record 8 is free
//   (the frame and the draw walk all nine). A second UIHUDMenu is built in a block of ours: its constructor
//   sub_826898F8 calls the base sub_82688FA8(this, menu id 0) and binds 43 pages (sub_8267A538(ui, slot, hash, record
//   0)) and 186 items (sub_8267A4C0, same arguments): each 0 there becomes 8. Then the loader with id 8 reads the HUD's
//   file as id 8. The binds ran before the load and found nothing, so they are noted and resolved after it
//   (sub_82678188 finds a page, sub_82678120 an item: 201 of 229, the HUD's own misses the same ones). Built once, at
//   the first HUD update with player 3 in the world and the game running (kGameState 2: no level load, whose loading
//   thread walks the same UI lists), on the main thread like the game's own menus.
// - Each frame after the HUD's own update (sub_826D4788, from 0x826B8ADC) the second's runs while player 3 is in the
//   world, with users 3/4 read for 0/1 (RemapScope, 14.) and the name's player index +3 (sub_827F24D8: player 3's name
//   is index 3, index 2 the companion's scratch; +2 copied a name without an end). Record 8 takes record 0's byte flags
//   +4..+8 every frame (the record constructor sub_82682E10 sets them 0, 0, 0, 0, 1; +5 is "drawn", and with them
//   record 8 hides in talks and cutscenes as the HUD does; +12 on is the record's own list heads).
// - Record 8 draws player 3's page (HUDpage_P1, panel 0) and player 4's (HUDpage_P2, panel 1), each only while he is
//   there or rests (18.: removed after his death animation, so the panel stays on its last frame, the bar at 0), moved
//   to its place in the row (kRowIn) with its page matrix during that draw; items below the screen stay out (the join prompt the
//   game parks there would slide into view).
// - Record 8 stayed the same through kit runs over many level changes (2026-12-08, one build each run); should it ever
//   change, the second HUD is dropped and the lib's panel comes back rather than writing into a freed record.
// - The combo text (items P1_Combo and P2_Combo, shown at x -250 / 250, y -90) has its place right above its panel, where
//   player 3's and 4's stood until the row (kRowOut): player 2's "Combo!" looked like player 4's (the owner, 2026-12-16).
//   In the row every text has that place of its own. Its matrix has 2.0 as the position row's w (item +828; measured, the
//   others' moves fit a 1.0), so a page's move counts twice for it: each move is divided by it.
// - A magic item's circle (item ItemPlane, a picture of the item with its time running out around it) stands at the bottom
//   in the middle, (0, -148) and 88 wide: right where the row has players 3 and 4. It moves up above the row.
// - The join line (40.) is the HUD's own too. Each player page holds an item with the text "Press A to join"
//   (P1_JoinMSG / P2_JoinMSG, text key PreesJoinMSG) and the plate behind it (HintsMessageBox03 / 02), parked below the
//   screen; sub_82690F58(HUD, one, two) starts the
//   page animations Show_JoinMSG and Hide_JoinMSG on the pages +704 / +708, that is how player 2's line comes. The same
//   animations run here on the second HUD's pages; while the player isn't in, only those two of his page are drawn. Its
//   text object is at item +432 (a name hash, its buffer of 2048 bytes at +4): sub_8267B808(text, 0) takes the key
//   away and sub_82679C78(text, string) copies a string in, as sub_826D2070 does for the players' names. Colours and
//   button pictures (&COLOR, &ICON) are expanded before that by sub_82860FC8, as for every text of the game's table
//   (sub_82861060): it returns a new buffer of 2048 bytes from the pool 0x82BB5488, sub_82132CC0(pool, buffer) gives
//   it back (sub_82158E08 does so when it can't keep one). The string is
//   the game's "Player 3" / "Player 4" (GAMESAVE_PLAYER_3_TITLE, ..4..) in the yellow of its other player lines and the
//   line itself, so it has the game's language, font and button picture. Found 2026-12-24 in hudmenu.lxb's names and with
//   the items read from a running game (kit/ssa_hud_item.py).
// If the second HUD can't be made, the lib's panel stays.
namespace {
constexpr uint32_t kUiSystem = 0x82C590B0u;
constexpr uint32_t kHudMenu = 0x82C577B4u;
constexpr uint32_t kSecondRecord = 8;
bool PanelRow();
constexpr uint32_t kPageP1 = 0x7F5A7357u;   // crc32("HUDpage_P1"), a page's name hash at +0x20
constexpr uint32_t kPageP2 = 0xE65322EDu;   // crc32("HUDpage_P2"): player 2's page, player 4's on the second HUD
// An extra player whose page the second HUD draws: there, or resting (18.: his panel stays on its last frame).
bool PageShown(int slot) { return g_extras[slot].present || g_extras[slot].resting; }
constexpr float kSecondHudRise = 76.0f;     // layout units (480 high, y up): the join line, just above player 1's panel
constexpr uint32_t kComboItems[2] = {0x7517D038u, 0x44FFCAA5u};  // crc32("P1_Combo"), crc32("P2_Combo")
// All panels in one row at the bottom while player 3 or 4 is there (auraoflucario991's idea, the owner 2026-12-24),
// instead of two stacked, whose "Combo!" had no place of its own: players 1 and 2 go outwards, 3 and 4 stand inside of
// them. Layout units (853 wide at 16:9; a panel with its element sign is about 187 wide and starts 91 from the edge), so
// 42 stay free at each edge and about 13 in the middle.
constexpr float kRowOut = 49.0f, kRowIn = 142.0f;
// The circle is four items: the plane the item's model turns on and the dark disc behind it, moved here, and the ring with
// the time left and the ring under it (Y_Bar_02, Y_Bar_BG_02), whose place the game sets anew every frame: sub_8269E3A0
// below. An item's name hash is at +0x18.
struct MagicItemPart {
  uint32_t name;
  float place;  // its middle in the layout, y of the item's matrix at +820
};
constexpr MagicItemPart kMagicItemParts[] = {{0x1796B4C7u, -148.0f},   // crc32("ItemPlane")
                                             {0x1DC49704u, -389.3f}};  // "MagicItemBgl"
uint32_t g_circle_items[std::size(kMagicItemParts)] = {};
constexpr float kMagicItemRise = 90.0f;             // its lower edge from -192 to -102, a panel's names end at -113
// The item is one with the layout's sorted rendering, drawn past the pages, so its own place changes and not a page's.
void PlaceMagicItemPart(uint8_t* base, uint32_t item, const MagicItemPart& part, bool row) {
  if (!HeapPointer(item) || Word(base, item + 0x18) != part.name) return;
  uint8_t* const at = base + item + 820;
  const float y = rex::memory::load_and_swap<float>(at);
  const float wanted = row ? part.place + kMagicItemRise : part.place;
  const float other = row ? part.place : part.place + kMagicItemRise;
  static int told = 0;
  if (std::abs(y - other) > 1.0f) return;  // there already, or somewhere the layout never puts it
  rex::memory::store_and_swap<float>(at, wanted);
  rex::memory::store_and_swap<float>(at - 64, wanted);  // the layout's own matrix, 0x40 in front, had the same place
  if (told++ < 16) REXLOG_INFO("Extra players: the magic item's circle, {:08X}, goes from {:.0f} to {:.0f}", part.name, y, wanted);
}
// The line that asks a player in: its page and the line itself both move, so it goes twice as far as a panel. Measured in
// two runs at 1600x900: 142 laid it over player 3's panel (left edge at 555), 10 over player 2's (1048); the free place is
// between 790 and 1175, the line is 365 wide.
constexpr float kRowJoinIn = 76.0f;
constexpr float kScreenBottom = -250.0f;    // below this an item is off the screen (the screen ends at -240)
constexpr uint32_t kRecordFlags = 4, kRecordFlagCount = 5;  // a record's byte flags +4..+8
constexpr uint32_t kExtraPage[kExtras] = {704, 708};  // a HUD's HUDpage_P1 / _P2: players 3 and 4's on the second one
uint32_t g_hud2 = 0;                        // the second UIHUDMenu, 0 until made
uint32_t g_hud2_record = 0;                 // its record (UI record 8) as loaded
bool g_hud2_failed = false;
// Set when the second HUD is dropped (its record changed): record 8 is then never drawn, so a record left there can't
// show every page of a HUD over the game's own (code review 2026-12-09; the game itself doesn't use id 8).
bool g_hud2_dropped = false;
thread_local bool g_hud2_building = false;  // its constructor and load run on this thread
thread_local bool g_hud2_names = false;     // its update runs: sub_827F24D8's player index +3
thread_local bool g_hud2_drawing = false;   // record 8 is drawn on this thread
struct Hud2Bind {
  uint32_t slot, hash;
  bool item;
};
std::vector<Hud2Bind> g_hud2_binds;

uint32_t g_combo_record = 0;                // the HUD's own record the first two items below were found in
uint32_t g_combo_items[2][2] = {};          // P1_Combo and P2_Combo of the HUD's own record and of the second HUD's

uint32_t UiRecord(uint8_t* base, uint32_t id) { return Word(base, kUiSystem + 368 + 4 * id); }
bool GameHudForThird() { return g_hud2 != 0; }

constexpr uint32_t kJoinItems[kExtras] = {0xB8BC1D46u, 0x81312183u};  // crc32("P1_JoinMSG"), crc32("P2_JoinMSG")
constexpr uint32_t kJoinPlates[kExtras] = {0xE747AA35u, 0x90409AA3u};  // crc32("HintsMessageBox03"), crc32("..02")
constexpr float kJoinPlateWider = 1.2f, kJoinPlateHigher = 1.3f;      // two lines on a plate made for one
constexpr uint32_t kJoinShowAnim = 0xB561EFE6u;                       // crc32("Show_JoinMSG")
constexpr uint32_t kJoinHideAnim = 0x73B3E8D4u;                       // crc32("Hide_JoinMSG")
constexpr uint32_t kItemText = 432;                                   // an item's text object
struct JoinShown {
  uint32_t record = 0, item = 0, plate = 0;  // the second HUD's record the two items were found in
  JoinSign sign = JoinSign::kNone;
  HandClock::time_point hidden_at{};  // its way out is still drawn for a second
};
JoinShown g_join_shown[kExtras];
thread_local const JoinShown* g_hud2_only = nullptr;  // record 8's page is drawn with this line's items only
bool JoinWished(int slot) {
  return g_join_wish[slot].sign != JoinSign::kNone &&
         HandClock::now() - g_join_wish[slot].at < std::chrono::milliseconds(300);
}
// (Its last wish counts as well: the HUD's update, which takes the line away, can stop before it did.)
bool JoinSignDrawn(int slot) {
  const JoinShown& s = g_join_shown[slot];
  const auto now = HandClock::now();
  if (!s.item) return false;
  if (s.sign != JoinSign::kNone) return now - g_join_wish[slot].at < std::chrono::milliseconds(1300);
  return now - s.hidden_at < std::chrono::milliseconds(1000);
}
bool GameHudWorks(int slot) {
  const JoinShown& s = g_join_shown[slot];
  return !g_hud2_failed && !(g_hud2_record != 0 && s.record == g_hud2_record && !s.item);
}
}  // namespace

extern "C" void sub_826898F8(PPCContext& __restrict ctx, uint8_t* base);  // UIHUDMenu's constructor (this)
extern "C" void sub_82684878(PPCContext& __restrict ctx, uint8_t* base);  // the scene loader (ui, id, flag)
extern "C" void sub_82678188(PPCContext& __restrict ctx, uint8_t* base);  // a record's page by name hash (record, hash)
extern "C" void sub_82678120(PPCContext& __restrict ctx, uint8_t* base);  // a record's item by name hash (record, hash)
extern "C" void sub_826D4788(PPCContext& __restrict ctx, uint8_t* base);  // UIHUDMenu's update (this, f1 = dt)

extern "C" void __imp__sub_82688FA8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82688FA8) {
  if (g_hud2_building && ctx.r4.u32 == 0) ctx.r4.u64 = kSecondRecord;
  __imp__sub_82688FA8(ctx, base);
}
extern "C" void __imp__sub_8267A538(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_8267A538) {
  if (g_hud2_building && ctx.r6.u32 == 0) {
    ctx.r6.u64 = kSecondRecord;
    g_hud2_binds.push_back({ctx.r4.u32, ctx.r5.u32, false});
  }
  __imp__sub_8267A538(ctx, base);
}
extern "C" void __imp__sub_8267A4C0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_8267A4C0) {
  if (g_hud2_building && ctx.r6.u32 == 0) {
    ctx.r6.u64 = kSecondRecord;
    g_hud2_binds.push_back({ctx.r4.u32, ctx.r5.u32, true});
  }
  __imp__sub_8267A4C0(ctx, base);
}
extern "C" void __imp__sub_828793E0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_828793E0) {
  const uint64_t lr = ctx.lr;
  __imp__sub_828793E0(ctx, base);
  if (g_hud2_building && lr == 0x8268495Cu && ctx.r3.u32 == 0) ctx.r3.u64 = kSecondRecord;
}
extern "C" void __imp__sub_827F24D8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827F24D8) {
  OwnerPadToIndex(ctx);  // 16.: the menu owner's pad -> player 4's index (two of its callers)
  if (g_hud2_names && ctx.r4.u32 < 2) ctx.r4.u64 = ctx.r4.u32 + 3;
  __imp__sub_827F24D8(ctx, base);
}

namespace {
// The second HUD, once: built, its record loaded, its binds resolved. False if any of it failed (logged once).
bool BuildSecondHud(PPCContext& ctx, uint8_t* base) {
  const uint32_t record0 = UiRecord(base, 0);
  if (!HeapPointer(record0)) return false;  // not yet: tried again at the next update
  if (UiRecord(base, kSecondRecord) != 0) {
    REXLOG_WARN("Extra players: UI record {} is taken; player 3 keeps the drawn panel", kSecondRecord);
    g_hud2_failed = true;
    return false;
  }
  static uint32_t block = 0;
  const uint32_t hud2 = LazyBlock(block, 4096);
  if (!hud2) {
    g_hud2_failed = true;
    return false;
  }
  g_hud2_binds.clear();
  g_hud2_building = true;
  ctx.r3.u64 = hud2;
  sub_826898F8(ctx, base);
  ctx.r3.u64 = kUiSystem;
  ctx.r4.u64 = kSecondRecord;
  ctx.r5.u64 = 0;
  sub_82684878(ctx, base);
  g_hud2_building = false;
  const uint32_t record = UiRecord(base, kSecondRecord);
  if (!HeapPointer(record)) {
    REXLOG_WARN("Extra players: the HUD's second scene didn't load; player 3 keeps the drawn panel");
    g_hud2_failed = true;
    return false;
  }
  rex::memory::store_and_swap<uint32_t>(base + hud2 + 44, record);  // its scene, as the base constructor would have
  int found = 0;
  for (const Hud2Bind& b : g_hud2_binds) {
    ctx.r3.u64 = record;
    ctx.r4.u64 = b.hash;
    if (b.item)
      sub_82678120(ctx, base);
    else
      sub_82678188(ctx, base);
    rex::memory::store_and_swap<uint32_t>(base + b.slot, ctx.r3.u32);
    if (ctx.r3.u32) ++found;
  }
  std::memcpy(base + record + kRecordFlags, base + record0 + kRecordFlags, kRecordFlagCount);
  REXLOG_INFO("Extra players: the extra players' panels from the game's HUD (record {}, {} of {} parts found)",
              kSecondRecord,
              found, g_hud2_binds.size());
  g_hud2_binds.clear();
  g_hud2_record = record;
  g_hud2 = hud2;
  return true;
}
}  // namespace

// The combo text: an attack's state with its byte +565 set (the last hit of a combo) starts animation 73DE3B35 on the
// panel of the player whose character it is, sub_828BCB88 at 0x828BCEC4: player 1's page, else player 2's, else none, so
// a combo of player 3 or 4 showed nothing (the owner asked, 2026-12-16; Stealth Elf as player 4). This hook right after
// the byte's load only notes whose combo it was; the HUD's update below starts the same animation on his page of the
// second HUD.
namespace {
constexpr uint32_t kComboAnim = 0x73DE3B35u;
std::atomic<bool> g_combo_shown[kExtras] = {};
}  // namespace
void ExtraPlayersCombo(PPCRegister& last_hit, PPCRegister& character) {
  if ((last_hit.u32 & 0xFFu) == 0 || !On() || character.u32 == 0) return;
  // By the player list, as the game's own two lookups: other characters run this state too, and the companion's
  // control component may answer with player 4's user (code review 2026-12-17).
  uint8_t* base = Base();
  for (int slot = 0; slot < kExtras; ++slot) {
    if (PlayerOfUser(base, kExtraUser[slot]) == character.u32) g_combo_shown[slot] = true;
  }
}

extern "C" void sub_8267E1A0(PPCContext& __restrict ctx, uint8_t* base);  // a page's animation (page, hash, 0, 0)
extern "C" void sub_8267B808(PPCContext& __restrict ctx, uint8_t* base);  // a text object's key (text, hash or 0)
extern "C" void sub_82679C78(PPCContext& __restrict ctx, uint8_t* base);  // a text object's own string (text, string)
extern "C" void sub_82860FC8(PPCContext& __restrict ctx, uint8_t* base);  // expands a text's markup (text): a new buffer
extern "C" void sub_82132CC0(PPCContext& __restrict ctx, uint8_t* base);  // gives a buffer back (pool, buffer)

namespace {
// GameText's words for the game's own text drawing. The Russian import's table for our menus is real Cyrillic; the
// game's font has those letters at U+00C0..U+00FF (docs/game/russian-language-import.md).
std::string ForGameFont(const std::string& text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    const uint8_t a = uint8_t(text[i]);
    const uint8_t b = i + 1 < text.size() ? uint8_t(text[i + 1]) : 0;
    if ((a != 0xD0 && a != 0xD1) || (b & 0xC0) != 0x80) {
      out += char(a);
      continue;
    }
    const uint32_t letter = (uint32_t(a & 0x1F) << 6) | (b & 0x3F);
    ++i;
    const uint32_t shown = letter == 0x401                       ? 0xA8
                           : letter == 0x451                     ? 0xB8
                           : letter >= 0x410 && letter <= 0x44F ? letter - 0x410 + 0xC0
                                                                : '?';
    if (shown >= 0x80) out += char(0xC0 | (shown >> 6));
    out += shown >= 0x80 ? char(0x80 | (shown & 0x3F)) : char(shown);
  }
  return out;
}

// The words of a player's join line, in the game's language and its markup.
std::string JoinWords(int slot, JoinSign sign) {
  const std::string number = std::to_string(kExtraPlayer[slot]);
  const std::string who = ssarecomp::GameText("GAMESAVE_PLAYER_" + number + "_TITLE").value_or("Player " + number);
  std::string what;
  if (sign == JoinSign::kPlace) {
    // "<yellow>Player 1:<white>\n Please put a Skylander\n on the Portal of Power.": what follows the name.
    what = ssarecomp::GameText("PlaceChampion1").value_or("");
    const size_t colour = what.rfind("&COLOR(");
    const size_t end = colour == std::string::npos ? std::string::npos : what.find(')', colour);
    what = end == std::string::npos ? "Please put a Skylander on the Portal of Power." : what.substr(end + 1);
    while (!what.empty() && (what.front() == '\n' || what.front() == ' ')) what.erase(0, 1);
  } else {
    what = ssarecomp::GameText("PreesJoinMSG").value_or("Press &ICON(0,ICON_ENTER) to join");
  }
  if (sign == JoinSign::kPlace) return ForGameFont(what);  // two lines already, as many as the plate holds
  return ForGameFont("&COLOR(255,255,0)" + who + ":&COLOR(255,255,255)\n" + what);
}

// The second HUD's join lines as JoinLines (40.) wants them; once a frame after the HUD's own update.
void UpdateJoinSigns(PPCContext& ctx, uint8_t* base) {
  for (int slot = 0; slot < kExtras; ++slot) {
    JoinShown& shown = g_join_shown[slot];
    if (shown.record != g_hud2_record) {
      shown = JoinShown{};
      ctx.r3.u64 = g_hud2_record;
      ctx.r4.u64 = kJoinItems[slot];
      sub_82678120(ctx, base);
      shown.record = g_hud2_record;
      shown.item = HeapPointer(ctx.r3.u32) ? ctx.r3.u32 : 0;
      ctx.r3.u64 = g_hud2_record;
      ctx.r4.u64 = kJoinPlates[slot];
      sub_82678120(ctx, base);
      shown.plate = HeapPointer(ctx.r3.u32) ? ctx.r3.u32 : 0;
      REXLOG_INFO("Extra players: player {}'s join line is the HUD's item {:08X} on {:08X}", kExtraPlayer[slot],
                  shown.item, shown.plate);
    }
    const JoinSign want = JoinWished(slot) ? g_join_wish[slot].sign : JoinSign::kNone;
    if (!shown.item || want == shown.sign) continue;
    // The second HUD sits in a LazyBlock below the heap, where Word() reads 0: read it directly (as the combo's page).
    const uint32_t page = rex::memory::load_and_swap<uint32_t>(base + g_hud2 + kExtraPage[slot]);
    if (!HeapPointer(page)) continue;
    if (want != JoinSign::kNone) {
      static uint32_t block = 0;
      constexpr uint32_t kSize = 1024;  // half of the text object's own buffer
      const uint32_t text = LazyBlock(block, kSize);
      if (!text) continue;
      const std::string words = JoinWords(slot, want);
      const size_t length = std::min<size_t>(words.size(), kSize - 1);
      std::memcpy(base + text, words.data(), length);
      base[text + length] = 0;
      ctx.r3.u64 = shown.item + kItemText;
      ctx.r4.u64 = 0;
      sub_8267B808(ctx, base);
      ctx.r3.u64 = text;
      sub_82860FC8(ctx, base);
      const uint32_t expanded = ctx.r3.u32;
      if (!expanded) continue;  // no memory: tried again next frame
      ctx.r3.u64 = shown.item + kItemText;
      ctx.r4.u64 = expanded;
      sub_82679C78(ctx, base);
      constexpr uint32_t kTextPool = 0x82BB5488;
      ctx.r3.u64 = kTextPool;
      ctx.r4.u64 = expanded;
      sub_82132CC0(ctx, base);
    }
    if (want == JoinSign::kNone || shown.sign == JoinSign::kNone) {
      ctx.r3.u64 = page;
      ctx.r4.u64 = want == JoinSign::kNone ? kJoinHideAnim : kJoinShowAnim;
      ctx.r5.u64 = 0;
      ctx.r6.u64 = 0;
      sub_8267E1A0(ctx, base);
    }
    if (want == JoinSign::kNone) shown.hidden_at = HandClock::now();
    shown.sign = want;
  }
}
}  // namespace
extern "C" void __imp__sub_826D4788(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_826D4788) {
  const uint32_t hud = ctx.r3.u32;
  const double dt = ctx.f1.f64;
  __imp__sub_826D4788(ctx, base);
  if (hud != kHudMenu || g_hud2_failed || !On()) return;
  // A combo noted for a player who went away since (his last hit, then out of health): not when he comes back.
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].present) g_combo_shown[slot] = false;
  }
  // Built once an extra player is there or can join, in play.
  if (!g_hud2 && ((!g_extras[0].present && !g_extras[1].present && !JoinWished(0) && !JoinWished(1)) ||
                  Word(base, kGameState) != 2))
    return;
  const uint64_t r3 = ctx.r3.u64;
  const double f1 = ctx.f1.f64;
  if (g_hud2 && UiRecord(base, kSecondRecord) != g_hud2_record) {
    REXLOG_WARN("Extra players: the HUD's second scene went away; players 3 and 4 get the drawn panels again");
    g_hud2 = 0;
    g_hud2_failed = true;
    g_hud2_dropped = true;
  } else if (g_hud2 || BuildSecondHud(ctx, base)) {
    const uint32_t record0 = UiRecord(base, 0);
    if (HeapPointer(record0)) {
      std::memcpy(base + g_hud2_record + kRecordFlags, base + record0 + kRecordFlags, kRecordFlagCount);
      if (record0 != g_combo_record) {
        for (int hud = 0; hud < 2; ++hud) {
          for (int panel = 0; panel < 2; ++panel) {
            ctx.r3.u64 = hud ? g_hud2_record : record0;
            ctx.r4.u64 = kComboItems[panel];
            sub_82678120(ctx, base);
            g_combo_items[hud][panel] = ctx.r3.u32;
          }
        }
        for (size_t part = 0; part < std::size(kMagicItemParts); ++part) {
          ctx.r3.u64 = record0;
          ctx.r4.u64 = kMagicItemParts[part].name;
          sub_82678120(ctx, base);
          g_circle_items[part] = ctx.r3.u32;
        }
        g_combo_record = record0;
        REXLOG_INFO("Extra players: the combo texts are {:08X} {:08X}, the extra players' {:08X} {:08X}",
                    g_combo_items[0][0], g_combo_items[0][1], g_combo_items[1][0], g_combo_items[1][1]);
      }
    }
    for (size_t part = 0; part < std::size(kMagicItemParts); ++part)
      PlaceMagicItemPart(base, g_circle_items[part], kMagicItemParts[part], PanelRow());
    UpdateJoinSigns(ctx, base);
    if (g_extras[0].present || g_extras[1].present) {
      // 28.: a panel's gold text is set once, then its latch (+1066 panel 0, player 3's; +1067 panel 1, player 4's)
      // skips it until the game's gold event clears it, which reaches only its own HUD: cleared here when his gold
      // changes, so the text follows it.
      static int32_t shown_gold[kExtras] = {-2, -2};
      for (int slot = 0; slot < kExtras; ++slot) {
        const int32_t gold = g_extras[slot].gold.load(std::memory_order_relaxed);
        // -1 (no confirmed save object this frame) keeps what the panel shows: cleared, the HUD would read the bag's
        // 0 (code review 2026-12-09).
        if (gold >= 0 && gold != shown_gold[slot]) {
          base[g_hud2 + kHudGoldLatch + slot] = 0;
          shown_gold[slot] = gold;
        }
      }
      // Its pages find their players by control user (sub_82821220): page 1 player 3's, page 2 player 4's (2, which
      // finds no one without him, as 4 did before he had a pad).
      RemapScope remap(kExtraUser[0], kExtraUser[1]);
      g_hud2_names = true;
      ctx.r3.u64 = g_hud2;
      ctx.f1.f64 = dt;
      sub_826D4788(ctx, base);
      g_hud2_names = false;
      for (int slot = 0; slot < kExtras; ++slot) {
        if (!g_combo_shown[slot].exchange(false) || !PageShown(slot)) continue;
        // The second HUD sits in a LazyBlock below the heap (0x3xxxxxxx), where Word() reads 0: read it directly.
        const uint32_t page = rex::memory::load_and_swap<uint32_t>(base + g_hud2 + kExtraPage[slot]);
        if (!HeapPointer(page)) continue;
        ctx.r3.u64 = page;
        ctx.r4.u64 = kComboAnim;
        ctx.r5.u64 = 0;
        ctx.r6.u64 = 0;
        sub_8267E1A0(ctx, base);
      }
    }
  }
  ctx.r3.u64 = r3;
  ctx.f1.f64 = f1;
}

extern "C" void __imp__sub_826807F0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_826807F0) {
  if (!g_hud2 || ctx.r3.u32 != UiRecord(base, kSecondRecord)) {
    if (g_hud2_dropped && ctx.r3.u32 == UiRecord(base, kSecondRecord)) return;
    __imp__sub_826807F0(ctx, base);
    return;
  }
  // No extra player and no line for one: no panel (it would show his last state).
  if (!PageShown(0) && !PageShown(1) && !JoinSignDrawn(0) && !JoinSignDrawn(1)) return;
  // The pause menu, a cutscene, the cannon view and the portal prompt hide players 1 and 2's panels by the HUD's own
  // bytes (kHudShown, kHudPlayersHidden) and the game's cutscene byte, which the second HUD doesn't get: his panel goes
  // with them (as the lib's did, 2026-12-05). On a ride too, see UpdateExtraHud.
  if (base[kHudShown] == 0 || base[kInCinematic] != 0 || base[kHudPlayersHidden] != 0 || ssarecomp::AnySeat() ||
      ssarecomp::PortalPromptActive())
    return;
  g_hud2_drawing = true;
  __imp__sub_826807F0(ctx, base);
  g_hud2_drawing = false;
}

namespace {
// The page's matrix times a move (row vectors: each row's x and y gain its w times the move), switched on if it was off.
void MovePage(uint8_t* base, uint32_t page, float dx, float dy) {
  auto get = [&](uint32_t off) { return rex::memory::load_and_swap<float>(base + page + off); };
  auto set = [&](uint32_t off, float v) { rex::memory::store_and_swap<float>(base + page + off, v); };
  if (base[page + 43] == 0) {
    for (uint32_t i = 0; i < 16; ++i) set(48 + 4 * i, i % 5 == 0 ? 1.0f : 0.0f);
    base[page + 43] = 1;
  }
  for (uint32_t row = 0; row < 4; ++row) {
    const uint32_t r = 48 + 16 * row;
    const float w = get(r + 12);
    if (dx != 0.0f) set(r, get(r) + w * dx);
    set(r + 4, get(r + 4) + w * dy);
  }
}
}  // namespace

// A page of record 8: player 3's (HUDpage_P1) and player 4's (HUDpage_P2) while each is shown, its matrix moved to its
// place in the row for this draw and put back after; players 1 and 2's own pages move outwards then. The line that asks
// a player in who isn't there yet stands in his free place, above players 1 and 2's panels as long as there is no row.
namespace {
bool PanelRow() { return g_hud2 != 0 && (PageShown(0) || PageShown(1)); }
}  // namespace

// The magic item's time ring: f1 of f2 seconds left, r6 the place of both rings (x, y, z on the caller's stack, a fixed
// one, its only caller sub_82654D70 writes it before every call). In the row the circle stands higher, the rings with it.
extern "C" void __imp__sub_8269E3A0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_8269E3A0) {
  if (PanelRow()) {
    uint8_t* const y = base + ctx.r6.u32 + 4;
    rex::memory::store_and_swap<float>(y, rex::memory::load_and_swap<float>(y) + kMagicItemRise);
  }
  __imp__sub_8269E3A0(ctx, base);
}

namespace {
float RowMove(bool second_hud, int panel) {
  if (!PanelRow()) return 0.0f;
  const float move = !second_hud ? -kRowOut : PageShown(panel) ? kRowIn : kRowJoinIn;
  return panel == 0 ? move : -move;
}
}  // namespace
extern "C" void __imp__sub_82680460(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82680460) {
  const uint32_t page = ctx.r3.u32;
  if (!g_hud2_drawing && (!PanelRow() || !HeapPointer(page))) {
    __imp__sub_82680460(ctx, base);
    return;
  }
  if (!HeapPointer(page)) return;
  const uint32_t name = Word(base, page + 0x20);
  const int slot = name == kPageP1 ? 0 : name == kPageP2 ? 1 : -1;
  if (!g_hud2_drawing) {
    if (slot < 0) {
      __imp__sub_82680460(ctx, base);
      return;
    }
    uint8_t own[65];
    own[0] = base[page + 43];
    std::memcpy(own + 1, base + page + 48, 64);
    MovePage(base, page, RowMove(false, slot), 0.0f);
    __imp__sub_82680460(ctx, base);
    base[page + 43] = own[0];
    std::memcpy(base + page + 48, own + 1, 64);
    return;
  }
  if (slot < 0 || (!PageShown(slot) && !JoinSignDrawn(slot))) return;
  g_hud2_only = PageShown(slot) ? nullptr : &g_join_shown[slot];  // not in: his page without his panel
  uint8_t saved[65];
  saved[0] = base[page + 43];
  std::memcpy(saved + 1, base + page + 48, 64);
  MovePage(base, page, RowMove(true, slot), PanelRow() ? 0.0f : kSecondHudRise);
  __imp__sub_82680460(ctx, base);
  g_hud2_only = nullptr;
  base[page + 43] = saved[0];
  std::memcpy(base + page + 48, saved + 1, 64);
}

extern "C" void __imp__sub_82255C78(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_82255C78) {
  if (g_hud2_drawing && g_hud2_only && ctx.r3.u32 != g_hud2_only->item && ctx.r3.u32 != g_hud2_only->plate) return;
  if (g_hud2_drawing && HeapPointer(ctx.r3.u32) &&
      rex::memory::load_and_swap<float>(base + ctx.r3.u32 + 820) < kScreenBottom)
    return;
  if (g_hud2_drawing && ctx.r3.u32 && (ctx.r3.u32 == g_join_shown[0].plate || ctx.r3.u32 == g_join_shown[1].plate)) {
    // Its matrix (+768, rows; the last one is its place) for this draw: the x and y rows longer, put back after.
    uint8_t* const rows = base + ctx.r3.u32 + 768;
    uint8_t was[32];
    std::memcpy(was, rows, sizeof(was));
    for (uint32_t i = 0; i < 8; ++i) {
      const float by = i < 4 ? kJoinPlateWider : kJoinPlateHigher;
      rex::memory::store_and_swap<float>(rows + 4 * i, rex::memory::load_and_swap<float>(rows + 4 * i) * by);
    }
    __imp__sub_82255C78(ctx, base);
    std::memcpy(rows, was, sizeof(was));
    return;
  }
  const uint32_t page = ctx.r4.u32;
  const int hud = g_hud2_drawing ? 1 : 0;
  const int panel = !ctx.r3.u32                          ? -1
                    : ctx.r3.u32 == g_combo_items[hud][0] ? 0
                    : ctx.r3.u32 == g_combo_items[hud][1] ? 1
                                                          : -1;
  if (panel < 0 || !PanelRow() || !HeapPointer(page)) {
    __imp__sub_82255C78(ctx, base);
    return;
  }
  // A combo text keeps its place above its own player's panel. Its page is moved already and that move counts w times
  // for it: the difference on the page's matrix for this one item, put back after.
  const float w = rex::memory::load_and_swap<float>(base + ctx.r3.u32 + 828);
  const float scale = w > 0.1f ? 1.0f / w : 1.0f;
  const float aside = RowMove(hud != 0, panel) * (scale - 1.0f);
  uint8_t saved[65];
  saved[0] = base[page + 43];
  std::memcpy(saved + 1, base + page + 48, 64);
  MovePage(base, page, aside, 0.0f);
  __imp__sub_82255C78(ctx, base);
  base[page + 43] = saved[0];
  std::memcpy(base + page + 48, saved + 1, 64);
}

// ---- 23. Elemental gates count player 3 ---------------------------------------------------------------------------
// SSARecomp #62: with a Magic Skylander as player 3 right at Shattered Island's Magic gate, the gate stayed shut and
// asked for a Magic Skylander; an Earth gate the same for an Earth player 3 (kit matrix run 6, 2026-12-09). Alone at
// the gate, a Magic player 1 opens it by standing there (kit run ssa_gate_control). The gate's update sub_82754D20
// (slot 2 of lux::SpyroElementalGate's vtable 820AFF04) asks player(0) and player(1) only, unrolled (sub_82821220 with
// li r4,0 / li r4,1): r27 |= (elementTable[player +764] == gate +40), the table at 0x82AA5A38 (lis -32086 / addi 23096
// at 0x82754DB4; +764 is the element the Lua native playerObjElementalType returns, sub_8291E540), and f29 = the
// ground distance of the nearer of the two (his transform +12, x/y at +52/+56, against the gate's position that
// sub_8214D680 wrote to r1+80). After both, from 0x82754F6C: r31 = r27 & 0xFF, the latch +48 = r27, and the state +44
// = 0 (f29 < +56), 1 (f29 < +52) or 2 (no element there, or too far). The nearer player's handle at r1+96 is only
// written and let go, never read.
// Until 2026-12-24 the hook added the extra players' element and distance itself, at 0x82754F70, and took the gate's
// position from r1+80. That slot is only written by player 1's and 2's own blocks, so with both of their figures off
// the portal the distance stayed at its start value 99999.0 and the gate was shut for players 3 and 4 (state 2).
// Now player 2's block does it: it runs from 0x82754E60 (li r4,1) to 0x82754F6C, where player 1's block and every early
// way out of his own one end too, and is sent through once more per extra player with index 1 read as his control user
// (14.). It looks him up, compares his element, asks the gate for its position and keeps the smaller distance in f29.
// Safe: it sets every register it uses but r26, r27, r29, r30 and f29, which carry the tables, the gate and the result on
// to the next pass; the nearer player's handle at r1+96 is taken and let go by the game's own sub_8222C388.
// Players 1 and 2 alone: nothing changes.

// One log line per event for the parts that help players 3 and 4 along (23., 42. to 47.): true when the same thing hasn't
// happened to the same player for five seconds, so a gate or a stick that is asked every frame gives one line, not sixty
// a second. Only the log depends on it.
namespace {
enum Event { kGate, kStick, kLockOn, kLockOff, kTeleport, kFind, kIdle, kStop, kSafe, kUnsafe, kUpgrade, kBox, kAlone, kEvents };
bool NewEvent(Event what, uint32_t user) {
  static std::atomic<int64_t> last[kEvents][4] = {};
  const int64_t now = std::chrono::steady_clock::now().time_since_epoch() / std::chrono::milliseconds(1);
  return now - last[what][user & 3].exchange(now, std::memory_order_relaxed) > 5000;
}
uint32_t PlayerNumber(uint32_t user) {
  const int slot = SlotOfUser(user);
  return slot >= 0 ? kExtraPlayer[slot] : user + 1;
}
// The flags word +424 of the extra player with that control user, 0 without one.
uint32_t PlayerFlags(uint32_t user) {
  const uint32_t object = PlayerOfUser(Base(), user);
  return object ? Word(Base(), object + 424) : 0;
}
}  // namespace

// A stretch of code the game has once for player 1 and once more for player 2, sent through again for the extra
// players: called where player 2's stretch ends (a midasm hook), true means "jump back to its start", with index 1 read
// as the next extra player's control user until the hook is here again. `wanted` counts on the first call only. Every
// way out of the stretch must lead to the hook, or the reading of index 1 would stay changed.
namespace {
thread_local uint32_t t_again_user = 0;  // the extra player whose pass just ended, 0: the game's own two
bool SecondPlayersPartAgain(bool wanted) {
  thread_local bool was_remap = false;
  thread_local uint32_t was_index = 1;
  if (t_again_user == 0) {
    if (!wanted || !On() || !AnyExtraPlaying()) return false;
    was_remap = g_line_remap;
    was_index = g_line_index[1];
  }
  const int next = NextExtraIndex(Base(), t_again_user == 0 ? 2 : t_again_user + 1, true);
  if (next < 0) {
    if (t_again_user != 0) {
      g_line_remap = was_remap;
      g_line_index[1] = was_index;
      t_again_user = 0;
    }
    return false;
  }
  t_again_user = uint32_t(next);
  g_line_index[1] = t_again_user;
  g_line_remap = true;
  return true;
}
}  // namespace

bool ExtraPlayersElementGate(PPCRegister& r27, PPCRegister& f29) {
  thread_local double before = 0.0;
  if (t_again_user != 0 && f29.f64 < before && NewEvent(kGate, t_again_user)) {
    REXLOG_INFO("Extra players: an element gate takes player {} {:.1f} away, the gate's element here: {}",
                PlayerNumber(t_again_user), f29.f64, (r27.u32 & 0xFF) != 0 ? "yes" : "no");
  }
  before = f29.f64;
  return SecondPlayersPartAgain(true);
}

// ---- 24. Player 3's buttons in a talk -----------------------------------------------------------------------------
// CoL #183: holding A speeds a talk's text up for players 1 and 2, not for player 3. The talk box's update sub_826C1930 (from the HUD's per-frame sub_826D8448 through sub_826CEE30(HUD + 296)
// and sub_826C08E8; found with a read watch on pad 2's held buttons while pad 2 held A, run ssa183_watch_p2) takes the
// buttons it reacts to from pads 0 and 1 only (0x826C1ACC..0x826C1B20, r11 = 0x82BC8DE8, 252 bytes a pad): r25 = the
// held buttons (+144) and, when the talk's +63 is set, r24 = the pressed ones (+148). The talk's +65 leaves pad 0 out and
// +66 pad 1 (sub_82688970 copies them from its description's +52 / +53).
// Runs before 0x826C1B28 (lfs f26,136(r26), right after loc_826C1B24's first instruction; not a branch target): with
// player 3 in and not resting, and both pads taken (+65 and +66 clear: a talk that leaves a player out leaves him out
// too), his pad's buttons join r25, and r24 when +63 is set. His pad's state is polled while he plays (the poll's user
// byte, 7.). Only r24 and r25 change. Kit 2026-12-09 (ssa_talk_p3_hold, Flynn's talk: +63 clear, so only held buttons
// count): with player 3 holding A a page filled at about 36 letters a second, without the hook about 16.
constexpr uint32_t kPadStates = 0x82BC8DE8;
void ExtraPlayersTalkButtons(PPCRegister& r24, PPCRegister& r25, PPCRegister& r31) {
  if (!On() || !AnyExtraPlaying()) return;
  uint8_t* base = Base();
  const uint32_t talk = r31.u32;
  if (!HeapPointer(talk) && (talk < 0x82000000 || talk >= 0x83000000)) return;  // where Word() reads
  const uint32_t flags = Word(base, talk + 64);  // bytes +64..+67: +65 at bits 16..23, +66 at bits 8..15
  if ((flags >> 16) & 0xFF || (flags >> 8) & 0xFF) return;
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].player || g_extras[slot].resting) continue;
    const uint32_t third = ExtraObject(base, slot);
    const int user = third ? UserIndex(base, third) : -1;
    if (user < 2) continue;
    const uint32_t pad = kPadStates + 252u * ExtraPadIndex(slot, user);
    r25.u64 = r25.u32 | Word(base, pad + 144);
    if (Word(base, talk + 60) & 0xFF) r24.u64 = r24.u32 | Word(base, pad + 148);  // +63, the lowest byte of +60
  }
}

// ---- 25. Pickups fly to player 3 too -------------------------------------------------------------------------------
// CoL #183: player 3 got no gold. A pickup (gold, food; the loot classes' update sub_827395F8) chooses whom it flies to
// in sub_82736280: the nearest player within its radius (+184) that isn't flagged (+420 bit 3), over sub_82821220(r30)
// for r30 = 0 and 1 only (827362D0..827363C4, cmpwi r30,2). The collect (sub_8273B3D8) gives the gold to that player's
// own data (sub_8275A440: his property bag at +300, no player index), so player 3 gets what flies to him.
// Runs before 0x827363C0 (cmpwi cr6,r30,2, after loc_827363BC's addi; not a branch target): with player 3 in and not
// resting, r30 = 2 (players 1 and 2 done) becomes 3 and the loop runs once more from its top (loc_827362D0) for control
// user 3 (sub_82821220 takes the control user: HUD diag 2026-12-05). r30 = 4 after that pass falls through the game's
// own compare and ends the loop. Only r30 changes; the lookup and the handle copy are the game's own.
// A game loop "for (i = 0; i < 2; ++i) sub_82821220(i)" that goes on with the extra players: at the loop's compare,
// a counter of 2 or more becomes the next extra player's control user at or above it (player 4's 2, then player 3's
// 3, each only while he plays and isn't resting) and the caller jumps back to the loop's top; with none left the
// game's own compare ends the loop. For loops whose counter serves only as the lookup's argument.
namespace {
bool ToNextExtraUser(PPCRegister& counter) {
  if (counter.u32 < 2 || !On() || !AnyExtraPlaying()) return false;
  uint32_t next = 0;
  for (int slot = 0; slot < kExtras; ++slot) {
    const uint32_t user = kExtraUser[slot];
    if (!g_extras[slot].player || g_extras[slot].resting || user < counter.u32) continue;
    if (next == 0 || user < next) next = user;
  }
  if (next == 0) return false;
  counter.u64 = next;
  return true;
}
}  // namespace

bool ExtraPlayersPickupTarget(PPCRegister& r30) { return ToNextExtraUser(r30); }

// ---- 28. Gold on player 3's game-HUD panel --------------------------------------------------------------------------
// The HUD update sub_826D4788 stores panel 0's gold at +1096 (0x826D5248, stw r3,1096(r31)): the player of user 0's
// property bag (his +300, resolved by sub_8223b830), its gold stat (sub_82954d28, read by sub_8220C988; 826D51DC..
// 826D5244; a missing stat gives r30). Our second UIHUDMenu runs it with users 3/4 read for 0/1 (RemapScope), so that is
// player 3's bag, and that is not his save object: a kit TEMP DIAG 2026-12-09 (run ssa_gold_p3_diag1): the second HUD
// read 0 from object 46C83070 while g_extras[0].saver was 476755C0, whose gold (the lib panel's, serial-checked in
// UpdateExtraHud) is right; the coins he takes reach his figure (part 25 runs: figure gold 60).
// The HUD sets the text from it once and latches +1066 (826D525C..826D5280); the game's gold event clears that only
// for its own HUD, so the second HUD's latch is cleared where its update is called, when his gold changes.
// Runs before 0x826D5248 (loc_826D5248, where the found and the missing-stat paths join, so both pass it): for the
// second HUD only (r31 = g_hud2), r3 becomes the gold UpdateExtraHud read for his panel, when it has one. The game's
// own HUD (r31 = 0x82C577B4) and every other value stay as they are; r3 only goes into the panel's gold field.
void SecondHudGold(PPCRegister& r3, PPCRegister& r31, int slot) {
  if (!g_hud2 || r31.u32 != g_hud2) return;
  const int32_t gold = g_extras[slot].gold.load(std::memory_order_relaxed);
  if (gold >= 0) r3.u64 = uint32_t(gold);
}
void ExtraPlayersSecondHudGold(PPCRegister& r3, PPCRegister& r31) { SecondHudGold(r3, r31, 0); }
// 28b. The same for panel 1, player 4's (code review 2026-12-09: it showed the bag's 0): the HUD update stores its gold
// at loc_826D55E4 (stw r3,1100(r31); its found and missing-stat paths join there as at 0x826D5248) and latches +1067.
void ExtraPlayersSecondHudGoldFour(PPCRegister& r3, PPCRegister& r31) { SecondHudGold(r3, r31, 1); }

// 28c. The pot of gold on players 3 and 4's panels (CoL #183, Toadbros2000 2026-12-14: player 3's panel never showed it).
// A gold pickup (the collect sub_8273B3D8, also sub_8275D370) calls the HUD's gold event sub_826BBBE0(ui + 3260). It
// returns at once in the front end (sub_828084C0(sub_82808C60())), while the HUD's byte +134 is set, or in a cutscene
// (kInCinematic); otherwise, for each panel whose user has a character (sub_82821220(0) / (1)), it reads his gold into
// +1096 / +1100, sets the gold text and plays an animation on that panel's page: 0x3A57B2C5 on HUDpage_P1 (+704) and
// 0xA35EE37F on HUDpage_P2 (+708), with sub_8267E1A0(page, hash, 0, 0) (826BBCE8..826BBD10, 826BBDE8..826BBE10): the
// pot over the portrait. So every panel shows it when anyone picks up gold; that is the game's own (kit run
// ssa_gold_pot_two, two players, extra players off, 2026-12-14: player 2's coins showed the pot on both panels). The
// event reaches only the game's HUD, never the second one, so players 3 and 4's panels stayed still.
// After the game's own event, with its three checks passed (through the same functions and bytes): the same two
// animations on the second HUD's pages, for each extra player who is there and not resting (his panel shows then).
// Only the animation: the event's gold read would take his bag's value, which isn't his (28.), so his text stays with
// the update. sub_826BBBE0 returns nothing and its two callers reload every register they use after it.
// Kit runs ssa_gold_pot_p3c/j (2026-12-14, player 3 picking up 50 + 10 gold in Level_023): without this, half a second
// after his pickup players 1 and 2's panels showed the pot and his the portrait; with it all three show the pot, and
// one second later all three pages go on to the same next animation (8476F738, the animation system's own chain).
extern "C" void __imp__sub_826BBBE0(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_826BBBE0) {
  const uint32_t hud = ctx.r3.u32;
  __imp__sub_826BBBE0(ctx, base);
  if (hud != kHudMenu || !g_hud2 || !On() || (!g_extras[0].present && !g_extras[1].present)) return;
  // Its pages only while record 8 is still the one it was built on: the update notices a changed record a frame
  // later, and a gold event in between would animate a freed page (code review 2026-12-14).
  if (g_hud2_dropped || UiRecord(base, kSecondRecord) != g_hud2_record) return;
  if (base[kHudMenu + 134] != 0 || base[kInCinematic] != 0) return;
  sub_82808C60(ctx, base);
  sub_828084C0(ctx, base);
  if ((ctx.r3.u32 & 0xFFu) != 0) return;
  constexpr uint32_t kPotAnim[kExtras] = {0x3A57B2C5u, 0xA35EE37Fu};
  for (int slot = 0; slot < kExtras; ++slot) {
    if (!g_extras[slot].present || g_extras[slot].resting) continue;
    // The second HUD sits in a LazyBlock below the heap (0x3xxxxxxx), where Word() reads 0: read it directly.
    const uint32_t page = rex::memory::load_and_swap<uint32_t>(base + g_hud2 + kExtraPage[slot]);
    if (!HeapPointer(page)) continue;
    ctx.r3.u64 = page;
    ctx.r4.u64 = kPotAnim[slot];
    ctx.r5.u64 = 0;
    ctx.r6.u64 = 0;
    sub_8267E1A0(ctx, base);
  }
}

// ---- 31. Player 3 comes with the level ------------------------------------------------------------------------------
// CoL #183 (LogicalMarcochip 2026-12-07): player 3's "placed on the portal" summon screen played on every level load
// and hub return. The game spawns its own players at a level's start in sub_8281EEA8 with sub_827F3080(spawn manager,
// number, matrix, 1, 1): the 1s spawn at once (sub_827F2A68), without the summon. Player 3 came back afterwards through
// the after-load give ("again after a level load"), whose spawn is queued with (0, 0) as a figure put on mid-level is
// (sub_827F38F8), and that shows the summon. A (1, 1) from the give itself ran out of that thread's stack in the
// spawn (kit TEMP run summon, 2026-12-10), so the level start's own loops run on for him instead (kit TEMP run
// levelstart: no summon screen, no after-load give needed). A level whose opening cutscene parks players 1/2 leaves him
// elsewhere and moves them to him at its end; 29b keeps part 29 from taking him to their parked spot meanwhile.
// Runs before the one-place loop's cmpwi cr6,r31,2 (0x8281F128, after the loop's addi, not a branch target): with r31
// at 2 or more (players 1 and 2 done; 2 is the companion's number, not a player's), r31 becomes the next extra player's
// number (3, then 4) that has a figure, isn't resting and isn't in the world yet, and the loop runs once more from its
// top; past the last one the game's own compare ends it. Players 1 and 2 alone: nothing changes. Only r31 changes; the
// spawn call is the game's own. Not in the main menu or an arena (no player 3 there, see InFrontEnd: SSA #60's crash
// was a player 3 spawn in the main menu); the loop's own front-end test (sub_828084C0) reads the same level hash at
// this point (the level manager 0x82CA3700 from sub_82808C60, +12). The spread loop (0x8281F030, taken when
// sub_828084C0 is true: the main menu, or the manager's +20 at BD608A50, no level folder's name) is left alone (code
// review 2026-12-10): its body turns r31 into a sideways offset (float(r31) * f31 - f30), so numbers 3 and 4 would
// stand well past player 2; there player 3 still comes through the after-load give. The hook can run off the main
// thread, so it reads only atomics and the guest's memory and leaves the frame hook a time (start_spawn_ticks).
// 48. also takes the place itself from the pass before: its matrix is at r1+160 (position +36), made by sub_8213F118 and
// handed to the spawn as r5.
bool ExtraPlayersLevelStartOnePlace(PPCRegister& r1, PPCRegister& r31) {
  if (r31.u32 < 2 || !On() || !AnyExtraPlaying()) return false;
  uint8_t* const base = Base();
  if (InFrontEnd(base) || InArena(base)) return false;
  uint32_t next = 0;
  int next_slot = -1;
  for (int slot = 0; slot < kExtras; ++slot) {
    const uint32_t number = kExtraPlayer[slot];
    if (!g_extras[slot].player || g_extras[slot].resting || number < r31.u32) continue;
    if (PlayerOfUser(base, kExtraUser[slot]) != 0) continue;  // already in the world (a restart without a load?)
    if (next == 0 || number < next) next = number, next_slot = slot;
  }
  if (next == 0) return false;
  for (int k = 0; k < 3; ++k) g_extras[next_slot].start_place[k].store(WordFloat(base, r1.u32 + 196 + 4 * k));  // 48.
  g_extras[next_slot].start_spawn_ticks.store(HandClock::now().time_since_epoch().count());  // 29b.
  g_extras[next_slot].stack_check_ticks.store(HandClock::now().time_since_epoch().count());  // 35.
  REXLOG_INFO("Extra players: player {} comes with the level's start (its own spawn, no summon)", next);
  r31.u64 = next;
  return true;
}

// ---- 32. Spinners take players 3 and 4 too -------------------------------------------------------------------------
// CoL #183: turning a spinner with the right stick did nothing for player 3. lux::Spinner (vtable 0x820ADA8C; Lua
// grep: in levels 006 021 025 026 027 032 037 040 046) looks at the players only in two loops over
// sub_82821220(counter) for counter 0 and 1: its arm check sub_828E7688 (r29, top 0x828E77A8, cmpwi cr6,r29,2 at
// 0x828E78CC) and its update sub_828E9A20 (r28, top 0x828E9A7C, cmpwi cr6,r28,2 at 0x828E9C40). Each pass finds or
// makes the player's own record in the spinner's list (+216, keyed by his handle: sub_828E6DD0), and the record's
// handlers read that player's own controller (+408 through sub_82206738), so a pass for player 3 is all he lacks.
// Both counters serve only as the lookup's argument (sub_828E9A20 sets r28 anew right after its loop; sub_828E7688
// doesn't read r29 after it). Debug tool class_player_lookups.py found the two loops (2026-12-09, 2026-12-14).
// Each runs before its loop's compare (see the config entries); a kit run with a temporary log (2026-12-14, Level_006,
// three players, nobody near the spinner) showed the arm check's third pass and a third record in the list.
bool ExtraPlayersSpinnerPlayerA(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersSpinnerPlayerB(PPCRegister& r28) { return ToNextExtraUser(r28); }

// ---- 33. Rumble for everyone reaches players 3 and 4 ---------------------------------------------------------------
// lux::SpyroControllerRumble (vtable slot 6, sub_82924C00) rumbles one player (the handle at +72), or with its byte
// +80 set every player: sub_82821220(r31) for r31 = 0 and 1 (82924C20..82924C88), each through sub_8281F808(player,
// rumble +68), which goes to that player's own pad object (sub_8281F378, +188) and the rumble table at 0x82BA2468.
// Debug tool two_player_loops.py found the loop (2026-12-14). r31 is only the lookup's argument; after the loop the
// function returns.
bool ExtraPlayersRumbleAll(PPCRegister& r31) { return ToNextExtraUser(r31); }

// ---- 34. Turrets look at players 3 and 4 too -----------------------------------------------------------------------
// CoL #183 (LogicalMarcochip 2026-12-07): player 3 couldn't use turrets. lux::SpyroReadyAimFire (vtable 0x820AEF90, its
// name in the table right after the turret parts' names) sends every player's handle (event 0x6848DEB2 / 0xD5D636C1,
// sub_82205238) to each object in its list, in one loop over sub_82821220(r30) for r30 = 0 and 1 (sub_82773478,
// 827734C0..827736FC); a player whose check sub_8276FEE8 (the same lookup, then a distance to the object) fails is
// skipped. Found by the class list of two-player loops (2026-12-15). r30 is only the lookups' argument; after the loop the
// function frees its list and returns.
// Read again 2026-12-24: 0x6848DEB2 is "FireWeapon", 0xD5D636C1 "Trigger", and the handle sent along is the player to aim
// at. So this makes the level's own weapons fire at players 3 and 4 too; it is no seat for a player. Level_018's class list
// has no other turret for players than its cannons (lux::SpyroCannonBody; lux::FireTurret is in Level_003, 009, 014,
// 034, 037 and 040), so the turrets of the report are most likely those.
bool ExtraPlayersReadyAimFire(PPCRegister& r30) { return ToNextExtraUser(r30); }

// ---- 36. Spore pods see players 3 and 4 too ------------------------------------------------------------------------
// CoL #183 (Toadbros2000 2026-12-15): the pods in Stormy Stronghold that swell and push a Skylander back ignored players
// 3 and 4. lux::Spore (vtable 0x820ADB24; SporePod_Template1_* in Level_026): sub_8297D5D8 runs once a frame, puts the
// players into a list at 0x82AD49F8 (a loop over sub_82821220(r30) for r30 = 0 and 1, 8297D600..8297D740), calls every
// pod's update (sub_8297DAB0: grows when one in the list is within its radius +188 / +192) and empties the list again
// (sub_8222DD48 for each entry, however many there are). The entries come from the list's own allocator. r30 is only the
// lookup's argument; right after the loop it is set anew.
bool ExtraPlayersSporePods(PPCRegister& r30) { return ToNextExtraUser(r30); }

// ---- 37. Eye doors, scripted enemies, trackers, birds and the invincibility trigger see players 3 and 4 ------------
// Read in the code after the pods (2026-12-15), each a loop over sub_82821220(counter) for 0 and 1 whose counter is only
// the lookup's argument and set anew before its next use (two_player_loops.py "simple", loop_body.py):
// - lux::SpyroEyeDoor (vtables 0x820AFD04, 0x820C9528) sub_827576D0: wakes the door when the nearest player is
//   within +144 (50 units in Level_023).
// - lux::AIScriptedBrain (0x820B32C0) sub_828C15B8: ends an enemy's scripted routine when a player is within +96.
// - lux::SpyroTracking (0x820B12E0, 0x820CAD2C) sub_82720370, two loops: starts at the first player within +140.
// - lux::SpyroPlayerTracker (0x820B0E18) sub_82921658: the one player it follows (the first, or one at random).
// - lux::PlayerInvincibleTrigger (0x820AE23C) sub_827902A8 sets +424 bit 0x10 on every player, sub_827901E8 and
//   sub_82790660 clear it. An extra player who rested in between is a new object with clear flags (his is deleted).
// - lux::SpyroBird (0x820AE9F4) sub_82785400, three loops: a player within +376, or +304 in the other two.
bool ExtraPlayersEyeDoor(PPCRegister& r31) { return ToNextExtraUser(r31); }

bool ExtraPlayersScriptedBrain(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersTracking(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersPlayerTracker(PPCRegister& r26) { return ToNextExtraUser(r26); }

bool ExtraPlayersInvincible(PPCRegister& r31) { return ToNextExtraUser(r31); }

bool ExtraPlayersBird(PPCRegister& r28) { return ToNextExtraUser(r28); }

// ---- 38. The idle timer, followers, the anvil's jolt, the shark's hold and the train see players 3 and 4 ------------
// More loops over sub_82821220(counter) for 0 and 1 (2026-12-16), read as in part 37 and checked for a second array
// beside the counter (loop_side_walks.py: lux::MagicItemPotion sub_82653E08 and lux::MagicItemZapper sub_828A8378 /
// sub_828A8BA0 keep one effect per player in places for two, so they stay out):
// - sub_82825CA0: +4 of sub_82808C60()'s object is the time since anyone played; a player's stick or buttons set it to 0.
//   With only player 3 moving it ran on.
// - lux::SplineFollowPlayerObj sub_827D8B68: the nearest player's place along its path.
// - lux::MagicItemAnvil sub_828AE510: the jolt for each player near an anvil that lands.
// - lux::SpyroShark sub_82788F20: [[player+408]+4]+36 of every player, 0.0 while it has one in its mouth, 1.0 after.
// - lux::SpyroTrainPassenger: sub_8299CAA0 hides the players when the ride starts (model flag 1, no collision),
//   sub_8299BDC0 shows them again at its end. The ride's own count of riders stays at players 1 and 2: it checks for 2.
//   Hidden they still ran, jumped and hit: rides_hook.cpp holds them.
bool ExtraPlayersIdleTimer(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersSplineFollow(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersAnvilJolt(PPCRegister& r30) { return ToNextExtraUser(r30); }

bool ExtraPlayersSharkHold(PPCRegister& counter) { return ToNextExtraUser(counter); }

bool ExtraPlayersTrainHide(PPCRegister& r29) { return ToNextExtraUser(r29); }

// ---- 39. The healing item heals players 3 and 4 --------------------------------------------------------------------
// lux::MagicItemRegeneration (vtable 0x820B969C) heals in its update sub_8298CA28, one block of code for player 1 and one
// for player 2 (2026-12-16). Runs at 0x8298D1FC, where both end (also when the item isn't running, its byte +53, or there
// is no player 2): true sends the game back to the start of player 2's block, with index 1 read as the next extra
// player's control user until the hook is here again. The other items' effects are for everyone (the potion and the shield
// set a flag the game reads for any player) or show something on players 1 and 2 only.
bool ExtraPlayersHealingItem(PPCRegister& item) {
  return SecondPlayersPartAgain(t_again_user != 0 || Base()[item.u32 + 53] != 0);
}

// ---- 42. The lock puzzle holds players 3 and 4 too -----------------------------------------------------------------
// lux::SpyroLockPuzzle (Level_009, 017, 032, 036, 037, 039 and the hub): when the puzzle opens, sub_82744B00 calls
// sub_827447F8(1), and sub_827448F8 calls it with 0 at its end. It walks sub_82821220(r30) for r30 = 0 and 1: the player
// goes to his idle state, +424 bit 0x100 is set or cleared, and sub_82825A10(player, on, 1) sets or clears +424 bit 8
// and bit 0x80 of his transform's flags. Players 3 and 4 went on running, jumping and fighting out of the picture
// while the camera was on the lock. Both calls come through the same loop, so what is set is cleared again; an extra player
// whose Skylander leaves in between is a new object with clear flags. r30 is only the lookup's argument, and the
// function returns after the loop.
// Who turns the lock is the one who started it (the puzzle's handle at +144, his own controller); with no such player
// sub_8273C808 takes the first of players 0 and 1 (r31, the same kind of loop, left at the first one found): with
// neither there, the first extra player.
bool ExtraPlayersLockHold(PPCRegister& r30) {
  if (!ToNextExtraUser(r30)) return false;
  const bool held = (PlayerFlags(r30.u32) & 0x100) != 0;  // before this pass: held is let go now
  if (NewEvent(held ? kLockOff : kLockOn, r30.u32)) {
    REXLOG_INFO("Extra players: a lock puzzle {} player {}", held ? "lets go of" : "holds", PlayerNumber(r30.u32));
  }
  return true;
}

bool ExtraPlayersLockTurner(PPCRegister& r31) { return ToNextExtraUser(r31); }

// ---- 43. Teleporters take players 3 and 4 along --------------------------------------------------------------------
// lux::TeleportTrigger and lux::SpyroTeleportTrigger (nearly every level) with their byte +164 set move every player, not
// only the one who touched them. Two loops over sub_82821220(counter) for 0 and 1:
// - sub_829491E0 (SpyroTeleportTrigger's trigger event, r30, top 0x829492CC) puts each player into the trigger's list
//   (+188); its state machine sub_82949728 stops, fades out, fades in and frees whoever is in that list, any number of
//   them.
// - sub_8297BD90 (the placing itself, both classes, r28, top 0x8297BE2C) puts each player at the target with
//   sub_82825540, player 2 a step of 1.5 beside player 1 along the target's side axis.
// Players 3 and 4 stayed where they were. The co-op teleport (20.) only fetches somebody who is more than about 25 away
// on the ground or 15 up or down, so after a short jump they stood behind the wall or the gap for good.
// The game would put each further player one more step to the same side (3 and 4.5), maybe over the edge of the place: here
// player 4 stands a step in front of player 1 and player 3 a step to his other side. The loop reads the place from
// r1+88..96 and the target's matrix lies untouched at r1+208..255 (side axis +0, facing +12, position +36; both axes are
// brought to length 1 as the game does). Both counters are only the lookup's argument and not read after the loop.
bool ExtraPlayersTeleportList(PPCRegister& r30) { return ToNextExtraUser(r30); }

bool ExtraPlayersTeleportPlace(PPCRegister& r1, PPCRegister& r28) {
  if (!ToNextExtraUser(r28)) return false;
  uint8_t* const base = Base();
  const uint32_t matrix = r1.u32 + 208;
  const bool third = r28.u32 == kExtraUser[0];
  const uint32_t axis = matrix + (third ? 0 : 12);
  const float x = WordFloat(base, axis), y = WordFloat(base, axis + 4), z = WordFloat(base, axis + 8);
  const float length = std::sqrt(x * x + y * y + z * z);
  const float step = length > 1e-4f ? (third ? -1.5f : 1.5f) / length : 0.0f;
  rex::memory::store_and_swap<float>(base + r1.u32 + 88, WordFloat(base, matrix + 36) + x * step);
  rex::memory::store_and_swap<float>(base + r1.u32 + 92, WordFloat(base, matrix + 40) + y * step);
  rex::memory::store_and_swap<float>(base + r1.u32 + 96, WordFloat(base, matrix + 44) + z * step);
  if (NewEvent(kTeleport, r28.u32)) {
    REXLOG_INFO("Extra players: a teleporter for everyone puts player {} at {:.1f} {:.1f} {:.1f}", PlayerNumber(r28.u32),
                WordFloat(base, r1.u32 + 88), WordFloat(base, r1.u32 + 92), WordFloat(base, r1.u32 + 96));
  }
  return true;
}

// ---- 44. What a find or a level's end gives everybody reaches players 3 and 4 too -----------------------------------
// Gold that lies around goes to whoever takes it (25.); a few things are given to every player, in loops over
// sub_82821220(counter) for 0 and 1:
// - lux::SpyroCollectionPickupItem's sub_8276C700 (vtable slot 11, the find is taken; r26, top 0x8276C7B4), for the
//   kind 0x1E9C73DC (+452): sub_8275A440 adds the gold at +176 of sub_827663A0()'s object to each player's own figure data
//   (his handle at +300), the number flies up over him, and the entry 0x4F0E9756 of the same data is written.
// - lux::LevelTrigger's sub_8276D5A0 (from sub_8276D9E0, r29, top 0x8276D60C): sets this mission's bit in the entry
//   0xDB8FC4BA of each figure (32 bits; all of them set ends in an achievement). By its use the Heroic Challenges a
//   Skylander has won (a guess: the entry has no name in the program).
// - lux::SpyroPlayerDataHandler's sub_8276DFD8 (r31, top 0x8276E330): a Skylander new to the collection comes, and the other
//   players' figures get their element's number counted again (sub_82765BD0).
// Each pass writes to that player's own data only, through the figure handle the game's own code takes from him.
// The counters are only the lookup's argument; right after the loops the registers are set anew.
bool ExtraPlayersFindForAll(PPCRegister& r26) {
  if (!ToNextExtraUser(r26)) return false;
  if (NewEvent(kFind, r26.u32)) REXLOG_INFO("Extra players: a find for everyone goes to player {} too", PlayerNumber(r26.u32));
  return true;
}

bool ExtraPlayersMissionDone(PPCRegister& r29) { return ToNextExtraUser(r29); }

bool ExtraPlayersCollectionCount(PPCRegister& r31) { return ToNextExtraUser(r31); }

// ---- 45. Players 3 and 4 stand still and can't be hurt in a cutscene or while a find is shown ----------------------
// What the game does to players 0 and 1 when it takes the picture away from them, all loops over
// sub_82821220(counter):
// - sub_828087B0 (r21; from lux::CinemaTrigger, SpyroCloseUpTrigger, CameraAttachTrigger, CharacterLock and UIDialog):
//   the player leaves his attack or run and goes to the idle state that fits (on the ground, in the air ..).
// - lux::CinemaTrigger: sub_827C6EE0 (r28) takes his speed away at the start, sub_827C4DE8 (r31) sets +424 bit 0x10, the
//   bit of lux::PlayerInvincibleTrigger (37.), and sub_827C3338 / sub_827C4748 (r31) clear it at the scene's end and when
//   its trigger goes.
// - the finds (SpyroCollectionPickupItem, SpyroCollectionHat, SpyroLootPickup): sub_8273A920 (r31) sets the same bit
//   when the find is held up to the camera, sub_827395F8 (r30) clears it afterwards.
// Players 3 and 4 kept the attack or the run they were in, and enemies could hurt them in a scene.
// Set and cleared are both hooked. An extra player who rests or leaves in between is a new object with clear flags; one
// who comes in between only gets a bit cleared he doesn't have. The counters are only the lookup's argument and not read
// after the loops. SpyroCloseUpTrigger's own bit is left alone: the game sets it on player 1 only (its code for player
// 2 tests and writes player 1's register again).
bool ExtraPlayersSceneIdle(PPCRegister& r21) {
  if (!ToNextExtraUser(r21)) return false;
  if (NewEvent(kIdle, r21.u32)) REXLOG_INFO("Extra players: a scene takes player {} out of his move", PlayerNumber(r21.u32));
  return true;
}

bool ExtraPlayersSceneStop(PPCRegister& r28) {
  if (!ToNextExtraUser(r28)) return false;
  if (NewEvent(kStop, r28.u32)) REXLOG_INFO("Extra players: a scene stops player {}", PlayerNumber(r28.u32));
  return true;
}

bool ExtraPlayersSceneSafe(PPCRegister& counter) {
  if (!ToNextExtraUser(counter)) return false;
  const bool safe = (PlayerFlags(counter.u32) & 0x10) != 0;  // before this pass: safe can be hurt again now
  if (NewEvent(safe ? kUnsafe : kSafe, counter.u32)) {
    REXLOG_INFO("Extra players: a scene or find, player {} {}", PlayerNumber(counter.u32),
                safe ? "can be hurt again" : "can't be hurt");
  }
  return true;
}

// ---- 46. Players 3 and 4 help at the things that are moved with the stick -------------------------------------------
// Three objects add up the stick of player 1 and player 2, one block of code for each (sub_82821220 with 0 and 1, his
// control +396, its stick through vfunc +60), and hand the sum in f31 to the same object that takes a player's push
// (sub_8279B4C8): lux::SpyroHatBox (the box with a hat, sub_828D3800), lux::SpyroFlag (Level_040, sub_8299DBF0) and
// lux::SpyroWaggleActivator (Level_026 and Level_036, sub_82986418 and sub_82987180). Players 3 and 4's sticks counted for
// nothing. Player 2's block goes on for them (SecondPlayersPartAgain, 23.), each time from its first instruction to the
// label where all its ways end.
// The hat box also decides who gets the hat (sub_828D47C0: +648 against +660, a tie goes to player 1): player 1's block adds
// his own push to +648, but player 2's block adds the running sum of all pushes to +660, so every further pass would
// add it once more, even for a player who only stands there, and player 2 would get the hat player 1 shook out. +660 is
// therefore put back to what the game's own two passes left; f29 and f30 (how hard the stick's picture shakes) grow the
// same way and get only the extra players' own pushes.
// Who opens the box: its START_HATBOX_MODE event (sub_828D4330) notes the one who came near at +640 (player 1) or +652
// (player 2), anybody else nowhere, and with both empty sub_828D3800 doesn't look at the sticks: player 3 or 4 alone in
// front of it got the box's view and nothing to do until he went away or player 1 or 2 came. With +652 empty he is noted
// there now, by player 2's block once more with his index; every user of +652 takes the handle, not the index, so the hat
// goes to him too when nobody else opened it, and player 2 takes the place over when he comes.
// The waggle and the flag note who stands in front of them the same way (their event functions sub_82986D40 and
// sub_8299D668): a handle for player 1 (+44, the flag +40) and one for player 2 (+52, +48), nobody else, and both start
// only while one of the two is there. Player 3 or 4 alone gets player 2's place while it is free (CoL #183, the lightning
// pylons of Stormy Stronghold), and it is emptied again when he leaves. A handle is the character and its counter, and the
// event's character (r30) is that same pointer (sub_8223B830), so the one who leaves is compared with the place itself.
// The waggle keeps the last stick it looked at in +352 / +356 (sub_82985CB0 doesn't count a jump of more than half the
// way through the middle). An extra player whose stick rests would make every push of player 1 look like such a jump, so
// each extra player has his own last stick here and the game's two words are put back after them.
// The sum in f31 before and after an extra player's pass: did his stick push?
void LogStick(double sum) {
  thread_local double before = 0.0;
  if (t_again_user != 0 && std::abs(sum - before) > 0.2 && NewEvent(kStick, t_again_user)) {
    REXLOG_INFO("Extra players: player {}'s stick pushes, {:.2f} with the others' {:.2f}", PlayerNumber(t_again_user), sum,
                before);
  }
  before = sum;
}

bool ExtraPlayersStickPush(PPCRegister& f31) {
  LogStick(f31.f64);
  return SecondPlayersPartAgain(true);
}

bool ExtraPlayersHatBoxPush(PPCRegister& r31, PPCRegister& f28, PPCRegister& f29, PPCRegister& f30, PPCRegister& f31) {
  LogStick(f31.f64);
  thread_local uint32_t count = 0;                  // +660, f28 to f31 as the game's own two passes left them
  thread_local double kept[4] = {0.0, 0.0, 0.0, 0.0};
  const uint32_t before = t_again_user;
  const bool again = SecondPlayersPartAgain(true);
  if (before == 0 && again) {
    count = Word(Base(), r31.u32 + 660);
    kept[0] = f28.f64, kept[1] = f29.f64, kept[2] = f30.f64, kept[3] = f31.f64;
  } else if (before != 0 && !again) {
    rex::memory::store_and_swap<uint32_t>(Base() + r31.u32 + 660, count);
    f29.f64 = double(float(kept[1] + (f28.f64 - kept[0])));
    f30.f64 = double(float(kept[2] + (f31.f64 - kept[3])));
  }
  return again;
}

bool ExtraPlayersHatBoxOpener(PPCRegister& r31) {
  const uint32_t before = t_again_user;
  const bool noted = Word(Base(), r31.u32 + 656) != 0;  // the handle's second word, as the game's own test reads it
  if (before != 0 && noted && NewEvent(kBox, before)) {
    REXLOG_INFO("Extra players: player {} opens a hat box", PlayerNumber(before));
  }
  // The second extra player's pass changes nothing when the first was the one: only the one who came is noted.
  return SecondPlayersPartAgain(before != 0 || !noted);
}

// Somebody comes: `place` is player 2's, as the game's own pass left it.
bool ComesAlone(uint32_t place) {
  const uint32_t before = t_again_user;
  const bool taken = Word(Base(), place + 4) != 0;
  if (before != 0 && taken && NewEvent(kAlone, before)) {
    REXLOG_INFO("Extra players: player {} stands alone at something to move with the stick", PlayerNumber(before));
  }
  return SecondPlayersPartAgain(before != 0 || !taken);
}
// Somebody leaves (`who`): only when the place is still his, or it would be emptied for the one who stays.
bool LeavesAlone(uint32_t place, uint32_t who) {
  const bool his = Word(Base(), place + 4) != 0 && Word(Base(), place) == who;
  return SecondPlayersPartAgain(t_again_user != 0 || his);
}
bool ExtraPlayersWaggleComes(PPCRegister& r29) { return ComesAlone(r29.u32 + 52); }
bool ExtraPlayersWaggleLeaves(PPCRegister& r29, PPCRegister& r30) { return LeavesAlone(r29.u32 + 52, r30.u32); }
bool ExtraPlayersFlagComes(PPCRegister& r29) { return ComesAlone(r29.u32 + 48); }
bool ExtraPlayersFlagLeaves(PPCRegister& r29, PPCRegister& r30) { return LeavesAlone(r29.u32 + 48, r30.u32); }

bool ExtraPlayersWagglePush(PPCRegister& r31, PPCRegister& f31) {
  LogStick(f31.f64);
  thread_local uint32_t kept[2] = {};     // the game's own last stick, as players 1 and 2 left it
  thread_local uint32_t last[4][2] = {};  // the extra players' last sticks, by control user
  uint8_t* const base = Base();
  const uint32_t at = r31.u32 + 352;
  const uint32_t before = t_again_user;
  const bool again = SecondPlayersPartAgain(true);
  if (before == 0 && !again) return false;
  uint32_t* const from = before == 0 ? kept : last[before & 3];
  from[0] = Word(base, at);
  from[1] = Word(base, at + 4);
  const uint32_t* const to = again ? last[t_again_user & 3] : kept;
  rex::memory::store_and_swap<uint32_t>(base + at, to[0]);
  rex::memory::store_and_swap<uint32_t>(base + at + 4, to[1]);
  return again;
}

// ---- 47. The upgrade scene shows the player who bought it ------------------------------------------------------------
// CoL #183 (Toadbros2000): an upgrade bought by player 3 worked, but player 2 was moved to Persephone and zapped. The
// buy sub_826D32B0 notes the buyer's control user (the HUD's menu owner, sub_82204058() +8800) at +832 and sends
// Trig_Upgrade the event for player 1 when that is 0, else the one for player 2 (0x826D3674). The hub has a scene for
// each; in lux::CinemaTrigger's sub_827C4DE8 an actor called "Player" (hash 0x9FB57F53) is player 0, "Player2"
// (0xE8280B3C) player 1: the index in r26 finds him (sub_82821220), a stand-in with his figure takes his place in the
// scene (sub_827C2C70, which reads his control user from him), he is hidden and put down where the scene ends.
// Runs at 0x827C5C78 (mr r4,r26, where both names' ways meet): while +832 holds an extra player who plays, "Player2" is
// that player. The menu that opens again after the scene (sub_826B9B50) sets +832 back to -1; every other scene finds it
// there. r26 goes on to the lookup, the stand-in and the scene's own note of the actor, so all three name the same player.
// The same place tells scene_players_hook.cpp the actor (r24 its animation, r30 its name), as the loop had it.
void SceneActorSeen(uint32_t index, uint32_t animation, uint32_t name);
void ExtraPlayersUpgradeActor(PPCRegister& r26, PPCRegister& r24, PPCRegister& r30) {
  SceneActorSeen(r26.u32, r24.u32, r30.u32);
  if (r26.u32 != 1 || !On() || !AnyExtraPlaying()) return;
  const uint32_t buyer = Word(Base(), kUpgradeBuyer);
  if (buyer != 2 && buyer != 3) return;
  if (NextExtraIndex(Base(), buyer, true) != int(buyer)) return;
  r26.u64 = buyer;
  if (NewEvent(kUpgrade, buyer)) REXLOG_INFO("Extra players: the upgrade scene shows player {}", PlayerNumber(buyer));
}
// What cannon_seats_hook.cpp, extra_seats.cpp and rides_hook.cpp ask (extra_players_hook.h).
namespace ssarecomp {

static_assert(kExtraSlots == kExtras && kExtraSlotUser[0] == kExtraUser[0] && kExtraSlotUser[1] == kExtraUser[1]);

bool ExtraPlayersOn() { return On(); }

uint32_t ExtraPlayerInPlay(uint8_t* base, int slot) {
  if (!On() || !g_extras[slot].player || g_extras[slot].resting) return 0;
  return PlayerOfUser(base, kExtraUser[slot]);  // as sub_82821220 finds him, so not ExtraObject's third in the list
}

uint32_t PlayerWithUser(uint8_t* base, uint32_t user) { return PlayerOfUser(base, user); }

bool SceneTakesExtra(int slot) {
  if (!On() || !g_extras[slot].player || g_extras[slot].resting) return false;
  uint8_t* const base = Base();
  const uint32_t buyer = Word(base, kUpgradeBuyer);
  if (buyer == 2 || buyer == 3) return false;  // 47.
  const uint32_t object = PlayerOfUser(base, kExtraUser[slot]);
  return !object || !HasSeat(object);
}

void EndSceneFloor(PPCContext& ctx, uint8_t* base, int slot) { ForgetFloor(ctx, base, slot); }

PlayerLookupScope::PlayerLookupScope(uint32_t instead_of_0, uint32_t instead_of_1)
    : was_on_(g_line_remap), was_{g_line_index[0], g_line_index[1]} {
  g_line_index[0] = instead_of_0;
  g_line_index[1] = instead_of_1;
  g_line_remap = true;
}

PlayerLookupScope::~PlayerLookupScope() {
  g_line_remap = was_on_;
  g_line_index[0] = was_[0];
  g_line_index[1] = was_[1];
}

}  // namespace ssarecomp

std::optional<skylanders::ScreenPoint> ssarecomp::SkylanderOnScreen(uint32_t user) {
  if (user >= 4) return std::nullopt;
  std::lock_guard lock(g_spots_mutex);
  const ScreenSpot& spot = g_spots[user];
  if (HandClock::now() - spot.at > std::chrono::milliseconds(200)) return std::nullopt;
  return skylanders::ScreenPoint{spot.x, spot.y};
}
