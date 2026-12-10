// "Gotta buy them all" (achievement 28, Core of Light #222): the game gives it when an upgrade bought makes the
// Skylander's set complete, but its test also counts a value the game keeps in the same field, so a Skylander with
// that value never gets it, on the console too.
//
// How it was found (2026-12-10, static): the purchase is sub_8274B040 (r4 the upgrade, its bit number at +12, its
// price at +16). It reads the Skylander's "upgrades" attribute (CRC-32 E6DB5005; "gold" is 47A91D51), sets the new
// upgrade's bit, writes it back, awards "I love shopping" (27) and then "Gotta buy them all" (28) only when the
// field is exactly 0x1FF or 0x2FF (0x8274B1DC: cmplwi cr6,r30,511 / 767): the eight upgrade bits 0-7 plus the path
// at bit 8 or 9 (sub_82766FF8 reads the path from 0x100 / 0x200). But sub_82765BD0 keeps a 0-3 value in bits 11-12
// of the same field (mask 0x1800: rlwimi r31,r11,11,19,20, from a per-element value of the save; sub_82765260 turns
// it into an elemental bonus). On the figure itself it is the element collection the shared library's
// figure_stats.cpp names in Flags1 bits 10-11 (the figure orders its bits differently: path in bits 0/1, upgrades in
// 2-9); test figures from a real collection carry it at 3 (Flags1 000C00). A
// player's report (8 purchases, 27 each time, 28 never) fits. So with that value above 0 the full set is 0x19FF or
// the like, and the test fails whatever the order of purchases.
//
// The hook clears bits 11-12 in r30 right before that test; any other bit counts as before (bit 10's use is not
// known, so it is left in). r30 is read only by the two compares (the branches after them never use it, and the
// function's epilogue restores the caller's r30 from the stack), so the field itself, what the game saves, and
// "I love shopping" stay as they are. A purchase that completes a set now awards the achievement; sets completed
// before this fix need one more purchase on that Skylander (the game checks only when one is bought), for example
// after Figures > Reset in Core of Light.
//
// Spyro's Adventure only: Giants, Swap Force and SuperChargers have no cmplwi with 511 at all; Trap Team's one is a
// clamp (sub_821FA4E8: ble, then li 511) and Imaginators' a range check (sub_831F9868: 315..511), no achievement test.

#include <cstdint>

#include <rex/logging.h>
#include <rex/ppc/context.h>

void BuyThemAllMask(PPCRegister& r30) {
  constexpr uint32_t kElementValue = 0x1800;
  const uint32_t field = r30.u32;
  if ((field & kElementValue) == 0) return;
  const uint32_t upgrades = field & ~kElementValue;
  if (upgrades == 0x1FF || upgrades == 0x2FF) {
    REXLOG_INFO("Achievements: upgrade set {:03X} complete (field {:04X}; the game's test now leaves out the element "
                "value in bits 11-12)",
                upgrades, field);
  }
  r30.u64 = upgrades;
}
