// The magic item Hidden Treasure puts its chest onto a place a player can't reach (SSARecomp #73, a report of
// 2026-12-22): below the path of a moving platform in Lair of Kaos, under a block of Creepy Citadel's puzzle.
//
// Every level has a fixed list of places for the chest, put there by its makers (objects with a SpyroHiddenTreasure
// part). When the item goes onto the portal, sub_82962848 copies that list (sub_8225CD28), draws a number and takes
// the remainder by the count; nothing looks at the place. So the original does the same, and putting the item on
// again draws anew.
//
// The hook sits at 0x8296289C, right after the remainder: r30 is the place's number, r11 the list (8 bytes per
// place: the object, its reference count), the count is at 132(r1). When the number is one of the places below, the
// next number that isn't takes over. Everything after it works with r30, so the chosen place is an ordinary one of
// the same level; a level whose places are all left out keeps the game's choice. The places were read from the
// disc's levels (all of them compared with the ground) and looked at one by one.

#include <cmath>
#include <cstdint>
#include <string>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {

struct Place {
  float x, y, z;
};

// No two places of the whole game lie within a unit of each other, so the level's name isn't needed.
constexpr Place kOutOfReach[] = {
    {75.59f, 158.25f, -10.93f},  // Lair of Kaos: inside a rock step on the way of a moving platform
    {-116.23f, 37.11f, 11.65f},  // Creepy Citadel: under the block puzzle
    {-96.96f, -46.58f, 11.43f},  // Creepy Citadel: no ground there
};

bool Mapped(uint32_t address) { return address >= 0x10000u && address < 0xD0000000u; }

// Where the object of the place is, at its +52 (seen in a running game: the same numbers as in the level's file).
Place PlaceOf(const uint8_t* base, uint32_t object) {
  if (!Mapped(object)) return {};
  return {rex::memory::load_and_swap<float>(base + object + 52), rex::memory::load_and_swap<float>(base + object + 56),
          rex::memory::load_and_swap<float>(base + object + 60)};
}

bool OutOfReach(const Place& place) {
  for (const Place& p : kOutOfReach) {
    if (std::fabs(place.x - p.x) < 1.0f && std::fabs(place.y - p.y) < 1.0f && std::fabs(place.z - p.z) < 4.0f) return true;
  }
  return false;
}

}  // namespace

void HiddenTreasurePlaceHook(PPCRegister& r1, PPCRegister& r11, PPCRegister& r30) {
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t count = rex::memory::load_and_swap<uint32_t>(base + r1.u32 + 132);
  const uint32_t first = r30.u32;
  if (first >= count || count > 256 || !Mapped(r11.u32)) return;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t number = (first + i) % count;
    const Place place = PlaceOf(base, rex::memory::load_and_swap<uint32_t>(base + r11.u32 + number * 8));
    if (OutOfReach(place)) continue;
    // One line per time the item goes on: a report of a chest nobody can get at then names the place.
    REXLOG_INFO("Hidden treasure: place {} of {} at {:.2f} {:.2f} {:.2f}{}", number + 1, count, place.x, place.y, place.z,
                i ? fmt::format(", as number {} can't be reached", first + 1) : std::string());
    r30.u64 = number;
    return;
  }
}

// The chest that rises in Darklight Crypt could never be opened (SSARecomp #73). When a player walks up, the chest's
// trigger ball sends a name, and the chest's handler (sub_8293F280, the name is the message's first word) starts the
// shaking only for CHEST_SHAKE_START and ends it only for CHEST_SHAKE_END. The places of that level send SHAKE_START
// and SHAKE_END instead, a slip of its makers (read from the disc, seen in a running game): the chest comes up and
// stays shut. Here it understands both. The message goes on to the object's other parts, so its own name comes back
// afterwards.
extern "C" void __imp__sub_8293F280(PPCContext& __restrict ctx, uint8_t* base);

REX_HOOK_RAW(sub_8293F280) {
  constexpr uint32_t kShakeStart = 0xFF4C04BC, kShakeEnd = 0xBA2A54C3;            // CRC-32 of SHAKE_START, SHAKE_END
  constexpr uint32_t kChestShakeStart = 0x2B5FA002, kChestShakeEnd = 0x49A9626E;  // CHEST_SHAKE_START, CHEST_SHAKE_END
  uint8_t* message = base + ctx.r4.u32;
  const uint32_t name = rex::memory::load_and_swap<uint32_t>(message);
  if (name != kShakeStart && name != kShakeEnd) return __imp__sub_8293F280(ctx, base);
  rex::memory::store_and_swap<uint32_t>(message, name == kShakeStart ? kChestShakeStart : kChestShakeEnd);
  __imp__sub_8293F280(ctx, base);
  rex::memory::store_and_swap<uint32_t>(message, name);
}
