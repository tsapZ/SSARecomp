// Four seats in the cannon (Core of Light #183): the gate and airship cannons (lux::SpyroCannonBody, vtable 0x820AF030)
// have two, so players 3 and 4 stood beside them and could only wait. With extra_players on they now shoot as well: when
// the shooting starts they vanish as players 1 and 2 do, each gets his own aim, reticle, cooldown and shots of his
// Skylander's element (player 3 out of player 1's barrel, player 4 out of player 2's), and at the end they stand beside
// player 1 again. They don't jump in yet; that is the next step.
//
// How: the cannon's own functions run a second time each frame, on a block of our own in place of the cannon ("the
// shadow") and with players 3 and 4 looked up for players 1 and 2 (PlayerLookupScope). Read in the recompiled code
// 2026-12-24:
//
// - The cannon's update is vtable slot 2, sub_8277C520, a jump to sub_8277AEC0(cannon, dt). Its state is at +60, the next
//   one at +64: 2 waiting, 8 turning, 4..7 players 1 and 2 jump in, 9 and 11 shooting, 10 between two rounds, 14 (aim
//   only) / 15 / 12 the result, 16..19 they jump out (16 shows them again), 13 the end. It does nothing while +148 of
//   sub_82856AA8()'s object is set or dt is below 0.
// - In states 9 and 11 it calls, among others: sub_827700C0 (the aim, from the sticks), sub_82774710 (the reticles),
//   sub_82774D18 (the aim as a point in the world), sub_827750A8 (the last ray's hit, and the next ray), sub_82770AF0 per
//   player (holds him), sub_82776150 (who fires) and sub_8277AB68 (the shots). All get the cannon in r3 and find a player
//   by sub_82821220(0 or 1) only.
// - A shot flies from the barrel's muzzle to the target point and knows no player, so two players can share a barrel.
// - The fields these functions read, and so all that the shadow is given: +12/+16 the cannon's node, +108..+120 the aim,
//   +124/+128 the reticles' textures, +132..+144 their firing animation, +148..+192 the points, +196 and +368 the ray
//   queries, +580..+592 the two barrels (weak handles, only looked at), +860/+864 cooldowns, +868 its length, +896/+897 who
//   is there, +1136/+1140 the aim's speed and distance. Everything else stays 0: the shadow owns no camera, sound, light,
//   round list or message, so nothing is there to be released twice.
//
// The ray queries are the dangerous part. A query of 172 bytes is linked into the physics world by its address, in three
// places: a list (sub_8283D868 sends it, +124/+128), an array of new queries (+122 set) and the broadphase, which keeps it
// as a permanent entry (id at +136, sub_8283D700). sub_828379F0, which the cannon calls at its end, only leaves the list.
// The query's own destructor sub_8296ED68 leaves all three and releases its handles; the game calls it from the cannon's
// destructor (sub_82233438). So the shadow's two queries always go through sub_8296ED68: when the cannon ends, and
// before the cannon itself is taken away (sub_82779788, slot 1, the level's end and a quit) or destroyed (sub_82233438).
// The block is never freed, only used again; if the physics world went away in between, it is left alone for good.
//
// Threads: the object manager calls the game's per-frame updaters one after another (sub_82856610 walks the list at
// +72, sub_8213A0E8 sorts them in by priority). The objects' updates, so the cannon's too, are number 7 (sub_82856B58)
// and the physics step, which empties the array of new queries, is number 15 (sub_8283FF28): never at the same time. The
// game's own destructors run in the same list and take no lock. Sending a query does (sub_8283D868, the word at the
// world's +0x2803C), and whether a job on another thread ever sends one can't be seen in the code (they go through
// pointers), so RemoveQuery takes a query out of the array under that lock.
//
// Holding, hiding and letting go of a player: extra_seats.cpp, shared with the rides.
//
// The start: the waiting cannon (state 2) asks every frame sub_82770818(cannon), is player 1 or 2 within +1124, and then
// sub_82776408(), does player 1 or 2 press Y; both yes sets the next state 8 once. Both ask by the numbers 0 and 1 only, so
// players 3 and 4 could not start it (seen with four players 2026-12-24). When the game says no, the same two functions are
// asked once more with player 3, then player 4, in player 1's place. He has to be near himself, with health left, for his Y
// to count, and players 1 and 2's Y counts as before only while one of them is near. Who presses in the same frame makes no
// difference: it is one answer to one question. Players 1 and 2 are then put in as if one of them had pressed.
//
// The crosshairs: the game starts both in the middle, player 2's drawn over player 1's, so with two players only one is to
// be seen until somebody moves (kit run ssa_p4_cannon4, 2026-12-24, picture v3a_two). With four that was three crosshairs,
// blue, yellow, yellow. So with an extra player in play:
// - Players 1 to 4 start side by side (kStartAim). 1 and 2 are put there once, just before the update that begins to shoot
//   (+64, the next state, is 9): from then on the aim at +108..+120 is only moved by the sticks (sub_827700C0).
// - Each has his player's colour, as the rings under the Skylanders: 1 red, 2 green, 3 blue, 4 yellow. The game's two pictures
//   are a blue one (+124) and a yellow one (+128); 3 and 4 have them as they are, as they sit on the shadow's seats 0 and 1.
//   Players 1 and 2 are both drawn from the yellow one, which has red and green in it, times a colour: sub_82774498(picture,
//   width, height, aim) fills in a white one at r1+80 and hands it to sub_8213AF30(material, colour, picture, ..), as
//   sub_8288AD50 does with one that isn't white. The pictures themselves are not touched.
// Safe: with two players (or player 3 and 4 not in play) neither is done, every value written is one the game writes itself, and the
// colour is four floats on the caller's stack.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"

