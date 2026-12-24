// The rides with places for two, with four players (Core of Light #183): the Lava Walker (Arkeyan Armory, Level_025), the
// train (Lava Lakes Railway, Level_024), the catapult (Empire of Ice, Level_003), the dragon flights (Dragon's Peak,
// Level_046) and the ship (Pirate Seas, Level_008). The game takes players 1 and 2 away (stand-ins ride, their own Skylanders are hidden and held) and lets them go
// at the end. Players 3 and 4 were left where they stood, with the camera gone: they could fall, get hurt or fight out of
// the picture. On the train they were hidden already (extra_players_hook.cpp part 38) but ran, jumped and hit on. Now they
// vanish and stand still for the ride and are beside player 1 again at its end, as in the cannon (extra_seats.cpp). They
// have no part in the ride itself: every ride keeps aim, meters and stand-ins in arrays of two.
//
// How: after a ride's own update function, a look at its state. Read in the recompiled code 2026-12-24 (class and vtable from
// the game's type names, the updates are vtable slot 2):
//
// - lux::SpyroLavaWalker (vtable 0x820B0260), sub_8297B3E8, a jump to sub_8297AC78(this, dt). State +40, the next one +44,
//   entered by sub_82979870: 1 waiting, 2 the start (takes players 1 and 2), 3 riding, 4 its health is gone, 5 back to the
//   start of the path, 6 the end (lets them go).
// - lux::SpyroTrainPassenger (0x820B1340), sub_8299CAA0. State +140: 0 off, 1 started, 2 to 8 the first player jumps on and the
//   way to the end. A start that works goes from 1 to 2 in its first update; one that finds no rider stays at 1 and gets no
//   update any more, so 1 after an update is no ride (players 3 and 4 would sit until the level ends).
//   Start and end are messages, both in sub_8299BDC0(this, message): "Trigger" sets 1, 0x9CAA723D (the ride's scene
//   is over) sets 0, lets everybody go and takes the object off the update list.
// - lux::SpyroCatapultMaster (0x820AF0AC), sub_82946498. +156 is a byte, 1 while it runs: vtable slot 9 (sub_82946E98) starts it,
//   slot 10 (sub_82946D20) ends it, also from slot 1.
// - lux::SpyroDragonFlight (0x820AF950), sub_828DA0B0, a jump to sub_828D9EB0(this, dt). State +432, the next one +436: 1 the
//   start (takes the players), 2 flying, 3 hit, 4 back to the start of the path. It has no end state: the level deletes
//   the object, and slot 1 lets the players go.
// - lux::SpyroPlayerShip (0x820B0DE8), sub_828D02E8. It gets updates only between its two messages (sub_828CF328): 0x9A31239E,
//   "start sailing" (sub_828CEC18 hides players 1 and 2, holds them and sets the byte +41, which stays 1; it comes again
//   when the ship was sunk), and 0x574111EF, the end (sub_828CEA18 lets them go, then the object leaves the update list).
//   They are the names START_SAILING_MODE and STOP_SAILING_MODE (crc32). The level's data sends only the first: there the
//   ride goes on until the level ends (slot 1).
//
// Each update does nothing while +148 of sub_82856AA8()'s object is set (the pause) or dt is below 0, and neither do we.
// Slot 1 of every class is "leaves the level" (a deleted object, the level's end, a restart, a quit): there the seats end
// too, in case the ride never came to its own end. Safe: with extra_players off only the game's own function runs. With it
// on but no extra player in play nothing is written, and the one call is sub_82856AA8, which only gives the object manager's
// address. What we do to players 3 and 4 is what the cannon's seats do.
//
// The train could also not start at all: see sub_8299BDC0 below.

#include <atomic>
#include <chrono>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"

