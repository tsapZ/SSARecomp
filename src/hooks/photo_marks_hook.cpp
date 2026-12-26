// The photo mode's pictures without the symbols that float over characters and things: the exclamation mark over whom to talk
// to, the button to press at a cannon or a lever.
//
// They are no part of the display the photo mode puts away, but objects in the level, and two classes have them (found
// 2026-12-26 in the code: sub_827F9EC0 puts one of a table of shared models into the level, and these two and the cannon
// with a seat call it):
//   - lux::ActionButtonTrigger (vtable 820AE734), a place where a button does something: the mark that is there from afar at
//     +172, the button when a player is near at +164. Its update sub_8278B6F0 hides both itself in a cutscene, with
//     sub_82875BA8, and does nothing while the game's time is stopped ([0x82C7CD20] +148), as it is in the photo mode.
//   - lux::Button3DTrigger (vtable 820AE708): the button at +80, moved along by its update sub_82789AB8, and hidden by its own
//     switch-off (sub_82789BE0) with the same function.
// Each of the three is a reference that doesn't keep the object, {object, its counts}: sub_8223B830 makes one that does, or 0
// when the object is gone, and sub_821395F0 lets go, as the game does around every use.
//
// So while the mode is open these updates hide what still shows, in the game's own way, and note it; the first update after the
// mode has closed, in whatever way, shows again what was noted (sub_82875B60). A trigger that went with its level is never
// updated again, and nothing of it has to be put back; what was noted for it is forgotten when the mode opens the next time.
//
// The seated cannon's button (lux::SpyroCannonBody) is left as it is.

#include <array>
#include <cstdint>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "portal_rex/photo_mode.h"

extern "C" void __imp__sub_8278B6F0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82789AB8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void sub_8223B830(PPCContext& __restrict ctx, uint8_t* base);  // (out, reference): one that keeps the object
extern "C" void sub_821395F0(PPCContext& __restrict ctx, uint8_t* base);  // (counts): lets go
extern "C" void sub_82875BA8(PPCContext& __restrict ctx, uint8_t* base);  // (object): hidden
extern "C" void sub_82875B60(PPCContext& __restrict ctx, uint8_t* base);  // (object): shown

namespace {

constexpr uint32_t kHiddenWord = 96, kHiddenBit = 1;  // in an object

uint32_t Load(const uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }

// The references whose object this file has hidden, with the object. The game's thread only, which updates the triggers.
struct Hidden {
  uint32_t reference = 0, object = 0;
};
std::array<Hidden, 256> g_hidden;
uint32_t g_count = 0;
bool g_open = false;  // the mode, as the last update saw it

// Hides or shows the object of a reference, if it is there and `only` (0: any). Returns the object when it was changed. The
// registers are back afterwards.
uint32_t SetHidden(PPCContext& ctx, uint8_t* base, uint32_t reference, bool hide, uint32_t only) {
  if (!Load(base, reference + 4)) return 0;  // names nothing
  const PPCContext saved = ctx;
  const uint32_t sp = (saved.r1.u32 - 0x100) & ~0xFu, kept = sp + 0x60;
  rex::memory::store_and_swap<uint32_t>(base + sp, saved.r1.u32);  // the back chain, as stwu leaves it
  ctx.r1.u64 = sp;
  ctx.r3.u64 = kept;
  ctx.r4.u64 = reference;
  sub_8223B830(ctx, base);
  const uint32_t object = Load(base, kept), counts = Load(base, kept + 4);
  uint32_t changed = 0;
  if (object && (!only || object == only) && ((Load(base, object + kHiddenWord) & kHiddenBit) != 0) != hide) {
    ctx.r3.u64 = object;
    if (hide) {
      sub_82875BA8(ctx, base);
    } else {
      sub_82875B60(ctx, base);
    }
    changed = object;
  }
  if (counts) {
    ctx.r3.u64 = counts;
    sub_821395F0(ctx, base);
  }
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);  // the FP mode on the host too, not only its cached copy
  return changed;
}

// Before a trigger's own update: what was hidden is shown again once the mode is closed.
void BeforeUpdate(PPCContext& ctx, uint8_t* base, uint32_t reference) {
  const bool open = skylanders::PhotoModeOpen();
  // Opened again: what is left over is of triggers that are gone, or that had no update since and still need their symbol back.
  if (open && !g_open && g_count > g_hidden.size() / 2) g_count = 0;
  g_open = open;
  if (open || g_count == 0) return;
  for (uint32_t i = 0; i < g_count; ++i) {
    if (g_hidden[i].reference != reference) continue;
    SetHidden(ctx, base, reference, false, g_hidden[i].object);
    g_hidden[i] = g_hidden[--g_count];
    return;
  }
}

// After it, as it may show the symbol until the game's time stands still.
void AfterUpdate(PPCContext& ctx, uint8_t* base, uint32_t reference) {
  if (!g_open || g_count == g_hidden.size()) return;
  const uint32_t object = SetHidden(ctx, base, reference, true, 0);
  if (!object) return;
  if (g_count == 0) REXLOG_INFO("Photo mode: the symbols in the level are left out");
  for (uint32_t i = 0; i < g_count; ++i) {
    if (g_hidden[i].reference != reference) continue;
    g_hidden[i].object = object;  // shown once more meanwhile, or another one
    return;
  }
  g_hidden[g_count++] = {reference, object};
}

}  // namespace

// lux::ActionButtonTrigger's update: r3 = the trigger.
REX_HOOK_RAW(sub_8278B6F0) {
  const uint32_t button = ctx.r3.u32 + 164, mark = ctx.r3.u32 + 172;
  BeforeUpdate(ctx, base, button);
  BeforeUpdate(ctx, base, mark);
  __imp__sub_8278B6F0(ctx, base);
  AfterUpdate(ctx, base, button);
  AfterUpdate(ctx, base, mark);
}

// lux::Button3DTrigger's update: r3 = the trigger.
REX_HOOK_RAW(sub_82789AB8) {
  const uint32_t button = ctx.r3.u32 + 80;
  BeforeUpdate(ctx, base, button);
  __imp__sub_82789AB8(ctx, base);
  AfterUpdate(ctx, base, button);
}
