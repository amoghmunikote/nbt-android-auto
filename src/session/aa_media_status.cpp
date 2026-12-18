// aa_media_status: Android Auto media playback status (channel 12) -> media.state / media.cover. Part of oneplus_native.
#include "aa_media_status.hpp"
#include "aa_protobuf.hpp"
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <string>
#include "nbt_common.h"

namespace {

// What the phone plays, for the head unit's own displays (instrument cluster, later the stock media source):
//   0x8001 MediaPlaybackStatus   {1 state (1 stopped, 2 playing, 3 paused), 2 media source (app name),
//                                 3 playback position in seconds}                              about once a second
//   0x8003 MediaPlaybackMetadata {1 song, 2 artist, 3 album, 4 album art (image file bytes), 6 duration in seconds}
// media.state is rewritten atomically whenever something changes; "track" counts the song changes, "cover" is the size
// of media.cover (0 = none; the picture itself is written before the state file names it).
const char* const kMediaState = NBT_RUNTIME_DIR "/media.state";
const char* const kMediaCover = NBT_RUNTIME_DIR "/media.cover";

struct MediaInfo {
    int state;
    long long position, duration;
    std::string source, title, artist, album;
    size_t cover;
    unsigned seq, track;
    MediaInfo() : state(0), position(-1), duration(-1), cover(0), seq(0), track(0) {}
};
MediaInfo g_media;

void media_write()
{
    char buf[900];
    ++g_media.seq;
    const int n = snprintf(buf, sizeof(buf),
                           "seq=%u\ntrack=%u\nstate=%d\nposition=%lld\nduration=%lld\nsource=%s\ntitle=%s\nartist=%s\n"
                           "album=%s\ncover=%u\n",
                           g_media.seq, g_media.track, g_media.state, g_media.position, g_media.duration,
                           g_media.source.substr(0, 60).c_str(), g_media.title.substr(0, 200).c_str(),
                           g_media.artist.substr(0, 200).c_str(), g_media.album.substr(0, 200).c_str(),
                           (unsigned)g_media.cover);
    if (n <= 0 || n >= (int)sizeof(buf))
        return;
    char tmp[80];
    snprintf(tmp, sizeof(tmp), "%s.tmp", kMediaState);
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    const ssize_t w = write(fd, buf, (size_t)n);
    close(fd);
    if (w == n)
        rename(tmp, kMediaState);
}

} // namespace

namespace aa_media {

// AASession media status callback (session thread: small RAM files only, never blocks on anything else)
void on_message(uint16_t id, const uint8_t* b, size_t len, void*)
{
    long long x;
    if (!b)
        return;
    if (id == 0x8001) {
        const int state = aa_pb::integer(b, len, 1, &x) ? (int)x : 0;
        const long long position = aa_pb::integer(b, len, 3, &x) ? x : 0;
        const std::string source = aa_pb::str(b, len, 2);
        if (state == g_media.state && position == g_media.position && source == g_media.source)
            return;
        if (state != g_media.state || source != g_media.source)
            printf("[MEDIA] state %d source '%s'\n", state, source.c_str());
        g_media.state = state;
        g_media.position = position;
        g_media.source = source;
        media_write();
    } else if (id == 0x8003) {
        const std::string title = aa_pb::str(b, len, 1), artist = aa_pb::str(b, len, 2), album = aa_pb::str(b, len, 3);
        const uint8_t* art = 0;
        size_t art_len = 0;
        const bool has_art = aa_pb::field(b, len, 4, 0, &art, &art_len) == 2 && art_len > 0 && art_len <= 2 * 1024 * 1024;
        if (title != g_media.title || artist != g_media.artist || album != g_media.album)
            ++g_media.track;
        g_media.title = title;
        g_media.artist = artist;
        g_media.album = album;
        g_media.duration = aa_pb::integer(b, len, 6, &x) ? x : -1;
        g_media.cover = 0;
        if (has_art) {
            char tmp[80];
            snprintf(tmp, sizeof(tmp), "%s.tmp", kMediaCover);
            const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0) {
                const ssize_t w = write(fd, art, art_len);
                close(fd);
                if (w == (ssize_t)art_len && !rename(tmp, kMediaCover))
                    g_media.cover = art_len;
            }
        } else
            unlink(kMediaCover);
        printf("[MEDIA] track %u: '%s' - '%s' ('%s', %lld s, cover %u bytes)\n", g_media.track, artist.c_str(),
               title.c_str(), album.c_str(), g_media.duration, (unsigned)g_media.cover);
        media_write();
    }
}

void reset()
{
    g_media = MediaInfo();
    remove_files();
}

void remove_files()
{
    unlink(kMediaState);
    unlink(kMediaCover);
}

} // namespace aa_media
