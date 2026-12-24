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
// Holding a player without the game's dummy (lux::CinemaCharacterDummy, for players 1 and 2): sub_82770AF0 alone takes
// him out of the physics (flag 2 in his node's +96, flag 4 in his +424), so he neither falls nor collides, but his state
// machine runs on and the fire button would make the invisible Skylander attack. The dummy's constructor sub_827C2C70
// also sets flag 8 in the node's +96 and sends the node "cinema on" (sub_82225800(node, 1)): the player's handler
// sub_82205578 -> sub_82821430(player, 1) stops him and sets flag 0x200 in +424, and with it his update sub_828266C8
// leaves out his state machine and his movement (+400, +408). We do the same, and the reverse at the end, as the
// dummy's end does.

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
#include "hooks/gather_hook.h"

extern "C" {
void __imp__sub_8277AEC0(PPCContext& __restrict ctx, uint8_t* base);  // the cannon's update(cannon, dt)
void __imp__sub_82779788(PPCContext& __restrict ctx, uint8_t* base);  // the cannon leaves the level(cannon)
void __imp__sub_82233438(PPCContext& __restrict ctx, uint8_t* base);  // the cannon's destructor(cannon)
void __imp__sub_8277A448(PPCContext& __restrict ctx, uint8_t* base);  // a shot(weapon, target, element)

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
void sub_82856AA8(PPCContext& __restrict ctx, uint8_t* base);  // the object manager()
void sub_82205E20(PPCContext& __restrict ctx, uint8_t* base);  // player to state(player, state, now, force)
void sub_82225800(PPCContext& __restrict ctx, uint8_t* base);  // cinema on / off(node, 1 or 0)
void sub_82145DB0(PPCContext& __restrict ctx, uint8_t* base);  // a node's opacity(node, f1)
void sub_8296BB80(PPCContext& __restrict ctx, uint8_t* base);  // an attached part(out handle, list, n)
void sub_821395F0(PPCContext& __restrict ctx, uint8_t* base);  // release a handle's reference(count)
}

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kCannonSize = 1552;            // sub_82777428 allocates this much for one
constexpr uint32_t kPhysicsWorld = 0x82BB4774;    // the pointer sub_8283D868 and sub_8296ED68 use
constexpr uint32_t kGameState = 0x82AA602C;       // 2 while a level runs (extra_players_hook.cpp)
constexpr uint32_t kElements = 0x82AA5A38;        // the element's hash by player +764, as sub_8277AB68 reads it
constexpr uint32_t kQuery[2] = {196, 368};        // the ray queries, seat 0 and 1
constexpr uint32_t kBarrel[2] = {580, 588};       // the weapons' handles: seat 0 fires +580, seat 1 +588
constexpr uint32_t kTarget[2] = {172, 184};       // the ray's hit, the shot's target
constexpr uint32_t kCooldown[2] = {860, 864};
constexpr uint32_t kSeatTaken = 896;              // + seat, a byte
constexpr uint32_t kStandingState = 0xB6CF4158;   // the state the cannon puts players 1 and 2 in at the start (0x8277AFF8)
// Player +424 (4: out of the physics, 8: no control, 0x1000: in the cannon, 0x40: set up) and his node's +96 (2 and 0x80 the
// same two on the node, 8: in a cinema, 0x20000: drawn), as sub_82770AF0 sets and state 13 (0x82779398) clears them.
constexpr uint32_t kPlayerHeld = 4 | 8 | 0x1000, kPlayerSetUp = 0x40;
constexpr uint32_t kNodeHeld = 2 | 0x80, kNodeCinema = 8, kNodeDrawn = 0x20000;
constexpr int kJoinFrames = 60;                   // a Skylander put on in the middle: let him come in first

uint32_t Load(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
void Store(uint8_t* base, uint32_t at, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + at, v); }
float LoadF(uint8_t* base, uint32_t at) {
  const uint32_t bits = Load(base, at);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}
void StoreF(uint8_t* base, uint32_t at, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  Store(base, at, bits);
}
// The game's own heap; our block is outside it.
bool Heap(uint32_t v) { return v >= 0x40000000u && v < 0x80000000u; }

// Calls into the game from a hook: a frame below the caller's with a scratch place in it, and every register (the
// floating-point mode on the host too, as gather_hook.cpp) as it was afterwards.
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

  uint32_t scratch() const { return saved_.r1.u32 - 256; }
  uint32_t operator()(PPCFunc* fn, uint32_t r3, uint32_t r4 = 0, uint32_t r5 = 0, uint32_t r6 = 0) {
    ctx_.r3.u64 = r3;
    ctx_.r4.u64 = r4;
    ctx_.r5.u64 = r5;
    ctx_.r6.u64 = r6;
    fn(ctx_, base_);
    return ctx_.r3.u32;
  }
  uint32_t WithFloat(PPCFunc* fn, uint32_t r3, double f1) {
    ctx_.f1.f64 = f1;
    return (*this)(fn, r3);
  }

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  PPCContext saved_;
};

