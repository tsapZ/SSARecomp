#include "portal_rex/movie_skip.h"
#include "settings_pages.h"

#include "localization.h"

#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include <rex/cvar.h>

#include "portal_rex/achievements_ui.h"
#include "portal_rex/button_prompts.h"
#include "portal_rex/discord_presence.h"
#include "portal_rex/player_menu.h"
#include "portal_rex/settings_schema.h"
#include "portal_rex/mods.h"

namespace ssarecomp {
namespace {

using skylanders::Setting;
using skylanders::SettingOption;
using skylanders::SettingsPage;

// UTF-8 is written as escapes, split where a hex digit follows ("n\xC3\xA4" "chsten").

// Resolution scale and present effect together. The FPS are the hub measurements of 2026-10-19
// (#50: 2560x1440 output, RTV, no frame rate limit): scale 1 + FSR 169, scale 2 + CAS 83,
// scale 3 + CAS 40.
Setting PresetSetting() {
  Setting s;
  s.en = "Preset";
  s.de = "Voreinstellung";
  s.help_en =
      "Sets the internal resolution and sharpening together.\n"
      "Performance: the game's own 720p picture, upscaled with FSR. For weaker PCs.\n"
      "Quality (recommended): twice the resolution, sharpened. Sharp on a 1440p screen; on a 4K "
      "screen FSR enlarges it, much faster than Best.\n"
      "Best: three times the resolution, for 4K screens. Needs a strong graphics card.\n"
      "\n"
      "Each step up roughly halves the frame rate.";
  s.help_de =
      "Stellt Aufl\xC3\xB6sung und Sch\xC3\xA4rfe zusammen ein.\n"
      "Leistung: das 720p-Bild des Spiels, mit FSR hochgerechnet. F\xC3\xBCr schw\xC3\xA4" "chere "
      "PCs.\n"
      "Qualit\xC3\xA4t (empfohlen): doppelte Aufl\xC3\xB6sung, nachgesch\xC3\xA4rft. Scharf auf "
      "einem 1440p-Bildschirm; auf einem 4K-Bildschirm vergr\xC3\xB6\xC3\x9F" "ert es FSR, viel "
      "schneller als Beste.\n"
      "Beste: dreifache Aufl\xC3\xB6sung, f\xC3\xBCr 4K-Bildschirme. Braucht eine starke "
      "Grafikkarte.\n"
      "\n"
      "Jede Stufe h\xC3\xB6her halbiert ungef\xC3\xA4hr die Bildrate.";
  s.options = {{"fastest", "Fastest", "Schnellste"},
               {"performance", "Performance", "Leistung"},
               {"quality", "Quality", "Qualit\xC3\xA4t"},
               {"best", "Best", "Beste"}};
  s.restart = true;
  s.current = [] {
    const std::string scale = rex::cvar::GetFlagByName("resolution_scale");
    const std::string effect = rex::cvar::GetFlagByName("present_effect");
    if (scale == "1" && effect == "fsr") return std::string("performance");
    if (scale == "2" && (effect == "cas" || effect == "fsr")) return std::string("quality");
    if (scale == "3" && (effect == "cas" || effect == "fsr")) return std::string("best");
    return std::string();
  };
  s.preset = [](const std::string& value) -> std::vector<std::pair<std::string, std::string>> {
    if (value == "fastest") return {{"resolution_scale", "1"}, {"present_effect", "bilinear"}, {"scene_size", "1024x576"}};
    if (value == "performance") return {{"resolution_scale", "1"}, {"present_effect", "fsr"}, {"scene_size", ""}};
    if (value == "best") return {{"resolution_scale", "3"}, {"present_effect", "fsr"}, {"scene_size", "1280x720"}};
    return {{"resolution_scale", "2"}, {"present_effect", "fsr"}, {"scene_size", "1280x720"}};
  };
  // "As on the console" (Core of Light #72): the Xbox 360's picture, its 720p unsharpened without the
  // native 3D picture, 30 FPS, no extra edge smoothing, glow and motion blur as in the game (motion
  // blur where the game has the setting). Another preset after it puts the frame rate back to 60.
  // "Fastest": for graphics built into the processor (measured on an Iris Xe, 2026-12-23: about 1.4 times the frame rate of the
  // Native 3D picture at 1x). The scene is a little smaller than the Xbox 360's 1120x704.
  s.help_en += "\nFastest: for laptops and PCs without a graphics card of their own. A bit softer than on the Xbox 360.";
  s.help_de += "\nSchnellste: f\xC3\xBCr Laptops und PCs ohne eigene Grafikkarte. Etwas weicher als auf der Xbox 360.";
  s.options.push_back({"console", "As on the console", "Wie auf der Konsole"});
  s.help_en += "\nAs on the console: the Xbox 360's 720p picture without sharpening, at 30 FPS.";
  s.help_de += "\nWie auf der Konsole: das 720p-Bild der Xbox 360 ohne Nachsch\xC3\xA4rfen, mit 30 FPS.";
  s.current = [base = s.current] {
    if (rex::cvar::GetFlagByName("resolution_scale") == "1" && rex::cvar::GetFlagByName("present_effect") == "bilinear" &&
        rex::cvar::GetFlagByName("scene_size") == "1024x576") {
      return std::string("fastest");
    }
    if (rex::cvar::GetFlagByName("resolution_scale") == "1" && rex::cvar::GetFlagByName("present_effect") == "bilinear" &&
        rex::cvar::GetFlagByName("frame_rate_limit") == "30") {
      return std::string("console");
    }
    return base();
  };
  s.preset = [base = s.preset](const std::string& value) -> std::vector<std::pair<std::string, std::string>> {
    if (value == "console") {
      std::vector<std::pair<std::string, std::string>> look = {
          {"resolution_scale", "1"}, {"present_effect", "bilinear"}, {"scene_size", ""},
          {"frame_rate_limit", "30"}, {"swap_post_effect", "none"},  {"bloom_strength", "0"}};
      if (rex::cvar::GetFlagInfo("motion_blur_strength")) look.push_back({"motion_blur_strength", "1"});
      return look;
    }
    std::vector<std::pair<std::string, std::string>> settings = base(value);
    if (rex::cvar::GetFlagByName("frame_rate_limit") == "30") settings.push_back({"frame_rate_limit", "60"});
    return settings;
  };
  return s;
}

SettingsPage GraphicsPage() {
  SettingsPage page{"Graphics", "Grafik", {}};
  page.settings.push_back(PresetSetting());
  page.settings.push_back(
      {"resolution_scale", "Internal resolution", "Interne Aufl\xC3\xB6sung",
       "How finely the game draws its 3D scenes, as a multiple of its own 1280x720.\n"
       "2x: right for a 1440p screen.\n"
       "3x: right for a 4K screen.\n"
       "\n"
       "Higher is sharper but costs a lot: each step roughly halves the frame rate.",
       "Wie fein das Spiel seine 3D-Szenen zeichnet, als Vielfaches seiner eigenen 1280x720.\n"
       "2x: passt zu einem 1440p-Bildschirm.\n"
       "3x: passt zu einem 4K-Bildschirm.\n"
       "\n"
       "H\xC3\xB6her ist sch\xC3\xA4rfer, kostet aber viel: Jede Stufe halbiert ungef\xC3\xA4hr die "
       "Bildrate.",
       {{"1", "1x (720p)", "1x (720p)"},
        {"2", "2x (1440p)", "2x (1440p)"},
        {"3", "3x (4K)", "3x (4K)"},
        {"4", "4x", "4x"}}});
  Setting scene{"scene_size", "Native 3D picture",
                "Natives 3D-Bild",
                "Draws the 3D scene at the screen's size instead of a smaller one.\n"
                "Off: as on the Xbox 360, the scene at 1120x704 stretched to 720p, a bit soft.\n"
                "Native: the scene at 1264x704, just under the 1280x720 screen. Sharper at every "
                "internal resolution.\n"
                "\n"
                "At 2x it costs about 12 % of the frame rate, at 1x almost nothing. The Performance preset turns it off. Needs D3D12.",
                "Zeichnet die 3D-Szene in Bildschirmgr\xC3\xB6\xC3\x9F" "e statt kleiner.\n"
                "Aus: wie auf der Xbox 360, die Szene in 1120x704 auf 720p gestreckt, etwas weich.\n"
                "Nativ: die Szene in 1264x704, knapp unter den 1280x720 des Bildschirms. "
                "Sch\xC3\xA4rfer bei jeder internen Aufl\xC3\xB6sung.\n"
                "\n"
                "Kostet bei 2x etwa 12 % Bildrate, bei 1x fast nichts. Die Voreinstellung Leistung schaltet es aus. Braucht D3D12.",
                {{"1024x576", "Small (1024x576)", "Klein (1024x576)"},
                 {"", "Off (1120x704)", "Aus (1120x704)"},
                 {"1280x720", "Native (720p)", "Nativ (720p)"}}};
  scene.restart = true;
  page.settings.push_back(scene);
  page.settings.push_back(
      {"present_effect", "Sharpening", "Sch\xC3\xA4rfe",
       "How the finished picture is scaled to your window.\n"
       "Soft: plain scaling, no sharpening.\n"
       "Sharpened (CAS): best when the internal resolution fits your screen.\n"
       "Automatic: sharpened like CAS when the picture fits the window, enlarged with FSR 1 "
       "when the window is bigger (1x, or a 4K screen at 2x).\n"
       "\n"
       "Costs almost nothing.",
       "Wie das fertige Bild auf dein Fenster skaliert wird.\n"
       "Weich: einfaches Skalieren ohne Sch\xC3\xA4rfen.\n"
       "Gesch\xC3\xA4rft (CAS): am besten, wenn die interne Aufl\xC3\xB6sung zum Bildschirm passt.\n"
       "Automatisch: gesch\xC3\xA4rft wie CAS, wenn das Bild ins Fenster passt, mit FSR 1 "
       "vergr\xC3\xB6\xC3\x9F" "ert, wenn das Fenster gr\xC3\xB6\xC3\x9F" "er ist (1x oder 4K-Bildschirm bei 2x).\n"
       "\n"
       "Kostet fast nichts.",
       {{"bilinear", "Soft", "Weich"},
        {"cas", "Sharpened (CAS)", "Gesch\xC3\xA4rft (CAS)"},
        {"fsr", "Automatic (FSR 1 when enlarging)", "Automatisch (FSR 1 beim Vergr\xC3\xB6\xC3\x9F" "ern)"}}});
  // Two of the SDK's presenter settings the menu didn't offer (presenter.cpp): CAS's strength and
  // dithering the 10-bit picture down to the window's 8 bits.
  Setting cas_strength{"present_cas_additional_sharpness", "Sharpening strength", "Sch\xC3\xA4rfe-St\xC3\xA4rke",
                       "How strongly Sharpened (CAS) sharpens.\n"
                       "Normal: gentle.\n"
                       "More: brings out texture detail and edges.\n"
                       "Maximum: can look grainy.",
                       "Wie stark \xE2\x80\x9EGesch\xC3\xA4rft (CAS)\xE2\x80\x9C sch\xC3\xA4rft.\n"
                       "Normal: sanft.\n"
                       "Mehr: holt Details und Kanten heraus.\n"
                       "Maximal: kann k\xC3\xB6rnig wirken.",
                       {{"0", "Normal", "Normal"}, {"0.5", "More", "Mehr"}, {"1", "Maximum", "Maximal"}}};
  cas_strength.restart = true;
  page.settings.push_back(cas_strength);
  Setting dither{"present_dither", "Smooth gradients (dithering)", "Farbverl\xC3\xA4ufe gl\xC3\xA4tten (Dithering)",
                 "Hides colour bands in skies and fog.\n"
                 "On: noise too fine to see smooths them out.\n"
                 "Off: skies and fog can fall into visible bands.\n"
                 "\n"
                 "The game draws in 10 bits per colour, the window shows 8.",
                 "Verdeckt Farbstreifen in Himmel und Nebel.\n"
                 "An: unsichtbar feines Rauschen gl\xC3\xA4ttet sie.\n"
                 "Aus: Himmel und Nebel k\xC3\xB6nnen in sichtbare Streifen zerfallen.\n"
                 "\n"
                 "Das Spiel rechnet mit 10 Bit pro Farbe, das Fenster zeigt 8."};
  dither.restart = true;
  page.settings.push_back(dither);
  page.settings.push_back(
      {"anisotropic_override", "Texture filtering", "Texturfilter",
       "Keeps floors and walls sharp when you look at them at a shallow angle.\n"
       "Off: they blur in the distance.\n"
       "16x (recommended): sharp into the distance.\n"
       "\n"
       "Costs about 1 % of the frame rate.",
       "H\xC3\xA4lt B\xC3\xB6" "den und W\xC3\xA4nde scharf, wenn man flach darauf schaut.\n"
       "Aus: Sie verschwimmen in der Ferne.\n"
       "16x (empfohlen): scharf bis in die Ferne.\n"
       "\n"
       "Kostet etwa 1 % Bildrate.",
       {{"0", "Off", "Aus"}, {"3", "4x", "4x"}, {"4", "8x", "8x"}, {"5", "16x", "16x"}}});
  page.settings.push_back(skylanders::HdTexturesSetting());  // the pack's on / off (all six games)
  page.settings.push_back(
      {"swap_post_effect", "Extra edge smoothing", "Zus\xC3\xA4tzliche Kantengl\xC3\xA4ttung",
       "A second edge smoothing over the whole picture, on top of the game's own.\n"
       "Off (recommended).\n"
       "FXAA, FXAA strong: smoother edges, but for now also a darker, paler picture (a known bug).",
       "Eine zweite Kantengl\xC3\xA4ttung \xC3\xBC" "ber das ganze Bild, zus\xC3\xA4tzlich zu der "
       "des Spiels.\n"
       "Aus (empfohlen).\n"
       "FXAA, FXAA stark: glattere Kanten, aber zurzeit auch ein dunkleres, blasseres Bild "
       "(bekannter Fehler).",
       {{"none", "Off", "Aus"}, {"fxaa", "FXAA", "FXAA"}, {"fxaa_extreme", "FXAA strong",
                                                         "FXAA stark"}}});
  page.settings.push_back(
      {"bloom_strength", "Glow (bloom)", "Leuchten (Bloom)",
       "A soft glow around bright areas and lights.\n"
       "Off: the original look (Spyro's Adventure has the effect but leaves it off).\n"
       "Weak to Strong: the game's own glow switched on, a look it was never tuned for.\n"
       "\n"
       "Costs nothing.",
       "Ein weicher Schein um helle Stellen und Lichter.\n"
       "Aus: der Original-Look (Spyro's Adventure hat den Effekt, l\xC3\xA4sst ihn aber aus).\n"
       "Schwach bis Stark: der Schein des Spiels eingeschaltet, ein Look, auf den es nie abgestimmt "
       "wurde.\n"
       "\n"
       "Kostet nichts.",
       {{"0", "Off (as in the game)", "Aus (wie im Spiel)"},
        {"0.5", "Weak", "Schwach"},
        {"1", "Medium", "Mittel"},
        {"1.5", "Strong", "Stark"}}});
  Setting fullscreen{"fullscreen", "Fullscreen", "Vollbild",
                     "Starts the game in fullscreen or in a window.",
                     "Startet das Spiel im Vollbild oder im Fenster."};
  fullscreen.restart = true;
  page.settings.push_back(fullscreen);
  page.settings.push_back(skylanders::MonitorSetting());  // which screen (all six, Core of Light #75)
  page.settings.push_back(
      {"resolution", "Window size", "Fenstergr\xC3\xB6\xC3\x9F" "e",
       "The window's size outside fullscreen, and the picture size the game works with.\n"
       "Wider than 16:9 (ultrawide): shows more to the sides.",
       "Die Gr\xC3\xB6\xC3\x9F" "e des Fensters au\xC3\x9F" "erhalb des Vollbilds, zugleich die "
       "Bildgr\xC3\xB6\xC3\x9F" "e, mit der das Spiel arbeitet.\n"
       "Breiter als 16:9 (Ultrawide): zeigt an den Seiten mehr.",
       {{"", "Automatic", "Automatisch"},
        {"1280x720", "1280x720", "1280x720"},
        {"1920x1080", "1920x1080", "1920x1080"},
        {"2560x1080", "2560x1080 (21:9)", "2560x1080 (21:9)"},
        {"2560x1440", "2560x1440", "2560x1440"},
        {"3440x1440", "3440x1440 (21:9)", "3440x1440 (21:9)"},
        {"3840x1600", "3840x1600 (24:10)", "3840x1600 (24:10)"},
        {"3840x2160", "3840x2160", "3840x2160"},
        {"5120x1440", "5120x1440 (32:9)", "5120x1440 (32:9)"}}});
  page.settings.push_back(
      {"ultrawide_hud", "HUD on ultrawide", "HUD bei Ultrawide",
       "For windows wider than 16:9 (ultrawide).\n"
       "On: in the levels the HUD, the dialogue box and the pause menu sit in the middle 16:9 of "
       "the window, in their own proportions (the title and the loading screens stay stretched).\n"
       "Off: stretched to the window's width.",
       "F\xC3\xBCr Fenster breiter als 16:9 (Ultrawide).\n"
       "An: in den Levels sitzen HUD, Dialogfenster und Pausenmen\xC3\xBC in der Mitte des Fensters in "
       "16:9, in ihren eigenen Proportionen (Titel und Ladebildschirme bleiben gestreckt).\n"
       "Aus: auf die Fensterbreite gestreckt."});
  // For the few who need them: how the game is drawn, and on what.
  page.settings.push_back(
      {"render_target_path_d3d12", "Render path", "Renderpfad",
       "How the Xbox 360's graphics memory is emulated.\n"
       "Automatic: Fast, but Exact on Intel graphics older than Arc (UHD, Iris), where Fast "
       "draws wrong textures.\n"
       "Fast (RTV): the most frames.\n"
       "Exact (ROV): bit for bit, about a third fewer frames.",
       "Wie der Grafikspeicher der Xbox 360 nachgebildet wird.\n"
       "Automatisch: Schnell, aber Genau auf Intel-Grafik vor Arc (UHD, Iris), wo Schnell "
       "falsche Texturen zeichnet.\n"
       "Schnell (RTV): die meisten Bilder.\n"
       "Genau (ROV): Bit f\xC3\xBCr Bit, rund ein Drittel weniger Bilder.",
       // "auto" (or nothing set): the SDK picks (render_target_cache.cpp); older settings files said "rtv"
       // and get "auto" once (skylanders-portal settings_schema.h: UpdateOldSettings, Core of Light #240).
       {{"auto", "Automatic", "Automatisch"},
        {"rtv", "Fast (RTV)", "Schnell (RTV)"},
        {"rov", "Exact (ROV)", "Genau (ROV)"}}});
  page.settings.push_back(
      {"d3d12_adapter", "Graphics card", "Grafikkarte",
       "Which graphics card draws the game, for PCs with more than one.",
       "Welche Grafikkarte das Spiel darstellt, f\xC3\xBCr PCs mit mehreren Grafikkarten.",
       {{"-1", "Automatic", "Automatisch"}, {"0", "GPU 1", "GPU 1"}, {"1", "GPU 2", "GPU 2"}}});
  page.settings.push_back(
      {"gpu_backend", "Graphics interface", "Grafikschnittstelle",
       "How the game talks to the graphics card.\n"
       "D3D12: the tested one, and the only one with the render path above.\n"
       "Vulkan: just as fast, to try if D3D12 causes trouble (crashes, graphics errors).\n"
       "Native Vulkan (experimental): a different renderer, faster on weak graphics cards and "
       "handhelds. Not every effect may be right yet, and it has no PlayStation button pictures.",
       "Wie das Spiel mit der Grafikkarte spricht.\n"
       "D3D12: getestet, und nur damit gibt es den Renderpfad von oben.\n"
       "Vulkan: genauso schnell, zum Ausprobieren, falls D3D12 Probleme macht (Abst\xC3\xBCrze, "
       "Grafikfehler).\n"
       "Natives Vulkan (experimentell): ein anderer Renderer, schneller auf schwachen Grafikkarten "
       "und Handhelds. Vielleicht stimmt noch nicht jeder Effekt, und PlayStation-Tastenbilder "
       "gibt es damit nicht.",
       {{"any", "Automatic (D3D12)", "Automatisch (D3D12)"}, {"d3d12", "D3D12", "D3D12"},
        {"vulkan", "Vulkan", "Vulkan"},
        {"native", "Native Vulkan (experimental)", "Natives Vulkan (experimentell)"}}});
  return page;
}

SettingsPage FrameRatePage() {
  SettingsPage page{"Frame rate", "Bildrate", {}};
  // The game swaps with presentation interval 1; its 30 FPS come from the emulated vblank, which
  // the SDK runs at 30 Hz without a limit (and a frame that misses a 60 Hz vblank waits for the
  // next). With a higher limit it runs as fast as the PC allows: 50-91 FPS in Chapter 1 here
  // (1080p, scale 2), the opening cutscenes take the same time (72.6 s at 30 FPS, 71.5 s), and
  // walking covers the same ground. docs/STATUS.md, 2026-10-20. The portal screen's light and
  // sparks step once per frame (#26), but the owner's video of the console shows that screen as
  // fast; at 60 the owner found the bounce pads and coins as in Xbox 360 videos (2026-10-21), so
  // 60 is the default (app header).
  page.settings.push_back(
      {"frame_rate_limit", "Frame rate limit", "Bildraten-Limit",
       "The game was made for 30 FPS and keeps its normal speed at higher rates.\n"
       "Best: your screen's refresh rate. If your PC can't reach it, the game simply runs as "
       "fast as it can.\n"
       "\n"
       "A few effects (the shine over \"Press Start\", the portal screen's light) run faster "
       "above 30.",
       "Das Spiel ist f\xC3\xBCr 30 FPS gemacht und l\xC3\xA4uft auch mit mehr FPS normal schnell.\n"
       "Am besten: die Bildwiederholrate deines Bildschirms. Schafft dein PC das nicht, l\xC3\xA4uft "
       "das Spiel einfach so schnell, wie er kann.\n"
       "\n"
       "Einige Effekte (der Glanz \xC3\xBC" "ber \xE2\x80\x9E" "Dr\xC3\xBC" "cke Start\xE2\x80\x9C, das Licht am Portal-Bildschirm) laufen "
       "\xC3\xBC" "ber 30 schneller.",
       {{"30", "30 (as on the console)", "30 (wie auf der Konsole)"},
        {"60", "60", "60"},
        {"120", "120", "120"},
        {"144", "144", "144"},
        {"165", "165", "165"},
        {"200", "200", "200"},
        {"240", "240", "240"}}});
  page.settings.push_back({"vsync", "VSync", "VSync",
                           "Waits for the screen before showing a frame.\n"
                           "On: the picture never tears in two when the camera moves.\n"
                           "Off: reacts a tiny bit faster but may tear; with a FreeSync or G-Sync screen it follows "
                           "the game's frame rate instead.",
                           "Wartet vor jedem Bild auf den Bildschirm.\n"
                           "An: Das Bild rei\xC3\x9Ft bei Kamerabewegungen nie in zwei Teile.\n"
                           "Aus: reagiert minimal schneller, kann aber rei\xC3\x9F" "en; mit einem FreeSync- "
                           "oder G-Sync-Bildschirm folgt er dann der Bildrate des Spiels."});
  skylanders::AddFrameRateDisplay(page);
  return page;
}

SettingsPage GamePage() {
  SettingsPage page{"Game", "Spiel", {}};
  // The disc has text and voices in ten languages (text\<lang>, audio\<lang>); the five here
  // are the Xbox 360 language ids the SDK knows. English and German checked in game (menus,
  // subtitles, voices). "auto" follows the Windows display language.
  Setting language{"language", "Language", "Sprache",
                   "Text and voices.\n"
                   "Automatic: the language of Windows, if the game has it.",
                   "Texte und Stimmen.\n"
                   "Automatisch: die Sprache von Windows, wenn das Spiel sie hat.",
                   {{"auto", "Automatic", "Automatisch"},
                    {"english", "English", "English"},
                    {"german", "Deutsch", "Deutsch"},
                    {"french", "Fran\xC3\xA7" "ais", "Fran\xC3\xA7" "ais"},
                    {"spanish", "Espa\xC3\xB1ol", "Espa\xC3\xB1ol"},
                    {"italian", "Italiano", "Italiano"}}};
  // Dutch (CoL #68) and the Nordic four (SSA #47) through the country, not a language id, and only
  // when the disc has them (localization.cpp).
  static const std::pair<const char*, const char*> kByCountry[] = {
      {"dutch", "Nederlands"}, {"swedish", "Svenska"}, {"norwegian", "Norsk"},
      {"danish", "Dansk"},     {"finnish", "Suomi"}};
  for (const auto& [name, label] : kByCountry) {
    if (ssarecomp::DiscHasCountryLanguage(name)) language.options.push_back({name, label, label});
  }
  language.restart = true;
  page.settings.push_back(language);
  Setting intro{"skip_intro", "Skip logo movies", "Logo-Videos \xC3\xBC" "berspringen",
                "Skips the Activision, XPEC and Toys for Bob logo videos and the legal notice at "
                "start-up.",
                "\xC3\x9C" "berspringt die Logo-Videos von Activision, XPEC und Toys for Bob und den "
                "rechtlichen Hinweis beim Start."};
  intro.restart = true;
  page.settings.push_back(intro);
  page.settings.push_back({"skip_opening_movie", "Skip the opening movie",
                           "Er\xC3\xB6" "ffnungsfilm \xC3\xBC" "berspringen",
                           "Skips the movie at the start of a new game (Eon, about a minute).",
                           "\xC3\x9C" "berspringt den Film beim Start eines neuen Spiels (Eon, etwa "
                           "eine Minute)."});
  // hooks/skip_talks_hook.cpp: the levels' talks and cutscenes made skippable when a level loads.
  page.settings.push_back({"skip_talks", "Let B skip every talk",
                           "Gespr\xC3\xA4" "che mit B \xC3\xBC" "berspringbar",
                           "B skips every talk and cutscene in the levels, also the ones the game "
                           "doesn't let you skip. From the next level on.",
                           "B \xC3\xBC" "berspringt jedes Gespr\xC3\xA4" "ch und jede Zwischensequenz in "
                           "den Leveln, auch die, die das Spiel sonst nicht \xC3\xBC" "berspringen "
                           "l\xC3\xA4" "sst. Ab dem n\xC3\xA4" "chsten Level."});
  page.settings.push_back(skylanders::MovieSkipSetting());
  page.settings.push_back(skylanders::AchievementsSetting());
  page.settings.push_back(skylanders::DiscordPresenceSetting());
  // Spiel beenden / neu starten: a controller alone can't press Alt+F4.
  skylanders::AddQuitSettings(page);
  return page;
}

SettingsPage PortalPage() {
  SettingsPage page{"Portal", "Portal", {}};
  Setting mode{"portal_mode", "Portal used", "Benutztes Portal",
               "Where the figures come from.\n"
               "Automatic: the portal menu (Xbox button) puts figures on, and a real Portal of "
               "Power works as soon as it's plugged in, for the figures you have and the ones you "
               "don't.\n"
               "Virtual: only the menu; a real portal is ignored.\n"
               "USB only: just the real portal.\n"
               "None: no portal at all.\n"
               "\n"
               "Real figures are backed up in figures\\real before the game writes to them.",
               "Woher die Figuren kommen.\n"
               "Automatisch: Das Portal-Men\xC3\xBC (Xbox-Taste) stellt Figuren auf, und ein echtes "
               "Portal of Power geht, sobald es eingesteckt ist, f\xC3\xBCr die Figuren, die du hast, "
               "und die, die du nicht hast.\n"
               "Virtuell: nur das Men\xC3\xBC; ein echtes Portal wird nicht benutzt.\n"
               "Nur USB: nur das echte Portal.\n"
               "Keins: gar kein Portal.\n"
               "\n"
               "Echte Figuren werden in figures\\real gesichert, bevor das Spiel auf sie schreibt.",
               {{"hybrid", "Automatic (menu + real portal)", "Automatisch (Men\xC3\xBC + echtes Portal)"},
                {"software", "Virtual (menu only)", "Virtuell (nur Men\xC3\xBC)"},
                {"usb", "Real USB portal only", "Nur echtes USB-Portal"},
                {"none", "None", "Keins"}}};
  mode.restart = true;
  page.settings.push_back(mode);
  page.settings.push_back(
      {"portal_menu_auto_open", "Menu opens by itself", "Men\xC3\xBC \xC3\xB6" "ffnet sich selbst",
       "When the game asks for a Skylander, the portal menu comes up for that player.",
       "Wenn das Spiel nach einem Skylander fragt, \xC3\xB6" "ffnet sich das Portal-Men\xC3\xBC "
       "f\xC3\xBCr diesen Spieler."});
  page.settings.push_back(
      {"portal_menu_take_off", "Take the Skylander off", "Skylander abnehmen",
       "What opening the portal menu during play does.\n"
       "Off: your Skylander stays on and the game pauses.\n"
       "On: your Skylander comes off, as if you lifted the toy, and the game shows its own portal screen. "
       "Closing the menu puts it back on.",
       "Was beim \xC3\x96" "ffnen des Portal-Men\xC3\xBCs im Spiel passiert.\n"
       "Aus: Dein Skylander bleibt auf dem Portal und das Spiel pausiert.\n"
       "Ein: Dein Skylander kommt herunter, als h\xC3\xA4ttest du die Figur abgenommen, und das Spiel zeigt "
       "seinen eigenen Portal-Bildschirm. Beim Schlie\xC3\x9F" "en des Men\xC3\xBCs kommt er wieder drauf."});
  page.settings.push_back(
      {"portal_menu_classic", "Classic menus", "Klassische Men\xC3\xBCs",
       "How the portal menu, these settings and the other menus on F4 look.\n"
       "Off: in the portal menu a column per element, and the chosen Skylander stands in a stone portal.\n"
       "On: the earlier look, framed cards with names, one element at a time.",
       "Wie das Portal-Men\xC3\xBC, diese Einstellungen und die anderen Men\xC3\xBCs unter F4 aussehen.\n"
       "Aus: im Portal-Men\xC3\xBC eine Spalte je Element, der gew\xC3\xA4hlte Skylander steht in einem Steinportal.\n"
       "Ein: die fr\xC3\xBChere Ansicht, gerahmte Karten mit Namen, ein Element nach dem anderen."});
  page.settings.push_back(
      {"portal_menu_animations", "Menu animations", "Men\xC3\xBC-Animationen",
       "The moving light of the portal in the portal menu.\n"
       "Off: it stands still. The menu costs next to no speed either way.",
       "Das bewegte Licht des Portals im Portal-Men\xC3\xBC.\n"
       "Aus: Es steht still. Das Men\xC3\xBC kostet so oder so kaum Leistung."});
  page.settings.push_back(
      {"portal_menu_owned_only", "Only my figures", "Nur eigene Figuren",
       "The portal menu lists only the figures you have a figure file for, in "
       "Documents\\Skylanders\\Figures (for example dumps of your own toys).\n"
       "Off: every Skylander of the game.",
       "Das Portal-Men\xC3\xBC zeigt nur die Figuren, f\xC3\xBCr die du eine Figurendatei hast, in "
       "Dokumente\\Skylanders\\Figures (zum Beispiel Dumps deiner eigenen Figuren).\n"
       "Aus: jeder Skylander des Spiels."});
  page.settings.push_back(
      {"portal_menu_ask_version", "Ask which version", "Nach der Version fragen",
       "For a Skylander with several versions (Series 2, LightCore and so on).\n"
       "On: the portal menu asks which one goes on.\n"
       "Off: the one on the card goes on at once. That is the version you picked last, or else the highest series you have a "
       "figure file for. Y (P on the keyboard) opens the list.",
       "F\xC3\xBCr einen Skylander mit mehreren Versionen (Serie 2, LightCore und so weiter).\n"
       "Ein: Das Portal-Men\xC3\xBC fragt, welche aufs Portal soll.\n"
       "Aus: Die Version auf der Karte kommt sofort drauf. Das ist die zuletzt gew\xC3\xA4hlte, sonst die h\xC3\xB6" "chste Serie, "
       "f\xC3\xBCr die du eine Figurendatei hast. Y (P auf der Tastatur) \xC3\xB6" "ffnet die Liste."});
  page.settings.push_back(
      {"portal_menu_later_versions", "Later games' figures", "Figuren sp\xC3\xA4terer Spiele",
       "Also shows the tabs of later games, with figures of the Skylanders this game knows.\n"
       "\n"
       "Those figures are among each Skylander's versions (Y) anyway; the game plays them as its "
       "own.",
       "Zeigt auch die Reiter sp\xC3\xA4terer Spiele, mit Figuren der Skylander, die dieses Spiel "
       "kennt.\n"
       "\n"
       "Diese Figuren stehen ohnehin bei den Versionen jedes Skylanders (Y); das Spiel spielt sie "
       "wie seine eigenen."});
  return page;
}

// The menus' controller buttons. Each choice is a value of the *_buttons settings; the info
// panel shows it on the controller picture (Setting::buttons). They count for every controller and
// apply at once. The choices keep apart from each other and from the game's own use of a button
// alone (Back: Skylander stats, Start: pause), so no two menus share a chord.
Setting ButtonSetting(const char* cvar, const char* en, const char* de, const char* help_en,
                      const char* help_de, std::vector<SettingOption> options) {
  Setting s{cvar, en, de, help_en, help_de, std::move(options)};
  s.buttons = true;
  return s;
}

SettingsPage ControlsPage() {
  SettingsPage page{"Controls", "Steuerung", {}};
  Setting overview;
  overview.en = "Button overview";
  overview.de = "Tasten\xC3\xBC" "bersicht";
  overview.help_en =
      "Every menu button on the controller. The game's own buttons (jump, attacks) are shown by "
      "the game: Pause > Options > Controls.";
  overview.help_de =
      "Alle Men\xC3\xBC-Tasten am Controller. Die Tasten des Spiels selbst (Sprung, Angriffe) "
      "zeigt das Spiel: Pause > Optionen > Steuerung.";
  overview.buttons = true;
  page.settings.push_back(std::move(overview));
  page.settings.push_back(ButtonSetting(
      "portal_menu_open_buttons", "Portal menu", "Portal-Men\xC3\xBC",
      "What opens the portal menu on a controller (keyboard: F6). Applies to every controller.\n"
      "\n"
      "If the Xbox button also opens the Xbox Game Bar, turn the Game Bar off in Windows.",
      "Womit sich das Portal-Men\xC3\xBC am Controller \xC3\xB6" "ffnet (Tastatur: F6). Gilt f\xC3\xBCr jeden "
      "Controller.\n"
      "\n"
      "Wenn die Xbox-Taste auch die Xbox Game Bar \xC3\xB6" "ffnet, schalte die Game Bar in Windows aus.",
      {{"guide,back+start,hold_back", "Xbox, Back+Start, hold Back",
        "Xbox, Back+Start, Back halten"},
       {"guide", "Xbox button only", "Nur Xbox-Taste"},
       {"back+start,hold_back", "Back+Start, hold Back", "Back+Start, Back halten"},
       {"back+start", "Back+Start only", "Nur Back+Start"}}));
  page.settings.push_back(ButtonSetting(
      "portal_item_off_buttons", "Portal overview", "Portal-\xC3\x9C" "bersicht",
      "Opens the portal overview: see what is on the portal and take each figure or the magic "
      "item off on its own (keyboard: F5).",
      "\xC3\x96" "ffnet die Portal-\xC3\x9C" "bersicht: Du siehst, was auf dem Portal steht, und kannst jede Figur "
      "und das magische Objekt einzeln herunternehmen (Tastatur: F5).",
      {{"back+y", "Back+Y", "Back+Y"}, {"back+b", "Back+B", "Back+B"}, {"", "Off", "Aus"}}));
  page.settings.push_back(ButtonSetting(
      "portal_quick_swap_buttons", "Quick swap", "Schnelltausch",
      "Puts the Skylander you played before back on the portal without opening the portal menu; "
      "press it again to swap back (keyboard: F2).",
      "Stellt den Skylander, den du vorher gespielt hast, wieder aufs Portal, ohne das "
      "Portal-Men\xC3\xBC zu \xC3\xB6" "ffnen; ein zweiter Druck tauscht zur\xC3\xBC" "ck (Tastatur: F2).",
      {{"back+x", "Back+X", "Back+X"}, {"", "Off", "Aus"}}));
  skylanders::AddSwapWheelSettings(page);  // Core of Light #280
  page.settings.push_back(ButtonSetting(
      "player_menu_buttons", "Player menu", "Spieler-Men\xC3\xBC",
      "Opens the player menu: which controller plays as which player (keyboard: F9).",
      "\xC3\x96" "ffnet das Spieler-Men\xC3\xBC: welcher Controller welcher Spieler ist "
      "(Tastatur: F9).",
      {{"ls+rs", "L3+R3 (press both sticks)", "L3+R3 (beide Sticks dr\xC3\xBC" "cken)"},
       {"back+lb", "Back+LB", "Back+LB"},
       {"", "Off", "Aus"}}));
  // The player menu from here too (its buttons can be switched off).
  page.settings.push_back(skylanders::PlayerMenuSetting());
  // hooks/gather_hook.cpp (Core of Light #183): listed only with a third player, the only time it acts.
  {
    Setting gather = ButtonSetting(
        "gather_buttons", "Gather players", "Spieler sammeln",
        "Brings the other players to the one who presses it, e.g. when player 3 got left behind. Only with a "
        "third player.",
        "Holt die anderen Spieler zu dem, der es dr\xC3\xBC" "ckt, z. B. wenn Spieler 3 zur\xC3\xBC" "ckgeblieben "
        "ist. Nur mit einem dritten Spieler.",
        {{"back+ls", "Back+L3", "Back+L3"}, {"", "Off", "Aus"}});
    gather.shown_by = "extra_players";
    page.settings.push_back(std::move(gather));
  }
  page.settings.push_back(ButtonSetting(
      "settings_menu_buttons", "Settings menu", "Einstellungsmen\xC3\xBC",
      "Opens this menu (keyboard: F4). With Back+X, Quick swap has no button.", "\xC3\x96" "ffnet dieses Men\xC3\xBC (Tastatur: F4). Mit Back+X hat der Schnelltausch keine Taste.",
      {{"back+rb", "Back+RB", "Back+RB"}, {"back+x", "Back+X", "Back+X"}}));
  // No "Aus" here (it was until 2026-10-23): with it a controller could no longer open this
  // menu, nor its Erfolge or Spiel beenden.
  page.settings.push_back(
      {"mnk_mode", "Keyboard and mouse", "Tastatur und Maus",
       "Play with the keyboard as a controller.", "Mit der Tastatur als Controller spielen."});
  Setting keyboard_player{
      "keyboard_player", "Keyboard plays as", "Tastatur spielt als",
      "Which player the keyboard is. Controllers are assigned in the player menu (L3 + R3).",
      "Welcher Spieler die Tastatur ist. Controller teilst du im Spieler-Men\xC3\xBC zu (L3 + R3).",
      {{"1", "Player 1", "Spieler 1"},
       {"2", "Player 2", "Spieler 2"}}};
  keyboard_player.enabled_by = "mnk_mode";  // greyed while the keyboard is off
  page.settings.push_back(keyboard_player);
  // PlayStation or Nintendo button prompts where the game's prompt textures are known (skylanders-portal
  // button_prompts.h); nothing for a game without.
  skylanders::AddButtonPromptsSetting(page, "Spyro's Adventure");
  return page;
}

}  // namespace

// hooks/free_camera_hook.cpp (docs/free-camera.md): the free camera and the settings most worth
// changing; the rest are in the settings file only. The cvars stay in [Game] of the settings file,
// where the first versions wrote them.
SettingsPage CameraPage() {
  SettingsPage page{"Camera", "Kamera", {}};
  // A row for a free_camera_* cvar; with `options`, stepped through with left / right.
  auto add = [&page](const char* cvar, const char* en, const char* de, const char* help_en,
                     const char* help_de, std::vector<SettingOption> options = {}) {
    Setting setting{cvar, en, de, help_en, help_de, std::move(options)};
    if (std::string(cvar) != "free_camera") setting.enabled_by = "free_camera";
    page.settings.push_back(std::move(setting));
  };
  // The values as options, shown with `unit` after them.
  auto numbers = [](std::initializer_list<double> values, const char* unit) {
    std::vector<SettingOption> options;
    for (const double v : values) {
      char value[32];
      std::snprintf(value, sizeof(value), "%g", v);
      const std::string label = std::string(value) + unit;
      options.push_back({value, label, label});
    }
    return options;
  };
  add("free_camera", "Free camera", "Freie Kamera",
      "Two more cameras besides the game's own: a third-person camera behind your Skylander and "
      "one you turn yourself. LT + R3 switches between the three; LT + right stick (or the right "
      "mouse button) turns the camera. The game takes its camera back in talks and cutscenes.",
      "Zwei weitere Kameras neben der des Spiels: eine Verfolgerkamera hinter deinem Skylander und "
      "eine, die du selbst drehst. LT + R3 wechselt zwischen den dreien; LT + rechter Stick (oder "
      "die rechte Maustaste) dreht die Kamera. In Gespr\xC3\xA4" "chen und Zwischensequenzen \xC3\xBC" "bernimmt das "
      "Spiel seine Kamera wieder.");
  {
    std::vector<SettingOption> fov{{"0", "As in the game", "Wie im Spiel"}};
    for (auto& o : numbers({60, 70, 80, 90, 100, 110, 120, 130}, "\xC2\xB0")) fov.push_back(o);
    add("free_camera_fov", "Field of view", "Sichtfeld",
        "The field of view of the third-person and turned cameras (horizontal). The game's own "
        "camera keeps the game's.",
        "Das Sichtfeld der Verfolger- und der gedrehten Kamera (waagerecht). Die Kamera des Spiels "
        "beh\xC3\xA4lt das des Spiels.",
        fov);
  }
  add("free_camera_speed", "Turning speed", "Drehgeschwindigkeit",
      "How fast the right stick turns the camera.", "Wie schnell der rechte Stick die Kamera dreht.",
      numbers({0.5, 0.75, 1, 1.25, 1.5, 2}, "x"));
  add("free_camera_invert_x", "Invert left / right", "Links / rechts umkehren",
      "Right on the right stick (or the mouse) turns the camera the other way.",
      "Rechts am rechten Stick (oder der Maus) dreht die Kamera andersherum.");
  add("free_camera_invert_y", "Invert up / down", "Oben / unten umkehren",
      "Up on the right stick (or the mouse) turns the camera the other way.",
      "Oben am rechten Stick (oder der Maus) dreht die Kamera andersherum.");
  add("free_camera_mouse", "Mouse look", "Mit der Maus umsehen",
      "Holding the right mouse button, the mouse turns the camera.",
      "Mit gehaltener rechter Maustaste dreht die Maus die Kamera.");
  add("free_camera_chase_distance", "Third person: distance", "Verfolger: Abstand",
      "How far the third-person camera stays behind your Skylander.",
      "Wie weit die Verfolgerkamera hinter deinem Skylander bleibt.",
      numbers({6, 8, 10, 12, 15, 20}, ""));
  add("free_camera_chase_elevation", "Third person: angle down", "Verfolger: Blick nach unten",
      "How far the third-person camera looks down at your Skylander, in degrees.",
      "Wie steil die Verfolgerkamera auf deinen Skylander herabblickt, in Grad.",
      numbers({0, 10, 15, 20, 25, 30, 40}, "\xC2\xB0"));
  return page;
}

// Cheats (hooks/extras.cpp): while one is on, achievements don't unlock (CheatSetting).
SettingsPage ExtrasPage() {
  SettingsPage page{"Extras", "Extras", {}};
  // hooks/extra_players_hook.cpp (Core of Light #183): a third figure plays as player 3. At the top of
  // Extras, not in Game (the owner, 2026-12-13): experimental, like the extras below.
  {  // read once at the start (extra_players_hook.cpp On()): a restart applies it
    auto third = decltype(page.settings)::value_type{"extra_players", "Third player (experimental)", "Dritter Spieler (experimentell)",
                           "A third Skylander on the portal plays as player 3, with the third controller: at the screen that "
                           "says too many Skylanders, press A there. "
                           "Experimental: the parts made for two players (cannons, minigames) aren't all checked "
                           "yet.\nOff: a third figure is 'too many', as in the original.",
                           "Ein dritter Skylander auf dem Portal spielt als Spieler 3, mit dem dritten Controller: Wenn das "
                           "Spiel zu viele Skylander meldet, dort A dr\xC3\xBC" "cken. "
                           "Experimentell: Die Stellen f\xC3\xBC" "r zwei Spieler (Kanonen, Minispiele) sind noch "
                           "nicht alle gepr\xC3\xBC" "ft.\nAus: Eine dritte Figur ist 'zu viele', wie im Original."};
    third.restart = true;
    page.settings.push_back(std::move(third));
    // extra_players_hook.cpp PlayableExtras(): a fourth figure plays as player 4 (read once at the start, as above).
    auto fourth = decltype(page.settings)::value_type{"extra_players_four", "Fourth player (experimental)",
                           "Vierter Spieler (experimentell)",
                           "A fourth Skylander on the portal plays as player 4, with the fourth controller. Only "
                           "with Third player on; experimental like it. With four players the game has no room left "
                           "for a magic item or an adventure pack.\nOff: a fourth figure is 'too many'.",
                           "Ein vierter Skylander auf dem Portal spielt als Spieler 4, mit dem vierten Controller. "
                           "Nur mit Dritter Spieler; experimentell wie dieser. Mit vier Spielern hat das Spiel keinen "
                           "Platz mehr f\xC3\xBCr einen magischen Gegenstand oder ein Abenteuer-Pack.\nAus: Eine "
                           "vierte Figur ist 'zu viele'."};
    fourth.restart = true;
    fourth.shown_by = "extra_players";
    page.settings.push_back(std::move(fourth));
  }
  // The owner's wish (2026-11-03): every cheat below can be hidden (and is switched off then).
  page.settings.push_back(skylanders::ShowCheatsSetting());
  // Off: achievements unlock with cheats on too (on by default; Core of Light Discussion #79).
  page.settings.push_back(skylanders::CheatsPauseAchievementsSetting());
  page.settings.push_back(skylanders::CheatSetting(
      {"cheat_no_health_loss", "No health loss", "Keine Lebenspunkte verlieren",
       "Your Skylanders' health keeps refilling to full.",
       "Die Lebenspunkte deiner Skylander werden st\xC3\xA4ndig wieder aufgef\xC3\xBCllt."}));
  page.settings.push_back(skylanders::FullGoldCheatSetting());
  // CoL #48: src/hooks/attribute_cheats_hook.cpp, the players' damage rule.
  page.settings.push_back(skylanders::CheatSetting(
      {"cheat_always_crit", "Always crit", "Immer kritisch",
       "Every hit of your Skylanders is a critical hit.",
       "Jeder Treffer deiner Skylander ist ein kritischer Treffer."}));
  page.settings.push_back(skylanders::CheatSetting(
      {"cheat_elemental_power", "Elemental power everywhere", "Elementarkraft \xC3\xBC" "berall",
       "Your Skylanders get their element's bonus in every area, as if each area were theirs.",
       "Deine Skylander bekommen den Bonus ihres Elements in jedem Gebiet, als w\xC3\xA4re jedes "
       "Gebiet ihres."}));
  // CoL #48: src/hooks/multiplier_cheats_hook.cpp, the gold and XP gain functions.
  page.settings.push_back(skylanders::GoldMultiplierCheatSetting());
  page.settings.push_back(skylanders::XpMultiplierCheatSetting());
  // CoL #138: src/hooks/unused_lines_hook.cpp, Gill Grunt's hose start states. Not a cheat (achievements stay on).
  page.settings.push_back({"unused_voice_lines", "Unused voice lines", "Ungenutzte Sprachzeilen",
                           "Gill Grunt's hose starts with the animation, valve sound and voice line his files have "
                           "for it, which the game never plays. From the next level on.",
                           "Gill Grunts Wasserschlauch startet mit der Animation, dem Ventil und der Sprachzeile, "
                           "die seine Dateien daf\xC3\xBCr haben, die das Spiel aber nie abspielt. Ab dem "
                           "n\xC3\xA4" "chsten Level."});
  return page;
}

std::vector<SettingsPage> BuildSettingsPages(std::function<void()> open_all_settings) {
  std::vector<SettingsPage> pages = {GraphicsPage(), FrameRatePage(), GamePage(), CameraPage(),
                                     PortalPage(), ControlsPage(), ExtrasPage(), skylanders::ModsPage("ssa")};
  SettingsPage advanced{"Advanced", "Erweitert", {}};
  Setting all;
  all.en = "All settings (for developers)";
  all.de = "Alle Einstellungen (f\xC3\xBCr Entwickler)";
  all.help_en =
      "The SDK's full list of every setting (F11). Its \"Save to config\" button rewrites the "
      "whole settings file and drops its comments; this menu saves only what you change.";
  all.help_de =
      "Die vollst\xC3\xA4ndige Liste aller Einstellungen des SDK (F11). Sein \"Save to config\" "
      "schreibt die ganze Einstellungsdatei neu und verwirft ihre Kommentare; dieses Men\xC3\xBC "
      "speichert nur, was du \xC3\xA4nderst.";
  all.action = std::move(open_all_settings);
  advanced.settings.push_back(std::move(all));
  pages.push_back(std::move(advanced));
  return pages;
}

}  // namespace ssarecomp
