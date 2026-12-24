// Players 3 and 4 out of the picture while the game has two players in fixed places (extra_seats.h), first written for
// the cannon (cannon_seats_hook.cpp, 2026-12-24) and then shared with the rides.
//
// Holding a player without the game's dummy (lux::CinemaCharacterDummy, for players 1 and 2): sub_82822688(player) alone
// takes him out of the physics (flag 2 in his node's +96, flag 4 in his +424), so he neither falls nor collides, but his
// state machine runs on and the fire button would make the invisible Skylander attack. The dummy's constructor
// sub_827C2C70 also sets flag 8 in the node's +96 and sends the node "cinema on" (sub_82225800(node, 1)): the player's
// handler sub_82205578 -> sub_82821430(player, 1) stops him and sets flag 0x200 in +424, and with it his update
// sub_828266C8 leaves out his state machine and his movement (+400, +408). We do the same, and the reverse at the end, as
// the dummy's end (sub_827C1210) does.

#include "hooks/extra_seats.h"

#include <atomic>

#include <rex/hook.h>
#include <rex/logging.h>

#include "hooks/gather_hook.h"

extern "C" {
void sub_82205E20(PPCContext& __restrict ctx, uint8_t* base);  // player to state(player, state, now, force)
void sub_82225800(PPCContext& __restrict ctx, uint8_t* base);  // cinema on / off(node, 1 or 0)
void sub_82145DB0(PPCContext& __restrict ctx, uint8_t* base);  // a node's opacity(node, f1)
void sub_8296BB80(PPCContext& __restrict ctx, uint8_t* base);  // an attached part(out handle, list, n)
void sub_821395F0(PPCContext& __restrict ctx, uint8_t* base);  // release a handle's reference(count)
void sub_82822688(PPCContext& __restrict ctx, uint8_t* base);  // a player out of the physics(player)
}