struct Seat {
  uint32_t object = 0;     // the player who sits here, 0 nobody
  bool our_cinema = false;  // we switched his cinema on (it wasn't already)
  bool shown = false;       // state 16 was here: he is drawn again
  float at[3] = {};         // where he stood when he sat down, for the log
  uint32_t waiting_for = 0;  // a player who came in the middle, and the frames he has been there
  int waited = 0;
  uint32_t shots = 0;
};

// The cannon whose shadow runs. The game thread's update sets it; the two hooks that take a cannon away only compare it
// on other cannons, so it is atomic and the rest is touched by the one that finds its own cannon.
std::atomic<uint32_t> g_cannon{0};
uint32_t g_shadow = 0;  // the block, kept for the whole run
uint32_t g_world = 0;   // the physics world its queries went to
uint32_t g_state = 0;   // the cannon's state at our last frame
Clock::time_point g_last_frame{};
Seat g_seats[2];
// The last shot sub_8277A448 made out of a barrel (for the log): its element, the live shots after it, the limit.
uint32_t g_shot_element = 0, g_shot_live = 0, g_shot_limit = 0;

uint32_t PlayerNumber(int seat) { return uint32_t(seat) + 3; }
bool AnySeat() { return g_seats[0].object || g_seats[1].object; }

// The player drawn or not, he and the up to 32 parts attached to him (+824), as the game's two loops do it for players
// 1 and 2: 0x82778494 hides (state 9), 0x82779264 shows (state 16).
void Draw(GuestCalls& call, uint8_t* base, uint32_t object, bool drawn) {
  const auto set = [&](uint32_t node) {
    if (!Heap(node)) return;
    const uint32_t flags = Load(base, node + 96);
    Store(base, node + 96, drawn ? flags | kNodeDrawn : flags & ~kNodeDrawn);
    call.WithFloat(sub_82145DB0, node, drawn ? 1.0 : 0.0);
  };
  set(Load(base, object + 12));
  const uint32_t parts = Load(base, object + 824);
  if (!Heap(parts)) return;
  const uint32_t out = call.scratch();
  for (uint32_t n = 0; n < 32; ++n) {
    call(sub_8296BB80, out, parts, n);  // a counted reference, released below; none past the end
    const uint32_t part = Load(base, out), count = Load(base, out + 4);
    if (Heap(part)) set(Load(base, part + 12));
    if (count) call(sub_821395F0, count);
  }
}

void TakeSeat(GuestCalls& call, uint8_t* base, int s, uint32_t object) {
  const uint32_t node = Load(base, object + 12);
  if (!Heap(node)) return;
  Seat& seat = g_seats[s];
  seat = Seat{};
  seat.object = object;
  for (int k = 0; k < 3; ++k) seat.at[k] = LoadF(base, node + 52 + 4 * k);
  const uint32_t player_flags = Load(base, object + 424), node_flags = Load(base, node + 96);
  // Already in a cinema of the game's: that one holds him, and ends it.
  seat.our_cinema = (node_flags & kNodeCinema) == 0;
  if (seat.our_cinema) {
    call(sub_82205E20, object, kStandingState, 1, 1);
    Store(base, node + 96, Load(base, node + 96) | kNodeCinema);
    call(sub_82225800, node, 1);  // draws him fully again, so before Draw
  }
  Draw(call, base, object, false);
  REXLOG_INFO("Cannon seats: player {} sits down (object {:08X} at {:.1f} {:.1f} {:.1f}, flags {:08X} -> {:08X}, node "
              "{:08X} -> {:08X}, element {:08X})",
              PlayerNumber(s), object, seat.at[0], seat.at[1], seat.at[2], player_flags, Load(base, object + 424),
              node_flags, Load(base, node + 96), Load(base, kElements + 4 * (Load(base, object + 764) & 15)));
}

void ShowSeat(GuestCalls& call, uint8_t* base, int s) {
  Seat& seat = g_seats[s];
  if (!seat.object || seat.shown) return;
  seat.shown = true;
  Draw(call, base, seat.object, true);
  const uint32_t node = Load(base, seat.object + 12);
  if (!Heap(node)) return;
  const float dx = LoadF(base, node + 52) - seat.at[0], dy = LoadF(base, node + 56) - seat.at[1],
              dz = LoadF(base, node + 60) - seat.at[2];
  REXLOG_INFO("Cannon seats: player {} is drawn again, moved by {:.2f} {:.2f} {:.2f} while he was held",
              PlayerNumber(s), dx, dy, dz);
}

