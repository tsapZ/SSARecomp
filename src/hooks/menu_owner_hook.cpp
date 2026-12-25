// A menu listens to the player who opened it (Core of Light #183, seen with four controllers 2026-12-24: every controller
// scrolled player 4's Skylander page).
//
// Read in the recompiled code 2026-12-24. The HUD's input (sub_826D8448) opens the pause menu or a Skylander's page for one
// controller: sub_826B94C0(hud, 1, 1 << user) keeps that mask at the HUD's +828 (sub_826B9398) and writes it into every
// menu page (+1324, sub_82678680); a page's input, sub_8267FEC0, skips the controllers that are not in it. "More info" and
// the owner change set the mask of the page below to 0 while their box is up, and the box's own handler puts it back when B
// closes it (MoreInfoMSG, sub_826A0B10, and MoreInfoMSGP, sub_82696528). Two things are wrong there, also with two players:
//
// - It puts back 15, every controller, not the mask from before. From then on everybody moved the page.
//   MenuListenersHook gives it the menu's own mask (+828) instead.
// - The B is only looked for on players 1 and 2, so players 3 and 4 could not close their own box and the others could.
//   Now the one who opened it is asked: he stands in for both while the handler runs (PlayerLookupScope). For both, as
//   closing the box can bring up the page below at once, which looks its player up by the opener's number, 1 for player 2.
//
// So that nobody gets stuck: when the controller of the one who opened the menu is gone, or in a box also when his
// Skylander is, everybody may steer. For player 3's and 4's pause menu, player 1's controller counted before
// (#71, the same reason); this takes its place.
//
// With one player the second controller's buttons don't even get that far: the pad poll (sub_828989E0) empties a
// controller whose user has no player (his byte at 0x82B80828 + user is 0, sub_827F6218 writes them), so it could not
// close the page (laptop run page4b, 2026-12-25). While everybody may steer because the opener's controller is gone,
// all four bytes are 1 for the poll and get their values back right after it.
//
// Safe: a menu the game opens for everybody (mask 15, its message boxes and the menus of its scripts) stays as it is, a page
// with the mask 0 stays shut, and the masks written are ones the game writes itself. The page's own mask is put back
// after the one call that everybody may steer.
//
// The collection's page with the text of a story scroll (pStoryNovels, sub_826991D8) asks for the B of player 1 or 2 in the
// same way and then goes back to the list (0xB74B45EC, the CRC-32 of pStoryTablets, a page of the same menu). It gets the
// opener as the two boxes above. The scroll picked up in a level is another page, closed with A.
//
// One more box with a button, which nobody opened, so everybody may close it: the one that explains the Back button
// (lux::SpyroInstructionTrigger, sub_82783C60) goes away when player 1 presses it; player 2 is only asked when there is no
// player 1. With an extra player in play, whoever of the four presses this frame stands in for them during the call. Nobody
// pressing, or players 1 and 2 alone:
// the game's own question. Safe: only that lookup changes, no value of the game is written.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"
#include "portal_rex/portal_menu_input.h"

extern "C" {
void __imp__sub_8267FEC0(PPCContext& __restrict ctx, uint8_t* base);  // a menu page's input(page)
void __imp__sub_828989E0(PPCContext& __restrict ctx, uint8_t* base);  // the poll of the four pads, each frame
void __imp__sub_826A0B10(PPCContext& __restrict ctx, uint8_t* base);  // the box "More info" on the stats, each frame
void __imp__sub_82696528(PPCContext& __restrict ctx, uint8_t* base);  // the same on the powers
void __imp__sub_82783C60(PPCContext& __restrict ctx, uint8_t* base);  // the instruction box's update(trigger, dt)
void __imp__sub_826991D8(PPCContext& __restrict ctx, uint8_t* base);  // the collection's story text, each frame
}

