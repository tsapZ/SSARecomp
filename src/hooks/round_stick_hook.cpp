// SSARecomp #96: Boomer walks at half his speed when the stick is pushed all the way, but diagonally.
//
// Read in the recompiled code: sub_82854A20, a pad's update once per frame, turns each axis of the sticks into a value of its own
// with sub_82898940: nothing below 0.25, then in a straight line up to 1 at the end of the axis. A stick that goes round in a
// circle gives 0.71 on both axes when it is pushed all the way diagonally, which leaves 0.61 on both, together 0.86 instead of 1.
// Most characters are only a little slower then, because their walk and run fade into each other. Boomer's don't: up to 0.89 he
// walks, above that he runs. Measured (runs of 2026-12-30, 72 directions): Boomer 3.4 between 35 and 55 degrees off an axis and
// 5.8 to 6.9 in all others, Eruptor 5.1 to 5.9 there. Many pads reach further out diagonally than a circle, so it shows less there.
//
// So the left stick's two values get the length the stick was really pushed by: 0.25 is still nothing, all the way is 1.
// Safe: only the length changes, never the direction, only upwards and never above 1. A push along one axis, and a pad (or the
// keyboard) that already gives 1 on both axes, stay as they are. In between it grows with the smaller of the two axes: a jump
// where that axis leaves its 0.25 (0.87 to 0.95 at once) would have had Boomer change between walking and running there.

#include <algorithm>
#include <cmath>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#if defined(SKYLANDERS_DEVKIT)
REXCVAR_DEFINE_BOOL(round_stick, true, "Extras", "Test: false leaves a stick pushed diagonally weaker than along an axis, as in the game");
#endif

namespace {

constexpr uint32_t kLeftX = 156, kLeftY = 160;  // the pad object's left stick after sub_82898940, -1 to 1
constexpr float kDeadzone = 0.25f;              // the game's own, per axis (sub_82854210 sets it)
constexpr float kFull = 0.97f;                  // sticks rarely reach the very end all the way round
constexpr float kWhole = 0.25f;                 // the smaller axis (after the deadzone) from which on it counts whole

float Float(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<float>(base + a); }

void MakeRound(uint8_t* base, uint32_t pad) {
  const float x = Float(base, pad + kLeftX), y = Float(base, pad + kLeftY);
  if (x == 0.0f || y == 0.0f) return;
  const float length = std::hypot(x, y);
  if (!(length > 0.0f && length < 1.0f)) return;
  const auto raw = [](float v) { return std::fabs(v) * (1.0f - kDeadzone) + kDeadzone; };
  const float pushed = std::hypot(raw(x), raw(y));
  const float round = std::min((pushed - kDeadzone) / (kFull - kDeadzone), 1.0f);
  const float share = std::min(std::min(std::fabs(x), std::fabs(y)) / kWhole, 1.0f);
  const float want = length + (round - length) * share;
  if (!(want > length)) return;
  rex::memory::store_and_swap<float>(base + pad + kLeftX, x * want / length);
  rex::memory::store_and_swap<float>(base + pad + kLeftY, y * want / length);
}

}  // namespace

extern "C" void __imp__sub_82854A20(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_82854A20) {
  const uint32_t pad = ctx.r3.u32;
  __imp__sub_82854A20(ctx, base);
#if defined(SKYLANDERS_DEVKIT)
  if (!REXCVAR_GET(round_stick)) return;
#endif
  MakeRound(base, pad);
}
