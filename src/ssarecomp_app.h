// ssarecomp - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#ifdef _WIN32
#include <windows.h>
#endif

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include <rex/system/gpu_plugin.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/ui/overlay/achievement_notification.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>

#include "dev/input_script.h"
#include "dev/write_watch.h"
#include "game/portal_prompt_watch.h"
#include "game/game_fonts.h"
#include "hooks/ultrawide_hook.h"
#include "hooks/free_camera_hook.h"
#include "hooks/gather_hook.h"
#include "hooks/where_hook.h"
#include "game/game_text.h"
#include "game/hats.h"
#include "game/upgrades.h"
#include "game/ui_images.h"
#include "dev/gpu_diagnostics.h"
#include "localization.h"
#include "portal/key_binds.h"
#include "portal_rex/achievements_ui.h"
#include "portal_rex/closing.h"
#include "portal_rex/discord_presence.h"
#include "portal_rex/extra_player_hud.h"
#include "portal_rex/portal_menu.h"
#include "portal_rex/portal_menu_input.h"
#include "portal_rex/photo_mode.h"
#include "portal_rex/player_menu.h"
#include "portal_rex/settings_menu.h"
#include "portal_rex/settings_schema.h"
#include "portal_rex/mods.h"
#include "portal_rex/menu_draw.h"
#include "portal_rex/title_music.h"
#include "settings_pages.h"
#include "portal_rex/portal_rex.h"
#include "xex/xex_verify.h"

