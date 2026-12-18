// aa_audio_fifo: Android Auto media sound -> the FIFO that nbt_a2i_play reads (NBT_AA_AUDIO_FIFO set by native_service).
// Part of oneplus_native. (usb-sound uses aa_audio.cpp instead.)
#include "aa_audio_fifo.hpp"
#include <sys/select.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <deque>
#include <vector>
#include "nbt_common.h"

namespace {

// Media sound over USB (NBT_AA_AUDIO_FIFO set by native_service, 2026-11-11): the PCM of every started 48 kHz stereo
// stream goes into the FIFO that nbt_a2i_play reads. Never blocks the session thread: what does not fit is dropped.
uint32_t g_audio_rate[256], g_audio_channels[256];
int g_audio_fd = -1;
unsigned long long g_audio_bytes, g_audio_lost;
pthread_mutex_t g_audio_m = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_audio_cv = PTHREAD_COND_INITIALIZER;
std::deque<std::vector<uint8_t> > g_audio_q;
volatile bool g_audio_stop = false;

void audio_state(uint8_t channel, bool started, uint32_t rate, uint32_t channels, void*)
{
    g_audio_rate[channel] = started ? rate : 0;
    g_audio_channels[channel] = started ? channels : 0;
    printf("AA_AUDIO channel %u %s rate=%u channels=%u (so far %llu bytes played, %llu dropped)\n", (unsigned)channel,
           started ? "started" : "stopped", (unsigned)rate, (unsigned)channels, g_audio_bytes, g_audio_lost);
}

void audio_frame(uint8_t channel, const uint8_t* pcm, size_t n, uint64_t, void*)
{
    // channel 9 is the media sink; it also counts when no stream start was reported for it
    const bool media = (g_audio_rate[channel] == 48000 && g_audio_channels[channel] == 2) ||
                       (channel == 9 && !g_audio_rate[channel]);
    if (!media || !n)
        return;
    // The session thread only queues the packet (car 2026-11-11: waiting for a full FIFO here held up the session, the
    // phone throttled the video and the session ended right when the music started; a single non-blocking write lost
    // most of every 8 KB packet, because the FIFO is smaller than that, and the sound was badly distorted).
    pthread_mutex_lock(&g_audio_m);
    if (g_audio_q.size() >= 48) { // about 2 s: the player is not taking the sound
        g_audio_lost += g_audio_q.front().size();
        g_audio_q.pop_front();
    }
    g_audio_q.push_back(std::vector<uint8_t>(pcm, pcm + (n & ~(size_t)3)));
    pthread_cond_signal(&g_audio_cv);
    pthread_mutex_unlock(&g_audio_m);
}

// own thread: sound queue -> FIFO of nbt_a2i_play, every packet completely
void* audio_writer(void*)
{
    for (;;) {
        pthread_mutex_lock(&g_audio_m);
        while (g_audio_q.empty() && !g_audio_stop)
            pthread_cond_wait(&g_audio_cv, &g_audio_m);
        if (g_audio_stop) {
            pthread_mutex_unlock(&g_audio_m);
            return 0;
        }
        std::vector<uint8_t> item;
        item.swap(g_audio_q.front());
        g_audio_q.pop_front();
        pthread_mutex_unlock(&g_audio_m);
        if (g_audio_fd < 0) {
            const char* path = getenv("NBT_AA_AUDIO_FIFO");
            g_audio_fd = path ? open(path, O_WRONLY | O_NONBLOCK) : -1;
            if (g_audio_fd < 0) {
                g_audio_lost += item.size();
                continue;
            }
        }
        size_t off = 0;
        const long long give_up = nbt_now_ms() + 1000;
        while (off < item.size() && !g_audio_stop) {
            ssize_t k = write(g_audio_fd, &item[off], item.size() - off);
            if (k > 0) {
                off += (size_t)k;
                continue;
            }
            if (k < 0 && errno == EINTR)
                continue;
            if (k < 0 && errno == EAGAIN && nbt_now_ms() < give_up) {
                fd_set set;
                FD_ZERO(&set);
                FD_SET(g_audio_fd, &set);
                timeval t = {0, 20000};
                select(g_audio_fd + 1, 0, &set, 0, &t);
                continue;
            }
            // the player is gone or stuck: start again with the next packet (whole sample frames are kept by padding)
            if (off & 3) {
                static const uint8_t zero[4] = {0, 0, 0, 0};
                ssize_t r = write(g_audio_fd, zero, 4 - (off & 3));
                (void)r;
            }
            if (k < 0 && errno != EAGAIN) {
                close(g_audio_fd);
                g_audio_fd = -1;
            }
            break;
        }
        g_audio_bytes += off;
        g_audio_lost += item.size() - off;
    }
}

} // namespace

namespace aa_audio_fifo {

bool start(nbt::AASession& session)
{
    pthread_t audio_thread;
    g_audio_stop = false;
    if (pthread_create(&audio_thread, 0, audio_writer, 0))
        return false;
    pthread_detach(audio_thread);
    session.setAudioStateCallback(audio_state, 0);
    session.setAudioFrameCallback(audio_frame, 0);
    return true;
}

} // namespace aa_audio_fifo
