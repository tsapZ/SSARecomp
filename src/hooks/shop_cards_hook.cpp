// The run's shop in the game's own upgrade menu (Core of Light #284): the three cards, their texts and the gold are the
// run's while the seller's shop is open. Nothing of it reaches the figure or the save.
//
// The menu, read in the recompiled code (2026-12-25):
// - sub_826B9B50 opens it (the scripts' open_upgrade_menu) for the control user at +8800 of the HUD (sub_82204058); bit 0
//   of the HUD's +4 is on while it is up. sub_826B96D8(HUD, 0) closes it.
// - Everything it shows comes from sub_8274A118(owner, player, out[], most): the upgrades that can be bought, as pointers
//   to records, and how many. A record: +4 the name's key, +8 the description's, +16 the price, +32 a condition, +36 a
//   ring of what must be bought before, +68 the path (3: not for sale). sub_82697AE0 draws the cards from it,
//   sub_826A7640 the chosen one's name, text and price.
// - The picture's key is the name's key gone on with "_Tex" (CRC-32), and what it leads to is a texture's name. The HUD's
//   portraits ("toy_<name>_hud") are always loaded.
// - sub_826A7640 sets the chosen card's texts by their keys and then empties the text objects' own text, so a text of ours
//   goes in after it.
// - sub_826D32B0(card) buys. When it can't, it sets the HUD's +885 (the sound) and +884 (draw the cards again). With a card
//   less the pictures stayed as they were (seen 2026-12-25), so after a purchase the menu closes and opens again.
// - sub_826D5D38 is the menu's own frame: +128 of it asks for the chosen card's texts, +129 for the cards.
//
// So the records below stand in for the game's as long as the shop is open; at any other time every hook here only calls on.

#include "hooks/shop_cards_hook.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "game/ui_images.h"
#include "portal/run_logic.h"
#include "portal_rex/menu_draw.h"
#include "portal_rex/menu_parts.h"
#include "portal_rex/run_rules.h"
#include "portal_rex/run_seller.h"

