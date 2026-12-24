// Players 3 and 4 out of the picture while the game has two players in fixed places: the cannon (cannon_seats_hook.cpp)
// and the rides (rides_hook.cpp). Each vanishes and stands still, and at the end he is back beside player 1. How and why:
// extra_seats.cpp. The same hold, but drawn, keeps them from falling in a scene without a floor (HoldStill).
// All of it on the game thread, from a hook inside or after one of the game's own update functions.

#pragma once

#include <cstdint>
#include <cstring>

#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "hooks/extra_players_hook.h"

namespace ssarecomp {

namespace guest {

// The guest memory's words, big-endian.
inline uint32_t Load(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
inline void Store(uint8_t* base, uint32_t at, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + at, v); }
inline float LoadF(uint8_t* base, uint32_t at) {
  const uint32_t bits = Load(base, at);
  float f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}
inline void StoreF(uint8_t* base, uint32_t at, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, sizeof(bits));
  Store(base, at, bits);
}
// An address in the game's own heap.
inline bool Heap(uint32_t v) { return v >= 0x40000000u && v < 0x80000000u; }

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

}  // namespace guest

struct ExtraSeat {
  uint32_t object = 0;       // the player who sits here, 0 nobody
  bool our_cinema = false;   // we switched his cinema on (it wasn't already)
  bool our_safe = false;     // we set his "can't be hurt" (KeepSeats)
  bool shown = false;        // he is drawn again
  float at[3] = {};          // where he stood when he sat down, for the log
  uint32_t waiting_for = 0;  // a player who came in the middle, and the seconds since his arrival
  float waited = 0.0f;
  float waited_all = 0.0f;   // the seconds since he was first seen waiting, and how long that may take
  float longest = 0.0f;
};

struct ExtraSeats {
  const char* log;  // what the log lines start with, "Cannon seats"
  ExtraSeat seat[kExtraSlots];
  bool told[kExtraSlots] = {};  // the log said why he has no seat, once until FreeSeats
  bool any() const { return seat[0].object || seat[1].object; }
};

inline uint32_t PlayerNumber(int slot) { return uint32_t(slot) + 3; }

// Who sits where this frame. With at_start (the game takes its own two players in this frame) the seats are taken at
// once; a Skylander put on later, or one who is just arriving then, waits until his arrival has been over for a while,
// but not longer than a few seconds: an arrival can wait for player 1, whom the ride has taken away.
// True when a seated Skylander left the world in the middle.
bool UpdateSeats(guest::GuestCalls& call, uint8_t* base, ExtraSeats& seats, bool at_start, double dt);

// For things that hold nobody themselves (the cannon does, every frame): whoever sits stays out of the physics, still,
// hidden and can't be hurt, whatever a scene that ends meanwhile gives back to him. Every frame.
void KeepSeats(guest::GuestCalls& call, uint8_t* base, ExtraSeats& seats);

// He is drawn again but still held (the game shows its players a moment before it lets them go).
void ShowSeat(guest::GuestCalls& call, uint8_t* base, ExtraSeats& seats, int slot);

// This player sits, or waits for his seat: nothing else may send him to player 1 now (extra_players_hook.cpp 20. and 29.).
bool HasSeat(uint32_t object);
// One of the two does.
bool AnySeat();

// Both seats empty. A player who is still there gets everything back and goes to player 1; else the level goes, or he
// is gone already, and nothing of him is touched.
void FreeSeats(guest::GuestCalls& call, uint8_t* base, ExtraSeats& seats);

// Without a seat and still drawn: this player stays where he is, out of the physics, still, and can't be hurt. Every
// frame until EndHold. A seat that takes him meanwhile takes the hold over.
void HoldStill(guest::GuestCalls& call, uint8_t* base, int slot, uint32_t object);

// He gets everything back, if he is still there; he goes nowhere by himself. Nothing happens without a hold.
void EndHold(guest::GuestCalls& call, uint8_t* base, int slot);

// Whether HoldStill's hold on this player is still its own (no seat took it over).
bool StillHeld(int slot, uint32_t object);

}  // namespace ssarecomp
