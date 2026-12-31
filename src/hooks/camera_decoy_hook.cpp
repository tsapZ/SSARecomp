// The camera stays with Stealth Elf while her decoy is out (SSARecomp #94, xzeronix2).
//
// The game's camera looks at the middle of its lux::PlayerCentroid's members (update sub_827F17E8, sum sub_827ED4A8). Her decoy
// becomes one of them: while it stands, the camera only follows half of her way, and when it is gone the middle takes most of a
// second to come back to her. Measured 2026-12-31 in the hub (dev kit run ssa_elf5, read from memory): two members with the decoy,
// the middle 1 behind her at first and 7 to 9 when it goes, at 30 and at 240 FPS, with the free camera and without; without
// the decoy one member, and the camera looks 2 ahead of her.
//
// So a member is left out when it is no player's and carries the name of a player's Skylander. The function already leaves out
// members whose entity has the top bit at +96, before it counts them; the hook answers that question for the decoy. Safe: the
// players themselves always stay in, and so does everything else a level lets the camera look at.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "hooks/extra_seats.h"

REXCVAR_DEFINE_BOOL(camera_leaves_decoy, true, "Extras", "Test: false lets the camera follow Stealth Elf's decoy too, as in the game");

namespace {

using namespace ssarecomp::guest;  // Load

constexpr uint32_t kPlayers = 0x82AB9C94, kCharacters = 0x82AB9C88;  // rings of nodes: next at +4, the object at +8
constexpr uint32_t kEntity = 12, kAttributes = 284, kNameText = 20;
constexpr int kMost = 512;  // longer than any level's list, so that a broken ring can't hold the game

// The object of the ring's list whose entity this is, or 0.
uint32_t ObjectOf(uint8_t* base, uint32_t ring, uint32_t entity) {
  uint32_t node = Load(base, ring + 4);
  for (int i = 0; node && node != ring && i < kMost; ++i, node = Load(base, node + 4)) {
    const uint32_t object = Load(base, node + 8);
    if (object && Load(base, object + kEntity) == entity) return object;
  }
  return 0;
}

const char* NameOf(uint8_t* base, uint32_t character) {
  const uint32_t attributes = Load(base, character + kAttributes);
  return attributes ? reinterpret_cast<const char*>(base + attributes + kNameText) : "";
}

bool IsDecoy(uint8_t* base, uint32_t entity) {
  if (ObjectOf(base, kPlayers, entity)) return false;
  const uint32_t character = ObjectOf(base, kCharacters, entity);
  if (!character) return false;
  const char* name = NameOf(base, character);
  if (!*name) return false;
  uint32_t node = Load(base, kPlayers + 4);
  for (int i = 0; node && node != kPlayers && i < kMost; ++i, node = Load(base, node + 4)) {
    const uint32_t player = Load(base, node + 8);
    if (player && std::strncmp(NameOf(base, player), name, 32) == 0) return true;
  }
  return false;
}

}  // namespace

// r11 the member's entity, r9 not 0: leave it out.
void CameraMemberHook(PPCRegister& r9, PPCRegister& r11) {
  if (r9.u32 || !REXCVAR_GET(camera_leaves_decoy)) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (IsDecoy(base, r11.u32)) r9.u64 = 1;
}