extern "C" {
void __imp__sub_8277AEC0(PPCContext& __restrict ctx, uint8_t* base);  // the cannon's update(cannon, dt)
void __imp__sub_82779788(PPCContext& __restrict ctx, uint8_t* base);  // the cannon leaves the level(cannon)
void __imp__sub_82233438(PPCContext& __restrict ctx, uint8_t* base);  // the cannon's destructor(cannon)
void __imp__sub_8277A448(PPCContext& __restrict ctx, uint8_t* base);  // a shot(weapon, target, element)
void __imp__sub_82774498(PPCContext& __restrict ctx, uint8_t* base);  // draw a reticle(picture, width, height, aim)
void __imp__sub_8213AF30(PPCContext& __restrict ctx, uint8_t* base);  // a material(material, colour, picture, ..)
void __imp__sub_82770818(PPCContext& __restrict ctx, uint8_t* base);  // is player 1 or 2 near(cannon)
void __imp__sub_82776408(PPCContext& __restrict ctx, uint8_t* base);  // does player 1 or 2 press Y()

void sub_82770AF0(PPCContext& __restrict ctx, uint8_t* base);  // hold player(cannon, 0 or 1)
void sub_827700C0(PPCContext& __restrict ctx, uint8_t* base);  // aim(cannon, dt)
void sub_82774710(PPCContext& __restrict ctx, uint8_t* base);  // draw the reticles(cannon)
void sub_82774D18(PPCContext& __restrict ctx, uint8_t* base);  // aim to world point(cannon)
void sub_827750A8(PPCContext& __restrict ctx, uint8_t* base);  // take the rays' hits, send the next(cannon)
void sub_827752E0(PPCContext& __restrict ctx, uint8_t* base);  // send the first rays(cannon)
void sub_82776150(PPCContext& __restrict ctx, uint8_t* base);  // who fires(cannon): 0, 1, 2 both, -1 nobody
void sub_8277AB68(PPCContext& __restrict ctx, uint8_t* base);  // fire(cannon, 0, 1 or 2)
void sub_82207330(PPCContext& __restrict ctx, uint8_t* base);  // a ray query's constructor(query)
void sub_8296ED68(PPCContext& __restrict ctx, uint8_t* base);  // a ray query's destructor(query)
void sub_82838BA8(PPCContext& __restrict ctx, uint8_t* base);  // a query out of the array of new ones(query)
void sub_828A1548(PPCContext& __restrict ctx, uint8_t* base);  // take a spinlock(lock)
void sub_82856AA8(PPCContext& __restrict ctx, uint8_t* base);  // the object manager()
}

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kCannonSize = 1552;            // sub_82777428 allocates this much for one
constexpr uint32_t kPhysicsWorld = 0x82BB4774;    // the pointer sub_8283D868 and sub_8296ED68 use
constexpr uint32_t kElements = 0x82AA5A38;        // the element's hash by player +764, as sub_8277AB68 reads it
constexpr uint32_t kQuery[2] = {196, 368};        // the ray queries, seat 0 and 1
constexpr uint32_t kBarrel[2] = {580, 588};       // the weapons' handles: seat 0 fires +580, seat 1 +588
constexpr uint32_t kTarget[2] = {172, 184};       // the ray's hit, the shot's target
constexpr uint32_t kCooldown[2] = {860, 864};
constexpr uint32_t kSeatTaken = 896;              // + seat, a byte
constexpr uint32_t kAim[2] = {108, 116};          // x, y on the screen, -1..1
constexpr uint32_t kYellowReticle = 128;          // player 2's picture
constexpr float kStartAim[4] = {-0.45f, -0.15f, 0.15f, 0.45f};  // players 1 to 4; a crosshair is 0.075 wide
// Players 1 and 2: the yellow picture (yellow, light yellow, white, a black edge) times this is red and green.
constexpr float kReticleColour[2][3] = {{1.0f, 0.22f, 0.18f}, {0.25f, 0.95f, 0.25f}};
constexpr uint32_t kWorldLock = 0x2803C;          // the physics world's lock, 0x30000 - 32708 in sub_8283D868
constexpr uint32_t kQueryIsNew = 122;             // the query's byte: it is in the array of new ones