namespace {

using namespace ssarecomp::guest;  // Load, Store
using Clock = std::chrono::steady_clock;
using ssarecomp::PlayerLookupScope;

constexpr uint32_t kOpenedFor = 0x82C56AF8 + 828;  // the open menu's mask, in sub_82204058()'s object
constexpr uint32_t kPageListeners = 1324;          // a page's
constexpr uint32_t kEverybody = 15;
constexpr uint32_t kPads = 0x82BC8DE8;             // the game's four controllers, by user
constexpr uint32_t kPadSize = 252;
constexpr uint32_t kPadFlags = 8;                  // bit 0: it is connected (sub_82854A20)
constexpr uint32_t kPadPressed = 148;              // pressed this frame
constexpr uint32_t kPadCounts = 0x82B80828;        // + user, a byte: his pad isn't emptied by the poll
constexpr uint32_t kB = 0x2000;                    // as the handlers ask
constexpr uint32_t kBack = 0x20;
constexpr uint32_t kControlFlags = 424;            // a player's; 0x80: his buttons don't count (sub_8281F378)
constexpr uint32_t kUsers[4] = {0, 1, ssarecomp::kExtraSlotUser[0], ssarecomp::kExtraSlotUser[1]};  // players 1 to 4

uint32_t Pad(uint32_t user) { return kPads + kPadSize * user; }

// Which users had a controller while a menu was open and lost it. The game's own flag isn't enough: player 1's stays set
// as long as there is a keyboard. Only the game thread's menu code comes here.
struct {
  bool had[4] = {};
  bool lost[4] = {};
  Clock::time_point asked{}, looked{};
} g_watch;

bool ControllerGone(uint8_t* base, uint32_t user) {
  const auto now = Clock::now();
  if (now - g_watch.asked > std::chrono::seconds(1)) g_watch = {};  // another menu
  g_watch.asked = now;
  if (now - g_watch.looked > std::chrono::milliseconds(250)) {
    g_watch.looked = now;
    for (uint32_t u = 0; u < 4; ++u) {
      const bool there = !skylanders::menu_input::PadsOfUser(u).empty();
      g_watch.lost[u] = !there && g_watch.had[u];
      g_watch.had[u] = g_watch.had[u] || there;
    }
  }
  return g_watch.lost[user] || (Load(base, Pad(user) + kPadFlags) & 1) == 0;
}

// None of those the mask names has a controller any more.
bool AllGone(uint8_t* base, uint32_t mask) {
  for (uint32_t user = 0; user < 4; ++user) {
    if ((mask >> user & 1) != 0 && !ControllerGone(base, user)) return false;
  }
  return true;
}

// When the last menu or box was up that everybody may steer because its opener's controller is gone. Both ask each frame.
std::atomic<Clock::rep> g_everybody{0};
void EverybodySteers() { g_everybody.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed); }

// Who opened the menu. 15 when the game doesn't say.
uint32_t MenuListeners(uint8_t* base) {
  const uint32_t mask = Load(base, kOpenedFor) & kEverybody;
  return mask ? mask : kEverybody;
}

// This player's button went down this frame, and it counts.
bool Pressed(uint8_t* base, uint32_t user, uint32_t player, uint32_t button) {
  return (Load(base, Pad(user) + kPadPressed) & button) != 0 && (Load(base, player + kControlFlags) & 0x80) == 0;
}

// A box's handler, with the player it may take the B from in the places of players 1 and 2.
void AskWhoOpened(PPCContext& ctx, uint8_t* base, PPCFunc* handler) {
  uint32_t mask = MenuListeners(base);
  if (mask != kEverybody && AllGone(base, mask)) {
    mask = kEverybody;
    EverybodySteers();
  }
  uint32_t somebody = PlayerLookupScope::kNobody, presser = PlayerLookupScope::kNobody, without_player = 0;
  const auto look = [&] {
    for (const uint32_t user : kUsers) {
      if ((mask >> user & 1) == 0) continue;
      const uint32_t player = ssarecomp::PlayerWithUser(base, user);
      if (!player) {
        without_player |= Load(base, Pad(user) + kPadPressed) & kB;
        continue;
      }
      if (somebody == PlayerLookupScope::kNobody) somebody = user;
      if (presser == PlayerLookupScope::kNobody && Pressed(base, user, player, kB)) presser = user;
    }
  };
  look();
  if (somebody == PlayerLookupScope::kNobody && mask != kEverybody) {  // his Skylander is off the portal
    mask = kEverybody;
    look();
  }
  if (presser == PlayerLookupScope::kNobody && without_player && mask == kEverybody &&
      somebody != PlayerLookupScope::kNobody) {
    // Player 1's controller is gone and the B comes from one that has no Skylander: the handler sees it on the Skylander
    // that is there.
    const uint32_t at = Pad(somebody) + kPadPressed, was = Load(base, at);
    Store(base, at, was | kB);
    PlayerLookupScope scope(somebody, somebody);
    handler(ctx, base);
    Store(base, at, was);
    return;
  }
  const uint32_t him = presser != PlayerLookupScope::kNobody ? presser : somebody;  // somebody: no B from him now
  PlayerLookupScope scope(him, him);
  handler(ctx, base);
}