// The flags state 13 clears for players 1 and 2, then the cinema off as the dummy's end (sub_827C1210) does it.
void LeaveSeat(GuestCalls& call, uint8_t* base, int s) {
  Seat& seat = g_seats[s];
  if (!seat.object) return;
  ShowSeat(call, base, s);
  Store(base, seat.object + 424, Load(base, seat.object + 424) & ~kPlayerHeld);
  const uint32_t node = Load(base, seat.object + 12);
  if (Heap(node)) {
    Store(base, node + 96, Load(base, node + 96) & ~(kNodeHeld | (seat.our_cinema ? kNodeCinema : 0)));
    if (seat.our_cinema) call(sub_82225800, node, 0);
  }
  ssarecomp::RequestExtraToFirst(ssarecomp::kExtraSlotUser[s]);
  REXLOG_INFO("Cannon seats: player {} is free again after {} shots (flags {:08X}, node {:08X}); on to player 1",
              PlayerNumber(s), seat.shots, Load(base, seat.object + 424), Heap(node) ? Load(base, node + 96) : 0);
}

// The shadow's rays out of the physics world and the seats empty. `why` for the log.
void End(PPCContext& ctx, uint8_t* base, const char* why) {
  if (!g_cannon.load(std::memory_order_relaxed)) return;
  GuestCalls call(ctx, base);
  const uint32_t world = Load(base, kPhysicsWorld);
  if (g_shadow && world && world == g_world) {
    for (const uint32_t query : kQuery) call(sub_8296ED68, g_shadow + query);
    std::memset(base + g_shadow, 0, kCannonSize);  // nothing points at it any more; ready for the next cannon
    REXLOG_INFO("Cannon seats: {}; both rays are out of the physics world {:08X}", why, world);
  } else {
    // The world the queries hang in is gone: nothing to leave, and nothing of it may be touched. The block stays as it
    // is, the next cannon gets a new one.
    REXLOG_WARN("Cannon seats: {}, but the physics world changed ({:08X} -> {:08X}); the block {:08X} is left alone",
                why, g_world, world, g_shadow);
    g_shadow = 0;
  }
  const bool playing = Load(base, kGameState) == 2;  // else the level goes, and the players with it
  for (int s = 0; s < 2; ++s) {
    if (playing && g_seats[s].object && ssarecomp::ExtraPlayerInPlay(base, s) == g_seats[s].object) {
      LeaveSeat(call, base, s);
    } else if (g_seats[s].object) {
      REXLOG_INFO("Cannon seats: player {} had {} shots; his Skylander goes with the level or already left",
                  PlayerNumber(s), g_seats[s].shots);
    }
    g_seats[s] = Seat{};
  }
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
  // Both of the game's reticles start in the middle; these beside it, player 3's on the left.
  StoreF(base, g_shadow + 108, -0.3f);
  StoreF(base, g_shadow + 116, 0.3f);
  Store(base, g_shadow + 140, 0xFFFFFFFFu);  // no firing animation
  Store(base, g_shadow + 144, 0xFFFFFFFFu);
  g_world = Load(base, kPhysicsWorld);
  if (!g_world) return false;
  GuestCalls call(ctx, base);
  for (const uint32_t query : kQuery) call(sub_82207330, g_shadow + query);
  call(sub_827752E0, g_shadow);
  g_cannon.store(cannon, std::memory_order_relaxed);
  g_state = state;
  for (Seat& seat : g_seats) seat = Seat{};
  REXLOG_INFO("Cannon seats: the shooting starts at cannon {:08X} (state {}, round {} of {}), shadow {:08X}, world "
              "{:08X}, barrels {:08X} {:08X}, cooldown {:.2f} s",
              cannon, state, Load(base, cannon + 1476), Load(base, cannon + 1480), g_shadow, g_world,
              Load(base, cannon + kBarrel[0]), Load(base, cannon + kBarrel[1]), LoadF(base, cannon + 868));
  return true;
}

// Who sits where this frame. The seats at the start are taken at once; a Skylander put on later waits until his
// arrival is over.
void UpdateSeats(GuestCalls& call, uint8_t* base, bool first) {
  for (int s = 0; s < 2; ++s) {
    Seat& seat = g_seats[s];
    const uint32_t object = ssarecomp::ExtraPlayerInPlay(base, s);
    if (seat.object && object != seat.object) {
      REXLOG_INFO("Cannon seats: player {}'s Skylander {:08X} left in the middle after {} shots", PlayerNumber(s),
                  seat.object, seat.shots);
      seat = Seat{};
    }
    if (!object || seat.object || (Load(base, object + 424) & kPlayerSetUp) == 0) continue;
    if (!first) {
      if (seat.waiting_for != object) seat.waiting_for = object, seat.waited = 0;
      if (++seat.waited < kJoinFrames) continue;
    }
    TakeSeat(call, base, s, object);
  }
}

