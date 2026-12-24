// Players 3 and 4 walk along in the game's scenes (Core of Light #183; the owner, 2026-12-24: "all four should walk along, it
// is no film, the real characters are moved").
//
// What the game does, read in the recompiled code 2026-12-24 (class names from its type information):
// - A scene is an lux::CinemaTrigger. Its scene file (the level's Cinematics\\Sc01_Intro.lx and so on) holds a list of actors
//   (trigger +356), each a name's crc32 and an animation. sub_827C4DE8 starts it and walks the list from 0x827C5C14; two
//   names are the players: "Player" (0x9FB57F53) is index 0, "Player2" (0xE8280B3C) index 1, in r26 at 0x827C5C78.
// - For a player's actor it makes a stand-in node without a picture, plays the actor's animation on it (that is the path) and
//   gives it a lux::CinemaCharacterDummy (sub_827C2C70(this, node, player's handle, index); vtable 0x820AC4CC): +12 the
//   stand-in, +88 the player's handle, +96 the index, +100 the last place. Last it goes on the trigger's list +84, which
//   the scene's end (sub_827C3338, sub_827C4748) takes down entry by entry, however many there are.
// - The dummy's constructor takes the player out of the physics and switches his cinema on. Its update (sub_827C1790, every
//   frame) sends him "run" or "stand" by how fast the stand-in moves, so every Skylander uses his own animations, and
//   sub_827C0F50(dummy, player's node, last) copies the stand-in's place onto him. Its end (sub_827C1210) lets him go there.
// - Without player 2 the game makes his stand-in and dummy all the same, with an empty handle. The update looks for the
//   player with the index while that is 0 or 1, and takes him in when he joins in the middle of the scene.
// So a scene has a place per actor, not per player, and all but 10 of the 143 scenes with players in the level files have
// both (debug tool ssa_scene_list.py, 2026-12-24).
//
// What we add: the game's own code for an actor runs once more for player 3 with player 1's actor and for player 4 with
// player 2's (or player 1's, where the scene has only him). The loop jumps back from its end (0x827C6CA8, 0x827C6CC8) to
// 0x827C5C78 with the control user of the extra player as the index; sub_82821220 finds him by it. The second stand-in runs
// the same path at the same time, so in sub_827C0F50 his place is taken kGap further back on the way it has come: he walks
// behind his partner over the ground the scene's maker laid the path on. At the scene's start, or when a scene moves its
// actors at once to another place, there is no way yet and he stands behind his partner's back.
// Safe: nothing here runs without an extra player. Only the loop's three registers that the jump target reads are set (r26
// index, r30 the name, r24 the animation, the last as the loop had it; r14 to r23 are the loop's constants and stay). The
// stand-in's place is changed for the length of one call and put back.
// Not in Persephone's upgrade scene (part 47 shows the buyer there) and not for a player who sits in the cannon or on a ride
// (extra_seats.cpp holds him).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>

#include "hooks/extra_players_hook.h"
#include "hooks/extra_seats.h"

