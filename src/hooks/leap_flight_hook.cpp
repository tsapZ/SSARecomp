// A leaping attack no longer throws the Skylander into the air (SSARecomp #97, xzeronix2).
//
// An attack that moves the Skylander (Stealth Elf's leap, Terrafin's punches) carries it on at 20 to 30 units a second. Against a
// rock or a stair the physics turn that into a way up along the slope, up to 19 a second, and the body keeps this speed when the
// slope ends: it flies up to 8 units high, over things a Skylander can't get over. Measured 2026-12-31 (test/leap-diag): each step
// of such a leap, at 30 FPS up to 15 a second and 5 units high, at 240 up to 19 and 8. No Skylander can jump in this game, and
// players of the console version don't know the flight.
//
// So when the ground ends, a player's Skylander loses the speed up that a slope gave it, and falls from there. sub_82840558 gives a
// character's body its speed for each physics step (r3 = the character's physics object: +12 the entity, +164 the body, whose first
// word leads to the speed at +160, +164, +168, as sub_82146918 reads and sub_82146E08 writes it; +484 its contact pairs). Safe: only
// for a speed up that fits the steepest slope it touched on this climb (the last touch is often a rock's level edge).
// A bounce pad, an updraught or an enemy's blow gives more than a flat floor could, so those stay as they are. A wall, a pad's rim or
// another Skylander (steeper than 84 degrees) counts as no slope: beside one, a pad's throw would look like its doing. The slope's share
// is reckoned with the speed along the ground after the step, which has lost some to the climb: at 30 FPS 13.8 up were seen
// where 10.6 came out (at 240 at most 1.1 times), so half as much again still counts as the slope's.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "hooks/extra_seats.h"

REXCVAR_DEFINE_BOOL(leap_stays_down, true, "Extras", "Test: false lets a leaping attack throw the Skylander up at rocks and stairs");

extern "C" void __imp__sub_82840558(PPCContext& __restrict ctx, uint8_t* base);

namespace {

using namespace ssarecomp::guest;  // Load, LoadF, StoreF

constexpr uint32_t kPlayers = 0x82AB9C94;  // the ring of the players' Skylanders: next at +4, the object at +8
constexpr float kLeast = 3.0f;             // units a second: walking up a stair isn't touched

struct Climb {
  uint32_t object;  // the physics object
  float slope;      // the most speed up the slopes could give it since it last went up less than kLeast
  bool rising;      // its last step went up along something it touched
};
Climb g_climbs[4] = {};

// Which player's Skylander the entity is, or -1.
int PlayerOf(uint8_t* base, uint32_t entity) {
  uint32_t node = Load(base, kPlayers + 4);
  for (int i = 0; node && node != kPlayers && i < 4; ++i, node = Load(base, node + 4)) {
    const uint32_t player = Load(base, node + 8);
    if (player && Load(base, player + 12) == entity) return i;
  }
  return -1;
}

// Whether the object touches anything, and the most speed up its contacts' slopes can give it at its speed along the ground.
bool Touches(uint8_t* base, uint32_t object, float x, float y, float& most) {
  bool any = false;
  int left = 64;  // longer than any list seen, so that a broken one can't hold the game
  for (uint32_t part = object; part && left > 0; part = Load(base, part + 512), --left) {
    for (uint32_t pair = Load(base, part + 484); pair && left > 0; --left) {
      const bool first = Load(base, pair + 448) == part;
      if (Load(base, pair + 440)) {
        any = true;
        const float sign = first ? 1.0f : -1.0f;
        const float up = sign * LoadF(base, pair + 56);
        const float along = -sign * (x * LoadF(base, pair + 48) + y * LoadF(base, pair + 52));
        if (along > 0 && up > 0.1f) most = std::max(most, along / up);
      }
      pair = Load(base, pair + (first ? 460 : 464));
    }
  }
  return any;
}

}  // namespace

REX_HOOK_RAW(sub_82840558) {
  const uint32_t object = ctx.r3.u32;
  const uint32_t entity = Load(base, object + 12), body = Load(base, object + 164);
  const int player = body && entity && REXCVAR_GET(leap_stays_down) ? PlayerOf(base, entity) : -1;
  if (player >= 0) {
    Climb& climb = g_climbs[player];
    if (climb.object != object) climb = {object, 0, false};
    const uint32_t speed = Load(base, body) + 160;
    const float up = LoadF(base, speed + 8);
    float most = 0;
    if (Touches(base, object, LoadF(base, speed), LoadF(base, speed + 4), most)) {
      climb.slope = std::max(up > kLeast ? climb.slope : 0.0f, most);
      climb.rising = up > kLeast && up < 1.5f * climb.slope + 1.0f;
    } else {
      if (climb.rising && up > 0) StoreF(base, speed + 8, 0.0f);
#if defined(SKYLANDERS_DEVKIT)
      if (up > kLeast) REXLOG_INFO("Leap flight: up {:.1f}, slope {:.1f}{}", up, climb.slope, climb.rising ? ", held" : "");
#endif
      climb.rising = false;
      climb.slope = 0;
    }
  }
  __imp__sub_82840558(ctx, base);
}
