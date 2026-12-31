// The small rockets of Drill Sergeant's upgraded drill turn towards their targets (SSARecomp #93, themuffin_god).
//
// Each of the game's weapons has a record (global.str, WeaponAttribute) with a guidance and its turnRate in degrees per second.
// sub_8266F2B8 is a projectile's guidance: for this kind it turns the flight by turnRate x the seconds since the last step.
// Eight weapons of the kind have 48, 60 or 128. Only the five small rockets (DrillBot_Drill_MIRV_1 to 5) have 3: they live three
// seconds, so one turns by 9 degrees in its whole flight, less than the 15 degrees they are fired apart, and passes its target.
// 3 degrees a step at the game's 30 FPS would be 90 a second, which is between the others' values, so that is what they get here.
//
// Read in the disc's data and code 2026-12-30. Safe: no other weapon has exactly 3, and only how fast these rockets turn changes.

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_INT32(drill_rocket_turn_rate, 90, "Extras",
                     "Test: degrees per second Drill Sergeant's small rockets turn by, 3 as on the disc");

void DrillRocketTurnHook(PPCRegister& f0) {
  if (f0.f64 == 3.0) f0.f64 = REXCVAR_GET(drill_rocket_turn_rate);
}
