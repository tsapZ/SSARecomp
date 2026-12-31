// Homing projectiles steer as strongly at a high frame rate as at the game's own 30 FPS.
//
// sub_8266F2B8 is a projectile's guidance and gets the seconds since its last step. Most kinds of guidance use them, three don't:
// one turns by the weapon's turnRate in degrees each step (Stump Smash's acorns), two add a speed of 4 towards the target each
// step (the cannons of enemy ships, and one that flies back to its owner). At 144 FPS they steer almost five times as strongly.
//
// Read in the code 2026-12-30. The hooks scale what one step does by its length against the 1/30 s of the original. Safe: at
// 30 FPS nothing changes, and a longer step is left as it is, so nothing ever steers more strongly than on the disc.

#include <algorithm>

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(fix_homing_time, true, "Extras",
                    "Test: false lets some homing shots steer more strongly at a high frame rate, as in the game");

namespace {

double StepShare(double seconds) { return REXCVAR_GET(fix_homing_time) ? std::clamp(seconds * 30.0, 0.0, 1.0) : 1.0; }

}  // namespace

// f29 the largest turn of this step in degrees, f26 the step's seconds.
void HomingTurnStepHook(PPCRegister& f29, PPCRegister& f26) { f29.f64 *= StepShare(f26.f64); }

// f1 the speed added towards the target, f26 the step's seconds.
void HomingPullStepHook(PPCRegister& f1, PPCRegister& f26) { f1.f64 *= StepShare(f26.f64); }