extern "C" void sub_82204058(PPCContext& __restrict ctx, uint8_t* base);          // the HUD
extern "C" void sub_8220CB68(PPCContext& __restrict ctx, uint8_t* base);          // the HUD's second manager
extern "C" void sub_82678120(PPCContext& __restrict ctx, uint8_t* base);          // an item of a layout by its name's hash
extern "C" void sub_82679C78(PPCContext& __restrict ctx, uint8_t* base);          // a text object's own text
extern "C" void sub_82679100(PPCContext& __restrict ctx, uint8_t* base);          // an item's picture by the texture's name
extern "C" void sub_826B9B50(PPCContext& __restrict ctx, uint8_t* base);          // open the upgrade menu
extern "C" void __imp__sub_826B96D8(PPCContext& __restrict ctx, uint8_t* base);   // the upgrade menu on or off
extern "C" void __imp__sub_8274A118(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_826A7640(PPCContext& __restrict ctx, uint8_t* base);   // the chosen card's name, text and price
extern "C" void __imp__sub_826D32B0(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_826D5D38(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8267B808(PPCContext& __restrict ctx, uint8_t* base);   // a text object's text by its key
extern "C" void __imp__sub_82679168(PPCContext& __restrict ctx, uint8_t* base);   // an item's picture by a key
extern "C" void __imp__sub_82763E30(PPCContext& __restrict ctx, uint8_t* base);   // the discount of the butterflies

namespace {

namespace menu_draw = skylanders::menu_draw;
namespace run = skylanders::run;

constexpr uint32_t kCards = 3;
constexpr uint32_t kRecord = 96, kText = 256;
constexpr uint32_t kNameKey = 0x5E11CA00, kTextKey = 0x5E11CA10;  // + the card; no text of the disc has them
constexpr uint32_t kTitleKey = 0xCE867D1D;                        // the menu's title in the text tables
constexpr uint32_t kCoinsItem = 0x9A1A2198;                       // the item with the gold (sub_826D5D38)
constexpr uint32_t kNameItem = 0x67BB2966, kTextItem = 0xFEB278DC;  // the items with the chosen card's texts (sub_826A7640)
// The white plates behind the cards, one per place (ui/textures/pausemenu/upgrade_white.dds, found in the open menu 2026-12-25).
// The game shows the chosen card's; its own pictures cover it, the portraits here are cut out. An item's tint is four floats at +112.
constexpr std::array<uint32_t, 6> kPlates = {0xFC2490E9, 0xF592DCC2, 0x8B23A07F, 0x8295EC54, 0x6C9B8D78, 0x1B9CBDEE};
constexpr uint32_t kTint = 112;
using Tint = std::array<float, 4>;
constexpr Tint kWhite = {1.0f, 1.0f, 1.0f, 1.0f};
constexpr uint32_t kMenuOwner = 8800, kRefused = 885, kDrawAgain = 884;
constexpr auto kReopenAfter = std::chrono::milliseconds(300);

uint32_t Load(uint8_t* base, uint32_t at) { return rex::memory::load_and_swap<uint32_t>(base + at); }
void Store(uint8_t* base, uint32_t at, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + at, v); }
bool Heap(uint32_t v) { return v >= 0x40000000u && v < 0x80000000u; }

// Calls into the game from a hook, on a frame below the caller's (as in seller_hook.cpp).
class GuestCalls {
 public:
  GuestCalls(PPCContext& ctx, uint8_t* base) : ctx_(ctx), base_(base), saved_(ctx) { ctx_.r1.u64 = saved_.r1.u64 - 512; }
  ~GuestCalls() {
    ctx_ = saved_;
    ctx_.fpscr.restoreGuestBits(saved_.fpscr.csr);
  }
  GuestCalls(const GuestCalls&) = delete;
  GuestCalls& operator=(const GuestCalls&) = delete;

  uint32_t operator()(PPCFunc* fn, uint32_t r3 = 0, uint32_t r4 = 0) {
    ctx_.r3.u64 = r3;
    ctx_.r4.u64 = r4;
    fn(ctx_, base_);
    return ctx_.r3.u32;
  }

 private:
  PPCContext& ctx_;
  uint8_t* base_;
  PPCContext saved_;
};

// CRC-32 as the game's names have it (sub_82898750), gone on from `seed`.
constexpr uint32_t Crc(std::string_view text, uint32_t seed) {
  uint32_t crc = ~seed;
  for (const char c : text) {
    crc ^= uint8_t(c);
    for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
  }
  return ~crc;
}

struct Card {
  std::string skylander;
  std::string text;
  std::string picture;
  Tint plate = kWhite;
};

// A card's plate: its element's colour, dark enough for the white price on it.
Tint PlateOf(skylanders::portal::Element element) {
  using skylanders::portal::Element;
  static const bool none = std::getenv("SKYLANDERS_SHOP_PLATE") != nullptr;  // TEMP DIAG
  if (none) return {0.0f, 0.0f, 0.0f, 0.0f};
  switch (element) {
    case Element::kMagic: return {0.42f, 0.20f, 0.62f, 0.85f};
    case Element::kEarth: return {0.50f, 0.32f, 0.14f, 0.85f};
    case Element::kWater: return {0.10f, 0.34f, 0.68f, 0.85f};
    case Element::kFire: return {0.68f, 0.22f, 0.06f, 0.85f};
    case Element::kTech: return {0.62f, 0.42f, 0.08f, 0.85f};
    case Element::kUndead: return {0.30f, 0.24f, 0.42f, 0.85f};
    case Element::kLife: return {0.18f, 0.46f, 0.14f, 0.85f};
    case Element::kAir: return {0.28f, 0.52f, 0.66f, 0.85f};
    default: return {0.12f, 0.14f, 0.20f, 0.85f};
  }
}

std::atomic<bool> g_open{false};  // asked by every hook first; the rest is the game thread's
uint32_t g_player = 0, g_visit = 0, g_user = 0;
bool g_reopen = false;  // closed after a purchase, opens again with the cards that are left
std::chrono::steady_clock::time_point g_reopen_at;
uint32_t g_block = 0;  // the records, then a line for texts
uint32_t g_title = 0;  // the title's item, found when the shop opens
std::vector<Card> g_cards;
size_t g_chosen = 0;  // the card whose texts are up
std::string g_says;  // the title's line; empty: the shop's name
bool g_fresh = false;

uint32_t RecordAt(uint32_t card) { return g_block + card * kRecord; }

// A line for one of the game's functions that takes a text (it copies it).
uint32_t Line(uint8_t* base, std::string_view text) {
  const uint32_t at = g_block + kCards * kRecord;
  const size_t size = std::min<size_t>(text.size(), kText - 1);
  std::memcpy(base + at, text.data(), size);
  base[at + size] = 0;
  return at;
}

std::string With(std::string text, std::string_view mark, std::string_view value) {
  if (const size_t at = text.find(mark); at != std::string::npos) text.replace(at, mark.size(), value);
  return text;
}

void Deal(uint8_t* base) {
  const bool german = menu_draw::GermanText();
  const std::string price = std::to_string(skylanders::portal::run::kShopPrice);
  g_cards.clear();
  for (const run::SellerWare& ware : run::SellerWares()) {
    if (g_cards.size() == kCards) break;
    const auto* sky = menu_draw::FigureOfCharacter(ware.skylander);
    Card card;
    card.skylander = ware.skylander;
    card.text = german ? "Element %e. Schlie\xC3\x9Ft sich f\xC3\xBCr %c M\xC3\xBCnzen deinem Durchlauf an."
                       : "%e Skylander. Joins your run for %c coins.";
    card.text = With(card.text, "%e", sky ? menu_draw::ElementWord(skylanders::portal::FigureElement(*sky)) : "?");
    card.text = With(card.text, "%c", price);
    card.plate = PlateOf(sky ? skylanders::portal::FigureElement(*sky) : skylanders::portal::Element::kNone);
    card.picture = sky ? ssarecomp::PortraitTexture(sky->id) : std::string();
    const uint32_t at = RecordAt(uint32_t(g_cards.size()));
    std::memset(base + at, 0, kRecord);
    Store(base, at + 4, kNameKey + uint32_t(g_cards.size()));
    Store(base, at + 8, kTextKey + uint32_t(g_cards.size()));
    Store(base, at + 16, skylanders::portal::run::kShopPrice);
    Store(base, at + 36, at + 36);  // nothing to buy before: a ring with nobody in it
    Store(base, at + 40, at + 36);
    g_cards.push_back(std::move(card));
  }
}

// The item of a layout whose text has this key; its items stand in a tree at +88 {left, right, …, name, item}.
uint32_t ItemWithText(uint8_t* base, uint32_t layout, uint32_t key) {
  if (!Heap(layout)) return 0;
  const uint32_t head = layout + 88;
  std::vector<uint32_t> open{Load(base, head)};
  for (int left = 4000; left > 0 && !open.empty(); --left) {
    const uint32_t node = open.back();
    open.pop_back();
    if (node == head || !Heap(node)) continue;
    const uint32_t item = Load(base, node + 16);
    if (Heap(item) && Load(base, item + 432) == key) return item;
    open.push_back(Load(base, node));
    open.push_back(Load(base, node + 4));
  }
  return 0;
}

void SetText(GuestCalls& call, uint8_t* base, uint32_t item, std::string_view text) {
  if (Heap(item)) call(sub_82679C78, item + 432, Line(base, text));
}

// The plates in a colour. The layout stays loaded and is the real upgrade menu's too, so they turn white again when ours closes.
void ColourPlates(GuestCalls& call, uint8_t* base, const Tint& tint) {
  const uint32_t layout = Load(base, call(sub_82204058) + 216);
  if (!Heap(layout)) return;
  for (const uint32_t plate : kPlates) {
    const uint32_t item = call(sub_82678120, layout, plate);
    if (!Heap(item)) continue;
    for (uint32_t k = 0; k < tint.size(); ++k) rex::memory::store_and_swap<float>(base + item + kTint + 4 * k, tint[k]);
  }
}

// The menu off, its title and plates as the game has them.
void CloseMenu(GuestCalls& call, uint8_t* base) {
  ColourPlates(call, base, kWhite);
  if (Heap(g_title)) call(__imp__sub_8267B808, g_title + 432, kTitleKey);
  g_title = 0;
  call(__imp__sub_826B96D8, call(sub_82204058), 0);
}

// The menu on for g_user, with the cards as they are dealt.
bool OpenMenu(GuestCalls& call, uint8_t* base) {
  const uint32_t hud = call(sub_82204058);
  if (Load(base, hud + 4) & 1) {  // the HUD is a part of the image (0x82C56AF8), no heap object
    REXLOG_WARN("Shop: a menu of the game is open already");
    return false;
  }
  g_title = 0;
  g_fresh = true;
  const uint32_t owner_before = Load(base, hud + kMenuOwner);
  Store(base, hud + kMenuOwner, g_user);
  g_open = true;
  call(sub_826B9B50);
  if (Load(base, hud + 4) & 1) return true;
  Store(base, hud + kMenuOwner, owner_before);
  REXLOG_WARN("Shop: the game's menu didn't open");
  return false;
}

void Closed(const char* why) {
  g_reopen = false;
  if (!g_open.exchange(false)) return;
  REXLOG_INFO("Shop: the game's menu closed ({})", why);
  run::SellerClosed(g_player, g_visit);
}

int CardOf(uint32_t key, uint32_t first) { return key >= first && key - first < g_cards.size() ? int(key - first) : -1; }

}  // namespace

namespace ssarecomp {

bool OpenShopCards(PPCContext& ctx, uint8_t* base, uint32_t player, uint32_t user, uint32_t visit) {
  if (g_open) return true;  // up, or about to open again
  if (!g_block) g_block = rex::system::kernel_state()->memory()->SystemHeapAlloc(kCards * kRecord + kText);
  if (!g_block) return false;
  Deal(base);
  if (g_cards.empty()) return false;  // before the first finished level or sold out: the page says so
  g_player = player;
  g_visit = visit;
  g_user = user;
  g_says.clear();
  g_reopen = false;
  GuestCalls call(ctx, base);
  if (!OpenMenu(call, base)) {
    g_open = false;
    return false;
  }
  REXLOG_INFO("Shop: the game's menu is open for player {}, {} card(s), {} coins", player + 1, g_cards.size(),
              run::CurrentChoices().coins);
  return true;
}

void ShopCardsFrame(PPCContext& ctx, uint8_t* base) {
  if (!g_open) return;
  GuestCalls call(ctx, base);
  const bool up = Load(base, call(sub_82204058) + 4) & 1;
  if (!g_reopen) {
    if (!up) Closed("gone");
    return;
  }
  if (!run::SellerHolds(g_player, g_visit)) return Closed("the seller's visit is over");
  run::SellerUsed(g_player, g_visit);
  if (up || std::chrono::steady_clock::now() < g_reopen_at) return;
  g_reopen = false;
  if (!OpenMenu(call, base)) return Closed("it didn't open again");
  REXLOG_INFO("Shop: the game's menu is open again, {} card(s), {} coins", g_cards.size(), run::CurrentChoices().coins);
}

}  // namespace ssarecomp

// What can be bought: the run's cards.
REX_HOOK_RAW(sub_8274A118) {
  if (!g_open) return __imp__sub_8274A118(ctx, base);
  const uint32_t out = ctx.r5.u32, most = ctx.r6.u32;
  for (uint32_t i = 0; out && i < most; ++i) Store(base, out + 4 * i, i < g_cards.size() ? RecordAt(i) : 0);
  ctx.r3.u64 = std::min<uint32_t>(most, uint32_t(g_cards.size()));
}

// No discount in the run's shop.
REX_HOOK_RAW(sub_82763E30) {
  if (!g_open) return __imp__sub_82763E30(ctx, base);
  ctx.f1.f64 = 0.0;
}

// Our keys lead to no text of the disc, and a text object without a key shows its own text.
REX_HOOK_RAW(sub_8267B808) {
  if (g_open && (CardOf(ctx.r4.u32, kNameKey) >= 0 || CardOf(ctx.r4.u32, kTextKey) >= 0)) ctx.r4.u64 = 0;
  __imp__sub_8267B808(ctx, base);
}

REX_HOOK_RAW(sub_826A7640) {
  const uint32_t card = ctx.r3.u32;
  __imp__sub_826A7640(ctx, base);
  if (!g_open || card >= g_cards.size()) return;
  g_chosen = card;
  GuestCalls call(ctx, base);
  const uint32_t layout = Load(base, call(sub_82204058) + 216);
  if (!Heap(layout)) return;
  SetText(call, base, call(sub_82678120, layout, kNameItem), g_cards[card].skylander);
  SetText(call, base, call(sub_82678120, layout, kTextItem), g_cards[card].text);
}

REX_HOOK_RAW(sub_82679168) {
  if (g_open) {
    for (uint32_t i = 0; i < g_cards.size(); ++i) {
      if (ctx.r4.u32 != Crc("_Tex", kNameKey + i) || g_cards[i].picture.empty()) continue;
      const uint32_t item = ctx.r3.u32;
      GuestCalls call(ctx, base);
      call(sub_82679100, item, Line(base, g_cards[i].picture));
      return;
    }
  }
  __imp__sub_82679168(ctx, base);
}

// A on a card.
REX_HOOK_RAW(sub_826D32B0) {
  if (!g_open) return __imp__sub_826D32B0(ctx, base);
  const uint32_t card = ctx.r3.u32;
  if (card >= g_cards.size()) return;
  const std::string name = g_cards[card].skylander;
  const bool german = menu_draw::GermanText();
  const uint32_t coins = run::CurrentChoices().coins, price = skylanders::portal::run::kShopPrice;
  const bool enough = coins >= price, bought = enough && run::Buy(name);
  REXLOG_INFO("Shop: player {} {} {}", g_player + 1, bought ? "bought" : enough ? "couldn't buy" : "has too few coins for", name);
  if (bought) {
    g_says = With(german ? "%s ist jetzt dabei." : "%s joins your run.", "%s", name);
  } else if (!enough) {
    g_says = With(german ? "Zu wenig M\xC3\xBCnzen: Es fehlen noch %u." : "Not enough coins: %u more needed.", "%u",
                  std::to_string(price - coins));
  }
  run::SellerUsed(g_player, g_visit);
  Deal(base);
  g_fresh = true;
  GuestCalls call(ctx, base);
  const uint32_t hud = call(sub_82204058);
  if (bought) {
    CloseMenu(call, base);
    if (g_cards.empty()) return Closed("sold out");
    g_reopen = true;
    g_reopen_at = std::chrono::steady_clock::now() + kReopenAfter;
    return;
  }
  base[hud + kRefused] = 1;
  base[hud + kDrawAgain] = 1;
}

// The menu's own frame: afterwards the title and the run's coins.
REX_HOOK_RAW(sub_826D5D38) {
  const uint32_t menu = ctx.r3.u32;
  if (g_open && g_fresh) {  // the texts of the chosen card too
    base[menu + 128] = 1;
    g_fresh = false;
  }
  __imp__sub_826D5D38(ctx, base);
  if (!g_open || g_reopen) return;
  if (!run::SellerHolds(g_player, g_visit)) {
    {
      GuestCalls call(ctx, base);
      CloseMenu(call, base);
    }
    Closed("the seller's visit is over");
    return;
  }
  run::SellerUsed(g_player, g_visit);  // the menu holds the game; nobody else waits at the seller
  GuestCalls call(ctx, base);
  if (g_chosen < g_cards.size()) ColourPlates(call, base, g_cards[g_chosen].plate);
  const uint32_t second = Load(base, call(sub_8220CB68) + 376), layout = Load(base, call(sub_82204058) + 216);
  if (Heap(second)) SetText(call, base, call(sub_82678120, second, kCoinsItem), std::to_string(run::CurrentChoices().coins));
  if (!g_title) {
    g_title = ItemWithText(base, layout, kTitleKey);
    if (!g_title) g_title = ItemWithText(base, second, kTitleKey);
    static std::atomic<int> told{0};
    if (told.fetch_add(1) < 3) REXLOG_INFO("Shop: the menu's title is {:08X} (layouts {:08X} {:08X})", g_title, layout, second);
    if (g_title) call(__imp__sub_8267B808, g_title + 432, 0);  // with a key it would show the key's text
    if (!g_title) g_title = 1;                                 // not there: not looked for again
  }
  const char* const shop = menu_draw::GermanText() ? "Shop im Seelenstein-Durchlauf" : "Soul Gem Run Shop";
  SetText(call, base, g_title, g_says.empty() ? std::string_view(shop) : std::string_view(g_says));
}

// The menu goes: the title gets its own text back, the plates are white again.
REX_HOOK_RAW(sub_826B96D8) {
  if (g_open && (ctx.r4.u32 & 0xFF) == 0) {
    GuestCalls call(ctx, base);
    ColourPlates(call, base, kWhite);
    if (Heap(g_title)) call(__imp__sub_8267B808, g_title + 432, kTitleKey);
    Closed("by the player");
  }
  __imp__sub_826B96D8(ctx, base);
}
