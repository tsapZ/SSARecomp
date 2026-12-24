// The Heroic Challenge "Flip the Script" (Challenge_Level_024) can't be won in some runs, and in others the same gate
// opens twice (SSARecomp #79, a player's report of 2026-12-24).
//
// The challenge: a random area opens (north, west or south), its switch opens one of the other two, that one's switch
// the last area, and the last switch the way to the end. Every switch is a trigger box with a list of messages. Two of
// the boxes for the second area are wrong on the disc (read in the level's own data; the other four of the same kind
// have no random flag and open the area that is left):
//
// 1. Challenge24_TriggerB2_01 (north, then west) sends to Challenge22_ForwardO_C3_01, which opens the south, and to
//    the counter Challenge24_count, but its list is marked "send one at random". Half the time only the counter gets
//    its message, nothing opens, and the box works only once: the run is lost.
// 2. Challenge24_TriggerB3_01 (north, then south) sends to Challenge22_ForwardTO_C2_01, which opens the north again.
//    The area left is the west: Challenge22_ForwardTO_C2_02 opens it (the box of "south, then north" uses it, and only
//    one of the two boxes is ever switched on in a run).
//
// sub_82792668 reads a trigger box from the level's data when the level makes its objects (r3 the box, r4 the data).
// Right after it the list holds only names. They are looked up once, when all the objects are there and the box starts
// (sub_82795A38, the vtable's fifth function, through sub_8279AAE8), so this is the place to correct them: no other code
// has seen the list yet, and the next load reads the disc again. A list that was looked up already is left alone.
// Both are changed only in this level, in the box of that name, and only when its list is exactly the one described.
//
// The fields, from the recompiled code:
//   box +12      the object it belongs to (sub_82876648 stores it); 0 when there is none
//   object +144  the object's name (sub_828764B8), the zlib CRC-32 the level's data has for it
//   box +116     its "on enter" list (sub_82792668 passes it to sub_82799FC0 with the name trigOnEnter, C30028A8):
//     +0, +4     the entries and how many there are (sub_8222E768 appends); 28 bytes each, the receiver's name at +0
//                (sub_827997C0)
//     +36        a byte: send one entry at random (sub_82799FC0 reads randomSend, 5EB336D7; sub_8279AD58 sends)
//     +38        a byte: the names were looked up (sub_8279AAE8 sets it; the box's constructor sub_82795B10 clears it)

#include <cstdint>
#include <string_view>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

extern "C" void __imp__sub_82792668(PPCContext& __restrict ctx, uint8_t* base);

namespace {

constexpr uint32_t Crc32(std::string_view s) {
  uint32_t crc = 0xFFFFFFFFu;
  for (unsigned char c : s) {
    crc ^= c;
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
  }
  return ~crc;
}

// The level manager (where_hook.cpp): the current level's name at +12, a requested one's at +16. sub_82809598 loads a
// level and makes the requested one the current one on the way, so while the objects are made it is one of the two.
constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12;
constexpr uint32_t kRequestedLevel = 0x82CA3700 + 16;
constexpr uint32_t kFlipTheScript = Crc32("Challenge_Level_024");

constexpr uint32_t kOwner = 12, kObjectName = 144, kOnEnter = 116;
constexpr uint32_t kEntries = 0, kEntryCount = 4, kSendOneAtRandom = 36, kLookedUp = 38, kEntrySize = 28;

constexpr uint32_t kWestAfterNorth = Crc32("Challenge24_TriggerB2_01");
constexpr uint32_t kSouthAfterNorth = Crc32("Challenge24_TriggerB3_01");
constexpr uint32_t kOpenSouth = Crc32("Challenge22_ForwardO_C3_01");
constexpr uint32_t kOpenNorth = Crc32("Challenge22_ForwardTO_C2_01");
constexpr uint32_t kOpenWest = Crc32("Challenge22_ForwardTO_C2_02");
constexpr uint32_t kCounter = Crc32("Challenge24_count");
// As the level's data has them.
static_assert(kWestAfterNorth == 0x3CB2763Eu && kSouthAfterNorth == 0x840E115Bu && kCounter == 0xF6BE9F77u);

uint32_t Load(const uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }

bool HeapPointer(uint32_t address) { return address >= 0x40000000 && address < 0x80000000 && (address & 3) == 0; }

void Repair(uint8_t* base, uint32_t box) {
  if (!HeapPointer(box)) return;
  const uint32_t object = Load(base, box + kOwner);
  if (!HeapPointer(object)) return;
  const uint32_t name = Load(base, object + kObjectName);
  if (name != kWestAfterNorth && name != kSouthAfterNorth) return;

  const uint32_t list = box + kOnEnter;
  const uint32_t entries = Load(base, list + kEntries);
  if (Load(base, list + kEntryCount) != 2 || !HeapPointer(entries) || base[list + kLookedUp] != 0) return;
  const uint32_t first = Load(base, entries), second = Load(base, entries + kEntrySize);
  if (second != kCounter) return;
  uint8_t& random = base[list + kSendOneAtRandom];

  if (name == kWestAfterNorth && first == kOpenSouth && random == 1) {
    random = 0;
    REXLOG_INFO("Flip the Script: the west switch after the north always opens the south now (SSARecomp #79)");
  } else if (name == kSouthAfterNorth && first == kOpenNorth && random == 0) {
    rex::memory::store_and_swap<uint32_t>(base + entries, kOpenWest);
    REXLOG_INFO("Flip the Script: the south switch after the north opens the west now, not the north again (SSARecomp #79)");
  }
}

}  // namespace

REX_HOOK_RAW(sub_82792668) {
  const uint32_t box = ctx.r3.u32;
  __imp__sub_82792668(ctx, base);
  if (Load(base, kCurrentLevel) == kFlipTheScript || Load(base, kRequestedLevel) == kFlipTheScript) Repair(base, box);
}
