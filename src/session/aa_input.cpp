// aa_input: iDrive controller keys from nbt_knob (input.fifo) -> Android Auto key / rotary events. Part of oneplus_native.
#include "aa_input.hpp"
#include <sys/stat.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "nbt_common.h"

namespace {

// nbt_knob writes "R <key> <delta>" (rotary) / "K <key> <0|1>" (key up/down) lines into this FIFO.
// Opened O_RDWR so the FIFO never reports EOF when nbt_knob is not running. Only the keys declared on input channel 7
// are accepted: HOME 3, BACK 4, CALL 5, DPAD 19..23, SEARCH 84, ROTARY 65536, MEDIA 65537, NAVIGATION 65538.
const char* const kInputFifo = NBT_RUNTIME_DIR "/input.fifo";

// Media keys (2026-11-12, steering wheel / skip): PLAY_PAUSE 85, NEXT 87, PREVIOUS 88, PLAY 126, PAUSE 127. They are
// added to the declared keys with NBT_SDR_MEDIA_KEYS=1 (sdr_builder).
bool allowed_key(unsigned k)
{
    return k == 3 || k == 4 || k == 5 || (k >= 19 && k <= 23) || k == 84 || k == 85 || k == 87 || k == 88 || k == 126 ||
           k == 127 || k == 65536 || k == 65537 || k == 65538;
}

} // namespace

namespace aa_input {

int open_fifo()
{
    struct stat st;
    if (lstat(kInputFifo, &st) == 0 && S_ISFIFO(st.st_mode))
        return open(kInputFifo, O_RDWR | O_NONBLOCK);
    return -1;
}

void handle(int fd, Lines& in, nbt::AASession& session)
{
    for (;;) {
        if (in.n >= sizeof(in.b))
            in.n = 0; // overlong garbage: drop it
        ssize_t r = read(fd, in.b + in.n, sizeof(in.b) - in.n);
        if (r <= 0)
            return;
        in.n += (size_t)r;
        char* start = in.b;
        char* nl;
        while ((nl = (char*)memchr(start, '\n', in.n - (size_t)(start - in.b)))) {
            *nl = 0;
            char kind = 0;
            unsigned key = 0;
            int value = 0;
            if (sscanf(start, "%c %u %d", &kind, &key, &value) == 3 && allowed_key(key)) {
                if (kind == 'R' && key == 65536 && value >= -20 && value <= 20 && value)
                    session.postRelativeEvent(key, value);
                else if (kind == 'K' && (value == 0 || value == 1))
                    session.postKeyEvent(key, value == 1);
            }
            start = nl + 1;
        }
        size_t rest = in.n - (size_t)(start - in.b);
        memmove(in.b, start, rest);
        in.n = rest;
    }
}

} // namespace aa_input