// Manual override for the ImGui overlay's size, since there's no reliable way to auto-detect "the
// default looks too small/big" across platforms: the SDK's own physical-to-logical DPI conversion
// (ImGuiDrawer::Draw/UpdateMousePosition) already compensates for actual OS display scaling, so
// this is on top of that -- for e.g. a large 4K monitor running at 100% OS scaling, which the SDK
// can't distinguish from a small one (both report the same "DPI").
REXCVAR_DEFINE_STRING(gpu_backend, "any", "GPU",
                      "Graphics backend: any (D3D12 where available), d3d12, vulkan (only in "
                      "builds with Vulkan compiled in) or native (the native Vulkan renderer, experimental)")
    .allowed({"any", "d3d12", "vulkan", "native"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_STRING(config_file, "", "Paths",
                      "Developer option: read and write this settings file instead of "
                      "ssarecomp.toml next to the executable, so test runs leave the real "
                      "one alone")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DEFINE_DOUBLE(ui_scale, 1.0, "UI",
                     "Scales the ImGui overlay's font size and widget sizing. Increase for large "
                     "screens where the default looks small.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
REXCVAR_DECLARE(std::string, scene_size);  // hooks/scene_size_hook.cpp
REXCVAR_DECLARE(bool, extra_players);       // hooks/extra_players_hook.cpp
REXCVAR_DECLARE(bool, extra_players_four);  // hooks/extra_players_hook.cpp

class SsarecompApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<SsarecompApp>(new SsarecompApp(ctx, "ssarecomp",
        PPCImageConfig));
  }

  // Override virtual hooks for customization:
  // void OnLoadXexImage(std::string& xex_image) override {}
  // void OnPostLoadXexImage() override {}

  // F7: the menus' own achievements list instead of the SDK's overlay; it opens and closes by
  // itself (and from F4 > Spiel > Erfolge with a controller), so nothing is kept here.
  std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override {
    skylanders::ToggleAchievementsMenu();
    return nullptr;
  }
  // An unlocked achievement pops up like on the Xbox 360: bottom middle, no sound.
  std::unique_ptr<rex::ui::AchievementNotificationDialog> CreateAchievementNotificationDialog()
      override {
    return skylanders::CreateAchievementToast(imgui_drawer(), immediate_drawer(), runtime());
  }

  // The window's X, Alt+F4 and every other close of it: the SDK ends the program right after this, without OnShutdown.
  bool OnWindowCloseRequested() override {
    ssarecomp::CountLevelAtClosing();
    skylanders::FinishBeforeClosing("the window was closed");
    return true;
  }

  // Only when the game ends by itself.
  void OnShutdown() override {
    ssarecomp::StopPortalPromptWatch();
    // The menu's textures belong to the immediate drawer, which goes away right after this.
    skylanders::ShutdownAchievementsMenu();
    skylanders::ShutdownPhotoMode();
    skylanders::ShutdownPortalMenu();
    skylanders::ShutdownPlayerMenu();
    skylanders::ShutdownSettingsMenu();
    skylanders::ShutdownExtraPlayerHud();
  }

  // The title screen's music: the Wwise stream the game reads from its streaming package there,
  // the only file it streams at the title (found with a run logging its file reads, 2026-10-22).
  static skylanders::TitleMusicSource TitleMusic() { return {{"audio/streaming.pck", "205913188"}}; }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    // "Fenstergröße: Automatisch" in fullscreen: the screen's size for this start, so an ultrawide
    // screen gets the wider picture by itself (UltrawideActive below reads `resolution`).
    skylanders::ResolutionFromScreenIfAutomatic();
    // Mods (F4 > Mods): their files folders laid over the disc, before the runtime mounts it
    // (portal_rex/mods.h).
    skylanders::ApplyMods("ssa");
    // Before the GPU plugin creates its device (testing only, gpu_crash_diagnostics).
    skylanders::dev::EnableGpuCrashDiagnostics();
    // A wider window with ultrawide_fov: the picture fills it (the camera sees more to the sides)
    // instead of the presenter's black bars, unless present_letterbox was set by hand.
    if (ssarecomp::UltrawideActive() && !rex::cvar::HasNonDefaultValue("present_letterbox")) {
      rex::cvar::SetFlagAsProgramDefault("present_letterbox", "false");
    }
    // A 3D scene larger than the 360's needs more EDRAM than it has (#30, scene_size_hook.cpp),
    // unless edram_tile_count was set by hand.
    if (!REXCVAR_GET(scene_size).empty() && !rex::cvar::HasNonDefaultValue("edram_tile_count")) {
      rex::cvar::SetFlagAsProgramDefault("edram_tile_count", "4096");
    }
    // The Xenos GPU plugin renders the Xbox 360 command stream; without it nothing is drawn. With
    // gpu_backend = "native" the SDK's native Vulkan renderer instead (skylanders-portal
    // settings_schema.h: LoadChosenGpuPlugin).
    // Loaded here with the backend gpu_backend names ("any": D3D12 when the plugin has it; Vulkan
    // only exists in builds configured with REXGLUE_USE_VULKAN=ON), not by the SDK right after this
    // function: the plugin's own settings (draw_resolution_scale_threshold, gpu_native_surfaces,
    // gpu_native_resolves_unscaled) only exist once it is loaded, and the defaults below set them.
    // Before that SetFlagByName fails ("Could not set ..." in the log, 2026-11-11); the settings file
    // and the command line are applied when a setting registers, defaults set in code are not.
    skylanders::LoadChosenGpuPlugin(config);
    // Settings files from older setups said render path Fast, which draws wrong textures on Intel graphics older
    // than Arc: once "auto" instead (settings_schema.h, Core of Light #240). After the plugin: its setting.
    skylanders::UpdateOldSettings(settings_path_);
    // Some of the game's text (e.g. the autosave warning dialog) is already resolved by the time
    // OnPostSetup runs -- apply this as early as possible, before the XEX even loads.
    ssarecomp::SetDiscRoot(game_data_root());
    ssarecomp::ApplyLanguageSetting();
    // The portal menu wraps every input driver: it notices its open button on any controller,
    // knows which player that controller is, and hides input from the game while it is open.
    config.input_factory = skylanders::CreatePortalMenuInputSystem;
    // The Guide button opens the portal menu (the menu hides it from the game). SDL drops Guide
    // presses unless this is on.
    SetDefault("guide_button", "true");
    // Texture and vertex fetch constants the GPU emulation calls "invalid" are used anyway (the SDK's
    // default is off: such a texture is left out, such a draw dropped). The installer's settings file
    // has had it on from the start, so every Windows install and every test run (D3D12 and Vulkan)
    // already draws this way. A settings file without the line (the Linux download, one the game
    // wrote itself) ran with it off and logged tens of thousands of warnings in play (Giants' hub:
    // 43000 in 2.5 min, 2026-12-11). A value in the settings file still wins.
    SetDefault("gpu_allow_invalid_fetch_constants", "true");
    // 60 FPS unless the settings file says otherwise (the owner's wish, 2026-10-21): the game's rate
    // follows frame_rate_limit, and it keeps its speed at more frames (measured, docs/STATUS.md).
    // "30 as on the console" in the menu is the limit 30, so it stays when chosen.
    SetDefault("frame_rate_limit", "60");
    // The game waits for the next vblank after each frame, so with a 60 Hz vblank a frame that takes
    // 19 ms waits for the second one and the game ran at 30 although 60 was set (a colleague's report,
    // measured here: 30.0 FPS at 60 Hz, 50.7 at 240 Hz in Chapter 1, 2026-10-24). A 240 Hz guest
    // vblank lets it go at the next one; frame_rate_limit still caps the rate. Safe here: the game
    // keeps its speed with a faster vblank (it ran at frame_rate_limit 144 and 240 with that vblank
    // at normal speed, docs/STATUS.md).
    SetDefault("guest_vblank_rate", "240");
    // The final picture sharpened (the menu's "Quality" preset) unless the settings file
    // or the command line sets present_effect (the owner asked for the best picture by default,
    // 2026-10-21). resolution_scale, the preset's other half, belongs to the GPU plugin, which
    // isn't loaded yet here; the installer's settings file sets it for the screen.
    // "fsr" is CAS whenever the picture fits the window and FSR 1's upscaler only when the window is
    // bigger (a 4K screen at 2x; presenter.cpp), so it is the same picture as "cas" everywhere else.
    SetDefaultIfUnset("present_effect", "fsr");
    // Dithering the 10-bit picture to the window's 8 bits, against bands in skies and fog (F4 >
    // Grafik, the dithering row): noise too fine to see, nothing to lose.
    SetDefaultIfUnset("present_dither", "true");
    // Render targets up to 640 pixels wide (the console's half and quarter size bloom, blur and
    // depth of field passes) stay at the console's size while the rest is scaled up: they are
    // blurred by design, so the picture looks the same, and they cost a quarter at 2x. In the hub
    // at 2x, uncapped: 158 -> 171.5 FPS (+8.5 %); story sweeps of every level with and without gave alike
    // pictures (2026-11-09). The SDK's switch (Xenia Canary's draw_resolution_scale_threshold,
    // D3D12 only); only when nothing set it.
    SetDefaultIfUnset("draw_resolution_scale_threshold", "640");
    // The mouse attacks as in the other games. There X is the first attack and Y the second, here it is A and X
    // (tried 2026-12-28 with Spyro: A the fireball, X the charge, Y nothing), so a left click only charged and a right
    // click did nothing (Core of Light #344). Rows the settings file names stay; the others get no click twice.
    {
      namespace binds = skylanders::portal::key_binds;
      const auto from_file = [](const char* row) -> std::optional<std::string> {
        if (rex::cvar::GetFlagSource(row) == rex::cvar::Source::kDefault) return std::nullopt;
        return rex::cvar::GetFlagByName(row);
      };
      const binds::AttackRows rows =
          binds::SpyroRows({from_file("keybind_a"), from_file("keybind_x"), from_file("keybind_y")});
      SetDefaultIfUnset("keybind_a", *rows.a);
      SetDefaultIfUnset("keybind_x", *rows.x);
      SetDefaultIfUnset("keybind_y", *rows.y);
      // Delete and "Reset all keys" on that page, and the launcher's list of settings.
      skylanders::SetKeyDefault("keybind_a", std::string(binds::kSpyroA));
      skylanders::SetKeyDefault("keybind_x", std::string(binds::kSpyroX));
      skylanders::SetKeyDefault("keybind_y", std::string(binds::kSpyroY));
    }
    // Spyro's Adventure knows only its own figures (later games' figures of the same characters
    // carry their own toy ids too).
    SetDefault("portal_menu_games", "Spyro's Adventure");
    // The sidekicks (Gill Runt, Terrabite, Trigger Snappy, Whisper Elf) stay in the menu: this game
    // takes them as companions that follow the Skylander on the portal, though not on their own
    // (Core of Light #114, tried 2026-11-20: Gill Runt alone, the game asks on for a Skylander; with
    // Chop Chop he walks along). #28 had hidden them as unknown here.
    // Player 2 leaves this game's portal screen with the right stick ("RS Spiel verlassen" under
    // the request), not with B as in Giants and Swap Force (#27).
    SetDefault("portal_menu_leave_button", "rs");
    // For the launcher (Core of Light): the settings menu's pages with their values as a file,
    // then quit, before a window opens (--settings_schema, settings_schema.h).
    skylanders::WriteSettingsSchemaIfRequested(
        config, [] { return ssarecomp::BuildSettingsPages([] {}); }, settings_path_);
    // For the launcher: the title music from the disc as a file, then quit (--export_title_music).
    skylanders::ExportTitleMusicIfRequested(game_data_root(), TitleMusic());
  }

  void OnPostSetup() override {
    // One figure folder for every game (Documents\Skylanders\Figures), like the real figures next
    // to the portal; the first start copies this game's old per-game folder into it.
    skylanders::InstallPortal(skylanders::SharedFiguresDir(user_data_root()));
    // The figure pictures this game reads from the disc, also as files for the Core of Light
    // launcher's figure library (Documents\Skylanders\Pictures\Spyro's Adventure).
    skylanders::StartFigurePictureCache(skylanders::SharedPicturesDir(user_data_root(), "Spyro's Adventure"));
    // And the title music, once (title_music.h).
    skylanders::StartTitleMusicExport(game_data_root(), TitleMusic(),
                                      skylanders::SharedPicturesDir(user_data_root(), "Spyro's Adventure"));
    // The Discord status, when the player switched it on (F4 > Spiel).
    skylanders::StartDiscordPresence("Spyro's Adventure");
    // In the crash log, the game's per-frame memory: its two pools of 4 MB, their size, the next free
    // byte in the one in use, and what the last whole frame took. The game takes from them without a
    // look at the end, and the job worker's block lies right behind the second (Core of Light #251).
    skylanders::dev::AddCrashWords("frame memory (pools, size, next free, last frame)",
                                   {0x82BB4F60, 0x82BB4F64, 0x82BB4F6C, 0x82BB4F68, 0x82BA8258});
    // A real crash logs where in the game it happened (guest call chain and registers).
    skylanders::dev::InstallCrashReport(runtime()->memory());
    // And where the player was: the log's "Where:" lines name the level and player 1's position.
    ssarecomp::InstallWhere(game_data_root_, user_data_root());
    // The free camera (free_camera, off by default) reads the right stick (free_camera_hook.cpp).
    ssarecomp::InstallFreeCamera(runtime()->input_system());
    // The achievements list (F7, F4 > Spiel > Erfolge); the kernel's list exists from launch on.
    skylanders::RegisterAchievementsMenu(
        imgui_drawer(), immediate_drawer(), &app_context(), runtime(),
        [this]() -> rex::system::AchievementManager* {
          return runtime() && runtime()->kernel_state() ? &achievements() : nullptr;
        });
    skylanders::dev::InstallInputScript(
        runtime()->input_system(), runtime()->memory(),
        [this]() -> uint64_t {
          auto* graphics_system = runtime() ? runtime()->graphics_system() : nullptr;
          return graphics_system ? graphics_system->guest_frame_count() : 0;
        },
        [this](std::function<void()> f) { app_context().CallInUIThread(std::move(f)); });
    // The F3 debug overlay's FPS line only shows once something calls this; nothing did, so it
    // silently stayed blank. Sampled from the SDK's dedicated guest-swap counter (which only
    // advances on an actual presented guest frame -- see CommandProcessor::guest_frame_count())
    // rather than counting how often the overlay itself gets redrawn: the overlay is repainted at
    // the host's presentation rate, which is a different clock than the guest's and would have
    // reported host FPS mislabeled as "Guest".
    SetGuestFrameStats([this] { return ComputeFrameStats(); });
    // Opens the portal menu by itself when the game shows its "place a Skylander" prompt.
    ssarecomp::StartPortalPromptWatch(runtime()->memory());
    // Items go on and off the portal only once the player's Skylander is back in the game.
    skylanders::SetGameBusyProvider([] { return ssarecomp::PortalPromptActive(); });
    // The box "place a Skylander on the Portal of Power": lines 108 to 360 of 1080 (pictures of 2026-12-28).
    skylanders::SetPromptBox(ssarecomp::PortalPromptActive, 360.0f);
    // Pictures for the portal menu from the game's own UI archive: HUD portraits, element symbols.
    ssarecomp::InstallUiImages(game_data_root_ / "uigameimage.str");
    // Names of magic items and adventure packs from the game's text, in its language.
    ssarecomp::InstallGameText(game_data_root_ / "text");
    // The details view's hat: the game's name, picture and bonuses.
    ssarecomp::InstallHats();
    // The details view's upgrades: names, descriptions and prices from the game's text.
    ssarecomp::InstallUpgrades();
    // 16x texture filtering unless the owner set his own (skylanders-portal settings_schema.h).
    skylanders::ApplyGraphicsDefaults();
    // An HD texture pack in Documents\Skylanders\Textures\Spyro's Adventure, if there is one.
    skylanders::UseTexturePack(user_data_root(), "Spyro's Adventure");
    // The blocky shadows "out of the ground" (#30): the game lights the sun only in the 32x32
    // tiles it marks in the stencil, and it picks those on the CPU from one render-to-texture
    // result, the 1120x704 32-bit resolve at guest 0x19bc0000. Without readback the CPU never
    // sees that result, so tiles at a shadow's edge stay unlit in square steps. Reading back just
    // this resolve (the previous frame's, "fast") fixes it for 2.5 % of the frame rate; every
    // resolve would cost 31 %. Found with a RenderDoc capture (the light buffer after each light
    // draw) and readback_resolve_log; the address is the same in the hub and in Chapter 1, at
    // scale 1 and 2 (the game allocates its targets at start). Both only when nothing set them
    // (readback_resolve = "none" in the settings file turns it off). Here, not in OnPreSetup: the
    // settings belong to the GPU plugin, loaded by now.
    // With another scene_size the game's targets have other sizes and the same resolve lands somewhere
    // else (0x19a80000 at 1264x704, #38; another place again at 1024x576, #87), and the blocky shadows
    // came back each time. So the address here is only the start: SunDepthAddressHook
    // (scene_size_hook.cpp) puts in the one the game gives its workers. One address, not a list, on
    // purpose: see there.
    SetDefaultIfUnset("readback_resolve", "fast");
    SetDefaultIfUnset("readback_resolve_addresses", "0x19bc0000");
    // At resolution scale 2 and up, the depth-of-field composite turns the pixel position into a
    // texture coordinate the D3D9 way, (position + 0.5) / size. With the SDK's corner position it
    // read the scene, its depth and the blur one host pixel off (1.5 at scale 3), and close objects
    // got a ghost outline against the blurred background (#40). Measured in a RenderDoc capture of
    // the Chapter 1 cutscene: the composite's picture one pixel up-left of its input before, on it
    // with the centred position. The title screen lines up with scale 1 either way.
    SetDefaultIfUnset("draw_resolution_scaled_pixel_position_centered", "true");
    // Native surfaces: the SDK leaves a render target's pixels where the game drew them instead of
    // copying them through its EDRAM model each time another target takes the same EDRAM, except
    // the copies this game needs (gpu_native_surfaces_keep, in gpu_transfer_report's names). This
    // one needs two, depth to the 2x MSAA colour target that reads it and back (D0x1->C2x1,
    // C2x1->D0x1): without them the lighting goes wrong, as in Giants, SuperChargers and Imaginators
    // without theirs (2026-11-08). Found with gpu_transfer_report and story sweeps of every level
    // with and without (pictures alike); in the hub at scale 3 it gave 74.0 -> 80.2 FPS (+8 %) on top
    // of the native resolves. Swap Force and Trap Team still need all their copies (a white sky,
    // streaks in the hub), so the SDK default stays off. Both only when nothing set them.
    // Two more since 2026-11-23 (Core of Light #120): the darkness in Crawling Catacombs (Level_023;
    // the reporter saw it in Cadaverous Crypt too: all dark but a lit circle around the player) needs the copy from a depth
    // target to the 8-bit colour target (D0x1->C0x1, D1x1->C0x1); without it only a strip at the
    // right edge went dark on D3D12 (Vulkan has no native surfaces). Found by bisecting the 15
    // kinds the dark part uses (debug\kit\ssa120_keep.ps1): either one alone fixes it, both kept.
    // The native Vulkan renderer has neither setting ("Could not set ..." in its log).
    if (!skylanders::NativeRenderer()) {
      SetDefaultIfUnset("gpu_native_surfaces", "true");
      SetDefaultIfUnset("gpu_native_surfaces_keep", "D0x1->C2x1,C2x1->D0x1,D0x1->C0x1,D1x1->C0x1");
    }
    // Estimate the EDRAM extent of draws without clipping by running their vertex shader on the
    // CPU (Xenia's default; the SDK defaults to off). In Swap Force, without it, the faster RTV
    // render target path let a full-screen float pass wrap around the EDRAM onto the lit scene and
    // every character composited from it turned black (SwapForceRecomp docs/STATUS.md,
    // 2026-10-17). Kept here as the safe default until this game is checked.
    if (!rex::cvar::HasNonDefaultValue("execute_unclipped_draw_vs_on_cpu") &&
        !rex::cvar::SetFlagAsProgramDefault("execute_unclipped_draw_vs_on_cpu", "true")) {
      REXLOG_WARN("Could not enable execute_unclipped_draw_vs_on_cpu");
    }
  }

  void OnConfigureFonts(ImFontAtlas* atlas) override {
    // The SDK's built-in font (ProggyTiny, forced OversampleH/V=1 + PixelSnapH) is a tiny debug
    // font with no antialiasing. Add a real, readable, antialiased font (ImFontConfig's default
    // oversampling applies since we don't override it) and make it the default everywhere,
    // including the SDK's own F3/console/F4/F7 overlays.
    const float font_size = 18.0f * float(REXCVAR_GET(ui_scale));
    // The import's unshifted table is UTF-8 Cyrillic, which the default Latin-only atlas drops.
    // These ranges cover it, plus the punctuation the Russian text uses (dashes, ellipses, №).
    // menu_draw.cpp's own kWindowsRanges is internal to that file, so this is the port's set.
    static ImVector<ImWchar> glyph_ranges;
    if (glyph_ranges.empty()) {
      ImFontGlyphRangesBuilder builder;
      builder.AddRanges(atlas->GetGlyphRangesDefault());  // Basic Latin + Latin-1 Supplement
      static const ImWchar kCyrillic[] = {0x0400, 0x045F, 0};  // Cyrillic
      static const ImWchar kPunctuation[] = {0x2010, 0x2027, 0};  // dashes, quotes, ellipsis
      builder.AddRanges(kCyrillic);
      builder.AddRanges(kPunctuation);
      builder.AddChar(0x2116);  // Numero sign
      builder.AddChar(0xFFFD);  // ImGui's default replacement character, kept
      builder.BuildRanges(&glyph_ranges);
    }
    ImFontConfig config;
    config.GlyphRanges = glyph_ranges.Data;
    ImFont* font = nullptr;
#ifdef _WIN32
    font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", font_size, &config);
#else
    ImFontConfig retry = config;
    retry.Flags |= ImFontFlags_NoLoadError;
    for (const std::string& path : skylanders::menu_draw::FindDefaultUiFontPaths()) {
      font = atlas->AddFontFromFileTTF(path.c_str(), font_size, &retry);
      if (font) break;
    }
#endif
    if (font) ImGui::GetIO().FontDefault = font;
    // The menus' titles and text in the game's own fonts (its bitmap fonts ltnob and bleeker).
    skylanders::SetGameFonts(ssarecomp::LoadGameFonts(game_data_root_));
    skylanders::AddPortalMenuFonts(atlas);
  }

  void OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) override {
    (void)ui_style;
    // Replace the SDK's green terminal-console theme with ImGui's normal dark theme, plus a
    // light blue accent so it still has some identity.
    ImGui::StyleColorsDark(&imgui_style);
    imgui_style.WindowRounding = 4.0f;
    imgui_style.FrameRounding = 3.0f;
    imgui_style.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.45f, 0.80f, 0.75f);
    imgui_style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.90f);
    imgui_style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
    imgui_style.Colors[ImGuiCol_Header] = ImVec4(0.20f, 0.45f, 0.80f, 0.55f);
    imgui_style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.70f);
    imgui_style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.16f, 0.38f, 0.70f, 0.85f);
    imgui_style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
    imgui_style.ScaleAllSizes(float(REXCVAR_GET(ui_scale)));
  }

  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    // The game's name in the title bar, the taskbar and Alt+Tab, not the program's and the SDK's version.
    if (window()) window()->SetTitle(SKYLANDERS_GAME_TITLE);
    skylanders::RegisterPortalMenu(drawer, &app_context(), immediate_drawer());
    // The Skylander stays on while the portal menu is open and comes off only when another Skylander is picked: lifted
    // at the menu's start, a magic item swap put it back on and the game played its arrival again (Core of Light
    // #249). The game pauses behind the menu instead (its own pause menu, Start; B before a swap), as in Giants.
    skylanders::KeepSkylanderOnWhileMenuOpen(true);
    skylanders::PauseGameWhileMenuOpen(true);
    // The portal menu's options (shown games, only my figures) go into the settings file.
    skylanders::SetPortalMenuConfigPath(settings_path_);
    // L3 + R3 or F9: which controller plays as which player.
    skylanders::RegisterPlayerMenu(drawer, &app_context());
    // A third player plays with guest user 3: the menu gets his column (Core of Light #183: a third
    // controller sat in "Not playing", the slot no one plays, with no way to player 3). A fourth one
    // plays with guest user 2, that slot: then four player columns and no "Not playing".
    skylanders::SetPlayerMenuExtraPlayers(
        !REXCVAR_GET(extra_players) ? 0 : REXCVAR_GET(extra_players_four) ? 2 : 1);
    // F1 or F4 > Camera: the game stands still and the camera flies (hooks/free_camera_hook.cpp).
    skylanders::RegisterPhotoMode(drawer, &app_context(), window(), {"Spyro's Adventure", &ssarecomp::PhotoModeCanOpen});
    // Back + L3: the other players to the one who pressed it (Core of Light #183; with a third player only).
    ssarecomp::InstallGather();
    // The swap wheel over the player's Skylander (Core of Light #280; hooks/extra_players_hook.cpp).
    skylanders::SetPlayerScreenPoint(&ssarecomp::SkylanderOnScreen);
    // The settings menu takes F4 (and Back + RB); the SDK's full list of every setting moves to
    // F11 and stays reachable from the menu's last page (F10 until 2026-12-21, but that is Play
    // together's lobby key while a co-op game is hosted).
    SetDefault("bind_settings", "F11");
    skylanders::RegisterSettingsMenu(
        drawer, &app_context(), ssarecomp::BuildSettingsPages([] {
          // Through the SDK overlay's own key bind.
          const auto key = rex::ui::ParseVirtualKey(rex::cvar::GetFlagByName("bind_settings"));
          rex::ui::KeyEvent event(nullptr, key, 1, false, false, false, false, false);
          rex::ui::ProcessKeyEvent(event);
        }),
        settings_path_);
    // The controls page shows the menu buttons on the game's own controller picture.
    skylanders::SetControllerPicture(ssarecomp::ControllerPictureLayout());
    skylanders::RegisterPortalOverlay(drawer);
    // Player 3's panel (the game's HUD has two players; extra_players_hook.cpp hands it the state).
    skylanders::RegisterExtraPlayerHud(drawer);
  }

  void OnConfigurePaths(rex::PathConfig& paths) override {
    // One data folder for every game (the owner's call, 2026-10-24): "Spyro's Adventure" in
    // Documents\Skylanders or in the folder picked in Core of Light. The game's old folder
    // (Documents\ssarecomp) is copied there once.
    skylanders::UseSharedDataFolder(paths.user_data_root, paths.cache_root, "Spyro's Adventure");
    // game_data_root is read from the cvar registry before the config file loads (see
    // ReXApp::SetupEnvironment), so --game_data_root can't be set via ssarecomp.toml the way
    // portal_mode etc. can. Defaulting to "rom" (relative to the working directory, matching every
    // documented way of running this game) means most users need neither the flag nor a config
    // entry for it.
    if (paths.game_data_root.empty()) paths.game_data_root = "rom";
    game_data_root_ = paths.game_data_root;
    if (!REXCVAR_GET(config_file).empty()) {
      paths.config_path = std::filesystem::u8path(REXCVAR_GET(config_file));
    }
    settings_path_ = paths.config_path;
  }

  void OnPostInitLogging() override {
    // The launcher only wants the settings pages (settings_schema.h), which need no disc.
    if (skylanders::SettingsSchemaRequested()) return;
    // ReXApp reports a missing --game_data_root itself when it builds the runtime.
    if (game_data_root_.empty()) return;
    const auto xex = game_data_root_ / "default.xex";
    // Utf8() and wide messages, not path::string(): that throws for characters outside the ANSI
    // code page, and this runs on every startup.
    // The build and the machine first: which version a report comes from (no names, no paths).
    REXLOG_INFO("{}", skylanders::xex::BuildAndSystemLine(SKYLANDERS_GAME_TITLE));
    REXLOG_INFO("{}", skylanders::xex::OriginLine());
    REXLOG_INFO("Checking {} against the pinned SHA-256", skylanders::xex::Utf8(xex));
    const auto result = skylanders::xex::VerifyXex(xex, SKYLANDERS_XEX_SHA256);
    const auto problem = skylanders::xex::DescribeXexProblem(
        xex, result, SKYLANDERS_XEX_SHA256, SKYLANDERS_GAME_TITLE, skylanders::menu_draw::GermanText());
    if (!problem.empty()) Fatal(problem);
    REXLOG_INFO("default.xex verified");
    // The text and menus are in a folder per language (text\<language>\global.lxb,
    // ui\<language>\hudmenu.str); an extract tool that left those folders out gave a game that froze
    // on its title screen with no word why (CoL #64). Any language folder will do: the game picks one.
    const auto missing = skylanders::xex::MissingRomFile(game_data_root_, "text/*/global.lxb,ui/*/hudmenu.str");
    if (!missing.empty()) {
      Fatal(skylanders::xex::DescribeMissingRomFile(game_data_root_, missing, SKYLANDERS_GAME_TITLE, skylanders::menu_draw::GermanText()));
    }
  }

 private:
  // Sets a setting's default without overriding what the user put in the settings file.
  static void SetDefault(std::string_view name, std::string_view value) {
    // A skip because the settings file or the command line set it (a higher source) is no failure.
    if (!rex::cvar::HasNonDefaultValue(name) && !rex::cvar::SetFlagAsProgramDefault(name, value) &&
        rex::cvar::GetFlagSource(name) <= rex::cvar::Source::kProgram) {
      REXLOG_WARN("Could not set {} to {}", name, value);
    }
  }

  // The same, but only when nothing set the setting at all, so a choice of the compiled-in value
  // (e.g. no sharpening, "bilinear") stays chosen.
  static void SetDefaultIfUnset(std::string_view name, std::string_view value) {
    if (rex::cvar::GetFlagSource(name) == rex::cvar::Source::kDefault &&
        !rex::cvar::SetFlagAsProgramDefault(name, value)) {
      REXLOG_WARN("Could not set {} to {}", name, value);
    }
  }

  [[noreturn]] static void Fatal(const std::string& message) {
    REXLOG_ERROR("{}", message);
#ifdef _WIN32
    // message is UTF-8; std::filesystem::path(std::string) assumes the ANSI code page on Windows
    // and mangles anything outside it, so go through the char8_t overload instead (see Utf8()'s
    // own comment for why path::string() has the same trap in the other direction).
    const std::u8string u8(reinterpret_cast<const char8_t*>(message.data()), message.size());
    const auto wide = std::filesystem::path(u8).wstring();
    MessageBoxW(nullptr, wide.c_str(), L"SSARecomp", MB_OK | MB_ICONERROR);
#endif
    std::exit(2);
  }

  // Averaged over kFpsRefreshInterval rather than a raw frame-to-frame delta: at 60-240Hz a raw
  // instantaneous value changes every single call and is unreadable.
  static constexpr double kFpsRefreshIntervalSeconds = 0.5;

  // Called once per host-rendered overlay frame (see OnPostSetup's comment above), which is a
  // different, faster-or-slower clock than the guest's. So rather than counting these calls, each
  // one just samples the SDK's presented-guest-frame counter and computes guest FPS from how much
  // *that* advanced over the window -- the call frequency of this function doesn't matter.
  rex::ui::FrameStats ComputeFrameStats() {
    const auto now = std::chrono::steady_clock::now();
    uint64_t guest_frame_count = 0;
    if (auto* graphics_system = runtime() ? runtime()->graphics_system() : nullptr) {
      guest_frame_count = graphics_system->guest_frame_count();
    }

    if (last_frame_stats_time_) {
      double elapsed_seconds = std::chrono::duration<double>(now - *last_frame_stats_time_).count();
      if (elapsed_seconds >= kFpsRefreshIntervalSeconds) {
        uint64_t delta_frames = guest_frame_count - last_guest_frame_count_;
        // Guard against a zero (or negative/wrapped) delta: with the overlay open but the guest
        // stalled/paused/loading, no new frames were presented in this window, so leave the
        // cached values as-is rather than dividing by a frame count of zero.
        if (delta_frames > 0 && guest_frame_count > last_guest_frame_count_) {
          cached_fps_ = double(delta_frames) / elapsed_seconds;
          cached_frame_time_ms_ = (elapsed_seconds / double(delta_frames)) * 1000.0;
        }
        last_guest_frame_count_ = guest_frame_count;
        last_frame_stats_time_ = now;
      }
    } else {
      last_guest_frame_count_ = guest_frame_count;
      last_frame_stats_time_ = now;
    }

    rex::ui::FrameStats stats;
    stats.fps = cached_fps_;
    stats.frame_time_ms = cached_frame_time_ms_;
    stats.frame_count = guest_frame_count;
    return stats;
  }

  std::filesystem::path game_data_root_;
  std::filesystem::path settings_path_;  // ssarecomp.toml
  std::optional<std::chrono::steady_clock::time_point> last_frame_stats_time_;
  uint64_t last_guest_frame_count_ = 0;
  double cached_fps_ = 0.0;
  double cached_frame_time_ms_ = 0.0;
};
