#pragma once

// Resolving the game's file names without depending on the filesystem's case rules: a Windows
// extraction writes Text/Eng and Textures, while the code asks for text/eng and textures.
//
// Everything stays on std::filesystem::path::native() (wchar_t on Windows, char on Linux): no
// path is narrowed to a narrow string, which throws for a non-ANSI name on Windows, and
// directory iteration uses the error_code overloads so a permission error or a vanished entry
// cannot throw.

#include <cstddef>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>

namespace ssarecomp {

using PathChar = std::filesystem::path::value_type;
using PathView = std::basic_string_view<PathChar>;

// Fold one path character for the ASCII letters only. The game names are ASCII, so this needs
// no locale and behaves identically for wchar_t and char.
inline PathChar FoldAsciiLower(PathChar ch) {
  if (ch >= static_cast<PathChar>('A') && ch <= static_cast<PathChar>('Z')) {
    return static_cast<PathChar>(ch - static_cast<PathChar>('A') + static_cast<PathChar>('a'));
  }
  return ch;
}

inline bool EqualsIgnoreCase(PathView a, PathView b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (FoldAsciiLower(a[i]) != FoldAsciiLower(b[i])) return false;
  }
  return true;
}

// `base / relative`, taking every component that exists with the spelling on disk. A missing
// component keeps the requested spelling, so the caller's own is_regular_file/ifstream check
// still reports it normally.
inline std::filesystem::path ResolveCaseInsensitive(const std::filesystem::path& base,
                                                    const std::filesystem::path& relative) {
  static constexpr PathChar kDot[] = {static_cast<PathChar>('.'), PathChar{}};
  static constexpr PathChar kDotDot[] = {static_cast<PathChar>('.'), static_cast<PathChar>('.'),
                                         PathChar{}};
  std::error_code ec;
  std::filesystem::path current = base;
  for (const std::filesystem::path& part : relative) {
    const auto& name = part.native();
    if (name.empty() || name == kDot) continue;
    if (name == kDotDot) {
      current /= part;
      continue;
    }
    std::filesystem::path next = current / part;
    ec.clear();
    const bool exists = std::filesystem::exists(next, ec);
    if (!exists && !ec) {
      ec.clear();
      if (std::filesystem::is_directory(current, ec) && !ec) {
        std::filesystem::path match;
        int matches = 0;
        std::filesystem::directory_iterator it(
            current, std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::directory_iterator end;
        for (; !ec && it != end; it.increment(ec)) {
          if (!EqualsIgnoreCase(it->path().filename().native(), name)) continue;
          match = it->path();
          ++matches;
          if (matches > 1) break;
        }
        if (!ec && matches == 1) next = std::move(match);
      }
    }
    current = std::move(next);
  }
  return current;
}

}  // namespace ssarecomp