void Fire(GuestCalls& call, uint8_t* base) {
  const int32_t who = int32_t(call(sub_82776150, g_shadow));
  if (who < 0) return;
  // With one seat empty, 0 or 1 fires both barrels, as for a player 1 who is alone; 2 is one barrel for each who is there.
  const bool both = g_seats[0].object && g_seats[1].object;
  g_shot_element = g_shot_live = g_shot_limit = 0;
  call(sub_8277AB68, g_shadow, both ? uint32_t(who) : 2u);
  for (int s = 0; s < 2; ++s) {
    Seat& seat = g_seats[s];
    if (!seat.object || (who != 2 && who != s)) continue;
    ++seat.shots;
    if (seat.shots > 5 && seat.shots % 25 != 0) continue;
    const uint32_t at = g_shadow + kTarget[s];
    REXLOG_INFO("Cannon seats: player {}'s shot {} (element {:08X}) to {:.1f} {:.1f} {:.1f}, aim {:.2f} {:.2f}; last "
                "shot made: element {:08X}, {} in the air of at most {}",
                PlayerNumber(s), seat.shots, Load(base, kElements + 4 * (Load(base, seat.object + 764) & 15)),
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
    if (!shooting) return;  // every other frame of every cannon ends here
    if (!ssarecomp::ExtraPlayerInPlay(base, 0) && !ssarecomp::ExtraPlayerInPlay(base, 1)) return;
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
    // The other one stopped without its end: its block may still be in the physics world.
    REXLOG_WARN("Cannon seats: cannon {:08X} never ended; its block {:08X} is left alone", ours, g_shadow);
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
  const bool new_state = first || state != g_state;
  if (!first && new_state) {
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
      UpdateSeats(call, base, first);
      for (int s = 0; s < 2; ++s) base[g_shadow + kSeatTaken + s] = g_seats[s].object ? 1 : 0;
      if (!AnySeat()) return;
      const auto user = [](int s) {
        return g_seats[s].object ? ssarecomp::kExtraSlotUser[s] : ssarecomp::PlayerLookupScope::kNobody;
      };
      ssarecomp::PlayerLookupScope lookups(user(0), user(1));
      for (int s = 0; s < 2; ++s) {
        if (g_seats[s].object) call(sub_82770AF0, g_shadow, uint32_t(s));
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
      // Not in a round's first frame: the target is still the last round's.
      if (!new_state) Fire(call, base);
      return;
    }
    case 10:  // the next round: the game sets its cooldowns back too (0x8277889C)
      for (const uint32_t at : kCooldown) Store(base, g_shadow + at, 0);
      return;
    case 12:
    case 15:
      return;
    case 16:
    case 17:
    case 18:
    case 19: {
      GuestCalls call(ctx, base);
      for (int s = 0; s < 2; ++s) {
        if (g_seats[s].object && ssarecomp::ExtraPlayerInPlay(base, s) == g_seats[s].object) ShowSeat(call, base, s);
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
  __imp__sub_8277AEC0(ctx, base);
  if (ssarecomp::ExtraPlayersOn()) AfterUpdate(ctx, base, cannon, dt);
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
// ones above the limit in the shot's data (+32, read at 0x8277A754 only). The limit is per barrel, so two players on one
// barrel would take each other's shots out of the air: while they share it the limit is twice as high, as if each had
// a barrel of his own. Safe: the word is changed for this one call and put back; the functions the call hands the data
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
  uint32_t data = 0;
  uint32_t entry = Load(base, weapon + 56);
  for (int n = 0; n < 64 && entry != weapon + 52 && Heap(entry); ++n) {
    if (Load(base, entry + 8) == element) data = Load(base, entry + 12);
    entry = Load(base, entry + 4);
  }
  const uint32_t limit = Heap(data) ? Load(base, data + 32) : 0;
  const bool shared = g_seats[barrel].object && limit > 0 && limit <= 64;
  if (shared) Store(base, data + 32, limit * 2);
  __imp__sub_8277A448(ctx, base);
  if (shared) Store(base, data + 32, limit);
  g_shot_element = element;
  g_shot_limit = shared ? limit * 2 : limit;
  g_shot_live = 0;
  for (uint32_t shot = Load(base, weapon + 80); shot != weapon + 76 && Heap(shot) && g_shot_live < 999;
       shot = Load(base, shot + 4)) {
    ++g_shot_live;
  }
}
