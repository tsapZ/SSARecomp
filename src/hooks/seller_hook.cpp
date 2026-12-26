// A shop character in the hub (run_seller, off by default): a second copy of one of the hub's own characters
// stands by the tree near the balloon, shows the game's own button over the head, and a press ends up in TalkedTo below
// instead of in one of the story's talks. When he is made and who has the shop is the library's (portal_rex/run_seller.h);
// here is only what Spyro's Adventure does for it, up to the press that opens the library's shop page (portal_rex/run_shop.h).
//
// How the hub makes a character (read in the recompiled code and in the level archives, 2026-12-24):
//
// - The hub's archive (mission.str and mission_stage2.str to 6) has one object layer with all its characters. A character
//   there is a named object with a lux::CharacterSpawnManager (vtable 820AA52C, loader sub_8281B9F0(layer, data)), which is
//   switched off (+104) until a message comes, then makes its character within the next frames (sub_8281B538, sub_8281BDA0)
//   and keeps it in the list at +88. The manager has the layer it came from at +352.
// - sub_82878078(out, layer, name hash, matrix) copies a named object of a layer to another place; the level scripts'
//   spawn(name, x, y, z) is a wrapper round it (sub_8291FF00). The copy brings its own manager, so it makes its own character
//   once it is told to.
// - Beside the manager the object has a lux::CharacterDefinition (vtable 820AA48C), which can make the character too, on its
//   own: sub_8281E7A0, what a message without a name ends in (sub_8278F2F0). It keeps him in the list at +188.
// - Only the manager then gives the character the parts of a second named object (its +344, sub_82877D80, called by
//   sub_8281BDA0): for the hub's characters their script and their button. The first two versions sent the copy a message
//   without a name: the definition answered it and the manager never made anybody, so he stood there without a button
//   (log of 2026-12-24 22:18: manager on, made 0). Now the hook asks the definition and makes the manager's call itself.
// - The script enters its character into the hub's table npcPointers under a fixed name, so a copy with it takes the
//   original's place in the story. That is why he gets the parts of "lockdoorABT", the one object that has the same button
//   (in range 6, on from the start) and no script. All six archives have it in the same layer. The copy's manager stays off
//   and keeps its own name at +344: at its start it deletes the object of that name from the hub (sub_8281AB98), which for
//   "lockdoorABT" would be the real button of the locked door.
// - The button is a lux::ActionButtonTrigger (vtable 820AE734; its states: extra_players_hook.cpp, part 15). A press sets
//   its next state (+196) to 6 and keeps the player at +180; sub_8278ACE8 then goes there: only the button nearest to him,
//   and only when no other press was taken before (the byte at 82BB4CFB), sends its messages. That is the press TalkedTo
//   gets, and the reason why two players never get through in the same moment. The messages (they are the locked door's) stay
//   out: sub_8279AD58 sends nothing while +39 of its block (+68 of the button) is 0.
//
// The copy is made at the start of the game's per-frame update, where the kit's spawn was tried (run ssa_hugo3: copies of
// three hub characters, visible, the originals untouched). Everything counts the game's frames and reads the game's memory
// only, so two copies of the game that run in step place and hear the seller alike. Taking the setting back works from the
// next time the hub loads.

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "hooks/seller_hook.h"
#include "hooks/shop_cards_hook.h"
#include "hooks/where_hook.h"
#include "portal_rex/run_seller.h"
#include "portal_rex/run_shop.h"

REXCVAR_DECLARE(bool, run_seller);    // the library's (portal_rex/run_rules.cpp)
REXCVAR_DECLARE(bool, run_shop);
REXCVAR_DECLARE(bool, run_soul_gems);
bool FourPlayers();                   // extra_players_hook.cpp: a fourth figure can play (player 4, user 2)
bool SessionScreenUp(uint8_t* base);  // extra_players_hook.cpp: a join or a needs-rest screen up

extern "C" void __imp__sub_8281B9F0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8278ACE8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_82877D80(PPCContext& __restrict ctx, uint8_t* base);  // add parts(layer, node reference, name hash)
extern "C" void sub_82878078(PPCContext& __restrict ctx, uint8_t* base);  // copy(out, layer, name hash, matrix)
extern "C" void sub_8281E810(PPCContext& __restrict ctx, uint8_t* base);  // start(character definition), once
extern "C" void sub_8281E7A0(PPCContext& __restrict ctx, uint8_t* base);  // make the character(character definition)
extern "C" void sub_8214E508(PPCContext& __restrict ctx, uint8_t* base);  // weak reference(out, counted reference)
extern "C" void sub_821395F0(PPCContext& __restrict ctx, uint8_t* base);  // release a counted reference(its counts)
extern "C" void sub_82131DC8(PPCContext& __restrict ctx, uint8_t* base);  // release a weak reference(its counts)