// A box everybody may close, with the one who presses its button now in the places of players 1 and 2.
void AskEverybody(PPCContext& ctx, uint8_t* base, PPCFunc* handler, uint32_t button) {
  if (ssarecomp::ExtraPlayerInPlay(base, 0) || ssarecomp::ExtraPlayerInPlay(base, 1)) {
    for (const uint32_t user : kUsers) {
      const uint32_t player = ssarecomp::PlayerWithUser(base, user);
      if (!player || !Pressed(base, user, player, button)) continue;
      PlayerLookupScope scope(user, user);
      handler(ctx, base);
      return;
    }
  }
  handler(ctx, base);
}

}  // namespace

REX_HOOK_RAW(sub_82783C60) { AskEverybody(ctx, base, __imp__sub_82783C60, kBack); }

REX_HOOK_RAW(sub_826A0B10) { AskWhoOpened(ctx, base, __imp__sub_826A0B10); }
REX_HOOK_RAW(sub_826991D8) { AskWhoOpened(ctx, base, __imp__sub_826991D8); }
REX_HOOK_RAW(sub_82696528) { AskWhoOpened(ctx, base, __imp__sub_82696528); }

// After both handlers' li r29,15, the mask they give the page below when their box closes (config: 0x826A0D98, 0x826966C4).
void MenuListenersHook(PPCRegister& mask) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  mask.u64 = MenuListeners(base);
  REXLOG_INFO("Menu: the box is closed, the page listens to the controllers {:04b} again (user 3..0)", mask.u32);
}

REX_HOOK_RAW(sub_8267FEC0) {
  const uint32_t listeners = ctx.r3.u32 + kPageListeners;
  const uint32_t mask = Load(base, listeners);
  if (mask == 0 || mask >= kEverybody || !AllGone(base, mask)) {
    __imp__sub_8267FEC0(ctx, base);
    return;
  }
  static uint32_t told = 0;
  if (told != mask) {
    told = mask;
    REXLOG_INFO("Menu: the controller it was opened with is gone ({:04b}, user 3..0), everybody may steer it", mask);
  }
  EverybodySteers();
  Store(base, listeners, kEverybody);
  __imp__sub_8267FEC0(ctx, base);
  if (Load(base, listeners) == kEverybody) Store(base, listeners, mask);  // not when a button of this frame shut it
}

// The poll, with every controller let through while everybody steers a menu left by its opener (see the top). 200 ms: a few
// frames, so a slow one doesn't end it. Safe: the bytes are read only here, and they are put back.
REX_HOOK_RAW(sub_828989E0) {
  const Clock::rep last = g_everybody.load(std::memory_order_relaxed);
  if (last == 0 || Clock::now().time_since_epoch() - Clock::duration(last) > std::chrono::milliseconds(200)) {
    __imp__sub_828989E0(ctx, base);
    return;
  }
  uint8_t was[4];
  std::memcpy(was, base + kPadCounts, sizeof(was));
  std::memset(base + kPadCounts, 1, sizeof(was));
  __imp__sub_828989E0(ctx, base);
  std::memcpy(base + kPadCounts, was, sizeof(was));
}
