// aa_audio_fifo.hpp: Android Auto media sound over USB into a FIFO (NBT_AA_AUDIO_FIFO, set by native_service,
// 2026-11-11): the PCM of every started 48 kHz stereo stream goes to nbt_a2i_play. Part of oneplus_native.
#ifndef AA_AUDIO_FIFO_HPP
#define AA_AUDIO_FIFO_HPP

#include "aa_session.hpp"

namespace aa_audio_fifo {

// starts the writer thread and registers the session's audio callbacks; false if the thread could not start
bool start(nbt::AASession& session);

} // namespace aa_audio_fifo

#endif