namespace {

bool SellerWanted() { return REXCVAR_GET(run_seller) && REXCVAR_GET(run_shop) && REXCVAR_GET(run_soul_gems); }

// CRC-32 of the names, as the level data keeps them.
constexpr uint32_t kHub = 0xD1F4E59D;             // "Level_Hub"
constexpr uint32_t kModel = 0x6EFA7F3A;           // "Banker": the character that is copied
constexpr uint32_t kButtonOnly = 0x7AD4E90D;      // "lockdoorABT"
constexpr uint32_t kDefinition = 0xCB25593A;      // "CharacterDefinition"
constexpr uint32_t kActionButton = 0x31B945CB;    // "ActionButtonTrigger"

constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12;  // where_hook.cpp
constexpr uint32_t kInCinematic = 0x82BB49F6;        // the game's "in a cutscene" byte (gather_hook.cpp). Read only.
constexpr uint32_t kPressTaken = 0x82BB4CFB;         // a button trigger has taken a press. Read only.
// While one of these is not 0 the button triggers' update (sub_8278B6F0) hides the icons or does nothing. Read only, for the log.
constexpr uint32_t kHidden1 = 0x82CA3700 + 80;   // a word, of the level manager
constexpr uint32_t kHidden2 = 0x82CA3700 + 116;  // a signed byte, above 0
constexpr uint32_t kHidden3 = 0x82C569B0 + 56;   // a word
constexpr uint32_t kHidden4 = 0x82C7CD20 + 148;  // a word

// By the tree beside the balloon, looking at the camera: the rows of the turn (half a turn round z), then the place.
constexpr std::array<float, 12> kPlace = {-1, 0, 0, 0, -1, 0, 0, 0, 1, -21.26f, -2.01f, 20.7f};

// The players (extras.cpp, level_star_hook.cpp). Read only.
constexpr uint32_t kPlayers = 0x82AB9C94;          // the player list, a ring round it: {previous, next, object, its counts}
constexpr uint32_t kHealthComponent = 0x118B3297;  // on his Skylander (+12 of the object): its component at +4, health at +688

uint32_t Load(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
void Store(uint8_t* base, uint32_t at, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + at, v); }
bool Heap(uint32_t v) { return v >= 0x40000000u && v < 0x80000000u; }

// Calls into the game from a hook, on a frame below the caller's; every register and the floating-point mode are as
// before afterwards (as in cannon_seats_hook.cpp).
class GuestCalls {
 public:
  GuestCalls(PPCContext& ctx, uint8_t* base) : ctx_(ctx), base_(base), saved_(ctx) {
    ctx_.r1.u64 = saved_.r1.u64 - 512;
  }
  ~GuestCalls() {
    ctx_ = saved_;
    ctx_.fpscr.restoreGuestBits(saved_.fpscr.csr);
  }
  GuestCalls(const GuestCalls&) = delete;
  GuestCalls& operator=(const GuestCalls&) = delete;