using namespace ssarecomp::guest;  // Load, Store, LoadF, StoreF, Heap, GuestCalls
using ssarecomp::PlayerNumber;

// The cannon whose shadow runs. The game thread's update sets it; the two hooks that take a cannon away only compare it
// on other cannons, so it is atomic and the rest is touched by the one that finds its own cannon.
std::atomic<uint32_t> g_cannon{0};
uint32_t g_shadow = 0;  // the block, kept for the whole run
uint32_t g_world = 0;   // the physics world its queries went to
uint32_t g_state = 0;   // the cannon's state at our last frame
Clock::time_point g_last_frame{};
ssarecomp::ExtraSeats g_seats{"Cannon seats"};
uint32_t g_shots[2] = {};  // of the two who sit now, for the log
uint32_t g_without_us = 0;  // a cannon that already shot while neither player 3 nor 4 was in play
// The element last fired out of each barrel, by the game's players (0) and by ours (1); 0 nothing yet. And whose
// sub_8277AB68 runs now. Set and read inside the cannon's update only.
uint32_t g_fired[2][2] = {};
bool g_ours_fire = false;
// The cannon whose update runs now with an extra player in play, else 0: its crosshairs get their players' colours.
uint32_t g_coloured = 0;
// The colour for the next material made on this thread (sub_8213AF30 may run on others too), or null.
thread_local const float* t_colour = nullptr;
// The last shot sub_8277A448 made out of a barrel (for the log): its element, the live shots after it, the limit.
uint32_t g_shot_element = 0, g_shot_live = 0, g_shot_limit = 0;

// Both seats empty.
void FreeSeats(GuestCalls& call, uint8_t* base) {
  for (int s = 0; s < 2; ++s) {
    if (g_seats.seat[s].object) REXLOG_INFO("Cannon seats: player {} had {} shots", PlayerNumber(s), g_shots[s]);
    g_shots[s] = 0;
  }
  ssarecomp::FreeSeats(call, base, g_seats);
}