extern "C" {
void __imp__sub_8297AC78(PPCContext& __restrict ctx, uint8_t* base);  // the Lava Walker's update(this, dt)
void __imp__sub_829795D0(PPCContext& __restrict ctx, uint8_t* base);  // it leaves the level(this)
void __imp__sub_8299CAA0(PPCContext& __restrict ctx, uint8_t* base);  // the train's update(this, dt)
void __imp__sub_8299BDC0(PPCContext& __restrict ctx, uint8_t* base);  // a message for the train(this, message)
void __imp__sub_8299B6D0(PPCContext& __restrict ctx, uint8_t* base);  // it leaves the level(this)
void __imp__sub_82946498(PPCContext& __restrict ctx, uint8_t* base);  // the catapult's update(this, dt)
void __imp__sub_82946D20(PPCContext& __restrict ctx, uint8_t* base);  // its end(this), also when it leaves the level
void __imp__sub_828D9EB0(PPCContext& __restrict ctx, uint8_t* base);  // the dragon flight's update(this, dt)
void __imp__sub_828DA180(PPCContext& __restrict ctx, uint8_t* base);  // it leaves the level(this)
void __imp__sub_828D02E8(PPCContext& __restrict ctx, uint8_t* base);  // the ship's update(this, dt)
void __imp__sub_828CF328(PPCContext& __restrict ctx, uint8_t* base);  // a message for the ship(this, its hash's address)
void __imp__sub_828CF1B8(PPCContext& __restrict ctx, uint8_t* base);  // it leaves the level(this)

void sub_82856AA8(PPCContext& __restrict ctx, uint8_t* base);  // the object manager()
}

namespace {

using namespace ssarecomp::guest;  // Load, Store, GuestCalls
using Clock = std::chrono::steady_clock;

constexpr uint32_t kShipEnd = 0x574111EF;    // STOP_SAILING_MODE, the message that ends the ship's ride
constexpr uint32_t kNobodyYet = 0xFFFFFFFF;  // the train's +128 until a start message names its first rider

// The ride that runs, 0 none. Set by the updates on the game thread; the hooks that take a ride away only compare it on
// other objects, so it is atomic and the rest is touched by the one that finds its own ride.
std::atomic<uint32_t> g_ride{0};
Clock::time_point g_last_frame{};
ssarecomp::ExtraSeats g_seats{"Ride"};
// The object whose update runs now, and whether it left the level inside it: its memory may be gone then.
uint32_t g_updating = 0;
bool g_updating_gone = false;

bool AnyExtra(uint8_t* base) {
  return ssarecomp::ExtraPlayerInPlay(base, 0) != 0 || ssarecomp::ExtraPlayerInPlay(base, 1) != 0;
}

void End(PPCContext& ctx, uint8_t* base, const char* why) {
  if (AnyExtra(base)) REXLOG_INFO("Ride: {:08X} {}", g_ride.load(std::memory_order_relaxed), why);
  GuestCalls call(ctx, base);
  ssarecomp::FreeSeats(call, base, g_seats);  // also one who still waited for his seat
  g_ride.store(0, std::memory_order_relaxed);
}

// After a ride's own update of this frame. `busy`: it has the game's players now.
void AfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t ride, const char* name, bool busy, double dt) {
  const uint32_t ours = g_ride.load(std::memory_order_relaxed);
  if (!busy) {
    if (ours == ride) End(ctx, base, "is over");
    return;
  }
  const auto now = Clock::now();
  if (ours && ours != ride) {
    // Players 1 and 2 are on one ride at a time, and so are 3 and 4. One that stopped without its end lets them go.
    if (now - g_last_frame < std::chrono::seconds(2)) return;
    End(ctx, base, "stopped without its end");
  }
  g_last_frame = now;
  GuestCalls call(ctx, base);
  if (dt < 0.0 || Load(base, call(sub_82856AA8, 0) + 148) != 0) return;  // the pause
  // The first frame of the ride: whoever comes later comes in the middle, also when nobody was here now.
  const bool first = g_ride.load(std::memory_order_relaxed) != ride;
  if (first) {
    g_ride.store(ride, std::memory_order_relaxed);
    if (AnyExtra(base)) REXLOG_INFO("Ride: the {} {:08X} takes the players", name, ride);
  }
  ssarecomp::UpdateSeats(call, base, g_seats, first, dt);
  ssarecomp::KeepSeats(call, base, g_seats);
}

// One frame of a ride: the game's update, then ours. `busy` reads the state, only while the object is still there.
template <typename Busy>
void Frame(PPCContext& ctx, uint8_t* base, PPCFunc* update, const char* name, Busy busy) {
  if (!ssarecomp::ExtraPlayersOn()) {
    update(ctx, base);
    return;
  }
  const uint32_t ride = ctx.r3.u32;
  const double dt = ctx.f1.f64;
  g_updating = ride;
  g_updating_gone = false;
  update(ctx, base);
  g_updating = 0;
  if (!g_updating_gone) AfterUpdate(ctx, base, ride, name, busy(ride), dt);
}