  uint32_t scratch() const { return saved_.r1.u32 - 256; }  // 256 bytes
  void operator()(PPCFunc* fn, uint32_t r3, uint32_t r4 = 0, uint32_t r5 = 0, uint32_t r6 = 0) {
    ctx_.r3.u64 = r3;
    ctx_.r4.u64 = r4;
    ctx_.r5.u64 = r5;
    ctx_.r6.u64 = r6;
    fn(ctx_, base_);
  }

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  PPCContext saved_;
};

// The hub's layer with the characters, from its last load (the loader may have a thread of its own).
std::atomic<uint32_t> g_layer{0};
// The rest is the game thread's: the frame hook and the button triggers.
uint32_t g_node = 0, g_counts = 0;  // the seller's own node in the scene: a weak reference (the node, its counts)
uint32_t g_state = 0;               // his button's state in the last frame, for the log

// A part of an object by its class (sub_828759B0): the table at +156 has +160 buckets, each a ring of
// {previous, next, class, part}.
uint32_t Part(uint8_t* base, uint32_t node, uint32_t name) {
  const uint32_t buckets = Load(base, node + 160), table = Load(base, node + 156);
  if (buckets == 0 || !Heap(table)) return 0;
  const uint32_t bucket = table + 8 * (name % buckets);
  uint32_t entry = Load(base, bucket + 4);
  for (int k = 0; k < 64 && entry != bucket && Heap(entry); ++k, entry = Load(base, entry + 4)) {
    if (Load(base, entry + 8) == name) return Load(base, entry + 12);
  }
  return 0;
}

// The object of a weak reference, 0 once the game has deleted it.
uint32_t Alive(uint8_t* base, uint32_t object, uint32_t counts) {
  return Heap(object) && Heap(counts) && Load(base, counts + 4) != 0 ? object : 0;
}

// The seller's own node in the scene, 0 while there is none.
uint32_t SellerNode(uint8_t* base) { return Alive(base, g_node, g_counts); }

// His button's states for the log (1 off, 2 and 3 wait for somebody near, 4 the icon is up, 6 pressed).
void WatchButton(uint8_t* base, uint32_t node) {
  const uint32_t button = node ? Part(base, node, kActionButton) : 0;
  const uint32_t state = Heap(button) ? Load(base, button + 192) : 0;
  if (state == g_state) return;
  if (state) {
    REXLOG_INFO("Seller: his button {:08X} is in state {} (was {}), on {}, hidden by {} {} {} {}", button, state, g_state,
                base[button + 157], Load(base, kHidden1), int(int8_t(base[kHidden2])), Load(base, kHidden3),
                Load(base, kHidden4));
  } else {
    REXLOG_WARN("Seller: his button is gone (was in state {}), his node is {:08X}", g_state, node);
  }
  g_state = state;
}

// The hub is gone, or he is made anew: nothing of the old one is kept.
void Forget(PPCContext& ctx, uint8_t* base) {
  if (g_counts) {
    GuestCalls call(ctx, base);
    call(sub_82131DC8, g_counts);
  }
  g_node = g_counts = g_state = 0;
}

void PlaceSeller(PPCContext& ctx, uint8_t* base) {
  Forget(ctx, base);
  const uint32_t layer = g_layer.load(std::memory_order_acquire);
  if (!Heap(layer)) {
    REXLOG_WARN("Seller: the hub's characters were not seen while it loaded, nobody placed");
    return;
  }
  GuestCalls call(ctx, base);
  const uint32_t out = call.scratch(), weak = out + 8, matrix = out + 32;
  for (size_t k = 0; k < kPlace.size(); ++k) {
    uint32_t bits;
    std::memcpy(&bits, &kPlace[k], sizeof(bits));
    Store(base, matrix + 4 * uint32_t(k), bits);
  }
  Store(base, out, 0);
  Store(base, out + 4, 0);
  call(sub_82878078, out, layer, kModel, matrix);
  const uint32_t copy = Load(base, out), counts = Load(base, out + 4);
  if (!Heap(copy) || !Heap(counts)) {
    REXLOG_WARN("Seller: the game made no copy of the character");
    return;
  }
  // The level owns the copy and deletes it when it ends; the reference that came back is not needed any more.
  call(sub_821395F0, counts);
  const uint32_t definition = Part(base, copy, kDefinition);
  if (!Heap(definition)) {
    REXLOG_WARN("Seller: the copy {:08X} has no character definition", copy);
    return;
  }
  if (base[definition + 56] == 0) call(sub_8281E810, definition);  // as the game does before the first message
  call(sub_8281E7A0, definition);
  const uint32_t newest = Load(base, definition + 188);  // its characters: a ring round +188, each a weak reference at +8
  const uint32_t character =
      newest != definition + 188 && Heap(newest) ? Alive(base, Load(base, newest + 8), Load(base, newest + 12)) : 0;
  if (!character || !Heap(Load(base, character + 12))) {
    REXLOG_WARN("Seller: the definition {:08X} made no character (model {:08X})", definition, Load(base, definition + 172));
    return;
  }
  // His node is a counted reference at +12 of the character: the manager's call for the parts takes it from there too.
  call(sub_82877D80, layer, character + 12, kButtonOnly);
  call(sub_8214E508, weak, character + 12);
  g_node = Load(base, weak);
  g_counts = Load(base, weak + 4);
  const uint32_t button = Part(base, g_node, kActionButton);
  REXLOG_INFO("Seller: placed at {:.2f} {:.2f} {:.2f}, character {:08X}, node {:08X}, button {:08X}", kPlace[9], kPlace[10],
              kPlace[11], character, g_node, button);
  if (!button) {
    REXLOG_WARN("Seller: he got no button: layer {:08X} with names {:08X} {}", layer, Load(base, layer + 156),
                Load(base, layer + 160));
  }
}

// Who pressed the button, until the next frame.
struct {
  bool wanted = false;
  uint32_t player = 0, user = 0, visit = 0;
} g_shop;

// The game's control user as a player, 0 to 3: the third player's is 3, the fourth's 2 (extra_players_hook.h).
uint32_t PlayerOfUser(uint32_t user) { return user == 3 ? 2 : user == 2 ? 3 : user; }

// The players with a Skylander in the hub that stands, bit n for player n + 1.
uint32_t Standing(uint8_t* base) {
  uint32_t mask = 0, node = Load(base, kPlayers + 4);
  for (int k = 0; k < 16 && node != kPlayers && Heap(node); ++k, node = Load(base, node + 4)) {
    const uint32_t object = Alive(base, Load(base, node + 8), Load(base, node + 12));
    const uint32_t control = object ? Load(base, object + 396) : 0;
    const uint32_t skylander = object ? Load(base, object + 12) : 0;
    if (!Heap(control) || !Heap(skylander)) continue;
    const uint32_t user = Load(base, control + 28);
    if (user > 3 || (user == 2 && !FourPlayers())) continue;  // user 2 is the companion's unless four can play
    const uint32_t part = Part(base, skylander, kHealthComponent);
    const uint32_t health = Heap(part) ? Load(base, part + 4) : 0;
    if (Heap(health)) {
      const uint32_t bits = Load(base, health + 688);
      if (static_cast<int32_t>(bits) <= 0) continue;  // a float not above 0
    }
    mask |= 1u << PlayerOfUser(user);
  }
  return mask;
}

// A player pressed the button in front of the seller.
void TalkedTo(uint32_t user) {
  if (user > 3) return;
  const uint32_t player = PlayerOfUser(user);
  const auto answer = skylanders::run::SellerTalkedTo(player);
  if (answer.open) g_shop = {true, player, user, answer.visit};  // opened with the next frame, not inside the button
}

void OpenShop(PPCContext& ctx, uint8_t* base) {
  if (!g_shop.wanted) return;
  g_shop.wanted = false;
  if (ssarecomp::OpenShopCards(ctx, base, g_shop.player, g_shop.user, g_shop.visit)) return;
  skylanders::run::OpenShopPage(g_shop.player, g_shop.visit);
}

}  // namespace