// A query out of the physics world. It is still in the array of new ones only when it was sent and no physics step came
// yet. The destructor takes it out of there without a lock (sub_82838BA8 at 0x8296EDA0), so we do that part first, under
// the lock a sender holds (see the top), and the destructor finds the byte cleared and skips it. Not the whole
// destructor: its sub_828379F0 takes the same lock, which would wait for itself. Safe: sub_82838BA8 calls only the
// array's growth, as the sender does under this lock.
void RemoveQuery(GuestCalls& call, uint8_t* base, uint32_t world, uint32_t query) {
  if (base[query + kQueryIsNew]) {
    call(sub_828A1548, world + kWorldLock);
    if (base[query + kQueryIsNew]) {
      call(sub_82838BA8, query);
      base[query + kQueryIsNew] = 0;
    }
    std::atomic_thread_fence(std::memory_order_seq_cst);  // the game's lwsync before it writes the 0
    Store(base, world + kWorldLock, 0);
  }
  call(sub_8296ED68, query);
}

// The shadow's rays out of the physics world and the seats empty. `why` for the log.
void End(PPCContext& ctx, uint8_t* base, const char* why) {
  if (!g_cannon.load(std::memory_order_relaxed)) return;
  GuestCalls call(ctx, base);
  const uint32_t world = Load(base, kPhysicsWorld);
  if (g_shadow && world && world == g_world) {
    for (const uint32_t query : kQuery) RemoveQuery(call, base, world, g_shadow + query);
    std::memset(base + g_shadow, 0, kCannonSize);  // nothing points at it any more; ready for the next cannon
    REXLOG_INFO("Cannon seats: {}; both rays are out of the physics world {:08X}", why, world);
  } else {
    // The world the queries hang in is gone: nothing to leave, and nothing of it may be touched. The block stays as it
    // is, the next cannon gets a new one.
    REXLOG_WARN("Cannon seats: {}, but the physics world changed ({:08X} -> {:08X}); the block {:08X} is left alone",
                why, g_world, world, g_shadow);
    g_shadow = 0;
  }
  FreeSeats(call, base);
  g_state = 0;
  g_cannon.store(0, std::memory_order_relaxed);
}

// What the real cannon may change while it runs: its node, the textures, the barrels, the settings.
void Refresh(uint8_t* base, uint32_t cannon) {
  static constexpr uint32_t kFields[] = {12, 16, 124, 128, 580, 584, 588, 592, 868, 1136, 1140};
  for (const uint32_t at : kFields) Store(base, g_shadow + at, Load(base, cannon + at));
}

bool Start(PPCContext& ctx, uint8_t* base, uint32_t cannon, uint32_t state) {
  if (!g_shadow) {
    g_shadow = rex::system::kernel_state()->memory()->SystemHeapAlloc(kCannonSize);  // 32-aligned, as the vectors need
    if (!g_shadow) return false;
  }
  std::memset(base + g_shadow, 0, kCannonSize);
  Refresh(base, cannon);
  std::memcpy(base + g_shadow + 148, base + cannon + 148, 48);  // the points, until the first ray is back
  for (int s = 0; s < 2; ++s) StoreF(base, g_shadow + kAim[s], kStartAim[2 + s]);
  Store(base, g_shadow + 140, 0xFFFFFFFFu);  // no firing animation
  Store(base, g_shadow + 144, 0xFFFFFFFFu);
  g_world = Load(base, kPhysicsWorld);
  if (!g_world) return false;
  GuestCalls call(ctx, base);
  for (const uint32_t query : kQuery) call(sub_82207330, g_shadow + query);
  call(sub_827752E0, g_shadow);
  g_cannon.store(cannon, std::memory_order_relaxed);
  g_state = state;
  for (ssarecomp::ExtraSeat& seat : g_seats.seat) seat = {};
  g_shots[0] = g_shots[1] = 0;
  std::memset(g_fired, 0, sizeof(g_fired));
  REXLOG_INFO("Cannon seats: the shooting starts at cannon {:08X} (state {}, round {} of {}), shadow {:08X}, world "
              "{:08X}, barrels {:08X} {:08X}, cooldown {:.2f} s",
              cannon, state, Load(base, cannon + 1476), Load(base, cannon + 1480), g_shadow, g_world,
              Load(base, cannon + kBarrel[0]), Load(base, cannon + kBarrel[1]), LoadF(base, cannon + 868));
  return true;
}

