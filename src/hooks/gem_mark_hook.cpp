// A question mark in the Soul Gems while they bring random Skylanders (skylanders-portal's run_gem_random).
//
// What stands in a Soul Gem is a flat picture: every gem has a model of its own in its level's mission.str
// (030_PandoranElite.soul_gem_PandoranElite, ...) with five materials, four of them the same for all gems (the
// metal frame, the bubble, two effects) and one, "<number>_<model>.<name>", with the Skylander's portrait: three
// 128 x 128 textures, colour (DXT5), normal and specular (DXT1). Read from the 32 models on the disc (2026-12-24).
// Nothing else in the level uses that material.
//
// The question mark is the game's own: "questionmark" in uigameimage.str, the pause menu's badge for something
// not found yet, 128 x 128 DXT5 in the same tiled layout, so its texels go into guest memory as they are and the
// portrait's fetch constant points at them. The normal map becomes a flat one and the specular map black, or the
// Skylander's relief would still show. The renderer isn't involved, so this works on every one of them.
//
// The material is found by its name's hash with sub_8262C720, and its samplers' records and texture objects are
// laid out as extra_players_hook.cpp describes them for the players' rings: material +0x34 -> {count, records},
// 24 bytes a record {CRC-32 of the sampler's name, 0, 0, texture object, 0, 1}, the fetch constant at the texture
// object's +0x30. The changed words are kept and put back when the switch goes off. The materials are the level's:
// gone with it, new with the next one.
//
// A guess until a run has shown it: that a changed content hash (material +0x1C) is enough for a draw recorded
// before the swap to be recorded again, as it is for the rings.
//
// The message at the pickup. sub_8276C700 hands out a collectible and opens the dialog with text keys, CRC-32 of the text's
// name: "SOULGEMin" ("You found a Soul Gem! \n New power is available:"), "UPGRADE_Lv<toy id>_Title" (the power's name)
// and "UPGRADE_Lv<toy id>" ("for Camo"). Every text of the game is looked up with sub_82860740 (r3 one of the three text
// tables at 0x82AA7018, r4 the key; returns the UTF-8 text or 0). From a random gem's pickup on, those three keys give the
// first sentence alone, the name of who joins and an empty line. The heading's first sentence ends with its "!" in all ten
// languages (rom/text/*/global.lxb, read 2026-12-24). The game's heading has two lines, the first tight under the frame's top
// edge; ours alone stands in the second one's place, in the middle between the edge and the picture. The preview's question after it stays: its movie is that one's, and so
// is the power the save gets. A gem taken with the switch off, or another level, gives the game's own texts back.
// The heading stands in ui/eng/dialogmenu.lxb and got its text when that page was loaded (runs of 2026-12-26), so its item is
// given the text again by its key (sub_8267B808), and once more when the message is the game's.
// The picture: the dialog's key for it ("<item>_Pic", r27 at 8276C9BC, before the dialog is made) is a text's key as well, and the
// text is the name of a texture (sub_8268EAD0, sub_82679168; a key without a text plays the preview's film there). So the key
// becomes the hash of "questionmark", and a fourth text of ours under it keeps the film away. The game has that texture loaded
// in the pause menu only (a run of 2026-12-26 got the see-through "alpha"), so the item gets one of ours after sub_8268EAD0: a
// copy of the gem's own colour texture object, 0x120 bytes as extra_players_hook.cpp copies them, which shows the question mark.

#include "hooks/gem_mark_hook.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>
#include <rex/thread/mutex.h>

#include "game/ui_images.h"
#include "portal/save_medals.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/run_rules.h"
#include "portal_rex/soul_gems.h"

extern "C" void sub_8262C720(PPCContext& __restrict ctx, uint8_t* base);  // a material by its name's hash
extern "C" void sub_8220CB68(PPCContext& __restrict ctx, uint8_t* base);  // the HUD's second manager, +380 the dialogs
extern "C" void sub_8268E958(PPCContext& __restrict ctx, uint8_t* base);  // the picture's item for a kind of dialog
extern "C" void sub_8267B808(PPCContext& __restrict ctx, uint8_t* base);  // a page item's text by its key
extern "C" void __imp__sub_8268EAD0(PPCContext& __restrict ctx, uint8_t* base);  // a dialog's picture into its page
extern "C" void __imp__sub_82860740(PPCContext& __restrict ctx, uint8_t* base);  // a text by its key

