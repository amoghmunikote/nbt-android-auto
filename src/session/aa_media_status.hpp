// aa_media_status.hpp: what the phone plays (Android Auto media playback status, channel 12) ->
// /fs/ram3/nbt-aa-native/media.state and media.cover, for the head unit's own displays (instrument cluster).
// Part of oneplus_native; the session (aa_video_capture.cpp) registers on_message as its media status callback.
#ifndef AA_MEDIA_STATUS_HPP
#define AA_MEDIA_STATUS_HPP

#include <stddef.h>
#include <stdint.h>

namespace aa_media {

// AASession media status callback (session thread: small RAM files only, never blocks on anything else)
void on_message(uint16_t id, const uint8_t* b, size_t len, void*);
// forgets the last track and removes the files (session start)
void reset();
// removes media.state and media.cover (session end)
void remove_files();

} // namespace aa_media

#endif
