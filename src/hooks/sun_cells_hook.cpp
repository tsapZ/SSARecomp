// Shadows no longer end in 32-pixel squares while the camera moves (#87).
//
// The sun is drawn in cells of 32x32 pixels, four times, each time with another program for the cells of one class: 2 the near
// shadow map, 4 the far one, 1 both and the band where they mix, 8 no shadow at all beyond them. Two workers on the CPU
// (sub_82891B80) sort the cells by the depth picture as soon as the graphics chip has drawn it (sub_82891B18), and write the
// classes (sub_82891A40) into the one buffer the four draws read. Two things go wrong here that didn't show on the Xbox 360:
//  - the depth picture is the frame before's (readback_resolve = "fast"; waiting for this frame's cost 145 -> 34 FPS);
//  - nothing makes the graphics chip wait for the workers. The game has a place for such a wait (+384 of the sun's object), but it
//    is never set, and the part of its Direct3D that would make one isn't in the program. The Xbox 360 had enough other work to
//    draw in between. Here the draws can come while the workers write: rows of cells with the new classes, then rows with the old
//    ones. Correcting the classes after the workers is too late for the same reason.
// With a still camera neither matters: the classes are the same as in the frame before.
//
// So while the camera moves the workers don't sort, they give every cell class 1. That is the game's own answer for a cell whose
// pixels need different programs, right for any pixel (0x82140378 in sub_8213FCC0). The buffer then holds the same values from one
// frame to the next, and it doesn't matter when it is read or how old the depth picture is. The cost is that program in every cell
// on the graphics card; the workers save their sorting. Left over: the first frame of a movement can still be drawn with the
// classes from before it.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(shadow_cells_follow_camera, true, "Graphics",
                    "Shadows don't end in square blocks while the camera moves (#87). Off: the game's own "
                    "sorting, which comes too late for the frame here");
REXCVAR_DEFINE_BOOL(shadow_cells_log, false, "Graphics",
                    "Write a line every 100 frames: how many had a moving camera, and how often its classes "
                    "weren't in place yet from the frame before (only when a movement starts)");

namespace {

constexpr uint32_t kInverseCamera = 96;  // of the sun's object: 4x4 floats, set by sub_82892A18 right before the workers start
constexpr uint32_t kMaxCells = 905;      // what the game's buffers hold (scene_size_hook.cpp)
constexpr uint8_t kBothMaps = 1;

// Starts of the workers a movement still counts for after its last one: the depth picture can be up to three frames old, and the
// game can be up to two frames ahead of the workers.
constexpr uint32_t kHold = 5;

std::atomic<uint32_t> g_start{kHold};   // counts the workers' starts
std::atomic<uint32_t> g_last_moved{0};  // the last start with another camera than the one before
std::atomic<uint32_t> g_late_fills{0};  // for the log: fills that found something else than class 1

// Signed: a worker can look between the two stores of a start.
bool Moving() { return int32_t(g_start.load() - g_last_moved.load()) < int32_t(kHold); }

}  // namespace

extern "C" void __imp__sub_828917F8(PPCContext& __restrict ctx, uint8_t* base);
extern "C" void __imp__sub_82891A40(PPCContext& __restrict ctx, uint8_t* base);

// Starts both workers, once per frame, on the thread that draws. r3 is the sun's object. Only looks at the camera.
REX_HOOK_RAW(sub_828917F8) {
  static uint8_t last_camera[64];  // only this thread comes here
  const auto* camera = rex::system::kernel_state()->memory()->TranslateVirtual<const uint8_t*>(ctx.r3.u32 + kInverseCamera);
  const bool was_moving = Moving();
  const uint32_t start = g_start.load() + 1;
  if (std::memcmp(last_camera, camera, sizeof(last_camera))) {
    std::memcpy(last_camera, camera, sizeof(last_camera));
    g_last_moved.store(start);
  }
  g_start.store(start);

  if (REXCVAR_GET(shadow_cells_log)) {
    static uint32_t frames = 0, moving = 0, movements = 0;
    const bool is_moving = Moving();
    moving += is_moving;
    movements += is_moving && !was_moving;
    if (++frames == 100) {
      REXLOG_INFO("Sun cells: 100 frames, {} with a moving camera, {} movements began, {} times other classes were in place", moving,
                  movements, g_late_fills.exchange(0));
      frames = moving = movements = 0;
    }
  }
  __imp__sub_828917F8(ctx, base);
}

// A worker's sorting: r4 the classes of its rows, a byte for each cell, r9 / r10 their columns and rows. Its other two buffers
// (+72 and +76 of the sun's object) are read by nobody else.
REX_HOOK_RAW(sub_82891A40) {
  const uint64_t cells = uint64_t(ctx.r9.u32) * ctx.r10.u32;
  if (!REXCVAR_GET(shadow_cells_follow_camera) || !Moving() || !ctx.r4.u32 || !cells || cells > kMaxCells) {
    __imp__sub_82891A40(ctx, base);
    return;
  }
  uint8_t* const classes = rex::system::kernel_state()->memory()->TranslateVirtual<uint8_t*>(ctx.r4.u32);
  // Untouched when they are in place already: writing would only make the graphics card load the same page again.
  if (std::any_of(classes, classes + cells, [](uint8_t c) { return c != kBothMaps; })) {
    std::memset(classes, kBothMaps, size_t(cells));
    g_late_fills.fetch_add(1);
  }
}