// Who sits where this frame.
void UpdateSeats(GuestCalls& call, uint8_t* base, bool at_start, double dt) {
  const uint32_t before[2] = {g_seats.seat[0].object, g_seats.seat[1].object};
  // With somebody gone the one who stays writes his element again with the next shot.
  if (ssarecomp::UpdateSeats(call, base, g_seats, at_start, dt)) g_fired[1][0] = g_fired[1][1] = 0;
  for (int s = 0; s < 2; ++s) {
    if (g_seats.seat[s].object == before[s]) continue;
    g_shots[s] = 0;
    // Until now the other one's aim was copied into his (sub_827700C0 with one seat empty).
    if (g_seats.seat[s].object) {
      StoreF(base, g_shadow + kAim[s], kStartAim[2 + s]);
      StoreF(base, g_shadow + kAim[s] + 4, 0.0f);
    }
  }
}

// Before the cannon's own update: players 1 and 2 start beside each other, and whether this frame's crosshairs are coloured.
void BeforeUpdate(uint8_t* base, uint32_t cannon) {
  g_coloured = 0;
  const uint32_t state = Load(base, cannon + 60), next = Load(base, cannon + 64);
  if (state != 9 && state != 11 && state != 14 && next != 9 && next != 11) return;  // no crosshairs
  if (!ssarecomp::ExtraPlayerInPlay(base, 0) && !ssarecomp::ExtraPlayerInPlay(base, 1)) return;
  g_coloured = cannon;
  if (next != 9 || state == 9) return;
  for (int s = 0; s < 2; ++s) {
    StoreF(base, cannon + kAim[s], kStartAim[s]);
    StoreF(base, cannon + kAim[s] + 4, 0.0f);
  }
}

void Fire(GuestCalls& call, uint8_t* base) {
  const int32_t who = int32_t(call(sub_82776150, g_shadow));
  if (who < 0) return;
  // With one seat empty, 0 or 1 fires both barrels, as for a player 1 who is alone; 2 is one barrel for each who is there.
  const bool both = g_seats.seat[0].object && g_seats.seat[1].object;
  g_shot_element = g_shot_live = g_shot_limit = 0;
  g_ours_fire = true;
  call(sub_8277AB68, g_shadow, both ? uint32_t(who) : 2u);
  g_ours_fire = false;
  for (int s = 0; s < 2; ++s) {
    const ssarecomp::ExtraSeat& seat = g_seats.seat[s];
    if (!seat.object || (who != 2 && who != s)) continue;
    ++g_shots[s];
    if (g_shots[s] > 5 && g_shots[s] % 25 != 0) continue;
    const uint32_t at = g_shadow + kTarget[s];
    REXLOG_INFO("Cannon seats: player {}'s shot {} (element {:08X}) to {:.1f} {:.1f} {:.1f}, aim {:.2f} {:.2f}; last "
                "shot made: element {:08X}, {} in the air of at most {}",
                PlayerNumber(s), g_shots[s], Load(base, kElements + 4 * (Load(base, seat.object + 764) & 15)),
                LoadF(base, at), LoadF(base, at + 4), LoadF(base, at + 8), LoadF(base, g_shadow + 108 + 8 * s),
                LoadF(base, g_shadow + 112 + 8 * s), g_shot_element, g_shot_live, g_shot_limit);
  }
}

