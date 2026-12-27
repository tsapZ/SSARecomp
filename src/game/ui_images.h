#pragma once

// The game's own pictures for the portal menu: the HUD portrait of every Skylander and the element
// symbols, read from the disc's uigameimage.str (see ui_images.cpp).

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "portal_rex/settings_menu.h"

namespace ssarecomp {

// Loads `archive` (rom/uigameimage.str) on a background thread and registers the portal menu's
// figure and art picture providers. Until it is loaded (or if it can't be read) the menu draws its
// own symbols. Call once.
void InstallUiImages(const std::filesystem::path& archive);

// The pause menu's question mark ("questionmark", 128x128 DXT5) as the disc has it, tiled and big-endian: ready for a
// texture in guest memory (gem_mark_hook.cpp). Empty while the archive loads or without it.
std::vector<uint8_t> QuestionMarkTexels();

// Such a texture (tiled 128x128 DXT5, 16-bit words big-endian) turned left to right: the Soul Gems show their portraits
// mirrored on both faces. Empty when it is too short.
std::vector<uint8_t> MirroredTexels(const std::vector<uint8_t>& texels);

// The controls page's controller picture (the start menu's pad, served as "controller:xbox360")
// and the buttons on it, for skylanders::SetControllerPicture.
skylanders::ControllerPicture ControllerPictureLayout();

// The name of the texture with a Skylander's HUD portrait, as the game itself asks for it (toy_<name>_hud); empty: none.
std::string PortraitTexture(uint16_t id);

}  // namespace ssarecomp
