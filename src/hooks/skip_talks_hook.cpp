// Skip talks (F4 > Game, off by default; the owner, 2026-11-16/17: "die labern zu viel", a general dialog
// skip, some of Hugo's lines can't be skipped).
//
// Whether the player may skip is level data, per object: the loaders read the flags by name (CRC-32
// keys of the levels' mission.str strings, matched to the lis/ori constants in the generated code):
//   sub_8278F7C0  lux::LockCtrl, a talk that holds the player: lockAI, lockPlayer (+69), canSkip (+70),
//                 ForceIdleWhenUnlock
//   sub_827C1BD0  a cinematic (lux::CinemaTrigger): ..., neverSkip (+497), alwaysSkip (+498), ...; its update
//                 sub_827C79A0 reads both when B is pressed
// With skip_talks on, each loader runs as it is and then its object is made skippable: canSkip = 1, and
// neverSkip = 0 / alwaysSkip = 1. Both functions take the object in r3. In Level_027 the option made three
// talks skippable that weren't (2026-11-16, skip_test.ps1); the opening talk with Hugo already ends on one B.
// Safe: only flags the game sets per object itself change, to values other objects of the same kind
// have. The same flags are set again where a scene (sub_827C6EE0, from its begin sub_827C74B8 or, when it had to
// wait, from its update) or a holding talk (sub_82798E58) begins, so the switch counts at once and not only from the next level (a player on Discord, 2026-12-28). Only at the beginning:
// the end of a holding talk (sub_82798DC0) reads canSkip again to take the right lock back (512 or 1).
//
// A small camera scene inside a level (a new enemy, a key, a gate that opens: lux::CameraAttachTrigger, the heroic missions
// have about 140 of them; a player on Discord, 2026-12-28) has the way too: its update sub_827D1278 lets the skip button end it
// after its first second when +90 is set. But its loader sub_827CF600 sets +90 to 0 for every scene and never looks at the
// level's own playerSkip. The update gets +90 from the switch; the scene then ends as after its hold time (sub_827D3CC8, the
// camera goes back, trigFinish is sent). +68 is the camera of the scene that runs, 0 when none does. Its first second is the
// camera on its way there, a press in it was lost (the same player, 2026-12-29): kSceneWait leaves 0.3 s of it. sub_827D3CC8 takes
// a camera that is still on its way (+140 = 0) as well as one that has arrived (2), and sends it back from where it is.
// Not in Level_010b, the last fight: KillBoss_01 to 04 start a camera scene of 6 s and switch three enemy makers on after 2, 3
// and 4 s, and the scene's end takes them away again. Ended before that, the enemies would come after it and stay.
//
// A talk with a text box (Flynn and the others in the hub, Core of Light #321, 2026-12-26) has no such flag: the box's
// update sub_826C1930 reads A only (it fills the page, held it types faster), and B only as the "no" of a question.
// The function has its own way to close a box without an answer: r19, 0 all the way through in this version, is looked
// at before the end (0x826C20FC: not 0 = no answer, +12 = 1, the box closes, its sound stops and its callback runs as
// after A on the last page). SkipTalkBox answers there for B pressed; see config/default.toml.

#include <bit>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(skip_talks, false, "Game",
                    "Talks and cutscenes in the levels can always be skipped (the game lets you skip "
                    "only some)")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace {

uint32_t Word(const uint8_t* at) {
  return uint32_t(at[0]) << 24 | uint32_t(at[1]) << 16 | uint32_t(at[2]) << 8 | at[3];
}

// What sub_8220FB98 answers: the weak pointer to the cutscene that runs now {object, count block} still has its object.
// Set where a cutscene starts. The count block's +4 is the number of owners.
bool CutsceneRuns(const uint8_t* base) {
  constexpr uint32_t kCutscene = 0x82C4DE64;
  const uint32_t object = Word(base + kCutscene), counts = Word(base + kCutscene + 4);
  return object && counts && int32_t(Word(base + counts + 4)) > 0;
}

float Number(const uint8_t* at) { return std::bit_cast<float>(Word(at)); }

void PutNumber(uint8_t* at, float value) {
  const uint32_t word = std::bit_cast<uint32_t>(value);
  for (int i = 0; i < 4; ++i) at[i] = uint8_t(word >> (24 - 8 * i));
}

// A small camera scene listens to the button once its clock (+128, 0 when none runs) is past 1 s. It starts here instead, so
// 0.3 s are left: an attack with B in the moment a scene begins does not end it.
constexpr float kSceneWait = 0.7f;

// The last fight (above). The level's name as CRC-32, where_hook.cpp.
bool InLastFight(const uint8_t* base) {
  constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12, kLevel010b = 0xAE44665C;
  return Word(base + kCurrentLevel) == kLevel010b;
}

}  // namespace

// Before 0x826C2100: r11 = the talk box closes without an answer, r31 = the box. +4 is its kind: 2, 4 and 5 are
// questions, which read B themselves. +65 / +66 leave pad 0 / pad 1 out of the talk (as the game does for A). +63: the box
// waits for a press. The others go on by themselves when their voice ends, Flynn's in the hub too, and a held A hurries
// them unless a cutscene runs (0x826C1D78, 0x826C1FBC ask sub_8220FB98); B closes them in the same cases. In a cutscene B
// skips the whole of it, which is the game's own.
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
  const bool question = kind == 2 || kind == 4 || kind == 5, waits = talk[63] != 0;
  if (r11.u32 || question || (!waits && CutsceneRuns(base))) {
    REXLOG_INFO("Skip talks: B left to a text box (kind {}, waits for a press {}, closing {})", kind, waits, r11.u32);
    return;
  }
  REXLOG_INFO("Skip talks: a text box closed with B (kind {})", kind);
  r11.u64 = 1;
}

extern "C" void __imp__sub_8278F7C0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_827C1BD0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82798E58(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_827C6EE0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_827D1278(PPCContext& __restrict ctx, uint8_t* base);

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

// A holding talk begins (r3 as in its loader).
REX_HOOK_RAW(sub_82798E58) {
  const uint32_t talk = ctx.r3.u32;
  if (REXCVAR_GET(skip_talks) && talk && base[talk + 69] != 0 && base[talk + 70] == 0) {
    REXLOG_INFO("Skip talks: talk {:08X} made skippable as it begins", talk);
    base[talk + 70] = 1;
  }
  __imp__sub_82798E58(ctx, base);
}

// Every frame of a small camera scene's trigger (r3).
REX_HOOK_RAW(sub_827D1278) {
  uint8_t* trigger = base + ctx.r3.u32;
  const bool skip = REXCVAR_GET(skip_talks) && !InLastFight(base);
  if (Word(trigger + 68) && (trigger[90] != 0) != skip) {
    if (skip) REXLOG_INFO("Skip talks: camera scene {:08X} made skippable", ctx.r3.u32);
    trigger[90] = skip ? 1 : 0;
  }
  if (skip && Word(trigger + 68) && Number(trigger + 128) < kSceneWait) PutNumber(trigger + 128, kSceneWait);
  __imp__sub_827D1278(ctx, base);
}

// A scene begins (r3 as in its loader).
REX_HOOK_RAW(sub_827C6EE0) {
  const uint32_t scene = ctx.r3.u32;
  if (REXCVAR_GET(skip_talks) && scene && (base[scene + 497] != 0 || base[scene + 498] == 0)) {
    REXLOG_INFO("Skip talks: scene {:08X} made skippable as it begins", scene);
    base[scene + 497] = 0;
    base[scene + 498] = 1;
  }
  __imp__sub_827C6EE0(ctx, base);
}
