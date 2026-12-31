// Two values that lose a fixed share in every step, so at a high frame rate they are gone sooner (found by reading the code for such
// steps, 2026-12-31).
//
//   - Two players at the end of the distance they may be apart: whoever pushed against it is pulled back a little when the stick is let
//     go. The pull gets x 0.85 in each step (sub_826EC840, the walking code): back by up to 1.8 units at 30 FPS, 0.4 at 144.
//   - What follows the player's place through sub_8274FB38 moves on by 0.1 of the way in each step (0.9 of the old place, 0.1 of the
//     new one), so five times as fast at 144 FPS.
//
// Both get the share that leads to the same value after the same time. At 30 FPS and below nothing changes.

#include <algorithm>
#include <cmath>

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(fix_step_shares, true, "Extras",
                    "Test: false lets the pull between two players and things that follow the player fade once per frame, as in the game");

namespace {

double Kept(double kept, double seconds) {
  if (!REXCVAR_GET(fix_step_shares) || !(kept > 0) || kept >= 1 || !(seconds > 0)) return kept;
  return double(float(std::pow(kept, std::min(seconds * 30.0, 1.0))));
}

}  // namespace

// f0 = 0.85, what stays of the pull; f24 the step's seconds.
void TetherPullHook(PPCRegister& f0, PPCRegister& f24) { f0.f64 = Kept(f0.f64, f24.f64); }

// f21 = 0.9, what stays of the old place, f23 = 0.1, the new one's part; f19 the step's seconds.
void FollowPlayerHook(PPCRegister& f21, PPCRegister& f23, PPCRegister& f19) {
  const double kept = Kept(f21.f64, f19.f64);
  if (kept == f21.f64) return;
  f21.f64 = kept;
  f23.f64 = double(float(1.0 - kept));
}
