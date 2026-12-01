#pragma once

// Resolving the game's file names without depending on the filesystem's case rules: a Windows
// extraction writes Text/Eng and Textures, while the code asks for text/eng and textures.

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace ssarecomp {

inline bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

// `base / relative`, taking every component that exists with the spelling on disk. A missing
// component keeps the requested spelling, so the caller's own is_regular_file/ifstream check
// still reports it normally.
inline std::filesystem::path ResolveCaseInsensitive(const std::filesystem::path& base,
                                                    const std::filesystem::path& relative) {
  std::error_code ec;
  std::filesystem::path current = base;
  for (const std::filesystem::path& part : relative) {
    const std::string name = part.string();
    if (name.empty() || name == ".") continue;
    if (name == "..") {
      current /= part;
      continue;
    }
    std::filesystem::path next = current / part;
    if (!std::filesystem::exists(next, ec) && std::filesystem::is_directory(current, ec)) {
      std::filesystem::path match;
      int matches = 0;
      for (const auto& entry : std::filesystem::directory_iterator(current, ec)) {
        if (!EqualsIgnoreCase(entry.path().filename().string(), name)) continue;
        match = entry.path();
        ++matches;
      }
      if (matches == 1) next = match;
    }
    current = next;
  }
  return current;
}

}  // namespace ssarecomp
