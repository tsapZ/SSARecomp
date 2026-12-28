// Shadows no longer end in 32-pixel squares while the camera moves (#87).
//
// The sun is drawn in cells of 32x32 pixels, each with the cheapest of four programs that fits what the cell shows: near shadow
// map, far one, the band where both mix, no shadow at all beyond them. Two workers on the CPU sort the cells by the depth picture
// (sub_82891B80 -> sub_82891A40 -> sub_8213FCC0 / sub_821404D8), with this frame's camera and shadow maps. On the Xbox 360 the
// depth is this frame's as well: the graphics chip waits for the workers. Here the picture comes back from the graphics card with
// readback_resolve = "fast", which doesn't wait (waiting cost 145 -> 34 FPS): the workers get the picture of the frame before, or
// an older one when the card is behind. Where something else has come into a cell since, the cell's program can lack the shadow map
// that is needed there, and the shadow stops at the cell's edge. At 30 FPS a turn moves twice as far per frame as at 60.
//
// So after both workers are done and before the graphics chip goes on, each cell also takes in what can have moved into it: the
// depth picture and the cameras of the last frames say how far the content moves, and the cells that far away are joined with the
// game's own rule for a cell with several classes (sun_cells.h). What came in from outside the picture gets the program for both
// maps, the one the game takes for mixed cells. The cost is that program in more cells; with a still camera one cell around each
// border between two classes (for characters that move).
//
// Not done instead: sorting with the camera the depth was made with. That is right for the old picture's cells, not for today's;
// level ground, which keeps its depth at a pixel while the camera turns, would get worse.

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "sun_cells.h"

REXCVAR_DEFINE_BOOL(shadow_cells_follow_camera, true, "Graphics",
                    "Shadows don't end in square blocks while the camera moves (#87). Off: the game's own "
                    "sorting, which reads a depth picture that is a frame old here");
REXCVAR_DEFINE_BOOL(shadow_cells_both_maps, false, "Graphics",
                    "With shadow_cells_follow_camera: while the camera moves every cell gets the program that "
                    "reads both shadow maps, right for any pixel, instead of only those something can have moved into");

namespace {

using sun_cells::Matrix;

// The sun's object (0x82BC07D0; the offsets are read in sub_828917F8, sub_82892A18 and sub_82891C88).
constexpr uint32_t kDepthPicture = 80;   // guest pointer: 32-bit depth and stencil, 4096 bytes for each cell
constexpr uint32_t kClasses = 84;        // guest pointer: a byte for each cell, a texture of the sun's vertex program
constexpr uint32_t kInverseCamera = 96;  // 4x4 floats: screen to world, this frame's
constexpr uint32_t kFirstColumns = 248;  // the first worker's part of the grid
constexpr uint32_t kFirstRows = 252;
constexpr uint32_t kWidth = 488, kHeight = 492, kColumns = 496, kRows = 500;

constexpr int kMaxCells = 905;  // what the game's buffers hold (scene_size_hook.cpp)
constexpr int kCellBytes = 4096;

struct Sorter {
  std::array<Matrix, sun_cells::kFramesBack> older;  // the last frames' inverse cameras, the newest first
  int older_count = 0;
  std::vector<uint8_t> classes, widened;
  std::vector<sun_cells::Move> moves;
  bool logged = false;
};

}  // namespace

