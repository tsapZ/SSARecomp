// Skip talks (F4 > Game, off by default; the owner, 2026-11-16/17: "die labern zu viel", a general dialog
// skip, some of Hugo's lines can't be skipped).
//
// Whether the player may skip is level data, per object: the loaders read the flags by name (CRC-32
// keys of the levels' mission.str strings, matched to the lis/ori constants in the generated code):
//   sub_8278F7C0  lux::LockCtrl, a talk that holds the player: lockAI, lockPlayer (+69), canSkip (+70),
//                 ForceIdleWhenUnlock
//   sub_827C1BD0  a cinematic: ..., neverSkip (+497), alwaysSkip (+498), ...; sub_827C3338, which decides
//                 whether B skips it, reads both first
// With skip_talks on, each loader runs as it is and then its object is made skippable: canSkip = 1, and
// neverSkip = 0 / alwaysSkip = 1. Both functions take the object in r3. In Level_027 the option made three
// talks skippable that weren't (2026-11-16, skip_test.ps1); the opening talk with Hugo already ends on one B.
// Safe: only flags the game sets per object itself change, to values other objects of the same kind
// have; read when a level loads, so the setting takes effect from the next level.
//
// A talk with a text box (Flynn and the others in the hub, Core of Light #321, 2026-12-26) has no such flag: the box's
// update sub_826C1930 reads A only (it fills the page, held it types faster), and B only as the "no" of a question.
// The function has its own way to close a box without an answer: r19, 0 all the way through in this version, is looked
// at before the end (0x826C20FC: not 0 = no answer, +12 = 1, the box closes, its sound stops and its callback runs as
// after A on the last page). SkipTalkBox answers there for B pressed; see config/default.toml.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(skip_talks, false, "Game",
                    "Talks and cutscenes in the levels can always be skipped (the game lets you skip "
                    "only some); from the next level on")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

uint32_t Word(const uint8_t* at) {
  return uint32_t(at[0]) << 24 | uint32_t(at[1]) << 16 | uint32_t(at[2]) << 8 | at[3];
}

bool HeapPointer(uint32_t pointer) {
  return pointer >= 0x40000000 && pointer < 0x80000000;
}

// Whether the game holds player 1's controls (+0x114 names what holds him, free_camera_hook.cpp), as it does in a talk.
// A hint in the middle of a level's play holds nobody, and there B is a move.
bool PlayerHeld(const uint8_t* base) {
  constexpr uint32_t kPlayers = 0x82AB9C94;  // where_hook.cpp
  const uint32_t node = Word(base + kPlayers + 4);
  if (node == kPlayers || !HeapPointer(node)) return false;
  const uint32_t player = Word(base + node + 8);
  return HeapPointer(player) && Word(base + player + 0x114) != 0;
}

}  // namespace

// Before 0x826C2100: r11 = the talk box closes without an answer, r31 = the box. +4 is its kind: 2, 4 and 5 are
// questions, which read B themselves. +65 / +66 leave pad 0 / pad 1 out of the talk (as the game does for A).
void SkipTalkBox(PPCRegister& r11, PPCRegister& r31) {
  if (!REXCVAR_GET(skip_talks)) return;
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint8_t* talk = base + r31.u32;
  const uint32_t kind = Word(talk + 4);
  constexpr uint32_t kPads = 0x82BC8DE8, kPadSize = 252, kPressed = 148, kB = 0x2000;
  uint32_t pressed = 0;
  if (!talk[65]) pressed |= Word(base + kPads + kPressed);
  if (!talk[66]) pressed |= Word(base + kPads + kPadSize + kPressed);
  // Players 3 and 4 (extra_players_hook.cpp): their pads are polled only while they play.
  if (!talk[65] && !talk[66]) pressed |= Word(base + kPads + 2 * kPadSize + kPressed) | Word(base + kPads + 3 * kPadSize + kPressed);
  if (!(pressed & kB)) return;
  const bool question = kind == 2 || kind == 4 || kind == 5, held = PlayerHeld(base);
  if (r11.u32 || question || !held) {
    REXLOG_INFO("Skip talks: B left to a text box (kind {}, held {}, closing {})", kind, held, r11.u32);
    return;
  }
  REXLOG_INFO("Skip talks: a text box closed with B (kind {})", kind);
  r11.u64 = 1;
}

extern "C" void __imp__sub_8278F7C0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_827C1BD0(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_8278F7C0) {
  const uint32_t talk = ctx.r3.u32;
  __imp__sub_8278F7C0(ctx, base);
  if (REXCVAR_GET(skip_talks) && talk) {
    if (base[talk + 70] == 0) REXLOG_INFO("Skip talks: talk {:08X} made skippable", talk);
    base[talk + 70] = 1;
  }
}

REX_HOOK_RAW(sub_827C1BD0) {
  const uint32_t scene = ctx.r3.u32;
  __imp__sub_827C1BD0(ctx, base);
  if (REXCVAR_GET(skip_talks) && scene) {
    if (base[scene + 497] != 0) REXLOG_INFO("Skip talks: cutscene {:08X} made skippable", scene);
    base[scene + 497] = 0;
    base[scene + 498] = 1;
  }
}