namespace ssarecomp {

void SellerFrame(PPCContext& ctx, uint8_t* base) {
  if (!InLevel(base) || Load(base, kCurrentLevel) != kHub) {
    Forget(ctx, base);  // a level was asked for, the hub is still there: the first frame of that comes before the load
    skylanders::run::SellerFrame({});
    return;
  }
  ShopCardsFrame(ctx, base);
  OpenShop(ctx, base);
  if (!SellerWanted() && g_counts == 0) return;
  skylanders::run::SellerSight sight;
  sight.in_hub = true;
  sight.calm = base[kInCinematic] == 0;
  sight.cutscene = !sight.calm;
  const uint32_t node = SellerNode(base);
  if (g_counts) WatchButton(base, node);
  sight.there = node != 0;
  sight.may_open = sight.calm && !SessionScreenUp(base);
  sight.players = Standing(base);
  if (skylanders::run::SellerFrame(sight).make) PlaceSeller(ctx, base);
}

}  // namespace ssarecomp

// A spawn manager is loaded: the layer (r3) of the hub's own Banker, whose name the loader keeps at +4 of the layer while it
// makes him (sub_82877628; a copy has none). Only when a level loads and when something is copied. The last one counts: each
// load of the hub makes him again.
REX_HOOK_RAW(sub_8281B9F0) {
  if (Load(base, ctx.r3.u32 + 4) == kModel) g_layer.store(ctx.r3.u32, std::memory_order_release);
  __imp__sub_8281B9F0(ctx, base);
}

// A button trigger goes to its next state; 6 is a press. Not every frame: only when a state changes.
REX_HOOK_RAW(sub_8278ACE8) {
  const uint32_t self = ctx.r3.u32;
  if (g_counts == 0 || Load(base, self + 196) != 6 || Load(base, self + 12) != SellerNode(base)) {
    __imp__sub_8278ACE8(ctx, base);
    return;
  }
  const uint32_t player = Alive(base, Load(base, self + 180), Load(base, self + 184));
  const uint32_t control = player ? Load(base, player + 396) : 0;  // his controller, its user index at +28
  const bool taken = base[kPressTaken] != 0;
  const uint8_t sends = base[self + 107];
  base[self + 107] = 0;
  __imp__sub_8278ACE8(ctx, base);
  base[self + 107] = sends;
  if (!taken && base[kPressTaken] != 0 && Heap(control)) TalkedTo(Load(base, control + 28));
}
