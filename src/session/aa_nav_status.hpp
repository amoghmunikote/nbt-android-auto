// aa_nav_status.hpp: Android Auto navigation status (channel 10) -> /fs/ram3/nbt-aa-native/nav.state for nbt_cluster.
// Part of oneplus_native; the session (aa_video_capture.cpp) registers on_message as its navigation status callback.
#ifndef AA_NAV_STATUS_HPP
#define AA_NAV_STATUS_HPP

#include <stddef.h>
#include <stdint.h>

namespace aa_nav {

// AASession navigation status callback: one message of the channel; rewrites nav.state when something changed
void on_message(uint16_t id, const uint8_t* b, size_t len, void*);
// removes nav.state (session start and end)
void remove_file();

} // namespace aa_nav

#endif