// After the cannon's own update of this frame.
void AfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t cannon, double dt) {
  const uint32_t state = Load(base, cannon + 60);
  const bool shooting = state == 9 || state == 11;
  const uint32_t ours = g_cannon.load(std::memory_order_relaxed);
  if (ours != cannon) {
    if (!shooting && state != 10 && state != 14) {  // every other frame of every cannon ends here
      if (g_without_us == cannon) g_without_us = 0;
      return;
    }
    if (!ssarecomp::ExtraPlayerInPlay(base, 0) && !ssarecomp::ExtraPlayerInPlay(base, 1)) {
      g_without_us = cannon;  // whoever comes now comes in the middle
      return;
    }
    if (!shooting) return;
  }
  const auto now = Clock::now();
  if (ours && ours != cannon) {
    // Level_018 has three cannons. Players 1 and 2 sit in one at a time, and so do 3 and 4: the first one keeps them.
    if (now - g_last_frame < std::chrono::seconds(2)) {
      static uint32_t told = 0;
      if (told != cannon) {
        told = cannon;
        REXLOG_WARN("Cannon seats: cannon {:08X} starts while players 3 and 4 still sit in {:08X}", cannon, ours);
      }
      return;
    }
    // The other one stopped without its end: its block may still be in the physics world. Its players are let go, or
    // they would stay hidden and held for good.
    REXLOG_WARN("Cannon seats: cannon {:08X} never ended; its block {:08X} is left alone", ours, g_shadow);
    {
      GuestCalls call(ctx, base);
      FreeSeats(call, base);
    }
    g_shadow = 0;
    g_cannon.store(0, std::memory_order_relaxed);
  }
  {
    // The update did nothing in this frame (the pause): neither do we.
    GuestCalls call(ctx, base);
    const uint32_t manager = call(sub_82856AA8, 0);
    if (dt < 0.0 || Load(base, manager + 148) != 0) {
      g_last_frame = now;
      return;
    }
  }
  const bool first = ours != cannon;
  if (first && !Start(ctx, base, cannon, state)) return;
  g_last_frame = now;
  const bool at_start = first && g_without_us != cannon;
  if (first) g_without_us = 0;
  if (!first && state != g_state) {
    REXLOG_INFO("Cannon seats: the cannon goes from state {} to {} (round {} of {})", g_state, state,
                Load(base, cannon + 1476), Load(base, cannon + 1480));
  }
  g_state = state;

  switch (state) {
    case 9:
    case 11:
    case 14: {
      Refresh(base, cannon);
      GuestCalls call(ctx, base);
      UpdateSeats(call, base, at_start, dt);
      for (int s = 0; s < 2; ++s) base[g_shadow + kSeatTaken + s] = g_seats.seat[s].object ? 1 : 0;
      if (!g_seats.any()) {
        // Somebody is still arriving: his rays go on (no player is looked up in there), so that his first shot has its target.
        call(sub_82774D18, g_shadow);
        call(sub_827750A8, g_shadow);
        return;
      }
      const auto user = [](int s) {
        return g_seats.seat[s].object ? ssarecomp::kExtraSlotUser[s] : ssarecomp::PlayerLookupScope::kNobody;
      };
      ssarecomp::PlayerLookupScope lookups(user(0), user(1));
      for (int s = 0; s < 2; ++s) {
        if (g_seats.seat[s].object) call(sub_82770AF0, g_shadow, uint32_t(s));
      }
      call.WithFloat(sub_827700C0, g_shadow, dt);
      call(sub_82774710, g_shadow);
      call(sub_82774D18, g_shadow);
      call(sub_827750A8, g_shadow);
      if (!shooting) return;
      for (const uint32_t at : kCooldown) {
        const float left = LoadF(base, g_shadow + at);
        if (left > 0.0f) StoreF(base, g_shadow + at, left - float(dt));
      }
      // Not in our first frame: the target is still the one copied from the cannon.
      if (!first) Fire(call, base);
      return;
    }
    case 10: {
      // Between two rounds the game sets its cooldowns back (0x8277889C) and goes on with the aim's points and the rays, but
      // not with the sticks and the reticles (from 0x8277BB4C). So do we, or the next round's first shot would fly to the
      // last round's target.
      Refresh(base, cannon);
      for (const uint32_t at : kCooldown) Store(base, g_shadow + at, 0);
      GuestCalls call(ctx, base);
      call(sub_82774D18, g_shadow);
      call(sub_827750A8, g_shadow);
      return;
    }
    case 12:
    case 15:
      return;
    case 16:
    case 17:
    case 18:
    case 19: {
      GuestCalls call(ctx, base);
      for (int s = 0; s < 2; ++s) {
        if (g_seats.seat[s].object && ssarecomp::ExtraPlayerInPlay(base, s) == g_seats.seat[s].object) {
          ssarecomp::ShowSeat(call, base, g_seats, s);
        }
      }
      return;
    }
    default:  // 13, or a reset (vtable slot 4, sub_82779C08, puts it into state 1)
      End(ctx, base, state == 13 ? "the cannon is done" : "the cannon was reset");
  }
}

}  // namespace