namespace {

using Clock = std::chrono::steady_clock;

// Each gem's level, toy id and the hash of its portrait's material: the name in lower letters, hash * 33 + letter from 0
// (sub_8262C720's own key). The hash stands in the model's header too, which is how each one was checked.
struct Gem {
  const char* level;
  int toy;
  uint32_t material;
};
constexpr Gem kGems[] = {
    {"Level_000", 32, 0x7E12C10C},  // 032_cynder.cynder
    {"Level_000", 11, 0x3B1C5FD9},  // 011_fireelf.fireelf
    {"Level_001", 7, 0xC112DF38},   // 007_gemgolem.gryphon
    {"Level_002", 19, 0x4A35120C},  // 019_goldencheat.gryphon
    {"Level_002", 29, 0xE76152EA},  // 029_shadowmaid.shadowmaid
    {"Level_003", 15, 0x1EDDE585},  // 015_yeti.gryphon
    {"Level_006", 12, 0x9F3EA15A},  // 012_sea_dragon.gryphon
    {"Level_008", 5, 0x61AF2F01},   // 005_landshark.gryphon
    {"Level_009", 25, 0x29B8D91E},  // 025_bambazooker.bambazooker
    {"Level_010", 18, 0xC479E13E},  // 018_wizard.gryphon
    {"Level_014", 13, 0xA61E53D1},  // 013_crab.crab
    {"Level_014", 22, 0x461D7674},  // 022_bomb_troll.gryphon
    {"Level_017", 26, 0x81E5D09D},  // 026_stealthelf.stealthelf
    {"Level_018", 1, 0xEE34BE4C},   // 001_gryphon.gryphon
    {"Level_019", 3, 0x48CDA96F},   // 003_stormgiant.gryphon
    {"Level_019", 4, 0xBB934131},   // 004_rock_dragon.gryphon
    {"Level_021", 27, 0xE63C18D4},  // 027_ent.ent
    {"Level_023", 16, 0x35CE2748},  // 016_spyro.gryphon
    {"Level_024", 9, 0x13430FDE},   // 009_eruptor.gryphon
    {"Level_025", 17, 0xE3DD975B},  // 017_skullorc.gryphon
    {"Level_026", 2, 0x2035163D},   // 002_skyturtle.gryphon
    {"Level_027", 30, 0x2E90896C},  // 030_pandoranelite.pandoranelite
    {"Level_032", 0, 0x6FB6086B},   // 000_airdragon.airdragon
    {"Level_034", 20, 0x70F04113},  // 020_metal_dragon.gryphon
    {"Level_034", 21, 0xE375DEC3},  // 021_drillbot.gryphon
    {"Level_036", 31, 0xC024B88D},  // 031_ghosteater.ghosteater
    {"Level_037", 10, 0x2370912F},  // 010_flameknight.gryphon
    {"Level_037", 6, 0x33064A9C},   // 006_dinorang.gryphon
    {"Level_038", 14, 0x6CD90812},  // 014_gillgrunt.gillgrunt
    {"Level_039", 23, 0xFE7DC32C},  // 023_forcefieldgrub.gryphon
    {"Level_040", 24, 0x13657A19},  // 024_lifedragon.lifedragon
    {"Level_046", 8, 0xEE989FED},   // 008_firedragon.gryphon
};

constexpr uint32_t kGameState = 0x82AA602C;         // 2 while a level plays
constexpr uint32_t kCurrentLevel = 0x82CA3700 + 12;  // CRC-32 of the level's name
constexpr uint32_t kFetch = 0x30;                    // the fetch constant in a texture object
constexpr uint32_t kTextureBytes = 0x120;            // a texture object
constexpr uint32_t kContentHash = 0x1C;              // in a material
constexpr uint32_t kItemTexture = 84;                // in a page's item: the texture object it shows
constexpr uint32_t kSide = 128;
constexpr uint32_t kSizeWord = (kSide - 1) | ((kSide - 1) << 13);

// The gem's three textures: the sampler's name hash (CRC-32), the Xenos format, the bytes of one level.
enum { kColour, kNormal, kSpecular, kMaps };
struct Map {
  uint32_t sampler;
  uint32_t format;
  uint32_t bytes;
};
constexpr Map kMap[kMaps] = {
    {0xC5D22A50, 0x14, kSide / 4 * kSide / 4 * 16},  // Diffuse_Texture1_Texture, DXT4_5
    {0xC7D25C9F, 0x12, kSide / 4 * kSide / 4 * 8},   // Normal_Map_Texture, DXT1
    {0xD5952D53, 0x12, kSide / 4 * kSide / 4 * 8},   // Specular_Map_Texture, DXT1
};

uint32_t g_physical[kMaps] = {};  // our textures' physical addresses, 0: not made yet
uint32_t g_message_physical = 0;  // the question mark for the message, not turned as the gem's is

// One texture as the game had it.
struct Kept {
  uint32_t texture = 0;  // the texture object, 0: not changed
  uint32_t w1 = 0, w4 = 0, w5 = 0;
};
struct Mark {
  uint32_t material = 0;  // 0: this gem is as the game made it
  uint32_t content_hash = 0;
  std::array<Kept, kMaps> kept;
};
std::array<Mark, std::size(kGems)> g_marks;

uint32_t g_picture = 0;  // a marked gem's colour texture object with the message's picture; game thread only

bool HeapPointer(uint32_t v) { return v >= 0x40000000 && v < 0x80000000; }
uint32_t Word(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
void PutWord(uint8_t* base, uint32_t address, uint32_t value) {
  rex::memory::store_and_swap<uint32_t>(base + address, value);
}

// The question mark and the two plain maps in physical memory, once; false while the picture isn't loaded.
bool MakeTextures() {
  if (g_physical[kColour]) return true;
  const std::vector<uint8_t> mark = ssarecomp::QuestionMarkTexels();
  const std::vector<uint8_t> turned = ssarecomp::MirroredTexels(mark);  // both faces of a gem show it mirrored
  if (mark.size() < kMap[kColour].bytes || turned.size() != kMap[kColour].bytes) return false;
  auto* memory = rex::system::kernel_state()->memory();
  uint32_t total = kMap[kColour].bytes;  // the message's
  for (const Map& map : kMap) total += map.bytes;
  const uint32_t block = memory->SystemHeapAlloc(total, 4096, rex::memory::kSystemHeapPhysical);
  if (!block) return false;
  // The heap is asked for the physical address: this block's view stands 0x1000 off its pages.
  const uint32_t physical = memory->GetPhysicalAddress(block);
  if (physical == UINT32_MAX) {
    memory->SystemHeapFree(block);
    return false;
  }
  static_assert(kMap[kColour].bytes % 4096 == 0 && kMap[kNormal].bytes % 4096 == 0 &&
                kMap[kSpecular].bytes % 4096 == 0);
  uint8_t* out = memory->TranslatePhysical(physical);
  std::memcpy(out, turned.data(), kMap[kColour].bytes);
  // DXT1 with both colours the same and every index 0. Flat: (132, 134, 255), the background of the gems' own normal
  // maps, 0x843F in 565; no highlight: black. Big-endian words, as the disc's.
  uint8_t* normal = out + kMap[kColour].bytes;
  for (uint32_t i = 0; i < kMap[kNormal].bytes; i += 8) {
    static constexpr uint8_t kFlat[8] = {0x84, 0x3F, 0x84, 0x3F, 0, 0, 0, 0};
    std::memcpy(normal + i, kFlat, sizeof(kFlat));
  }
  uint8_t* specular = normal + kMap[kNormal].bytes;
  std::memset(specular, 0, kMap[kSpecular].bytes);
  std::memcpy(specular + kMap[kSpecular].bytes, mark.data(), kMap[kColour].bytes);
  // The renderer may still have an older texture's bytes of this place (memory the game freed) and doesn't see a write
  // through TranslatePhysical: told as xfile.cpp does after reading a file.
  memory->TriggerPhysicalMemoryCallbacks(rex::thread::global_critical_region::AcquireDirect(), block, total, true,
                                         true);
  g_physical[kNormal] = physical + kMap[kColour].bytes;
  g_physical[kSpecular] = g_physical[kNormal] + kMap[kNormal].bytes;
  g_message_physical = g_physical[kSpecular] + kMap[kSpecular].bytes;
  g_physical[kColour] = physical;
  return true;
}

// The loaded material with this name's hash, else 0. Uses the caller's registers.
uint32_t FindMaterial(PPCContext& ctx, uint8_t* base, uint32_t hash) {
  static uint32_t name = 0;  // {the text's address, the hash}, then an empty text
  if (!name) name = rex::system::kernel_state()->memory()->SystemHeapAlloc(16);
  if (!name) return 0;
  PutWord(base, name, name + 8);
  PutWord(base, name + 4, hash);
  PutWord(base, name + 8, 0);
  ctx.r3.u64 = name;
  sub_8262C720(ctx, base);
  return HeapPointer(ctx.r3.u32) ? ctx.r3.u32 : 0;
}

// The texture object of one of the material's samplers, as long as it is what the disc's models have.
uint32_t TextureOf(uint8_t* base, uint32_t material, const Map& map) {
  const uint32_t list = Word(base, material + 0x34);
  if (!HeapPointer(list)) return 0;
  const uint32_t count = Word(base, list), records = Word(base, list + 4);
  if (count == 0 || count > 16 || !HeapPointer(records)) return 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (Word(base, records + 24 * i) != map.sampler) continue;
    const uint32_t texture = Word(base, records + 24 * i + 12);
    if (!HeapPointer(texture)) return 0;
    const uint32_t w0 = Word(base, texture + kFetch), w1 = Word(base, texture + kFetch + 4);
    // A tiled 128 x 128 texture of this format with its 16-bit words big-endian.
    if ((w0 & 3) != 2 || !(w0 >> 31) || (w1 & 0x3F) != map.format || ((w1 >> 6) & 3) != 1 ||
        Word(base, texture + kFetch + 8) != kSizeWord) {
      return 0;
    }
    return texture;
  }
  return 0;
}

// Puts the question mark into the gem with this material; false when it doesn't look as expected.
bool SetMark(uint8_t* base, uint32_t material, Mark& mark) {
  std::array<uint32_t, kMaps> textures;
  for (int i = 0; i < kMaps; ++i) textures[i] = TextureOf(base, material, kMap[i]);
  if (!textures[kColour]) return false;
  mark = {};
  mark.material = material;
  mark.content_hash = Word(base, material + kContentHash);
  for (int i = 0; i < kMaps; ++i) {
    if (!textures[i]) continue;  // no such map: nothing to hide in it
    const uint32_t fetch = textures[i] + kFetch;
    mark.kept[i] = {textures[i], Word(base, fetch + 4), Word(base, fetch + 16), Word(base, fetch + 20)};
    // One level only (the portrait has smaller ones for the distance), and its base address.
    PutWord(base, fetch + 16, mark.kept[i].w4 & ~(0xFu << 6));
    PutWord(base, fetch + 20, mark.kept[i].w5 & 0xFFFu);
    PutWord(base, fetch + 4, (mark.kept[i].w1 & 0xFFFu) | (g_physical[i] & 0xFFFFF000u));
  }
  PutWord(base, material + kContentHash, mark.content_hash ^ 0x47454D3Fu);  // "GEM?"
  if (!g_picture) g_picture = rex::system::kernel_state()->memory()->SystemHeapAlloc(kTextureBytes, 128);
  if (g_picture) {
    std::memcpy(base + g_picture, base + textures[kColour], kTextureBytes);
    const uint32_t fetch = g_picture + kFetch;
    PutWord(base, fetch + 4, (Word(base, fetch + 4) & 0xFFFu) | (g_message_physical & 0xFFFFF000u));
  }
  return true;
}

// Whether the gem's portrait is our question mark now (a level loaded again has the disc's).
bool Marked(uint8_t* base, uint32_t material) {
  const uint32_t texture = TextureOf(base, material, kMap[kColour]);
  return texture && g_physical[kColour] &&
         (Word(base, texture + kFetch + 4) & 0xFFFFF000u) == (g_physical[kColour] & 0xFFFFF000u);
}

// The Skylander's portrait back, if this is still the material that was changed.
void ClearMark(uint8_t* base, uint32_t material, Mark& mark) {
  if (material == mark.material && Marked(base, material)) {
    for (int i = 0; i < kMaps; ++i) {
      const Kept& kept = mark.kept[i];
      if (!kept.texture || TextureOf(base, material, kMap[i]) != kept.texture) continue;
      PutWord(base, kept.texture + kFetch + 4, kept.w1);
      PutWord(base, kept.texture + kFetch + 16, kept.w4);
      PutWord(base, kept.texture + kFetch + 20, kept.w5);
    }
    PutWord(base, material + kContentHash, mark.content_hash);
  }
  mark = {};
}

// The message's four texts while they are ours: the keys, and the texts in the game's memory. A key of 0: not ours. Written
// by the game thread before the dialog opens, read wherever the game looks up a text.
enum { kHeading, kPower, kFor, kPicture, kTexts };
constexpr char kMarkName[] = "questionmark";
constexpr uint32_t kItemText = 432;  // in a page's item: its text, the key first
constexpr uint32_t kTextTables = 0x82AA7018;  // three of 16 bytes
constexpr uint32_t kTextBytes = 128;
std::array<std::atomic<uint32_t>, kTexts> g_text_key{};
uint32_t g_texts = 0;  // the block, kTexts places of kTextBytes; set before the first key
bool g_heading_old = false;  // the page's heading has to be asked for again (GemMarkFrame)

void GameTexts(uint8_t* base) {
  g_heading_old = g_heading_old || g_text_key[kHeading].load(std::memory_order_acquire) != 0;
  for (std::atomic<uint32_t>& key : g_text_key) key.store(0, std::memory_order_release);
}

// The game's own text for a key, "" for none: sub_82860740's search, a sorted tree whose nodes are {smaller keys, larger
// keys, .., the key at +12, the text at +16} and end at the table itself.
std::string GameText(uint8_t* base, uint32_t key) {
  const auto pointer = [](uint32_t v) { return v >= 0x40000000 && v < 0xE0000000; };  // physical memory too
  for (const uint32_t table : {kTextTables + 32, kTextTables + 16, kTextTables}) {  // the game's order
    uint32_t node = Word(base, table);
    for (int depth = 0; depth < 64 && node != table && pointer(node); ++depth) {
      const uint32_t here = Word(base, node + 12);
      if (here != key) {
        node = Word(base, here < key ? node + 4 : node);
        continue;
      }
      const uint32_t at = Word(base, node + 16);
      if (!pointer(at)) break;
      const char* text = reinterpret_cast<const char*>(base + at);
      return std::string(text, strnlen(text, 512));
    }
  }
  return {};
}

}  // namespace