namespace {

using ssarecomp::guest::Load;

constexpr uint32_t kDummyNode = 12, kDummyPlayer = 88, kDummyIndex = 96;  // of a lux::CinemaCharacterDummy
constexpr uint32_t kNodeFacing = 28, kNodePlace = 52;                     // of a node: matrix row 2, position
constexpr uint32_t kPlayerNode = 12;                                      // a player object's node
constexpr uint32_t kInCinematic = 0x82BB49F6;  // the game's "in a cutscene" byte (extra_players_hook.cpp). Read only.

// How far behind his partner an extra player walks, and how far where both follow player 1 (the second one).
constexpr float kGap = 2.2f;
constexpr float kStep = 0.25f;   // a point of the way every so far
constexpr float kCut = 3.0f;     // further than this in one frame: the scene has put its actors somewhere else
constexpr int kPoints = 32;      // enough for twice kGap

float LoadFloat(uint8_t* base, uint32_t at) {
  const uint32_t bits = Load(base, at);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
void StoreFloat(uint8_t* base, uint32_t at, float f) {
  uint32_t bits;
  std::memcpy(&bits, &f, 4);
  ssarecomp::guest::Store(base, at, bits);
}

struct Point {
  float x = 0, y = 0, z = 0;
};
float Distance(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

// The way a stand-in has come: the newest point first.
struct Way {
  Point points[kPoints];
  int count = 0;
  Point last;  // where it was in the last call

  void Start(const Point& at, float back_x, float back_y, float gap) {
    points[0] = at;
    points[1] = {at.x + back_x * gap * 1.5f, at.y + back_y * gap * 1.5f, at.z};
    count = 2;
    last = at;
  }
  void Go(const Point& at) {
    last = at;
    if (Distance(at, points[0]) < kStep) return;
    count = std::min(count + 1, kPoints);
    for (int i = count - 1; i > 0; --i) points[i] = points[i - 1];
    points[0] = at;
  }
  // The place `gap` back on the way from where the stand-in is now.
  Point Back(float gap) const {
    Point from = last;
    for (int i = 0; i < count; ++i) {
      const float d = Distance(from, points[i]);
      if (d >= gap && d > 0) {
        const float t = gap / d;
        return {from.x + (points[i].x - from.x) * t, from.y + (points[i].y - from.y) * t,
                from.z + (points[i].z - from.z) * t};
      }
      gap -= d;
      from = points[i];
    }
    return from;
  }
};

// An extra player's place in the running scene. It ends with the dummy (sub_827C1210), not with the level's state: an opening
// starts while the game state still goes through 0 to 2 (kit run ssa_p4_scene032, 2026-12-24: cleared there after one frame,
// players 3 and 4 walked inside 1 and 2).
struct ScenePlace {
  uint32_t dummy = 0;  // his lux::CinemaCharacterDummy, 0 none
  float gap = kGap;
  Way way;
};
ScenePlace g_place[ssarecomp::kExtraSlots];

int SlotOf(uint32_t dummy) {
  for (int s = 0; s < ssarecomp::kExtraSlots; ++s) {
    if (dummy && g_place[s].dummy == dummy) return s;
  }
  return -1;
}

// One run of sub_827C4DE8's loop over the scene's actors.
struct ActorLoop {
  uint32_t name[2] = {}, animation[2] = {};  // of the actors "Player" and "Player2" as the loop had them
  bool done[ssarecomp::kExtraSlots] = {};
  int actor = -1;  // the player's actor whose turn it is, -1 none
  int slot = -1;   // the extra player whose extra turn it is, -1 none
  float gap = kGap;
};
thread_local ActorLoop t_loop;

// The loop reads its constants through r25, which it loads anew at 0x827C5C14 for each actor (from r1+240, written once at
// the start of the function). The way back lands behind that, and an actor who is no player leaves his own object in r25.
constexpr uint32_t kLoopConstants = 0x820A5E40;

bool TakeTurn(int slot, int actor, float gap, PPCRegister& r26, PPCRegister& r25, PPCRegister& r24, PPCRegister& r30) {
  t_loop.done[slot] = true;
  if (!ssarecomp::SceneTakesExtra(slot)) return false;
  t_loop.slot = slot;
  t_loop.gap = gap;
  r26.u64 = ssarecomp::kExtraSlotUser[slot];
  r25.u64 = kLoopConstants;
  r24.u64 = t_loop.animation[actor];
  r30.u64 = t_loop.name[actor];
  return true;
}
}  // namespace

namespace ssarecomp {

bool InScenePlace(uint8_t* base, int slot) {
  if (base[kInCinematic] == 0) return false;
  const uint32_t object = ExtraPlayerInPlay(base, slot);
  return g_place[slot].dummy && object && Load(base, g_place[slot].dummy + kDummyPlayer) == object;
}

}  // namespace ssarecomp

// At 0x827C5C78 (extra_players_hook.cpp's part 47 is there too and calls this): the loop has a player's actor, r26 = 0 or 1.
void SceneActorSeen(uint32_t index, uint32_t animation, uint32_t name) {
  if (t_loop.slot >= 0 || index > 1) return;
  t_loop.actor = int(index);
  t_loop.name[index] = name;
  t_loop.animation[index] = animation;
}

// At 0x827C6CA8, where every actor of the loop ends: true sends it back to 0x827C5C78 for the extra player.
bool SceneActorDone(PPCRegister& r26, PPCRegister& r25, PPCRegister& r24, PPCRegister& r30) {
  const int actor = t_loop.actor;
  t_loop.actor = -1;
  t_loop.slot = -1;
  if (actor < 0 || t_loop.done[actor]) return false;
  return TakeTurn(actor, actor, kGap, r26, r25, r24, r30);
}

// At 0x827C6CC8, after the last actor: an extra player whose partner has no actor in this scene walks behind the other
// pair's. Afterwards the loop comes here again through 0x827C6CA8 (its counter is past the end).
bool SceneActorsDone(PPCRegister& r26, PPCRegister& r25, PPCRegister& r24, PPCRegister& r30) {
  t_loop.slot = -1;
  for (int slot = 0; slot < ssarecomp::kExtraSlots; ++slot) {
    if (t_loop.done[slot]) continue;
    const int actor = t_loop.animation[0] ? 0 : 1;
    if (!t_loop.animation[actor]) return false;  // no players in this scene
    if (TakeTurn(slot, actor, 2 * kGap, r26, r25, r24, r30)) return true;
  }
  return false;
}

extern "C" void __imp__sub_827C4DE8(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827C4DE8) {
  const ActorLoop outer = t_loop;
  t_loop = {};
  __imp__sub_827C4DE8(ctx, base);
  t_loop = outer;
}

// The dummy's constructor. The cannon and the rides make dummies too, outside the loop above.
extern "C" void __imp__sub_827C2C70(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827C2C70) {
  const int slot = t_loop.slot;
  if (slot < 0) {
    if (const int old = SlotOf(ctx.r3.u32); old >= 0) g_place[old].dummy = 0;  // another dummy in the same memory
    __imp__sub_827C2C70(ctx, base);
    return;
  }
  ssarecomp::EndSceneFloor(ctx, base, slot);  // a hold of ours would let him go in the middle of the scene
  const float gap = t_loop.gap;
  __imp__sub_827C2C70(ctx, base);
  g_place[slot] = {};
  g_place[slot].dummy = ctx.r3.u32;
  g_place[slot].gap = gap;
  REXLOG_INFO("Extra players: player {} has a place in the scene{}{}", ssarecomp::kExtraSlotUser[slot] == 3 ? 3 : 4,
              gap > kGap ? ", behind player 1" : "", Load(base, ctx.r3.u32 + kDummyPlayer) ? "" : " (not in the world yet)");
}

// The dummy's update. For an index above 1 the game never looks its player up again; so while our dummy's player isn't the
// one in play (he came late, or changed his figure), the index is 0 for one call and the lookup finds the extra player.
extern "C" void __imp__sub_827C1790(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827C1790) {
  const uint32_t dummy = ctx.r3.u32;
  const int slot = SlotOf(dummy);
  const uint32_t object = slot >= 0 ? ssarecomp::ExtraPlayerInPlay(base, slot) : 0;
  if (!object || Load(base, dummy + kDummyPlayer) == object || !ssarecomp::SceneTakesExtra(slot)) {
    __imp__sub_827C1790(ctx, base);
    return;
  }
  ssarecomp::EndSceneFloor(ctx, base, slot);
  ssarecomp::guest::Store(base, dummy + kDummyIndex, 0);
  {
    ssarecomp::PlayerLookupScope scope(ssarecomp::kExtraSlotUser[slot], ssarecomp::PlayerLookupScope::kNobody);
    __imp__sub_827C1790(ctx, base);
  }
  ssarecomp::guest::Store(base, dummy + kDummyIndex, ssarecomp::kExtraSlotUser[slot]);
  REXLOG_INFO("Extra players: player {} comes into the running scene", ssarecomp::kExtraSlotUser[slot] == 3 ? 3 : 4);
}

// The stand-in's place onto the player: for ours the place behind (above).
extern "C" void __imp__sub_827C0F50(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827C0F50) {
  const uint32_t dummy = ctx.r3.u32;
  const int slot = SlotOf(dummy);
  const uint32_t node = slot >= 0 ? Load(base, dummy + kDummyNode) : 0;
  if (!node) {
    __imp__sub_827C0F50(ctx, base);
    return;
  }
  ScenePlace& place = g_place[slot];
  const Point at = {LoadFloat(base, node + kNodePlace), LoadFloat(base, node + kNodePlace + 4), LoadFloat(base, node + kNodePlace + 8)};
  if (place.way.count == 0 || Distance(at, place.way.last) > kCut) {
    float x = LoadFloat(base, node + kNodeFacing), y = LoadFloat(base, node + kNodeFacing + 4);
    const float length = std::hypot(x, y);
    x = length > 0.01f ? x / length : 0.0f;
    y = length > 0.01f ? y / length : 1.0f;
    place.way.Start(at, -x, -y, place.gap);
    REXLOG_INFO("Extra players: player {}'s path in the scene starts at {:.1f} {:.1f} {:.1f}, facing {:.2f} {:.2f}",
                ssarecomp::kExtraSlotUser[slot] == 3 ? 3 : 4, at.x, at.y, at.z, x, y);
  } else {
    place.way.Go(at);
  }
  const Point back = place.way.Back(place.gap);
  StoreFloat(base, node + kNodePlace, back.x);
  StoreFloat(base, node + kNodePlace + 4, back.y);
  StoreFloat(base, node + kNodePlace + 8, back.z);
  __imp__sub_827C0F50(ctx, base);
  StoreFloat(base, node + kNodePlace, at.x);
  StoreFloat(base, node + kNodePlace + 4, at.y);
  StoreFloat(base, node + kNodePlace + 8, at.z);
}

// The dummy's end: he is let go where he stands.
extern "C" void __imp__sub_827C1210(PPCContext& __restrict ctx, uint8_t* base);
REX_HOOK_RAW(sub_827C1210) {
  const int slot = SlotOf(ctx.r3.u32);
  __imp__sub_827C1210(ctx, base);
  if (slot < 0) return;
  g_place[slot].dummy = 0;
  const uint32_t object = ssarecomp::ExtraPlayerInPlay(base, slot);
  const uint32_t node = object ? Load(base, object + kPlayerNode) : 0;
  if (!node) return;
  REXLOG_INFO("Extra players: player {}'s place in the scene ends at {:.1f} {:.1f} {:.1f}",
              ssarecomp::kExtraSlotUser[slot] == 3 ? 3 : 4, LoadFloat(base, node + kNodePlace), LoadFloat(base, node + kNodePlace + 4),
              LoadFloat(base, node + kNodePlace + 8));
}