REX_HOOK_RAW(sub_8277AEC0) {
  const uint32_t cannon = ctx.r3.u32;
  const double dt = ctx.f1.f64;
  if (!ssarecomp::ExtraPlayersOn()) {
    __imp__sub_8277AEC0(ctx, base);
    return;
  }
  BeforeUpdate(base, cannon);
  __imp__sub_8277AEC0(ctx, base);
  g_coloured = 0;
  AfterUpdate(ctx, base, cannon, dt);
}

namespace {
// The cannon that asks for its start now, and whether one of the game's own two players is near it. Set by the first
// question, read by the second, both in sub_8277AEC0 on the game thread.
uint32_t g_asking = 0;
bool g_own_near = true;
constexpr uint32_t kHealth = 688;        // a player's health (extra_players_hook.cpp, the HUD)
constexpr uint32_t kControlFlags = 424;  // 0x80: his buttons don't count (sub_8281F378)

// Player 3 (slot 0) or 4 stands near this cannon and can press.
bool ExtraIsNear(PPCContext& ctx, uint8_t* base, uint32_t cannon, int slot) {
  const uint32_t player = ssarecomp::ExtraPlayerInPlay(base, slot);
  if (!player || !Heap(Load(base, player + 12)) || LoadF(base, player + kHealth) <= 0.0f ||
      (Load(base, player + kControlFlags) & 0x80) != 0) {
    return false;
  }
  ssarecomp::PlayerLookupScope him(ssarecomp::kExtraSlotUser[slot], ssarecomp::PlayerLookupScope::kNobody);
  GuestCalls call(ctx, base);
  return (call(__imp__sub_82770818, cannon) & 0xFF) != 0;
}
}  // namespace

REX_HOOK_RAW(sub_82770818) {
  const uint32_t cannon = ctx.r3.u32;
  __imp__sub_82770818(ctx, base);
  if (!ssarecomp::ExtraPlayersOn()) return;
  g_asking = cannon;
  g_own_near = (ctx.r3.u32 & 0xFF) != 0;
  for (int s = 0; s < 2 && (ctx.r3.u32 & 0xFF) == 0; ++s) {
    if (ExtraIsNear(ctx, base, cannon, s)) ctx.r3.u64 = 1;  // also raises the barrels, as for players 1 and 2
  }
}

REX_HOOK_RAW(sub_82776408) {
  if (!ssarecomp::ExtraPlayersOn() || !g_asking) {
    __imp__sub_82776408(ctx, base);
    return;
  }
  const uint32_t cannon = g_asking;
  g_asking = 0;
  if (g_own_near) {
    __imp__sub_82776408(ctx, base);
    if ((ctx.r3.u32 & 0xFF) != 0) return;
  }
  ctx.r3.u64 = 0;
  for (int s = 0; s < 2; ++s) {
    if (!ExtraIsNear(ctx, base, cannon, s)) continue;
    bool pressed;
    {
      ssarecomp::PlayerLookupScope him(ssarecomp::kExtraSlotUser[s], ssarecomp::PlayerLookupScope::kNobody);
      GuestCalls call(ctx, base);
      pressed = (call(__imp__sub_82776408, 0) & 0xFF) != 0;
    }
    if (!pressed) continue;
    REXLOG_INFO("Cannon seats: player {} starts the cannon", PlayerNumber(s));
    ctx.r3.u64 = 1;
    return;
  }
}

// One crosshair (called from sub_82774710 only, on the game thread): r6 is the aim it is for, so whose it is. The
// shadow's, players 3 and 4, stay as they are.
REX_HOOK_RAW(sub_82774498) {
  const uint32_t aim = ctx.r6.u32;
  const uint32_t picture = g_coloured ? Load(base, g_coloured + kYellowReticle) : 0;
  if (picture && (aim == g_coloured + kAim[0] || aim == g_coloured + kAim[1])) {
    ctx.r3.u64 = picture;
    t_colour = kReticleColour[aim == g_coloured + kAim[0] ? 0 : 1];
  }
  __imp__sub_82774498(ctx, base);
  t_colour = nullptr;
}

