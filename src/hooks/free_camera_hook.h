// Free camera (free_camera, off by default): third-person and turned cameras; and the photo mode's camera
// (skylanders-portal photo_mode.h). Both in free_camera_hook.cpp.

#pragma once

#include <cstdint>

#include <rex/ppc/context.h>

namespace rex::system {
class IInputSystem;
}

namespace ssarecomp {

// Remembers the input system the hook reads the right stick from. Call once the runtime exists.
void InstallFreeCamera(rex::system::IInputSystem* input_system);

// At the start of the game's per-frame update (where_hook.cpp): puts the game camera's own
// transform back before its camera logic runs.
void FreeCameraFrameStart(uint8_t* base);

// Whether the photo mode can open now: a level or the hub plays, with player 1 in it, his controls his, and the game
// shows its HUD (no talk, cutscene, pause menu, portal screen or load). UI thread; only reads.
bool PhotoModeCanOpen();

}  // namespace ssarecomp

// The main scene's build (sub_828578E8's wrapper): turns the game camera's transform (ctx.r4).
void FreeCameraSceneBuild(PPCContext& ctx, uint8_t* base);
