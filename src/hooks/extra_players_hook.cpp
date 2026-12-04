// A third player (Core of Light #183; experimental, off by default: extra_players). Spyro's Adventure knows two players
// (the game's numbers 0 and 1) and the companion (2); a third character figure on the portal is "too many Skylanders".
// With extra_players on, that figure plays as the game's player 3, with the fourth controller. Every table behind a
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
//     matrix): player 3's write overwrote the matrix and its seven reads took a matrix float as a character (the last
//     one crashed reading +16 of no node). They go to slots of our own.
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
//
// Every hook returns at once with extra_players off; then nothing differs from the game.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(extra_players, false, "Gameplay",
                    "Experimental: a third Skylander figure on the portal plays as player 3, with the fourth "
                    "controller (no HUD for it yet)");

namespace {

bool On() { return REXCVAR_GET(extra_players); }

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }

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

// ---- 1. The session's player -> pad table -------------------------------------------------------------------------
constexpr uint32_t kSession = 0x82C569B0;

void PadRead(uint32_t player, PPCRegister& pad, PPCRegister& table, uint32_t site) {
  (void)site;
  if (!On() || table.u32 != kSession || player != 3) return;
  pad.u64 = 3;
}

// ---- 2. The character manager's per-pad records -------------------------------------------------------------------
constexpr uint32_t kMgr = 0x82C59660;
constexpr uint32_t kRecords = 17120;
constexpr uint32_t kBytes = 17184;
constexpr uint32_t kCurrentPad = 17116;
constexpr uint32_t kFirstExtraPad = 3;
constexpr uint32_t kExtraPads = 3;  // pads 3, 4, 5
uint32_t g_block = 0;               // kExtraPads records of 32 bytes, then 8 pad bytes (index = pad)