// The material of the crosshair: its colour, on the stack of sub_82774498, before it is copied. A dozen calls in the game make
// one here; without a colour set this is one comparison.
REX_HOOK_RAW(sub_8213AF30) {
  if (t_colour) {
    for (uint32_t i = 0; i < 3; ++i) StoreF(base, ctx.r4.u32 + 4 * i, t_colour[i]);
    t_colour = nullptr;
  }
  __imp__sub_8213AF30(ctx, base);
}

// The cannon leaves the level (vtable slot 1: the level's end, a chapter restart, a quit). The game takes the cannon's own
// two rays back here.
REX_HOOK_RAW(sub_82779788) {
  if (ctx.r3.u32 == g_cannon.load(std::memory_order_relaxed)) End(ctx, base, "the cannon leaves the level");
  __imp__sub_82779788(ctx, base);
}

// The cannon's destructor (from slot 0, sub_822333E0), in case it comes without the call above.
REX_HOOK_RAW(sub_82233438) {
  if (ctx.r3.u32 == g_cannon.load(std::memory_order_relaxed)) End(ctx, base, "the cannon is destroyed");
  __imp__sub_82233438(ctx, base);
}

// A shot out of a barrel. After making it the function counts the weapon's live shots (list at +76) and ends the oldest
// ones above the limit in the shot's data (+32, read at 0x8277A754 only). It counts all of them, whatever their element
// (the loop at 0x8277A744), against the limit of the element fired. So two players on one barrel would take each
// other's shots out of the air: once the other side (the game's players or ours) fired out of this barrel, the limit
// of its element is added. Safe: the word is changed for this one call and put back; the functions the call hands the data
// to (sub_8299EC20, sub_8266A0E0, sub_82670BB0) read other fields of it. The data is found as the function does it: the
// weapon's list at +52, its nodes {+4 next, +8 element, +12 data}, the last match.
REX_HOOK_RAW(sub_8277A448) {
  const uint32_t weapon = ctx.r3.u32, element = ctx.r5.u32;
  const uint32_t cannon = g_cannon.load(std::memory_order_relaxed);
  int barrel = -1;
  if (cannon && Heap(weapon)) {
    // The cannon keeps the barrel's node (sub_827756D8 hands it over), the weapon has it at +12.
    const uint32_t node = Load(base, weapon + 12);
    for (int s = 0; s < 2; ++s) {
      if (node && Load(base, cannon + kBarrel[s]) == node) barrel = s;
    }
  }
  if (barrel < 0) {
    __imp__sub_8277A448(ctx, base);
    return;
  }
  g_fired[g_ours_fire ? 1 : 0][barrel] = element;
  const uint32_t others = g_fired[g_ours_fire ? 0 : 1][barrel];
  uint32_t data = 0, others_data = 0;
  uint32_t entry = Load(base, weapon + 56);
  for (int n = 0; n < 64 && entry != weapon + 52 && Heap(entry); ++n) {
    if (Load(base, entry + 8) == element) data = Load(base, entry + 12);
    if (others && Load(base, entry + 8) == others) others_data = Load(base, entry + 12);
    entry = Load(base, entry + 4);
  }
  const uint32_t limit = Heap(data) ? Load(base, data + 32) : 0;
  const uint32_t others_limit = Heap(others_data) ? Load(base, others_data + 32) : 0;
  const bool shared = limit > 0 && limit <= 64 && others_limit > 0 && others_limit <= 64;
  if (shared) Store(base, data + 32, limit + others_limit);
  __imp__sub_8277A448(ctx, base);
  if (shared) Store(base, data + 32, limit);
  g_shot_element = element;
  g_shot_limit = shared ? limit + others_limit : limit;
  g_shot_live = 0;
  for (uint32_t shot = Load(base, weapon + 80); shot != weapon + 76 && Heap(shot) && g_shot_live < 999;
       shot = Load(base, shot + 4)) {
    ++g_shot_live;
  }
}
