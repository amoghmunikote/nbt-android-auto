// aa_input.hpp: iDrive controller input for the Android Auto session (live mode). nbt_knob writes
// "R <key> <delta>" (rotary) / "K <key> <0|1>" (key up/down) lines into /fs/ram3/nbt-aa-native/input.fifo.
// Part of oneplus_native.
#ifndef AA_INPUT_HPP
#define AA_INPUT_HPP

#include <stddef.h>
#include "aa_session.hpp"

namespace aa_input {

struct Lines {
    char b[256]; // partial line buffer
    size_t n;
    Lines() : n(0) {}
};

// the controller FIFO, opened O_RDWR | O_NONBLOCK (never EOF while nbt_knob is not running); -1 if it is missing
int open_fifo();
// reads what is there and posts the declared keys to the session
void handle(int fd, Lines& in, nbt::AASession& session);

} // namespace aa_input

#endif