// A ride leaves the level. Before the game's own function, which lets players 1 and 2 go.
void Gone(PPCContext& ctx, uint8_t* base) {
  const uint32_t ride = ctx.r3.u32;
  if (ride == g_updating) g_updating_gone = true;
  if (ride && ride == g_ride.load(std::memory_order_relaxed)) End(ctx, base, "leaves the level");
}

}  // namespace

REX_HOOK_RAW(sub_8297AC78) {
  Frame(ctx, base, __imp__sub_8297AC78, "Lava Walker", [&](uint32_t walker) {
    const uint32_t state = Load(base, walker + 40);
    return state >= 2 && state <= 5;
  });
}

REX_HOOK_RAW(sub_829795D0) {
  Gone(ctx, base);
  __imp__sub_829795D0(ctx, base);
}

REX_HOOK_RAW(sub_8299CAA0) {
  Frame(ctx, base, __imp__sub_8299CAA0, "train", [&](uint32_t train) { return Load(base, train + 140) > 1; });
}

// The train's messages (their hash at +12). The end: the object gets no update any more, so the seats end here.
//
// The start: a trigger box sends it, once, for the first player who walks into it. The game counts players 1 and 2 (+124) and
// notes which of them it was (+128, the other one +132), the first to jump on. When player 3 or 4 was first, +128 stays at
// the -1 of the constructor (sub_8299C040): in its first frame the ride hides everybody, finds no player -1 for its
// stand-in (sub_8299C160 returns at once) and switches itself off (sub_82209500, called at 0x8299CC10): everybody stays
// invisible, no ride and no second try. So then it is player 1, or player 2 when there is no player 1, as if he had been
// first. Safe: the word is only written while it is -1, which the game itself can't use, and only with an extra player in
// play.
REX_HOOK_RAW(sub_8299BDC0) {
  const uint32_t train = ctx.r3.u32;
  __imp__sub_8299BDC0(ctx, base);
  if (!ssarecomp::ExtraPlayersOn()) return;
  const uint32_t state = Load(base, train + 140);
  if (state == 0) {
    if (train == g_ride.load(std::memory_order_relaxed)) End(ctx, base, "is over");
    return;
  }
  const uint32_t riders = Load(base, train + 124);
  if (state != 1 || Load(base, train + 128) != kNobodyYet || riders == 0 || !AnyExtra(base)) return;
  const uint32_t first = riders == 1 && !ssarecomp::PlayerWithUser(base, 0) ? 1 : 0;
  Store(base, train + 128, first);
  if (riders == 2) Store(base, train + 132, first ^ 1);
  REXLOG_INFO("Ride: the train {:08X} was started by neither player 1 nor 2; player {} jumps on first", train, first + 1);
}

REX_HOOK_RAW(sub_8299B6D0) {
  Gone(ctx, base);
  __imp__sub_8299B6D0(ctx, base);
}

REX_HOOK_RAW(sub_82946498) {
  Frame(ctx, base, __imp__sub_82946498, "catapult", [&](uint32_t catapult) { return base[catapult + 156] != 0; });
}

REX_HOOK_RAW(sub_82946D20) {
  Gone(ctx, base);
  __imp__sub_82946D20(ctx, base);
}

REX_HOOK_RAW(sub_828D9EB0) {
  Frame(ctx, base, __imp__sub_828D9EB0, "dragon flight", [&](uint32_t flight) {
    const uint32_t state = Load(base, flight + 432);
    return state >= 1 && state <= 4;
  });
}

REX_HOOK_RAW(sub_828DA180) {
  Gone(ctx, base);
  __imp__sub_828DA180(ctx, base);
}

REX_HOOK_RAW(sub_828D02E8) {
  Frame(ctx, base, __imp__sub_828D02E8, "ship", [&](uint32_t ship) { return base[ship + 41] != 0; });
}

// The ship's end is a message, and it gets no update after it: the seats end here, once players 1 and 2 are free.
REX_HOOK_RAW(sub_828CF328) {
  const uint32_t ship = ctx.r3.u32;
  const uint32_t message = Load(base, ctx.r4.u32);
  __imp__sub_828CF328(ctx, base);
  if (message != kShipEnd || !ssarecomp::ExtraPlayersOn()) return;
  if (ship == g_updating) g_updating_gone = true;  // sent from inside its own update: that frame takes nobody again
  if (ship && ship == g_ride.load(std::memory_order_relaxed)) End(ctx, base, "is over");
}

REX_HOOK_RAW(sub_828CF1B8) {
  Gone(ctx, base);
  __imp__sub_828CF1B8(ctx, base);
}
