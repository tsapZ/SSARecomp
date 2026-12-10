// "Gotta buy them all" (achievement 28, Core of Light #222): the game gives it when an upgrade bought makes the
// Skylander's set complete, but its test also counts a value the game keeps in the same field, so a Skylander with
// that value never gets it, on the console too.
//
// How it was found (2026-12-10, static): the purchase is sub_8274B040 (r4 the upgrade, its bit number at +12, its
// price at +16). It reads the Skylander's "upgrades" attribute (CRC-32 E6DB5005; "gold" is 47A91D51), sets the new
// upgrade's bit, writes it back, awards "I love shopping" (27) and then "Gotta buy them all" (28) only when the
// field is exactly 0x1FF or 0x2FF (0x8274B1DC: cmplwi cr6,r30,511 / 767): the eight upgrade bits 0-7 plus the path
// at bit 8 or 9 (sub_82766FF8 reads the path from 0x100 / 0x200). But sub_82765BD0 keeps a 0-3 value in bits 11-12
// of the same field (rlwimi r31,r11,11,19,20 from a per-element value of the save; sub_82765260 turns it into an
// elemental bonus), the element collection the shared library's figure_stats.cpp names in the figure's Flags1. Copies
// of the owner's real figures carry it at 3 (Flags1 000C00: Double Trouble, Drobot, Legendary Trigger Happy), and a
// player's report (8 purchases, 27 each time, 28 never) fits. So once a save holds several Skylanders of an element,
// their full sets are 0x19FF and the like, and the test fails whatever the order of purchases.
//
// The hook masks r30 to its ten upgrade and path bits right before that test. r30 is read only by the two compares
// (the branches after them never use it, and the function's epilogue restores the caller's r30 from the stack), so
// the field itself, what the game saves, and "I love shopping" stay as they are. A purchase that completes a set now
// awards the achievement; sets completed before this fix need one more purchase on that Skylander (the game checks
// only when one is bought), for example after Figures > Reset in Core of Light.

#include <cstdint>

#include <rex/logging.h>
#include <rex/ppc/context.h>

void BuyThemAllMask(PPCRegister& r30) {
  const uint32_t field = r30.u32;
  const uint32_t upgrades = field & 0x3FF;
  if (upgrades == field) return;
  if (upgrades == 0x1FF || upgrades == 0x2FF) {
    REXLOG_INFO("Achievements: upgrade set {:03X} complete (field {:04X}, the game's test ignores bits 10 and up now)",
                upgrades, field);
  }
  r30.u64 = upgrades;
}
