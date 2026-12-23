// The last accolade, for all the others (Spyro's Adventure; Core of Light #189: 18 of 18 and the last one still a "?").
//
// sub_8276ABB0(r3 the player's data, r4 an accolade's name hash) gives one accolade: nothing when it is there already,
// else its flag, one more on a counter (BBD0CA63), and the last accolade (9874F280) once the counter is at 18. It then
// hands the flag to the save (sub_82767370), but not the counter: that one goes along only when the whole data is
// written, at a level's end (sub_8276D9E0). An accolade that comes in the Ruins (figures, hats) followed by leaving the
// game keeps its flag and loses its count, and from then on the counter never gets to 18. (Read in the code 2026-12-23;
// the original does the same.)
//
// So the counter is set to what the flags say before each accolade, and at a level's end a save that has all 18 without
// the last one gets it, the way the game gives it. Nothing else reads the counter.

#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

extern "C" void __imp__sub_8276ABB0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8276D9E0(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr uint32_t kCounter = 0xBBD0CA63;
constexpr uint32_t kLast = 0x9874F280;
// In the order of the accolades' page (the handlers of EventAccolade01 to 18 read them).
constexpr uint32_t kOthers[] = {0x618886C7, 0x233FF31E, 0xB4785E58, 0xC0229A19, 0x01940FD6, 0xD78CAB81,
                                0x53861F7B, 0x0B402799, 0x3E4F7155, 0xFB871AFA, 0x7AE692BA, 0x75BE313B,
                                0xD14BE122, 0xF15BA98B, 0x42D71D2C, 0x20D36ADA, 0xFB0645FF, 0xFDF1AA89};
constexpr uint32_t kAll = sizeof(kOthers) / sizeof(kOthers[0]);
constexpr uint32_t kWholeNumber = 1;

uint32_t Load(const uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }

// A value of the player's data by its name, as sub_82954D28 looks it up: a tree at +44 (smaller at +0, larger at +4, the
// name at +12), the value's kind at +28 and the value at +32. 0 when it isn't there.
uint32_t Find(const uint8_t* base, uint32_t data, uint32_t name) {
  const uint32_t end = data + 44;
  uint32_t node = Load(base, end), found = end;
  for (int k = 0; k < 64 && node != end && node != 0; ++k) {
    if (Load(base, node + 12) >= name) {
      found = node;
      node = Load(base, node);
    } else {
      node = Load(base, node + 4);
    }
  }
  return found != end && Load(base, found + 12) == name ? found : 0;
}

bool Has(const uint8_t* base, uint32_t data, uint32_t name) {
  const uint32_t node = Find(base, data, name);
  return node && Load(base, node + 28) == kWholeNumber && Load(base, node + 32) != 0;
}

uint32_t Given(const uint8_t* base, uint32_t data) {
  uint32_t given = 0;
  for (const uint32_t name : kOthers) given += Has(base, data, name);
  return given;
}

void SetCounter(uint8_t* base, uint32_t data, uint32_t to) {
  const uint32_t node = Find(base, data, kCounter);
  if (!node || Load(base, node + 28) != kWholeNumber || Load(base, node + 32) == to) return;
  REXLOG_INFO("Accolades: the counter was at {}, now {}", Load(base, node + 32), to);
  rex::memory::store_and_swap<uint32_t>(base + node + 32, to);
}

}  // namespace

REX_HOOK_RAW(sub_8276ABB0) {
  const uint32_t data = Load(base, ctx.r3.u32 + 8);
  if (data && ctx.r4.u32 != kLast) SetCounter(base, data, Given(base, data));
  __imp__sub_8276ABB0(ctx, base);
}

REX_HOOK_RAW(sub_8276D9E0) {
  const uint32_t player = ctx.r3.u32;
  __imp__sub_8276D9E0(ctx, base);
  const uint32_t data = Load(base, player + 8);
  if (!data || Has(base, data, kLast) || Given(base, data) != kAll || !Find(base, data, kCounter)) return;
  REXLOG_INFO("Accolades: all {} there, the last one comes now", kAll);
  // Below 18 after its own "one more": else the game would give the last one twice.
  SetCounter(base, data, kAll - 2);
  const PPCContext saved = ctx;
  ctx.r3.u64 = player;
  ctx.r4.u64 = kLast;
  __imp__sub_8276ABB0(ctx, base);
  ctx = saved;
  // The call can switch the processor's flush mode: back to what the context says (as in gather_hook).
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
  SetCounter(base, data, kAll);
}
