// Gather (Core of Light #183, a player's wish 2026-12-06 for playing with three): a button entry (gather_buttons,
// Back + left stick press by default) brings every other player to the one who pressed it, like the game's own co-op
// teleport but to whoever pressed it. Only with a third player (extra_players): the game's two players stay together
// through its camera, player 3 can be left far behind. Only in a level or the hub, not in a cutscene (the game puts
// the players back there anyway), not in Battle Mode's arenas (no third player there; it would pull the opponent).
//
// The move goes through the game's own Lua, the way its level scripts move objects. player_obj(n) is the player whose
// controller has control index n (sub_82938C18 -> sub_82718790 -> sub_828210D8 walks the player list at 82AB9C94 for
// the controller whose +396, a virtual call, is n; found 2026-10-28). Player 3's controller has index 3, so the guest
// user the lib hands the handler (0, 1 or 3) is that index. position() gives x, y, z (z up), position(x, y, z) sets
// them like a teleport. Each player_obj call runs in its own pcall: a player without a Skylander is nil or an error,
// never a stop.
//
// The chunk runs at the start of the game's per-frame update (where_hook.cpp's hook of sub_8280A008), on the game's
// own thread, where no script runs. The game's Lua 5.1 (found 2026-10-28 from luaB_loadstring and luaB_pcall):
// lua_load = sub_82111460(L, reader, data, chunk name), with lauxlib's string reader getS (82112FB0, its data
// {text, length}); luaD_pcall = sub_8211B578(L, f_call 82111450, {func, nresults}, func - stack base [L+32], 0). A
// stack slot (TValue) is 16 bytes: the value at +0, its type at +8; the top is [L+8]. L is the main thread of the
// state that loaded a chunk last (G(L) at L+16, its main thread at G+112): the first state seen is often an object
// script's coroutine, which the game collects later. The text and the two structs sit on the game thread's stack
// 16 KB below its frame, and the calls run below them.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "hooks/gather_hook.h"
#include "game/portal_prompt_watch.h"
#include "hooks/where_hook.h"
#include "portal_rex/portal_menu_input.h"

REXCVAR_DECLARE(bool, extra_players);  // extra_players_hook.cpp
bool InArena(uint8_t* base);           // extra_players_hook.cpp: one of Battle Mode's nine arenas
bool ThirdPlayerIn();                  // extra_players_hook.cpp: an extra player given and not left
bool FourPlayers();                    // extra_players_hook.cpp: a fourth figure can play (player 4, user 2)
bool SessionScreenUp(uint8_t* base);   // extra_players_hook.cpp: a join or a needs-rest screen up
namespace ssarecomp {
bool AnySeat();                        // extra_seats.cpp: player 3 or 4 is held in the cannon or on a ride
}

REXCVAR_DEFINE_STRING(gather_buttons, "back+ls", "Portal",
                      "Controller buttons that bring every other player to the one who pressed them (with a third "
                      "player, extra_players); same format as portal_menu_open_buttons, empty for none");

