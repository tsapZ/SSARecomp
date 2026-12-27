// SSARecomp #85: at a high frame rate a character can't step over a low rail (Troll Warehouse: the rail of an opened door).
//
// Read in the recompiled code: a character's body ends in a cone (lux::CollisionPencil, sub_82838A80), so its lowest part is a
// tip, and sub_82840558 takes the part of its speed away that points into a contact steeper than 45 degrees, also into one it
// doesn't touch yet. sub_82839378(world, .., .., r6 = contact, r7 and r8 = the two bodies, ..) files each new contact, and marks
// one at a character's foot as a step (contact +60 = 1 or -1: up): such a contact lifts and never stops. But only when the other
// body is of the kind ground (0x10 of its halfword +156, the levels' StaticGround). The door's rail is a StaticObj, which hasn't
// got the bit, so the rail's side is a wall 0.06 high. Our run: 4 of 5 tries got over the rail with steps of 1/60 s, 1 of 5 at
// 1/120, none at 1/167 and 1/240, where the player stood 0.05 in front of it. Likely, not shown yet: a long step carries the
// tip past the edge, and from there the nearest way out is up; short ones all end in front of it.
//
// So above 72 FPS a contact this low against the side of a fixed object gets the game's own mark for a step.
// Safe: the mark is all that changes, it stands for this one contact, and the game's function writes the same field itself. Only
// for contacts at most kLowest above the foot (a taller thing meets the body beside the tip, higher up) that are the side of
// something, not a slope; never against another character or anything that has a body. At 60 FPS and below nothing changes.

#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#if defined(SKYLANDERS_DEVKIT)
REXCVAR_DEFINE_BOOL(low_sill_step, true, "Extras", "Test: false leaves a low rail a wall at a high frame rate, as in the game");
#endif

namespace {

constexpr float kLowest = 0.15f;    // the rail is 0.06 to 0.07 high; one frame at 30 FPS is about 0.17 at a run
constexpr float kSide = 0.7072f;    // the game walks up to 45 degrees by itself; the tip at the rail's edge gives 0.69, a wall by a hair
constexpr float kFastStep = 1.2f;   // 72 FPS
constexpr uint32_t kStepRate = 0x2819C;  // world: (1 / step) / 60, written by sub_8283F310 before it looks for contacts

uint32_t Word(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
uint32_t Half(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint16_t>(base + a); }
float Float(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<float>(base + a); }

bool IsCharacter(uint8_t* base, uint32_t object) { return Word(base, object + 468) & 0x1000; }

// The object of a compound that has its body, as sub_82839378 finds it.
uint32_t Root(uint8_t* base, uint32_t object) {
  if (const uint32_t root = Word(base, object + 516)) return root;
  if (const uint32_t root = Word(base, object + 508)) return root;
  return object;
}

// How far a point is above the character's foot, and the height below which the game itself takes ground for a step
// (sub_822004F8, sub_822004B0: the body's half height and radius, times its scale).
bool AboveFoot(uint8_t* base, uint32_t character, float z, float& above, float& game_limit) {
  uint32_t shape = character;
  for (int i = 0; i < 8; ++i) {
    const uint32_t next = Word(base, shape + 516);
    if (!next) break;
    shape = next;
  }
  const uint32_t body = Word(base, shape + 164);
  if (!body) return false;
  const float x = Float(base, shape + 288), y = Float(base, shape + 292), w = Float(base, shape + 296);
  const float scale = std::sqrt(x * x + y * y + w * w);
  above = z - (Float(base, character + 308) - scale * Float(base, body + 84));
  game_limit = scale * Float(base, body + 80) + 0.01f;
  return true;
}

void MarkLowSide(uint8_t* base, uint32_t world, uint32_t contact, uint32_t a, uint32_t b) {
  const bool first = IsCharacter(base, a);
  if (first == IsCharacter(base, b)) return;
  const float rate = Float(base, world + kStepRate);
  if (!(rate > kFastStep)) return;
  const uint32_t character = first ? a : b, other = first ? b : a;
  if (Half(base, other + 156) & 0x10) return;                    // ground: the game does it itself
  if (Word(base, Root(base, other) + 164)) return;               // has a body
  if (!(Word(base, Root(base, character) + 468) & 0x2000)) return;  // set by the walking code (sub_826EBB78)
  const float up = first ? Float(base, contact + 56) : -Float(base, contact + 56);
  if (!(up > -0.05f && up < kSide)) return;
  float above = 0, game_limit = 0;
  if (!AboveFoot(base, character, Float(base, contact + (first ? 44 : 32)), above, game_limit)) return;
  if (!(above <= kLowest && above <= game_limit)) return;
#if defined(SKYLANDERS_DEVKIT)
  static uint32_t seen = 0;
  if (seen < 10 || seen % 100 == 0) {
    REXLOG_INFO("Low sill: {} rate {:.2f} at {:.2f} {:.2f} {:.2f}, {:.3f} above the foot (game's limit {:.3f}), normal {:.2f} {:.2f} {:.2f}, "
                "gap {:.3f}, kinds {:04X} {:04X}",
                REXCVAR_GET(low_sill_step) ? "step" : "wall", rate, Float(base, contact + (first ? 36 : 24)),
                Float(base, contact + (first ? 40 : 28)), Float(base, contact + (first ? 44 : 32)), above, game_limit,
                Float(base, contact + 48), Float(base, contact + 52), Float(base, contact + 56), Float(base, contact + 84),
                Half(base, other + 156), Half(base, other + 158));
  }
  ++seen;
  if (!REXCVAR_GET(low_sill_step)) return;
#endif
  rex::memory::store_and_swap<float>(base + contact + 60, first ? 1.0f : -1.0f);
}

}  // namespace

extern "C" void __imp__sub_82839378(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_82839378) {
  MarkLowSide(base, ctx.r3.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32);
  __imp__sub_82839378(ctx, base);
}
