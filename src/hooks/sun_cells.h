// The arithmetic behind sun_cells_hook.cpp, free of the game's memory and of the SDK: which cells of the sun's grid can show
// something else than the depth picture says that they were sorted from. See there for the whole story.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sun_cells {

constexpr int kCellSize = 32;       // pixels
constexpr int kSamplesPerCell = 4;  // depths looked at in each cell
constexpr int kMaxReach = 6;        // cells; what moves further than this between two pictures is taken as unknown
constexpr int kFramesBack = 3;      // how old the depth picture can be

// The game's classes, one bit each: 2 the near shadow map, 1 the band where both maps mix, 4 the far map, 8 beyond both. Its
// workers "or" the pixels' bits of a cell and make one class out of them (0x82140378 in sub_8213FCC0): a single bit stays, a mix
// with 1 or 2 in it becomes 1, the program that knows both maps and the end of the far one, and 4 with 8 becomes 4. The same rule
// on the "or" of several cells gives the class of all their pixels together.
constexpr uint8_t kBothMaps = 1;
inline uint8_t OneClass(uint8_t bits) {
  if (!(bits & (bits - 1))) return bits;
  return (bits & 3) ? kBothMaps : uint8_t(4);
}

// A depth of the Xbox 360's 24-bit float format (4 bits exponent, 20 bits mantissa) as the workers read it (sub_82142EF0).
inline float Depth(uint32_t d24) {
  const uint32_t exponent = (d24 >> 20) & 0xF, mantissa = d24 & 0xFFFFF;
  return exponent ? std::ldexp(1.0f + float(mantissa) / 1048576.0f, int(exponent) - 15)
                  : std::ldexp(float(mantissa) / 1048576.0f, -14);
}

// Row vectors as in the game: point * matrix.
struct Matrix {
  double m[4][4];
};

inline Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix out;
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      out.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + a.m[r][3] * b.m[3][c];
    }
  }
  return out;
}

inline bool Invert(const Matrix& in, Matrix& out) {
  double a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      if (!std::isfinite(in.m[r][c])) return false;
      a[r][c] = in.m[r][c];
      a[r][c + 4] = r == c;
    }
  }
  for (int c = 0; c < 4; ++c) {
    int best = c;
    for (int r = c + 1; r < 4; ++r) {
      if (std::fabs(a[r][c]) > std::fabs(a[best][c])) best = r;
    }
    if (std::fabs(a[best][c]) < 1e-30) return false;
    if (best != c) std::swap_ranges(a[c], a[c] + 8, a[best]);
    const double scale = 1.0 / a[c][c];
    for (double& v : a[c]) v *= scale;
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      const double f = a[r][c];
      for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
    }
  }
  for (int r = 0; r < 4; ++r) std::memcpy(out.m[r], a[r] + 4, sizeof(out.m[r]));
  return true;
}

// How far a cell's content moved on the screen since the older pictures, in pixels: the range over its samples and those
// pictures, 0 always in it. `unknown`: it went behind the camera or out of all proportion.
struct Move {
  float left = 0, right = 0, up = 0, down = 0;
  bool unknown = false;
};

// Adds where a point of the older picture (ndc x / y, depth) is now. `older_to_now`: older camera's inverse * today's camera.
inline void AddMove(Move& move, const Matrix& older_to_now, double x, double y, double depth, int width, int height) {
  const auto& m = older_to_now.m;
  const double w = x * m[0][3] + y * m[1][3] + depth * m[2][3] + m[3][3];
  if (!(w > 1e-6)) {
    move.unknown = true;
    return;
  }
  const double nx = (x * m[0][0] + y * m[1][0] + depth * m[2][0] + m[3][0]) / w;
  const double ny = (x * m[0][1] + y * m[1][1] + depth * m[2][1] + m[3][1]) / w;
  const float dx = float((nx - x) * 0.5 * width), dy = float((y - ny) * 0.5 * height);
  if (!(std::fabs(dx) <= 4.0f * width && std::fabs(dy) <= 4.0f * height)) {
    move.unknown = true;
    return;
  }
  move.left = std::min(move.left, dx);
  move.right = std::max(move.right, dx);
  move.up = std::min(move.up, dy);
  move.down = std::max(move.down, dy);
}

// The classes with every cell widened to what it can show by now. `classes` and `moves` are columns * rows, row by row. A cell
// takes in the cells within its own reach (what it showed has moved on, and what it hid comes out) and those that reach it (what
// moved into it). One cell always: characters move with the camera at rest too. Whatever may have come in from outside the picture
// is unknown: both maps, which is right for any pixel.
inline void Widen(const std::vector<uint8_t>& classes, const std::vector<Move>& moves, int columns, int rows, int width, int height,
                  std::vector<uint8_t>& out) {
  out = classes;
  const auto reach = [](float a, float b) {
    return std::clamp(int(std::ceil(std::max(-a, b) / kCellSize)), 1, kMaxReach);
  };
  for (int row = 0; row < rows; ++row) {
    for (int column = 0; column < columns; ++column) {
      const int at = row * columns + column;
      const Move& move = moves[at];
      const int rx = move.unknown ? 1 : reach(move.left, move.right), ry = move.unknown ? 1 : reach(move.up, move.down);
      const int x0 = std::max(column - rx, 0), x1 = std::min(column + rx, columns - 1);
      const int y0 = std::max(row - ry, 0), y1 = std::min(row + ry, rows - 1);
      const uint8_t own = classes[at];
      uint8_t seen = 0;
      for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
          seen |= classes[y * columns + x];
          out[y * columns + x] |= own;
        }
      }
      out[at] |= seen;
      // Half a pixel: the arithmetic's own noise is no movement.
      const float x = float(column * kCellSize), y = float(row * kCellSize);
      const bool from_outside = (move.right > 0.5f && x < move.right) || (move.left < -0.5f && x + kCellSize > width + move.left) ||
                                (move.down > 0.5f && y < move.down) || (move.up < -0.5f && y + kCellSize > height + move.up);
      const float limit = float(kMaxReach * kCellSize);
      if (move.unknown || from_outside || std::max(-move.left, move.right) > limit || std::max(-move.up, move.down) > limit) {
        out[at] |= kBothMaps | 2;
      }
    }
  }
  for (uint8_t& bits : out) bits = OneClass(bits);
}

}  // namespace sun_cells