// A text of the game by its key.
REX_HOOK_RAW(sub_82860740) {
  const uint32_t table = ctx.r3.u32 - kTextTables, key = ctx.r4.u32;
  __imp__sub_82860740(ctx, base);
  if (table > 32 || !key || !ctx.r3.u32) return;
  for (uint32_t i = 0; i < kTexts; ++i) {
    if (g_text_key[i].load(std::memory_order_acquire) == key) ctx.r3.u64 = g_texts + i * kTextBytes;
  }
}

// A dialog (r3) puts its picture into its page: by the key at +144, into the item sub_8268E958 names for its kind (+4). The game
// sets that item anew for every dialog, so ours is gone with the message.
REX_HOOK_RAW(sub_8268EAD0) {
  const uint32_t dialog = ctx.r3.u32, key = Word(base, dialog + 144);
  __imp__sub_8268EAD0(ctx, base);
  if (!key || key != g_text_key[kPicture].load(std::memory_order_acquire) || !g_picture) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = Word(base, dialog + 4);
  sub_8268E958(ctx, base);
  const uint32_t item = ctx.r3.u32;
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
  if (!HeapPointer(item)) return;
  PutWord(base, item + kItemTexture, g_picture);
  REXLOG_INFO("Soul Gem mark: the message shows the question mark");
}

