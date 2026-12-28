// The controller's rumble lasts as long above 60 FPS as at 60.
//
// Each pad object (252 bytes, four from 0x82BC8DE8) has its rumble at +188: +0 on, +4 its time, then for each of the two motors
// strength, duration and fade (+8 and +20). sub_82853F40 works out the two strengths, hands them to XInput and adds 1/60 s to the
// time. sub_82854A20, a pad's update, calls it once, so once per frame: at 120 FPS a rumble was over in half the time, at 240 in a
// quarter. Read in the recompiled code 2026-12-28.
//
// The hook puts the real time since the pad's last step in the place of the 1/60 s, and never more than that. So at 60 FPS and
// below nothing changes, and neither does the first step of a rumble. Safe: only that time is written with it.

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>

#include <rex/ppc/context.h>

// f0 = 1/60 s, r31 = the pad's rumble.
void RumbleStepHook(PPCRegister& f0, PPCRegister& r31) {
  using Clock = std::chrono::steady_clock;
  struct Last {
    uint32_t rumble = 0;
    Clock::time_point at{};
  };
  // Per thread, so nothing has to be locked: a pad's first step on another thread is a whole one.
  static thread_local Last pads[4];
  static thread_local size_t next = 0;
  const auto now = Clock::now();
  for (Last& pad : pads) {
    if (pad.rumble != r31.u32) continue;
    const double seconds = std::chrono::duration<double>(now - pad.at).count();
    pad.at = now;
    f0.f64 = std::min(f0.f64, seconds);
    return;
  }
  pads[next] = {r31.u32, now};
  next = (next + 1) % std::size(pads);
}