uint32_t Block(uint8_t* base) {
  if (g_block) return g_block;
  const uint32_t size = kExtraPads * 32 + 8;
  const uint32_t block = rex::system::kernel_state()->memory()->SystemHeapAlloc(size);
  if (!block) return 0;
  std::memset(base + block, 0, size);
  for (uint32_t i = 0; i < kExtraPads; ++i) {  // set up as sub_8220FBF0 sets up the game's two
    const uint32_t r = block + 32 * i;
    rex::memory::store_and_swap<uint32_t>(base + r + 0, r);  // list 1 empty (points at itself)
    rex::memory::store_and_swap<uint32_t>(base + r + 4, r);
    rex::memory::store_and_swap<uint32_t>(base + r + 12, r + 12);  // list 2 empty
    rex::memory::store_and_swap<uint32_t>(base + r + 16, r + 12);
    rex::memory::store_and_swap<uint32_t>(base + r + 28, 0xFFFFFFFFu);  // as sub_828F3FD0's reset leaves it
  }
  g_block = block;
  REXLOG_INFO("Extra players: records for pads {}..{} at {:08X}", kFirstExtraPad, kFirstExtraPad + kExtraPads - 1, block);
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
  if (mgr != kMgr || pad < kFirstExtraPad || pad >= kFirstExtraPad + kExtraPads) return;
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
  for (uint32_t pad = kFirstExtraPad; pad < kFirstExtraPad + kExtraPads; ++pad) {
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
bool g_player3 = false;     // 8.: set right before player 3's give, cleared when its figure leaves

uint32_t HashBlock(uint8_t* base) {
  if (!g_hash_block) {
    g_hash_block = rex::system::kernel_state()->memory()->SystemHeapAlloc(32);
    if (g_hash_block) std::memset(base + g_hash_block, 0, 32);
  }
  return g_hash_block;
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

// The seventh read (sub_827F2758 0x827F28AC lwzx r9,r9,r26): its destination is its index register, so this one runs
// before the load and points the index at our slot.
void ExtraPlayersHashReadBefore(PPCRegister& index, PPCRegister& manager) {
  if (!On() || manager.u32 != kSpawnMgr || index.u32 < 12 || index.u32 >= 24) return;
  uint8_t* base = Base();
  const uint32_t block = HashBlock(base);
  if (block) index.u64 = uint32_t(block + (index.u32 - 12) - kSpawnMgr);
}

// ---- 3. Pad 3 is an active player while player 3 is there -----------------------------------------------------------
// (From right before the give on: the state machine may ask during the give, before player 3's character slot is set.)
extern "C" void __imp__sub_827EE4B8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827EE4B8) {
  if (On() && ctx.r4.u32 == 3 && (g_player3 || ExtraCharacter(base, 3) != 0)) {
    ctx.r3.u64 = 1;
    return;
  }
  __imp__sub_827EE4B8(ctx, base);
}

// ---- 5. The session's two-wide word and character arrays ----------------------------------------------------------
// sub_827E5078 at 0x827E5D5C, for player p (r30) of the session (r31): 4 bytes from *(session + 28) + 8 into
// session + 32 + 4p (r11, byte by byte) and the character (r27) into session + 184 + 4p (stwx r27,r7,r31). Before
// 0x827E5D78 (both addresses computed) a player >= 3 writes into our block instead.
namespace {
uint32_t g_session_block = 0;  // [0..2] the +32 array's words for players 3..5, [4..6] the +184 array's
}  // namespace
void ExtraPlayersSessionWrite(PPCRegister& dest_a, PPCRegister& index_b, PPCRegister& player, PPCRegister& session) {
  if (!On() || player.u32 < 3 || player.u32 > 5) return;
  uint8_t* base = Base();
  if (!g_session_block) {
    g_session_block = rex::system::kernel_state()->memory()->SystemHeapAlloc(32);
    if (!g_session_block) return;
    std::memset(base + g_session_block, 0, 32);
  }
  dest_a.u64 = g_session_block + 4 * (player.u32 - 3);
  index_b.u64 = uint32_t(g_session_block + 16 + 4 * (player.u32 - 3) - session.u32);
}

// ---- 6. The spawn queue's node for player 3 ------------------------------------------------------------------------
namespace {
// Player 1's current 3x4 matrix (its entity, object +12, +16..+60: the rotation, then the place at +52) into guest
// memory at dst (12 words), the place 2 units over in x. False without a player 1 (or with no sane place).
bool PlayerOneMatrix(uint8_t* base, uint32_t dst) {
  const uint32_t object = PlayerObject(base, 0);
  const uint32_t entity = object ? Word(base, object + 12) : 0;
  if (!HeapPointer(entity)) return false;
  std::memcpy(base + dst, base + entity + 16, 48);
  float x = WordFloat(base, dst + 36);
  if (!(x > -100000.f && x < 100000.f)) return false;
  x += 2.f;
  uint32_t bits;
  std::memcpy(&bits, &x, 4);
  rex::memory::store_and_swap<uint32_t>(base + dst + 36, bits);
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
  if (!PlayerOneMatrix(base, node.u32 + 12)) g_hold_next = true;
}

// ---- 7. User 3 in the pad poll --------------------------------------------------------------------------------------
extern "C" void __imp__sub_827F6218(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827F6218) {
  __imp__sub_827F6218(ctx, base);
  if (On() && ExtraCharacter(base, 3) != 0) base[0x82B8082Bu] = 1;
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
uint32_t g_given[4] = {};       // the portal manager's toy records given to player 3 (one at a time)
int g_third_missing = 0;        // frames without a third player in the list
bool g_third_seen = false;      // player 3 has been in the world since its give

// Player 3's object deleted as the world bounds check deletes an object (sub_82842F08: sub_82856AA8() for the object
// manager, sub_82855DE8(manager, &object + 12)); it leaves the player list as player 2 does when its figure goes.
void DeletePlayerThree(PPCContext& __restrict ctx, uint8_t* base) {
  const uint32_t third = PlayerObject(base, 2);
  if (!third) return;
  const uint64_t r1 = ctx.r1.u64;
  ctx.r1.u64 = r1 - 512;
  sub_82856AA8(ctx, base);
  ctx.r4.u64 = third + 12;
  sub_82855DE8(ctx, base);
  ctx.r1.u64 = r1;
}
}  // namespace

// The portal manager's update as the game has it, then its toy records (mgr + 4 + 88 * n, the holder's first word the
// state: 1 / 3 on the portal) looked at: only while both player slots (+5032 / +5036) hold toys on the portal, a
// character toy without a slot (its waiting field mgr + 5060 + 4 * n is 32) is given to player 3.
REX_HOOK_RAW(sub_8264A2D0) {
  const uint32_t mgr = ctx.r3.u32;
  __imp__sub_8264A2D0(ctx, base);
  if (!On()) return;
  const uint64_t saved_r3 = ctx.r3.u64;
  g_third_missing = PlayerObject(base, 2) ? 0 : g_third_missing + 1;
  // "Seen" only while a figure is player 3's: right after its figure left, the deleted player 3 stays in the list for
  // a few frames, and a "seen" from then made the next give look like one after a level load (a second give and
  // spawn, 2026-12-04 port test: players 1 and 2 were gone after it).
  bool given = false;
  for (uint32_t k = 0; k < 4; ++k) given = given || g_given[k] != 0;
  if (!g_third_missing && given) g_third_seen = true;
  auto present = [&](uint32_t record) {
    const uint32_t holder = record ? Word(base, record) : 0;
    const uint32_t state = holder ? Word(base, holder) : 0;
    return state == 1 || state == 3;
  };
  const uint32_t slot0 = Word(base, mgr + 5032), slot1 = Word(base, mgr + 5036);
  // Only while both player slots hold toys on the portal (as tested): at a level load the slots and records are
  // looked at before the game fills them, and a "left the portal" then would delete player 3 for nothing.
  if (!present(slot0) || !present(slot1)) return;
  for (uint32_t n = 0; n < 4; ++n) {
    const uint32_t rec = mgr + 4 + 88 * n;
    if (!present(rec)) {
      if (g_given[n]) {  // player 3's figure left the portal
        g_given[n] = 0;
        DeletePlayerThree(ctx, base);
        SetExtraCharacter(3, 0);
        g_third_seen = false;
        g_player3 = false;
        REXLOG_INFO("Extra players: player 3's figure left the portal; player 3 leaves");
      }
      continue;
    }
    if (rec == slot0 || rec == slot1 || Word(base, rec + 4) != 0) continue;
    const uint32_t field = Word(base, mgr + 5060 + 4 * n);
    // After a level load the game spawns two players; the toy waits for nothing (no 32). Player 3 is given and queued
    // again once it has been missing for 180 frames (its first join takes over 3 s: only after it was in the world).
    const bool again = g_given[n] && g_third_seen && g_third_missing > 180;
    if (!again && (g_given[n] || field != 32)) continue;
    bool other = false;  // one extra player for now: a fourth figure stays "too many" as in the game
    for (uint32_t k = 0; k < 4; ++k) other = other || (k != n && g_given[k]);
    if (other) continue;
    const uint32_t variant = (uint32_t(base[mgr + 375 + 32 * n]) << 8) | base[mgr + 374 + 32 * n];
    const uint32_t toy = (uint32_t(base[mgr + 373 + 32 * n]) << 8) | base[mgr + 372 + 32 * n];
    if (variant != 0) continue;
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
    if (character) {
      g_player3 = true;
      ctx.r3.u64 = session;
      ctx.r4.u64 = 3;
      ctx.r5.u64 = character;
      sub_827E2768(ctx, base);
      // As the game's own hand-over: the toy no longer waits for a slot.
      rex::memory::store_and_swap<uint32_t>(base + mgr + 5060 + 4 * n, field & ~32u);
      SetExtraCharacter(3, character);
      g_given[n] = rec;
      if (!again) {  // a fresh join: "seen" counts from this player 3 on
        g_third_seen = false;
        g_third_missing = 0;
      }
      if (again) {
        g_third_missing = 0;
        if (PlayerOneMatrix(base, buf + 64)) {  // queued as the join flow does (no flag: a node in the queue)
          ctx.r3.u64 = kSpawnMgr;
          ctx.r4.u64 = 3;
          ctx.r5.u64 = buf + 64;
          ctx.r6.u64 = 0;
          ctx.r7.u64 = 0;
          sub_827F3080(ctx, base);
        }
      }
      REXLOG_INFO("Extra players: toy {} plays as player 3 (character {:08X}){}", toy, character,
                  again ? ", again after a level load" : "");
    }
    ctx.r1.u64 = old_r1;
  }
  ctx.r3.u64 = saved_r3;
}
