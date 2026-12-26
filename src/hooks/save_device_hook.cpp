// The question "where to save" could be over before it was asked, and then Spyro's Adventure plays on without saving for the
// whole session (one way into Core of Light #262).
//
// sub_82853428 opens the console's device choice on the save system's own thread: it sets the storage object's state (+0) to
// 1, "asked", clears the chosen device (+24) and calls XamShowDeviceSelectorUI, which marks the request (an XOVERLAPPED at
// +860) as running. The main thread looks at that request every frame while the state is 1 (sub_82853CA0, sub_82853530).
// Between the two the request still says what the last one ended with, "done": the main thread takes the state back to 0, the
// save thread goes on with device 0, and the game's checks before the title menu find no device. "No storage device has been
// selected. Game progress will not be saved." is all the player sees of it, once. The gap is a few instructions long, so it
// is one start in very many. Read from the code, never seen in a run.
//
// The hook marks the request as running before the state says so. XamShowDeviceSelectorUI sets the same value a moment later
// and always ends it (the SDK picks its one device and completes the request).

#include <cstdint>

#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {

constexpr uint32_t kRequest = 860;    // the storage object's XOVERLAPPED; its first word is the result
constexpr uint32_t kIoPending = 997;  // ERROR_IO_PENDING
constexpr uint32_t kSigninOpen = 5142;  // the session object's "the sign-in screen is open"

}  // namespace

// At 0x828534A8 in sub_82853428, the store of state 1; r31 is the storage object (the store itself writes to it).
void SaveDeviceAskedHook(PPCRegister& r31) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  rex::memory::store_and_swap<uint32_t>(base + r31.u32 + kRequest, kIoPending);
}

// At 0x82805F64 in sub_82805CC8, the loop that empties the queue of system notices after somebody signed in; r11 is the
// notice's value (0: the console's screen closed), r27 the session object. The game forgets here that the sign-in screen
// closed, and its title would wait for that for ever. The SDK sends the two notices apart, a long stutter can still bring
// them together.
void SigninScreenOffHook(PPCRegister& r11, PPCRegister& r27) {
  if (r11.u32 != 0) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  base[r27.u32 + kSigninOpen] = 0;
}
