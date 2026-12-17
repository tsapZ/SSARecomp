// A crash on the title screen in about one start of sixty (2026-12-17; first seen 2026-12-01): the game's text drawing
// writes into an object it has deleted.
//
// sub_8288C2C8 and sub_8288BD38 draw a line of text: a block of the small block pool's class 21 (sub_82132418, sizes 169
// to 176), a lux::IMUI built in it (sub_82903CF8 or sub_82903D60), and sub_8288AD50 to fill it with the letters. That one
// deletes the object at its end (the virtual function 0 with r4 = 1, sub_8214B990: the destructor, then the pool's
// free). Back in the caller the text's bounds, two points with the same z and w = 1, still go to the object's +80 and +96.
// For the two smaller drawings inside sub_8288AD50 (0x8288B5B0) the game does it the right way round.
//
// Mostly the freed block is nobody's and nothing happens. But any thread may ask the pool for a block of this class right
// then, lux::Objects among others (176 bytes). Such an object's two buffers at +104 and +108 become 103.2 and 1.0, and its
// destructor frees the number (a write of guest 0 in sub_828A1EC8). The object in the crash of run 42 of 60 starts held
// exactly two such points, (505.5, 112.8, 103.2, 1) and (111.0, 20.0, 103.2, 1), and was sound otherwise.
//
// The game checks the object's register for 0 before the write (it may not have got a block); the hook makes it 0 right
// before that check, at all three places. Safe: the object is gone in any case, nothing reads the bounds afterwards, and
// the register isn't used again before it is set anew.

#include <rex/ppc/context.h>

void TextBoundsAfterFree(PPCRegister& object) { object.u64 = 0; }