extern "C" void __imp__sub_82111460(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_8211B578(PPCContext& __restrict ctx, uint8_t* base);

#if defined(SKYLANDERS_DEVKIT)
// The developer kit (a private test build only) hooks lua_load itself and keeps the same state.
uint32_t DevKitLuaMainState();
#endif

namespace ssarecomp {
namespace {

constexpr uint32_t kGetS = 0x82112FB0;   // lauxlib's getS: luaL_loadbuffer's reader
constexpr uint32_t kFCall = 0x82111450;  // lapi's f_call: lua_pcall's protected function
constexpr uint32_t kSlot = 16;           // sizeof(TValue)
constexpr uint32_t kMaxCode = 0x800;  // the wrapper chunk (31.) is about 1.6 KB with player 4's users
// The game's "in a cutscene" byte (extra_players_hook.cpp: what the Lua native Game_InCinematic returns). Read only.
constexpr uint32_t kInCinematic = 0x82BB49F6;
// The HUD menu object's "players hidden" byte (extra_players_hook.cpp, kHudPlayersHidden): set while a cannon has the
// players (sub_82777518, state 8 to 13). Nobody is moved then: the cannon holds players 1 and 2 on itself. Read only.
constexpr uint32_t kPlayersHidden = 0x82C577B4 + 0x85;
// 31. (GatherFrame): wraps every object script's getNearestPlayer and isThereAPlayer (entity.lua's, one copy per
// script) so they see player 3 too (and player 4: every user in __p3_users, set before the chunk), and sets __p3_on,
// the wrappers' switch; returns how many helpers it wrapped this
// time. Everything about player 3 runs under pcall (player_obj, alive, position, the distances): an error in a
// wrapper would end that object's script. A position that isn't a number, or 0,0,0 (a Skylander not placed yet,
// where_hook.cpp), doesn't count.
constexpr const char* kSeePlayerThree =
    "if not __p3_env then "
    "local ours = setmetatable({}, {__mode = 'k'}) "
    "local function one(u) local ok, c = pcall(player_obj, u) if ok then return c end end "
    "local function placed(c) local x, y, z = c.position() "
    "if type(x) == 'number' and (x ~= 0 or y ~= 0 or z ~= 0) then return {x, y, z} end end "
    "local function dist(e, c, pos) if not (c.alive and c.alive()) then return nil end "
    "local cp = placed(c) if cp then return e.getDistance(cp, pos), e.getDistance2D(cp, pos) end end "
    "__p3_env = function() "
    "local n = 0 "
    "for _, v in pairs(debug.getregistry()) do if type(v) == 'thread' then "
    "local e = debug.getfenv(v) "
    "if type(e) == 'table' then "
    "local near = rawget(e, 'getNearestPlayer') "
    "if type(near) == 'function' and not ours[near] then "
    "local f = function(pos) "
    "local p, d, d2 = near(pos) "
    "if __p3_on and type(pos) == 'table' then for _, u in ipairs(__p3_users) do local c = one(u) if c then "
    "local ok, cd, cd2 = pcall(dist, e, c, pos) "
    // d is a number whenever p is (every entity.lua copy; nil, math.huge without one), but a compare with anything else
    // would end the object's script: then the game's own answer stands (code review 2026-12-09).
    "if ok and cd and (not p or (type(d) == 'number' and cd < d)) then p, d, d2 = c, cd, cd2 end "
    "end end end "
    "return p, d, d2 "
    "end "
    "ours[f] = true rawset(e, 'getNearestPlayer', f) n = n + 1 "
    "end "
    "local any = rawget(e, 'isThereAPlayer') "
    "if type(any) == 'function' and not ours[any] then "
    "local g = function() local ok, p = any() if ok then return ok, p end "
    "if __p3_on then for _, u in ipairs(__p3_users) do local c = one(u) "
    "if c then local fine, cp = pcall(placed, c) if fine and cp then return true, c end end end end "
    "return false, nil end "
    "ours[g] = true rawset(e, 'isThereAPlayer', g) n = n + 1 "
    "end "
    "end "
    "end end "
    "return n "
    "end "
    "end "
    "__p3_on = true "
    "return tostring(__p3_env())";

std::atomic<uint32_t> g_main_state{0};
std::atomic<uint32_t> g_pending{0};  // the presser's guest user + 1; 0: nothing to do
std::atomic<uint32_t> g_follow{0};   // RequestExtraToFirst: bit u: user u's player to player 1 at the next frame
std::atomic<uint32_t> g_aside{0};    // RequestExtraAside: bit u: user u's player one step aside at the next frame
std::atomic<uint32_t> g_to_place{0};  // RequestExtraToPlace: bit u: user u's player to g_place[u] at the next frame
float g_place[4][3];

uint32_t Load32(uint8_t* base, uint32_t address) { return rex::memory::load_and_swap<uint32_t>(base + address); }
void Store32(uint8_t* base, uint32_t address, uint32_t value) {
  rex::memory::store_and_swap<uint32_t>(base + address, value);
}

uint32_t MainState() {
#if defined(SKYLANDERS_DEVKIT)
  return DevKitLuaMainState();
#else
  return g_main_state.load(std::memory_order_relaxed);
#endif
}

// The state still a Lua thread whose main thread is itself (GCObject: tt at +4, LUA_TTHREAD 8; G(L) at +16, its main
// thread at G+112): a state the game closed since it loaded a chunk would fail this unless its memory was reused for
// another state (code review 2026-12-06: the state is only learned from lua_load).
bool LiveMainState(uint8_t* base, uint32_t L) {
  if (L < 0x40000000 || L >= 0xA0000000 || base[L + 4] != 8) return false;
  const uint32_t global = Load32(base, L + 16);
  return global >= 0x40000000 && global < 0xA0000000 && Load32(base, global + 112) == L;
}

// A string or number result as text, for the log; anything else by its type number.
std::string SlotText(uint8_t* base, uint32_t slot) {
  const uint32_t type = Load32(base, slot + 8);
  if (type == 3) {
    const uint64_t bits = rex::memory::load_and_swap<uint64_t>(base + slot);
    double d;
    std::memcpy(&d, &bits, sizeof(d));
    return fmt::format("{}", d);
  }
  if (type == 4) {
    const uint32_t ts = Load32(base, slot);  // TString: its length at +12, the characters from +16
    const uint32_t len = std::min<uint32_t>(Load32(base, ts + 12), 512);
    return std::string(reinterpret_cast<const char*>(base + ts + 16), len);
  }
  return fmt::format("(Lua type {})", type);
}

// Runs `code` as a chunk in the game's Lua, on the game thread; its one result, or the error, as text.
std::string RunChunk(PPCContext& ctx, uint8_t* base, const std::string& code) {
  const uint32_t L = MainState();
  if (!L) return "no Lua state yet";
  if (!LiveMainState(base, L)) return fmt::format("the Lua state {:08X} isn't one any more", L);
  if (code.size() > kMaxCode) return "chunk too long";
  PPCContext saved = ctx;
  const uint32_t sp = (ctx.r1.u32 - 0x4000 - 0x200 - kMaxCode) & ~0xFu;  // the text ends 16 KB below the frame
  const uint32_t loads = sp + 0x100, name = sp + 0x110, calls = sp + 0x120, text = sp + 0x200;
  std::memcpy(base + text, code.data(), code.size());
  Store32(base, loads, text);
  Store32(base, loads + 4, uint32_t(code.size()));
  std::memcpy(base + name, "=gather", 8);
  ctx.r1.u64 = sp;
  ctx.r3.u64 = L;
  ctx.r4.u64 = kGetS;
  ctx.r5.u64 = loads;
  ctx.r6.u64 = name;
  __imp__sub_82111460(ctx, base);
  int status = ctx.r3.s32;
  if (status == 0) {
    // lua_pcall(L, 0, 1, 0): the chunk is on top.
    const uint32_t func = Load32(base, L + 8) - kSlot;
    Store32(base, calls, func);
    Store32(base, calls + 4, 1);
    ctx.r1.u64 = sp;
    ctx.r3.u64 = L;
    ctx.r4.u64 = kFCall;
    ctx.r5.u64 = calls;
    ctx.r6.u64 = func - Load32(base, L + 32);
    ctx.r7.u64 = 0;
    __imp__sub_8211B578(ctx, base);
    status = ctx.r3.s32;
  }
  // The result or the error message is on top either way: read, then popped.
  const uint32_t top = Load32(base, L + 8);
  std::string result = (status ? fmt::format("error {}: ", status) : std::string()) + SlotText(base, top - kSlot);
  Store32(base, L + 8, top - kSlot);
  // The registers back, and the game's floating-point mode on the host too: ctx = saved alone would only put back the
  // cached copy of it (code review 2026-12-06; the SDK's RestoreNonVolatiles does the same).
  ctx = saved;
  ctx.fpscr.restoreGuestBits(saved.fpscr.csr);
  return result;
}

uint32_t PlayerNumber(uint32_t user) { return user == 3 ? 3 : user == 2 ? 4 : user + 1; }  // player 4 is user 2

}  // namespace

void InstallGather() {
  using skylanders::menu_input::ButtonAction;
  // No entries without a third player, so Back and L3 aren't kept back from the game for it then.
  skylanders::menu_input::SetButtonEntries(ButtonAction::kGather, [] {
    return REXCVAR_GET(extra_players) ? std::string(REXCVAR_GET(gather_buttons)) : std::string();
  });
  skylanders::menu_input::SetButtonHandler(ButtonAction::kGather, [](rex::input::DeviceId, uint32_t user) {
    // Guest user 2 is the slot no one plays, unless a fourth figure can play (player 4's controller).
    if ((user == 2 && !FourPlayers()) || user > 3) return;
    g_pending.store(user + 1, std::memory_order_relaxed);
  });
}

void RequestExtraToFirst(uint32_t user) {
  if (user < 32) g_follow.fetch_or(1u << user, std::memory_order_relaxed);
}

bool ExtraMovesTaken(uint8_t* base) {
  return ThirdPlayerIn() && InLevel(base) && !InArena(base) && !PortalPromptActive() && !SessionScreenUp(base);
}

void RequestExtraToPlace(uint32_t user, float x, float y, float z) {
  if (user >= 4) return;
  g_place[user][0] = x, g_place[user][1] = y, g_place[user][2] = z;
  g_to_place.fetch_or(1u << user, std::memory_order_relaxed);
}

void RequestExtraAside(uint32_t user) {
  if (user < 32) g_aside.fetch_or(1u << user, std::memory_order_relaxed);
}

// Lua that sets bx, by to the one of eight spots 1.5 round the Lua locals x, y that is farthest from every other
// placed player (the user's own player left out). CoL #183 (2026-12-15): player 4 came back inside player 1 after a
// level's opening scene, at the bare midpoint (his step was 0, only player 3 had one). No math library needed: the
// eight directions are written out. Player 4 scans them from the opposite side: both extra players usually move in
// the same frame, where one may not see the other's new place yet, and a tie (one other player alone, every spot
// equally far) then puts them across from each other, not on one spot (code review).
static std::string FreeSpotLua(uint32_t user) {
  return fmt::format(
      "local dx = {{1, 0.7071, 0, -0.7071, -1, -0.7071, 0, 0.7071}} "
      "local dy = {{0, 0.7071, 1, 0.7071, 0, -0.7071, -1, -0.7071}} "
      "local bx, by, best = x + 1.5, y, -1 "
      "for j = 1, 8 do "
      "  local k = j + {1} if k > 8 then k = k - 8 end "
      "  local cx, cy = x + 1.5 * dx[k], y + 1.5 * dy[k] "
      "  local near = 1e9 "
      "  for i = 0, 3 do "
      "    if i ~= {0} then "
      "      local g, o = pcall(player_obj, i) "
      "      if g and o then "
      "        local okp, ox, oy, oz = pcall(o.position) "
      "        if okp and type(ox) == 'number' and (ox ~= 0 or oy ~= 0 or oz ~= 0) then "
      "          local d = (cx - ox) * (cx - ox) + (cy - oy) * (cy - oy) "
      "          if d < near then near = d end "
      "        end "
      "      end "
      "    end "
      "  end "
      "  if near > best then bx, by, best = cx, cy, near end "
      "end ",
      user, user == 2 ? 4 : 0);
}

void GatherFrame(PPCContext& ctx, uint8_t* base) {
  // 31. The object scripts' entity.lua helpers getNearestPlayer and isThereAPlayer look at player_obj(0) and (1)
  // only (the text in every level archive; 26 levels call getNearestPlayer: the hub's cutscene triggers and NPCs,
  // Shattered Island, chapter 4's floating barrels that a player bumps ...), so those objects never reacted to player
  // 3. Every script has its own copy of both (74 in the hub, their metatable falls back to _G: kit run
  // ssa_lua_env_probe_1, 2026-12-09), and scripts come and go with the level, so while player 3 is in play each copy
  // not yet wrapped is wrapped (kSeePlayerThree): at once on entering a level or on a new Lua state, then every 60th
  // frame (no clock read here), a failed pass again after 10. The original runs as before, with its side effects and
  // its answer for players 1 and 2, and player 3 (player_obj(3), alive and placed) is taken when he is nearer or the
  // only one, as the original weighs players 1 and 2 (isThereAPlayer, like the original, without the alive test).
  // When he leaves, __p3_on = false turns the wrappers into the originals again, in play only and until it worked.
  // No chunk outside play: a level loading or an arena only resets the pass (as Gather, where_hook.cpp). A pass
  // costs about 0.35 ms on the game thread, at worst 0.67 ms, once a second (hub 74 scripts, Shattered Island 66: a
  // timed TEMP DIAG, 2026-12-09). Two code reviews (2026-12-09).
  static uint32_t wait = 0;       // frames to the next pass
  static uint32_t tried = 0;      // the Lua state the pass last ran on, 0 none
  static bool switched = false;   // __p3_on may be true there
  static std::string failed;      // the last failure message, logged once
  auto failure = [](const std::string& what, const std::string& result) {
    if (result == failed) return;
    failed = result;
    REXLOG_WARN("Extra players: {} failed: {}", what, result);
  };
  if (!InLevel(base) || InArena(base)) {
    tried = 0;
    wait = 0;
  } else if (ThirdPlayerIn()) {
    const uint32_t state = MainState();
    if (state != tried) {
      tried = state;
      wait = 0;
    }
    if (wait > 0) {
      --wait;
    } else {
      const std::string wrapped =
          RunChunk(ctx, base, std::string(FourPlayers() ? "__p3_users = {3, 2} " : "__p3_users = {3} ") + kSeePlayerThree);
      if (!wrapped.empty() && wrapped.find_first_not_of("0123456789") == std::string::npos) {
        wait = 59;
        switched = true;
        failed.clear();
        if (wrapped != "0") REXLOG_INFO("Extra players: {} more of the object scripts' helpers see player 3", wrapped);
      } else {
        wait = 9;
        failure("the object scripts' player 3 pass", wrapped);
      }
    }
  } else if (switched) {
    const std::string off = RunChunk(ctx, base, "__p3_on = false return 'off'");
    if (off == "off") {
      switched = false;
      tried = 0;  // a player 3 who comes back gets a pass at once
      failed.clear();
    } else {
      failure("turning the object scripts' player 3 wrappers off", off);
    }
  }
  // Part 29's move (extra_players_hook.cpp): only player 3, also in a cutscene (Gather's own press below stays out
  // of them). Halfway between players 1 and 2 when they stand within 6 of each other (a spot between two standing
  // players; at player 1's own spot he stood inside him, kit run ssa_p3_fall_p29b), else 1.5 beside player 1; 0.5
  // above the higher of them, so he drops onto the ground. The same pcall'd player_obj calls as the press, and its
  // checks (code review on part 29: a request from the frame a cutscene ended may meet a load or a screen); a
  // request that fails them is dropped.
  const uint32_t follow_users = g_follow.load(std::memory_order_relaxed) ? g_follow.exchange(0) : 0;
  for (uint32_t user = 2; user < 4 && follow_users; ++user) {
    if (!(follow_users & (1u << user))) continue;
    if (!ExtraMovesTaken(base)) {
      REXLOG_INFO("Extra players: player {}'s move after a cutscene dropped: not in play any more",
                  PlayerNumber(user));
      continue;  // the other player's request gets its own line; the Gather press below keeps its own checks
    }
    const std::string follow = fmt::format(
        "local ok, a = pcall(player_obj, 0) "
        "if not ok or not a then return 'no player 1' end "
        "local got, p = pcall(player_obj, {0}) "
        "if not got or not p then return 'no such player' end "
        "local x, y, z = a.position() "
        // Not placed (no number, or 0,0,0 as in the wrapper chunk's placed()): no move to the world's origin (code review
        // 2026-12-09); player 2 the same before he counts for the midpoint.
        "if type(x) ~= 'number' or (x == 0 and y == 0 and z == 0) then return 'player 1 not placed' end "
        "local mid = false "
        "local hb, b = pcall(player_obj, 1) "
        "if hb and b then "
        "  local bx, by, bz = b.position() "
        "  local placed = type(bx) == 'number' and (bx ~= 0 or by ~= 0 or bz ~= 0) "
        "  local dx, dy = placed and bx - x or 99, placed and by - y or 99 "
        "  if dx * dx + dy * dy < 36 then "
        "    x, y = (x + bx) / 2, (y + by) / 2 "
        "    if bz > z then z = bz end "
        "    mid = true "
        "  end "
        "end ",
        user) +
        FreeSpotLua(user) +  // beside player 1, or across the line between players 1 and 2
        "x, y = bx, by "
        "z = z + 0.5 "
        "p.position(x, y, z) "
        "return string.format('to %.2f %.2f %.2f', x, y, z)";
    REXLOG_INFO("Extra players: player {} to player 1 after a cutscene left him: {}", PlayerNumber(user),
                RunChunk(ctx, base, follow));
  }
  // 48. (extra_players_hook.cpp): an extra player who sank out of the level in a scene back to his place. The follow's
  // checks; a request that fails them is dropped (it comes again after half a second while he still sinks).
  const uint32_t place_users = g_to_place.load(std::memory_order_relaxed) ? g_to_place.exchange(0) : 0;
  for (uint32_t user = 2; user < 4 && place_users; ++user) {
    if (!(place_users & (1u << user))) continue;
    if (!ExtraMovesTaken(base)) continue;
    const std::string back = fmt::format(
        "local got, p = pcall(player_obj, {}) "
        "if not got or not p then return 'no such player' end "
        "p.position({:.3f}, {:.3f}, {:.3f}) "
        "return 'done'",
        user, g_place[user][0], g_place[user][1], g_place[user][2]);
    const std::string answer = RunChunk(ctx, base, back);
    if (answer != "done") REXLOG_INFO("Extra players: player {} back to his place: {}", PlayerNumber(user), answer);
  }
  // 35. (extra_players_hook.cpp): an extra player who stands inside another player after the level's start steps
  // aside: of eight spots 1.5 round his own place the one farthest from the others, 0.5 up, so he drops onto the
  // ground. The follow's checks; a request that fails them is dropped.
  const uint32_t aside_users = g_aside.load(std::memory_order_relaxed) ? g_aside.exchange(0) : 0;
  for (uint32_t user = 2; user < 4 && aside_users; ++user) {
    if (!(aside_users & (1u << user))) continue;
    if (!ExtraMovesTaken(base)) {
      REXLOG_INFO("Extra players: player {}'s step aside dropped: not in play any more", PlayerNumber(user));
      continue;
    }
    const std::string aside = fmt::format(
        "local got, p = pcall(player_obj, {0}) "
        "if not got or not p then return 'no such player' end "
        "local x, y, z = p.position() "
        "if type(x) ~= 'number' or (x == 0 and y == 0 and z == 0) then return 'not placed' end ",
        user) +
        FreeSpotLua(user) +
        "p.position(bx, by, z + 0.5) "
        "return string.format('to %.2f %.2f %.2f', bx, by, z + 0.5)";
    REXLOG_INFO("Extra players: player {} stood inside another player after the level's start, steps aside: {}",
                PlayerNumber(user), RunChunk(ctx, base, aside));
  }
  if (g_pending.load(std::memory_order_relaxed) == 0) return;  // every frame: a plain read
  const uint32_t pending = g_pending.exchange(0, std::memory_order_relaxed);
  if (!pending) return;
  const uint32_t user = pending - 1;
  // Only with player 3 in the game, as the setting says (code review on the next41 branch: with two players it moved
  // player 2 to player 1, and a player 3 who had just left was still in the player list for a few frames).
  if (!ThirdPlayerIn()) {
    REXLOG_INFO("Gather: player {} pressed it without a third player; nobody moved", PlayerNumber(user));
    return;
  }
  if (PortalPromptActive() || SessionScreenUp(base)) {
    REXLOG_INFO("Gather: player {} pressed it on the portal prompt or a join / rest screen; nobody moved",
                PlayerNumber(user));
    return;
  }
  if (!InLevel(base) || base[kInCinematic] != 0 || InArena(base)) {
    REXLOG_INFO("Gather: player {} pressed it outside play (a load, a cutscene, a menu or an arena); nobody moved",
                PlayerNumber(user));
    return;
  }
  if (base[kPlayersHidden] != 0) {
    REXLOG_INFO("Gather: player {} pressed it in a cannon; nobody moved", PlayerNumber(user));
    return;
  }
  // A ride doesn't set kPlayersHidden, but it holds players 1 and 2, and players 3 and 4 have their seats (rides_hook.cpp):
  // a move would take the hidden Skylanders out of their places.
  if (AnySeat()) {
    REXLOG_INFO("Gather: player {} pressed it on a ride; nobody moved", PlayerNumber(user));
    return;
  }
  const std::string code = fmt::format(
      "local ok, me = pcall(player_obj, {0}) "
      "if not ok or not me then return 'no Skylander for that player' end "
      "local x, y, z = me.position() "
      "local moved = 0 "
      // Each one 1.5 from the presser, a third of a turn apart, 0.5 up so he drops onto the ground. On the presser's
      // own spot player 4 stayed inside him (CoL #183, 2026-12-15).
      "local ox = {{1.5, -0.75, -0.75}} "
      "local oy = {{0, 1.299, -1.299}} "
      "for i = 0, 3 do "
      "  if i ~= {1} and i ~= {0} then "
      "    local got, p = pcall(player_obj, i) "
      "    if got and p then "
      "      local n = moved + 1 if n > 3 then n = 3 end "
      "      p.position(x + ox[n], y + oy[n], z + 0.5) "
      "      moved = moved + 1 "
      "    end "
      "  end "
      "end "
      "return string.format('%d moved to %.2f %.2f %.2f', moved, x, y, z)",
      user, FourPlayers() ? -1 : 2);  // user 2 is player 4's while he can play, else no one's
  REXLOG_INFO("Gather: player {} pressed it: {}", PlayerNumber(user), RunChunk(ctx, base, code));
}

}  // namespace ssarecomp

#if !defined(SKYLANDERS_DEVKIT)
// lua_load: remembers the loading state's main thread, each time (a level load makes a new state). Runs when a script
// is loaded, not every frame.
REX_HOOK_RAW(sub_82111460) {
  const uint32_t global = ssarecomp::Load32(base, ctx.r3.u32 + 16);
  ssarecomp::g_main_state.store(ssarecomp::Load32(base, global + 112), std::memory_order_relaxed);
  __imp__sub_82111460(ctx, base);
}
#endif