namespace ssarecomp {

using namespace guest;

namespace {

constexpr uint32_t kGameState = 0x82AA602C;       // 2 while a level runs (extra_players_hook.cpp)
constexpr uint32_t kElements = 0x82AA5A38;        // the element's hash by player +764, as sub_8277AB68 reads it
constexpr uint32_t kStandingState = 0xB6CF4158;   // the state the cannon puts players 1 and 2 in at the start (0x8277AFF8)
// Player +424 (4: out of the physics, 8: no control, 0x1000: in the cannon, 0x40: set up, 0x10: can't be hurt, the bit of
// lux::PlayerInvincibleTrigger) and his node's +96 (2 and 0x80 the first two on the node, 8: in a cinema, 0x20000: drawn),
// as sub_82770AF0 sets and the cannon's state 13 (0x82779398) clears them.
constexpr uint32_t kPlayerHeld = 4 | 8 | 0x1000, kPlayerNoControl = 8, kPlayerSetUp = 0x40, kPlayerSafe = 0x10;
constexpr uint32_t kNodeHeld = 2 | 0x80, kNodeNoControl = 0x80, kNodeCinema = 8, kNodeDrawn = 0x20000;
// In his arrival or a teleport (+424 and +428 bit 0), as extra_players_hook.cpp reads them: the seat would break it off.
constexpr uint32_t kPlayerArriving = 0x40000000;
constexpr float kArrivalSeconds = 1.5f;           // and this long after it (kThirdSettle there)
// The longest wait for that, for one who is arriving when the ride starts and for one put on later (his way out of the
// portal takes longer). Kit run ssa_p4_walker (2026-12-24): the scene before the Lava Walker had left players 3 and 4
// behind, they were in a teleport when the ride took player 1 out of the world, and stayed in it for ten seconds, sinking
// out of the level; then the co-op teleport (extra_players_hook.cpp 20.), which comes after 0.5 s, began the next one
// before the 1.5 s were over. Nobody ever sat down. Breaking an arrival off is safe: the change of state in TakeSeat goes
// through the state machine (sub_826EE6C8 -> sub_826EE790), which calls the old state's exit (its vtable +36) first, and
// that clears the arrival's flags (sub_826DECF0, sub_826DEF88, sub_826DF6E8).
constexpr float kLongestAtStart = 2.5f, kLongestLater = 6.0f;

// The players who sit or wait for a seat, for HasSeat.
std::atomic<uint32_t> g_has_seat[kExtraSlots];

// The players held without a seat (HoldStill). Game thread only.
ExtraSeat g_hold[kExtraSlots];

// The player drawn or not, he and the up to 32 parts attached to him (+824), as the cannon's two loops do it for players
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

void CinemaOn(GuestCalls& call, uint8_t* base, uint32_t node) {
  Store(base, node + 96, Load(base, node + 96) | kNodeCinema);
  call(sub_82225800, node, 1);  // draws him fully again, so before Draw
}

// Standing, his speed gone, and nothing of him runs on.
void StandStill(GuestCalls& call, uint8_t* base, uint32_t object, uint32_t node) {
  call(sub_82205E20, object, kStandingState, 1, 1);
  CinemaOn(call, base, node);
}

void TakeSeat(GuestCalls& call, uint8_t* base, ExtraSeats& seats, int s, uint32_t object) {
  const uint32_t node = Load(base, object + 12);
  if (!Heap(node)) return;
  ExtraSeat& seat = seats.seat[s];
  seat = ExtraSeat{};
  seat.object = object;
  g_has_seat[s].store(object, std::memory_order_relaxed);
  for (int k = 0; k < 3; ++k) seat.at[k] = LoadF(base, node + 52 + 4 * k);
  const uint32_t player_flags = Load(base, object + 424), node_flags = Load(base, node + 96);
  // Already in a cinema of the game's: that one holds him, and ends it. In one of HoldStill's: that is ours now.
  ExtraSeat& hold = g_hold[s];
  const bool held = hold.object == object, still = (node_flags & kNodeCinema) != 0;
  seat.our_cinema = !still || (held && hold.our_cinema);
  seat.our_safe = held && hold.our_safe;
  hold = ExtraSeat{};
  if (!still) StandStill(call, base, object, node);
  Draw(call, base, object, false);
  REXLOG_INFO("{}: player {} sits down (object {:08X} at {:.1f} {:.1f} {:.1f}, flags {:08X} -> {:08X}, node "
              "{:08X} -> {:08X}, element {:08X})",
              seats.log, PlayerNumber(s), object, seat.at[0], seat.at[1], seat.at[2], player_flags,
              Load(base, object + 424), node_flags, Load(base, node + 96),
              Load(base, kElements + 4 * (Load(base, object + 764) & 15)));
}

// The flags the cannon's state 13 clears for players 1 and 2, then the cinema off as the dummy's end does it.
void Release(GuestCalls& call, uint8_t* base, const ExtraSeat& seat) {
  Store(base, seat.object + 424,
            Load(base, seat.object + 424) & ~(kPlayerHeld | (seat.our_safe ? kPlayerSafe : 0)));
  const uint32_t node = Load(base, seat.object + 12);
  if (!Heap(node)) return;
  Store(base, node + 96, Load(base, node + 96) & ~(kNodeHeld | (seat.our_cinema ? kNodeCinema : 0)));
  if (seat.our_cinema) call(sub_82225800, node, 0);
}

void LeaveSeat(GuestCalls& call, uint8_t* base, ExtraSeats& seats, int s) {
  ExtraSeat& seat = seats.seat[s];
  if (!seat.object) return;
  ShowSeat(call, base, seats, s);
  Release(call, base, seat);
  const uint32_t node = Load(base, seat.object + 12);
  RequestExtraToFirst(kExtraSlotUser[s]);
  REXLOG_INFO("{}: player {} is free again (flags {:08X}, node {:08X}); on to player 1", seats.log,
              PlayerNumber(s), Load(base, seat.object + 424),
              Heap(node) ? Load(base, node + 96) : 0);
}

// One held player's frame: out of the physics, still and safe, whatever a scene that ends meanwhile gives back to him.
void Keep(GuestCalls& call, uint8_t* base, ExtraSeat& seat, int s, const char* log, bool drawn) {
  const uint32_t node = seat.object ? Load(base, seat.object + 12) : 0;
  if (!Heap(node)) return;
  // A scene that still ran when he was taken switches the cinema and the protection it gave him off when it ends.
  if ((Load(base, node + 96) & kNodeCinema) == 0) {
    seat.our_cinema = true;
    CinemaOn(call, base, node);
    if (!drawn) Draw(call, base, seat.object, false);
    REXLOG_INFO("{}: player {} is held on after a scene's end", log, PlayerNumber(s));
  } else if (!drawn && (Load(base, node + 96) & kNodeDrawn) != 0) {
    Draw(call, base, seat.object, false);
  }
  // As the cannon's sub_82770AF0 does it every frame, without its own two marks (+896 of the cannon, +424 bit 0x1000).
  call(sub_82822688, seat.object);
  const uint32_t flags = Load(base, seat.object + 424);
  if ((flags & kPlayerSafe) == 0) seat.our_safe = true;
  Store(base, seat.object + 424, flags | kPlayerNoControl | kPlayerSafe);
  Store(base, node + 96, Load(base, node + 96) | kNodeNoControl);
}

// Why he has no seat yet, once per ride.
void TellWhy(uint8_t* base, ExtraSeats& seats, int s, uint32_t object, const char* why) {
  if (seats.told[s]) return;
  seats.told[s] = true;
  REXLOG_INFO("{}: player {} has no seat yet: {} (object {:08X}, flags {:08X} {:08X})", seats.log, PlayerNumber(s), why,
              object, object ? Load(base, object + 424) : 0, object ? Load(base, object + 428) : 0);
}

}  // namespace

bool HasSeat(uint32_t object) {
  if (!object) return false;
  for (const auto& seated : g_has_seat) {
    if (seated.load(std::memory_order_relaxed) == object) return true;
  }
  return false;
}

bool AnySeat() {
  return g_has_seat[0].load(std::memory_order_relaxed) != 0 || g_has_seat[1].load(std::memory_order_relaxed) != 0;
}

void ShowSeat(GuestCalls& call, uint8_t* base, ExtraSeats& seats, int s) {
  ExtraSeat& seat = seats.seat[s];
  if (!seat.object || seat.shown) return;
  seat.shown = true;
  Draw(call, base, seat.object, true);
  const uint32_t node = Load(base, seat.object + 12);
  if (!Heap(node)) return;
  const float dx = LoadF(base, node + 52) - seat.at[0], dy = LoadF(base, node + 56) - seat.at[1],
              dz = LoadF(base, node + 60) - seat.at[2];
  REXLOG_INFO("{}: player {} is drawn again, moved by {:.2f} {:.2f} {:.2f} while he was held", seats.log,
              PlayerNumber(s), dx, dy, dz);
}

void FreeSeats(GuestCalls& call, uint8_t* base, ExtraSeats& seats) {
  const bool playing = Load(base, kGameState) == 2;
  for (int s = 0; s < kExtraSlots; ++s) {
    ExtraSeat& seat = seats.seat[s];
    if (playing && seat.object && ExtraPlayerInPlay(base, s) == seat.object) {
      LeaveSeat(call, base, seats, s);
    } else if (seat.object) {
      REXLOG_INFO("{}: player {}'s Skylander goes with the level or already left", seats.log, PlayerNumber(s));
    }
    seat = ExtraSeat{};
    seats.told[s] = false;
    g_has_seat[s].store(0, std::memory_order_relaxed);
  }
}

bool UpdateSeats(GuestCalls& call, uint8_t* base, ExtraSeats& seats, bool at_start, double dt) {
  bool left = false;
  for (int s = 0; s < kExtraSlots; ++s) {
    ExtraSeat& seat = seats.seat[s];
    const uint32_t object = ExtraPlayerInPlay(base, s);
    if (seat.object && object != seat.object) {
      REXLOG_INFO("{}: player {}'s Skylander {:08X} left in the middle", seats.log, PlayerNumber(s), seat.object);
      seat = ExtraSeat{};
      g_has_seat[s].store(0, std::memory_order_relaxed);
      left = true;
    }
    if (seat.object) continue;
    if (!object) {
      g_has_seat[s].store(0, std::memory_order_relaxed);
      TellWhy(base, seats, s, 0, "he isn't in play");
      continue;
    }
    if ((Load(base, object + 424) & kPlayerSetUp) == 0) {
      TellWhy(base, seats, s, object, "his Skylander isn't set up");
      continue;
    }
    // The state change in TakeSeat would force him out of his arrival.
    const bool arriving =
        (Load(base, object + 424) & kPlayerArriving) != 0 || (Load(base, object + 428) & 1) != 0;
    if (!at_start || arriving) {
      if (seat.waiting_for != object) {
        seat.waiting_for = object;
        seat.waited_all = 0.0f;
        seat.longest = at_start ? kLongestAtStart : kLongestLater;
        seat.waited = 0.0f;
        g_has_seat[s].store(object, std::memory_order_relaxed);
        TellWhy(base, seats, s, object, arriving ? "he is arriving or in a teleport" : "he has just come");
      }
      seat.waited = arriving ? 0.0f : seat.waited + float(dt);
      seat.waited_all += float(dt);
      if (seat.waited < kArrivalSeconds && seat.waited_all < seat.longest) continue;
      if (seat.waited < kArrivalSeconds) {
        REXLOG_INFO("{}: player {}'s arrival doesn't end, he sits down all the same", seats.log, PlayerNumber(s));
      }
    }
    TakeSeat(call, base, seats, s, object);
  }
  return left;
}

void KeepSeats(GuestCalls& call, uint8_t* base, ExtraSeats& seats) {
  for (int s = 0; s < kExtraSlots; ++s) Keep(call, base, seats.seat[s], s, seats.log, false);
}

void HoldStill(GuestCalls& call, uint8_t* base, int s, uint32_t object) {
  ExtraSeat& hold = g_hold[s];
  const uint32_t node = Load(base, object + 12);
  if (!Heap(node)) return;
  if (hold.object != object) {
    hold = ExtraSeat{};
    hold.object = object;
    hold.our_cinema = (Load(base, node + 96) & kNodeCinema) == 0;  // else a scene's own, as in TakeSeat
    if (hold.our_cinema) StandStill(call, base, object, node);
  }
  Keep(call, base, hold, s, "Extra players", true);
}

bool StillHeld(int s, uint32_t object) { return object && g_hold[s].object == object; }

void EndHold(GuestCalls& call, uint8_t* base, int s) {
  ExtraSeat& hold = g_hold[s];
  if (hold.object && Load(base, kGameState) == 2 && ExtraPlayerInPlay(base, s) == hold.object) Release(call, base, hold);
  hold = ExtraSeat{};
}

}  // namespace ssarecomp