// Before 0x82891A00 in sub_828919A0, the thread that waits for the two workers: both are done, the graphics chip still waits
// (0x82891A18 lets it go on). r31 is the sun's object. Only this one thread comes here.
void SunCellsSortedHook(PPCRegister& r31) {
  static Sorter sorter;
  if (!REXCVAR_GET(shadow_cells_follow_camera)) {
    sorter.older_count = 0;
    return;
  }
  auto* memory = rex::system::kernel_state()->memory();
  const uint8_t* sun = memory->TranslateVirtual<const uint8_t*>(r31.u32);
  const auto word = [sun](uint32_t offset) { return rex::memory::load_and_swap<uint32_t>(sun + offset); };

  Matrix inverse;
  for (int i = 0; i < 16; ++i) {
    inverse.m[i / 4][i % 4] = rex::memory::load_and_swap<float>(sun + kInverseCamera + i * 4);
  }
  const auto older = sorter.older;
  const int older_count = sorter.older_count;
  for (size_t i = sorter.older.size() - 1; i > 0; --i) sorter.older[i] = sorter.older[i - 1];
  sorter.older[0] = inverse;
  if (sorter.older_count < sun_cells::kFramesBack) ++sorter.older_count;

  const int width = int(word(kWidth)), height = int(word(kHeight));
  const int columns = int(word(kColumns)), rows = int(word(kRows));
  const uint32_t depth_address = word(kDepthPicture), classes_address = word(kClasses);
  if (!depth_address || !classes_address || width <= 0 || height <= 0 || columns <= 0 || rows <= 0 || columns > kMaxCells ||
      rows > kMaxCells || columns * rows > kMaxCells) {
    return;
  }
  Matrix camera;
  if (!sun_cells::Invert(inverse, camera)) return;

  // The second worker's classes start at a multiple of 16 bytes (sub_828917F8, as the sun's vertex program reads them).
  const int cells = columns * rows;
  const int first = int(word(kFirstColumns) * word(kFirstRows));
  if (first < 0 || first > cells) return;
  const int second = (first + 15) & ~15;
  uint8_t* classes = memory->TranslateVirtual<uint8_t*>(classes_address);
  sorter.classes.resize(cells);
  std::memcpy(sorter.classes.data(), classes, first);
  std::memcpy(sorter.classes.data() + first, classes + second, cells - first);

  // Only the older cameras that stood elsewhere: with a still one there is nothing to look up in the depth picture.
  std::array<Matrix, sun_cells::kFramesBack> older_to_now;
  int moved = 0;
  for (int i = 0; i < older_count; ++i) {
    if (std::memcmp(&older[i], &inverse, sizeof(inverse))) older_to_now[moved++] = sun_cells::Multiply(older[i], camera);
  }
  sorter.moves.assign(cells, {});
  if (moved && REXCVAR_GET(shadow_cells_both_maps)) {
    // Something near that comes in from outside, or ground a near thing uncovers, can't be known from the older pictures.
    std::memset(classes, sun_cells::kBothMaps, first);
    std::memset(classes + second, sun_cells::kBothMaps, cells - first);
    return;
  }
  if (moved) {
    const uint8_t* depth = memory->TranslateVirtual<const uint8_t*>(depth_address);
    for (int cell = 0; cell < cells; ++cell) {
      // The cell's middle is near enough for each of its samples.
      const double x = (cell % columns * sun_cells::kCellSize + 16) * 2.0 / width - 1.0;
      const double y = 1.0 - (cell / columns * sun_cells::kCellSize + 16) * 2.0 / height;
      for (int sample = 0; sample < sun_cells::kSamplesPerCell; ++sample) {
        const int at = cell * kCellBytes + sample * (kCellBytes / sun_cells::kSamplesPerCell) + 512;
        const float z = sun_cells::Depth(rex::memory::load_and_swap<uint32_t>(depth + at) >> 8);
        for (int i = 0; i < moved; ++i) sun_cells::AddMove(sorter.moves[cell], older_to_now[i], x, y, z, width, height);
      }
    }
  }
  sun_cells::Widen(sorter.classes, sorter.moves, columns, rows, width, height, sorter.widened);
  if (sorter.widened != sorter.classes) {
    std::memcpy(classes, sorter.widened.data(), first);
    std::memcpy(classes + second, sorter.widened.data() + first, cells - first);
  }
  if (!sorter.logged) {
    sorter.logged = true;
    REXLOG_INFO("Sun cells: {} x {} for {}x{}, {} of them the first worker's; they follow the camera", columns, rows, width,
                height, first);
  }
}