namespace ssarecomp {

void GemTaken(uint8_t* base, int toy) {
  GameTexts(base);
  if (!skylanders::run::GemsAreRandom()) return;
  const std::string joins = skylanders::GemJoiner(skylanders::SkylanderWithId(static_cast<uint16_t>(toy)));
  if (joins.empty()) return;  // nobody left to join: the game's own message
  const std::string item = fmt::format("UPGRADE_Lv{:02}", toy);
  const std::array<uint32_t, kTexts> keys = {skylanders::portal::NameCrc32("SOULGEMin"),
                                             skylanders::portal::NameCrc32(item + "_Title"),
                                             skylanders::portal::NameCrc32(item),
                                             skylanders::portal::NameCrc32(kMarkName)};
  std::string heading = GameText(base, keys[kHeading]);
  const size_t end = heading.find('!');
  if (end != std::string::npos) heading = " \n" + heading.substr(0, end + 1);
  const std::array<std::string, kTexts> texts = {heading, joins, " ", kMarkName};
  if (!g_texts) {
    g_texts = rex::system::kernel_state()->memory()->SystemHeapAlloc(kTexts * kTextBytes);
    if (!g_texts) return;
  }
  for (uint32_t i = 0; i < kTexts; ++i) {
    // Without the "!", or too long for its place: the game's own line.
    if (texts[i].empty() || texts[i].size() >= kTextBytes || (i == kHeading && end == std::string::npos)) continue;
    std::memcpy(base + g_texts + i * kTextBytes, texts[i].c_str(), texts[i].size() + 1);
    g_text_key[i].store(keys[i], std::memory_order_release);
  }
  g_heading_old = true;
  REXLOG_INFO("Soul Gem mark: the pickup's message names {}", joins);
}

void GemMessageOver(uint8_t* base) { GameTexts(base); }

uint32_t GemPicture(uint32_t key) {
  static const uint32_t mark = skylanders::portal::NameCrc32(kMarkName);
  return g_text_key[kPower].load(std::memory_order_acquire) ? mark : key;
}

// The heading of the message's page asked for again by its key: ours or the game's, as g_text_key says.
void HeadingAgain(PPCContext& ctx, uint8_t* base) {
  g_heading_old = false;
  const PPCContext saved = ctx;
  sub_8220CB68(ctx, base);
  const uint32_t layout = ctx.r3.u32 ? Word(base, ctx.r3.u32 + 380) : 0;  // the dialogs' page; r3 = 0x82C590B0
  const uint32_t key = skylanders::portal::NameCrc32("SOULGEMin");
  int found = 0;
  if (HeapPointer(layout)) {
    // Its items stand in a tree at +88: {left, right, .., name, item}.
    const uint32_t head = layout + 88;
    std::vector<uint32_t> open{Word(base, head)};
    for (int left = 4000; left > 0 && !open.empty(); --left) {
      const uint32_t node = open.back();
      open.pop_back();
      if (node == head || !HeapPointer(node)) continue;
      open.push_back(Word(base, node));
      open.push_back(Word(base, node + 4));
      const uint32_t item = Word(base, node + 16);
      if (!HeapPointer(item) || Word(base, item + kItemText) != key) continue;
      ctx = saved;
      ctx.r3.u64 = item + kItemText;
      ctx.r4.u64 = key;
      sub_8267B808(ctx, base);
      ++found;
    }
  }
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
  REXLOG_INFO("Soul Gem mark: the message's heading set in {} places", found);
}

void GemMarkFrame(PPCContext& ctx, uint8_t* base) {
  if (g_heading_old) HeadingAgain(ctx, base);
  static uint32_t last_level = 0;
  static bool last_wanted = false;
  static Clock::time_point next{};
  const uint32_t level = Word(base, kGameState) == 2 ? Word(base, kCurrentLevel) : 0;
  const bool wanted = level && skylanders::run::GemsAreRandom();
  const Clock::time_point now = Clock::now();
  // At a level's start and when the switch changes at once, else a look once a second.
  if (level == last_level && wanted == last_wanted && now < next) return;
  if (level != last_level || !wanted) GameTexts(base);
  if (wanted) skylanders::GemJoiner({});  // asked all the time, so the answer is there when a gem is taken
  last_level = level;
  last_wanted = wanted;
  next = now + std::chrono::seconds(1);
  if (!level) return;
  static const std::array<uint32_t, std::size(kGems)> levels = [] {
    std::array<uint32_t, std::size(kGems)> out{};
    for (size_t i = 0; i < out.size(); ++i) out[i] = skylanders::portal::NameCrc32(kGems[i].level);
    return out;
  }();
  std::optional<PPCContext> saved;  // only when the game's code is called
  for (size_t i = 0; i < std::size(kGems); ++i) {
    Mark& mark = g_marks[i];
    if (levels[i] != level || (!wanted && !mark.material)) continue;
    if (wanted && !MakeTextures()) break;  // the pictures are still loading: again in a second
    if (!saved) saved = ctx;
    const uint32_t material = FindMaterial(ctx, base, kGems[i].material);
    if (!wanted) {
      ClearMark(base, material, mark);
      REXLOG_INFO("Soul Gem mark: gem {} of {} shows its Skylander again", kGems[i].toy, kGems[i].level);
    } else if (material && !Marked(base, material)) {
      const bool set = SetMark(base, material, mark);
      static bool told = false;
      if (set || !told) {
        REXLOG_INFO("Soul Gem mark: gem {} of {}: {} (material {:08X})", kGems[i].toy, kGems[i].level,
                    set ? "a question mark" : "not as expected, left alone", material);
      }
      told = told || !set;
    }
  }
  if (saved) {
    ctx = *saved;
    // The call can switch the processor's flush mode: back to what the context says (as in gather_hook).
    ctx.fpscr.restoreGuestBits(saved->fpscr.csr);
  }
}

}  // namespace ssarecomp
