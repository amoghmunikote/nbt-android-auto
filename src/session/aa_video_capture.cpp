// aa_video_capture: runs one Android Auto session (the NBT-AAD core, nbt::AASession) over the phone's USB accessory link
// and takes care of what the head unit needs from it. Part of the oneplus_native program (--capture-video).
//
// Two modes:
//   capture mode (diagnostics)  H.264 frames go to <prefix>.h264 with an index <prefix>.csv; bounded by time, frame
//                               count and 8 MB.
//   live mode (the product)     NBT_AA_LIVE_FIFO is set by native_service: H.264 goes into annexb.fifo for the decoder
//                               (via a queue and a writer thread), iDrive controller keys come in from input.fifo,
//                               navigation guidance goes out to nav.state for nbt_cluster. Runs until SIGTERM.
//
// Data flow:
//   USB (transfer callback) --reader thread--> socket pair --> AASession (TLS, protocol)
//   AASession video callback --> save() --> live queue --> live_writer thread --> annexb.fifo --> fifo_http --> decoder
//   input.fifo (nbt_knob) --> aa_input::handle() --> AASession key / rotary events          (aa_input.cpp)
//   AASession navigation callback --> aa_nav::on_message() --> nav.state                    (aa_nav_status.cpp)
//   AASession media callback --> aa_media::on_message() --> media.state / media.cover        (aa_media_status.cpp)
//   AASession audio callbacks --> FIFO of nbt_a2i_play (aa_audio_fifo.cpp) or usb-sound      (aa_audio.cpp)
#include "aa_video_capture.h"
#include "aa_session.hpp"
#include "h264_sps_timing.hpp"
#include "aa_mic.hpp"
#include "aa_audio.hpp"
#include "aa_audio_fifo.hpp"
#include "aa_input.hpp"
#include "aa_media_status.hpp"
#include "aa_nav_status.hpp"
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <string>
#include <deque>
#include <vector>
#include "nbt_common.h"

namespace {

// ===== video: session thread -> queue -> writer thread -> decoder FIFO =================================================
//
// Live mode (car 2026-11-07): writing H.264 into the decoder FIFO directly from the AA session thread blocked that thread
// whenever the decoder fell behind (up to 2 s per frame). Media acks and controller keys then queued behind it (3-4 s input
// lag), the phone throttled the video and finally ended the session. Now the session thread only queues the access unit;
// a writer thread feeds the FIFO. When the queue exceeds its budget the frames are dropped up to the next IDR picture, so
// the decoder always resumes on a clean picture and the session thread never waits.
// Flow control (2026-11-12): with the video ack gate on (NBT_AA_VIDEO_GATE, set by native_service) the phone gets the ack
// for a picture only after the writer has handed it to the decoder (or dropped it), see AASession::setVideoAckGate. The
// phone then is never more than its ack window (3 pictures) ahead of the player: a player that reads slowly or stops for
// a moment pauses the phone's video instead of filling this queue, overflowing it and forcing a key frame request.
struct LiveItem {
    std::vector<uint8_t> data; // one H.264 access unit (or the codec config)
    unsigned acks;             // phone pictures it stands for: 1 for a picture, 0 for config / filler
    LiveItem() : acks(0) {}
    LiveItem(const uint8_t* p, size_t n, unsigned a) : data(p, p + n), acks(a) {}
    size_t size() const { return data.size(); }
};

struct LiveQueue {
    pthread_mutex_t m;
    pthread_cond_t cv;
    std::deque<LiveItem> items;              // H.264 access units
    size_t bytes;                            // total size of items
    bool stop, dropping;                     // dropping: skipping frames until the next IDR / config
    bool resync;                             // the decoder needs a fresh key frame: the main loop asks the phone for one
    bool reader_lost;                        // resync because the decoder was restarted (it has no codec config yet)
    unsigned dropped, drops;                 // dropped frames, number of drop runs
    unsigned reader_losses;                  // how often the decoder side of the FIFO went away (decoder restart)
    std::vector<uint8_t> config;             // last codec config (SPS/PPS): a restarted decoder needs it before the IDR
    LiveQueue() : bytes(0), stop(false), dropping(false), resync(false), reader_lost(false), dropped(0), drops(0), reader_losses(0)
    {
        pthread_mutex_init(&m, 0);
        pthread_cond_init(&cv, 0);
    }
    ~LiveQueue()
    {
        pthread_cond_destroy(&cv);
        pthread_mutex_destroy(&m);
    }
};
// Queue limit in bytes. Frames are padded to 8 KB (NBT_AA_PAD), so this is about 1.5 s of video: with the old 3 MB the
// picture could run up to 12 s behind the controller before anything was dropped (review 2026-11-11).
// 2026-11-12: 384 KB was too tight. With the navigation map moving, the queue overflowed 14 times in 20 minutes; every
// overflow costs a key frame request (the phone restarts its video: picture gone for a moment) and, because nothing was
// sent meanwhile, the player ended the stream ("stream inactive") and had to be restarted: 42 restarts in that drive.
const size_t kLiveBudget = 1024 * 1024;

struct Capture {
    pthread_mutex_t mutex;
    nbt_capture_transfer transfer; // USB transfer callback from oneplus_aoa.c
    void* transport;
    int socket;      // our end of the socket pair to the session
    int data;        // capture file or live FIFO
    int index;       // capture mode: .csv index
    int error;
    size_t bytes;
    unsigned frames, configs, frame_limit;
    bool live;
    LiveQueue queue;
    nbt::AASession* session; // for the video ack gate
    Capture()
        : socket(-1), data(-1), index(-1), error(0), bytes(0), frames(0), configs(0), frame_limit(300), live(false),
          session(0)
    {
        pthread_mutex_init(&mutex, 0);
    }
    ~Capture() { pthread_mutex_destroy(&mutex); }
};

// n phone pictures have left the queue (written or dropped): their acks may go out. wake = false from the session thread
// itself (it sends the acks right after the callback returns).
void grant(Capture* c, unsigned n, bool wake)
{
    if (n && c->session)
        c->session->postVideoConsumed(n, wake);
}

// empties the queue (lock held) and returns how many phone pictures were in it
unsigned clear_items(LiveQueue& q)
{
    unsigned acks = 0;
    for (size_t i = 0; i < q.items.size(); ++i)
        acks += q.items[i].acks;
    q.items.clear();
    q.bytes = 0;
    return acks;
}

// Annex-B access unit contains an IDR slice (NAL type 5)?
bool has_idr(const uint8_t* p, size_t n)
{
    for (size_t i = 0; i + 3 < n; ++i)
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1 && (p[i + 3] & 0x1f) == 5)
            return true;
    return false;
}

// session thread: never blocks on the decoder
void live_enqueue(Capture* c, const uint8_t* p, size_t n, bool config)
{
    LiveQueue& q = c->queue;
    pthread_mutex_lock(&q.m);
    // NBT_AA_PAD (bytes, car 2026-11-07): a static Android Auto screen is only ~600 bytes per frame (~16 KB/s), so any
    // byte-sized input buffer of the decoder chain (HTTP client, demuxer) delays the picture by seconds. Each access
    // unit is padded with one H.264 filler NAL (type 12, ignored by decoders) up to this size.
    static long pad = -1;
    if (pad < 0) {
        const char* e = getenv("NBT_AA_PAD");
        pad = e ? strtol(e, 0, 10) : 0;
        if (pad < 0 || pad > 65536)
            pad = 0;
    }
    // the size the picture really takes in the queue: the budget counts the padding (mbalous, fix/padded-video-queue-budget)
    const size_t padded_size = !config && pad > 0 && n + 6 < (size_t)pad ? (size_t)pad : n;
    const bool restart = config || has_idr(p, n);
    if (config)
        q.config.assign(p, p + n);
    const unsigned acks = config ? 0u : 1u;
    if (q.dropping && !restart) {
        ++q.dropped;
        pthread_mutex_unlock(&q.m);
        grant(c, acks, false);
        return;
    }
    // first key frame after the decoder was restarted: it has never seen the codec config, so that goes first
    if (q.resync && !config && !q.config.empty()) {
        q.items.push_back(LiveItem(&q.config[0], q.config.size(), 0));
        q.bytes += q.config.size();
    }
    if (restart)
        q.resync = q.reader_lost = false;
    if (q.bytes + padded_size > kLiveBudget) {
        if (!restart) {
            if (!q.dropping)
                printf("AA_LIVE_OVERFLOW queue full (%u bytes): dropping until the next key frame\n", (unsigned)q.bytes);
            q.dropping = true;
            q.resync = true; // the phone only sends a key frame when asked
            ++q.drops;
            ++q.dropped;
            pthread_mutex_unlock(&q.m);
            grant(c, acks, false);
            return;
        }
        // a fresh IDR/config does not fit: throw away the old backlog, the decoder restarts on this picture
        unsigned freed = 0;
        while (!q.items.empty() && q.bytes + padded_size > kLiveBudget) {
            q.bytes -= q.items.front().size();
            freed += q.items.front().acks;
            q.items.pop_front();
            ++q.dropped;
        }
        grant(c, freed, false);
    }
    q.dropping = false;
    q.items.push_back(LiveItem(p, n, acks));
    if (padded_size != n) {
        std::vector<uint8_t>& v = q.items.back().data;
        const size_t fill = (size_t)pad - n - 6;
        static const uint8_t head[5] = {0, 0, 0, 1, 0x0c}; // start code + NAL header type 12 (filler data)
        v.insert(v.end(), head, head + 5);
        v.insert(v.end(), fill, (uint8_t)0xff);
        v.push_back(0x80); // rbsp trailing bits
    }
    // Input lag (2026-11-11): a decoder that reads a raw H.264 stream only knows that a picture is complete when the next
    // one begins. The phone sends pictures only while the screen changes, so the LAST picture of every change (the one
    // that shows what a turn or push did) waited in the decoder until something else moved. An access unit delimiter
    // (NAL type 9) right behind each picture tells the decoder at once that it is complete. NBT_AA_AUD=0 switches it off.
    static int aud = -1;
    if (aud < 0) {
        const char* e = getenv("NBT_AA_AUD");
        aud = !(e && e[0] == '0');
    }
    if (!config && aud) {
        static const uint8_t delimiter[6] = {0, 0, 0, 1, 0x09, 0xf0};
        std::vector<uint8_t>& v = q.items.back().data;
        v.insert(v.end(), delimiter, delimiter + 6);
    }
    q.bytes += q.items.back().size();
    pthread_cond_signal(&q.cv);
    pthread_mutex_unlock(&q.m);
}

long long now_ms();

// write everything; a non-blocking descriptor may stay full for at most 2 s
bool write_all(int fd, const unsigned char* p, size_t n)
{
    long long deadline = 0;
    while (n) {
        ssize_t k = write(fd, p, n);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0 && errno == EAGAIN) {
            if (!deadline)
                deadline = now_ms() + 2000;
            if (now_ms() >= deadline)
                return false;
            fd_set set;
            FD_ZERO(&set);
            FD_SET(fd, &set);
            timeval t = {0, 100000};
            if (select(fd + 1, 0, &set, 0, &t) < 0 && errno != EINTR)
                return false;
            continue;
        }
        if (k <= 0)
            return false;
        p += k;
        n -= k;
    }
    return true;
}

// one H.264 access unit (or codec config) from the session
void save(Capture* c, const uint8_t* p, size_t n, uint64_t pts, bool config)
{
    pthread_mutex_lock(&c->mutex);
    if (!c->error && c->frames < c->frame_limit) {
        const bool annexb = n >= 4 && p[0] == 0 && p[1] == 0 && (p[2] == 1 || (p[2] == 0 && p[3] == 1));
        if (!annexb || n > 2 * 1024 * 1024 || (!c->live && n > 8 * 1024 * 1024 - c->bytes))
            c->error = 1;
        else {
            char row[160];
            int k = snprintf(row, sizeof(row), "%s,%u,%llu,%u,%u\n", config ? "config" : "frame", c->frames,
                             (unsigned long long)pts, (unsigned)c->bytes, (unsigned)n);
            if (c->live)
                live_enqueue(c, p, n, config);
            else if (!write_all(c->data, p, n) || (c->index >= 0 && !write_all(c->index, (const unsigned char*)row, k)))
                c->error = 1;
            else {
                c->bytes += n;
                if (config)
                    ++c->configs;
                else
                    ++c->frames;
            }
        }
    }
    pthread_mutex_unlock(&c->mutex);
}

// AASession video frame callback
void video(uint32_t, const uint8_t* p, size_t n, uint64_t pts, void* v)
{
    save((Capture*)v, p, n, pts, false);
}

// The phone asked for the screen back (car 2026-11-10: the "exit to car" icon in the Android Auto rail, picked with the
// controller): it stops the video, our decoder ran dry ("stream inactive"), the service ended the session and the phone
// refused the reconnect - the "connected but nothing works" drop-out. This head unit has no native screen to hand back
// to (MENU leaves Android Auto), so the projection is given back to the phone half a second later and AA simply goes on.
volatile long long g_refocus_at = 0; // monotonic ms at which to send video focus PROJECTED again (0 = nothing pending)

void focus_request(bool projected, uint32_t reason, void*)
{
    if (projected)
        return;
    printf("AA_FOCUS phone asked for the native screen (reason %u): giving the projection back in 0.5 s\n",
           (unsigned)reason);
    // Ask nbt_knob to press MENU in the HMI, so the car's main menu opens instead of Android Auto restarting.
    int mfd = open(NBT_RAM_MENU, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (mfd >= 0)
        close(mfd);
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    g_refocus_at = (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000 + 500;
}


// AASession codec config callback (SPS/PPS)
// NBT_AA_SPS_FPS > 0 writes that frame rate into the SPS (h264_sps_timing.hpp). OFF by default: car 2026-11-12 with
// 60 fps the player kept a 3.9 MB video queue ("NmeGraph video 3.9 MB") = ~10 s delay. The frame rate is limited with
// paced video acks in the session instead (NBT_AA_VIDEO_FPS).
void config(const uint8_t* p, size_t n, void* v)
{
    Capture* c = (Capture*)v;
    static long fps = -1;
    if (fps < 0) {
        const char* e = getenv("NBT_AA_SPS_FPS");
        fps = e ? strtol(e, 0, 10) : 0;
        if (fps < 0 || fps > 240)
            fps = 0;
    }
    if (c->live && fps > 0) {
        bool changed = false;
        const std::vector<uint8_t> patched = nbt_sps::annexb_with_timing(p, n, (unsigned)fps, changed);
        static bool told = false;
        if (!told) {
            told = true;
            printf("AA_SPS %s (%u -> %u bytes)\n", changed ? "timing info added" : "left as it is", (unsigned)n,
                   (unsigned)patched.size());
        }
        if (changed && !patched.empty()) {
            save(c, &patched[0], patched.size(), 0, true);
            return;
        }
    }
    save(c, p, n, 0, true);
}

// reader thread: USB -> socket pair (the session reads the other end)
void* reader(void* v)
{
    Capture* c = (Capture*)v;
    unsigned char b[65536];
    long long last = 0;   // the phone pings once a second: a longer pause is a stall (logged, this thread only; valinet)
    for (;;) {
        unsigned n = sizeof(b);
        if (!c->transfer(c->transport, 1, b, &n) || !n || n > sizeof(b) || !write_all(c->socket, b, n))
            break;
        const long long t = now_ms();
        if (last && t - last >= 1500)
            printf("AA_USB_PAUSE %lld ms without data from the phone, then %u bytes\n", t - last, n);
        last = t;
    }
    shutdown(c->socket, SHUT_RDWR);
    return 0;
}

long long now_ms()
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return -1;
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// live mode writer: queue -> decoder FIFO. Waits as long as the decoder needs (the queue absorbs it), stops on a hard error.
void* live_writer(void* v)
{
    Capture* c = (Capture*)v;
    LiveQueue& q = c->queue;
    for (;;) {
        pthread_mutex_lock(&q.m);
        // flush_left: after the last picture of a change, three 8 KB fillers go out 30 ms apart, so that picture is
        // pushed through the byte buffers of the player's HTTP reader instead of waiting there for the next change
        static int flush_left = 0;
        bool idle = false;
        while (q.items.empty() && !q.stop && !idle) {
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            if (flush_left > 0) {
                until.tv_nsec += 30000000;
                if (until.tv_nsec >= 1000000000) {
                    until.tv_nsec -= 1000000000;
                    until.tv_sec += 1;
                }
            } else
                until.tv_sec += 1;
            idle = pthread_cond_timedwait(&q.cv, &q.m, &until) == ETIMEDOUT;
        }
        if (q.stop) {
            pthread_mutex_unlock(&q.m);
            return 0;
        }
        std::vector<uint8_t> item;
        unsigned item_acks = 0;
        if (!q.items.empty()) {
            item.swap(q.items.front().data);
            item_acks = q.items.front().acks;
            q.items.pop_front();
            q.bytes -= item.size();
            flush_left = 3;
        } else if (!q.reader_lost && !q.config.empty()) {   // also while waiting for a key frame after an overflow
            // Nothing from the phone for a second (it only sends pictures when the screen changes, and it pauses when
            // the session is busy): one filler NAL keeps the stream alive. The stock player ends a stream that is
            // silent for a few seconds ("stream inactive"), which used to end the whole session.
            static const uint8_t head[5] = {0, 0, 0, 1, 0x0c};
            item.assign(head, head + 5);
            item.insert(item.end(), flush_left > 0 ? 8192 : 2048, (uint8_t)0xff);
            item.push_back(0x80);
        }
        if (idle && flush_left > 0)
            --flush_left;
        pthread_mutex_unlock(&q.m);
        size_t off = 0;
        // Diagnostics (2026-11-12): how long the player did not read. A player that falls behind fills its own input
        // buffer and then stops reading; this shows it in the capture log before the chain is restarted.
        long long blocked_since = 0;
        static long long last_blocked_report = 0;
        while (off < item.size()) {
            ssize_t k = write(c->data, &item[off], item.size() - off);
            if (k > 0) {
                off += (size_t)k;
                continue;
            }
            if (k < 0 && errno == EINTR)
                continue;
            if (k < 0 && errno == EPIPE && blocked_since) {
                const int saved = errno; // printf may change it
                printf("AA_LIVE_BLOCKED %lld ms, then the reader went away\n", now_ms() - blocked_since);
                errno = saved;
            }
            if (k < 0 && errno == EAGAIN) { // FIFO full: wait for the decoder, unless we are stopping
                if (!blocked_since)
                    blocked_since = now_ms();
                pthread_mutex_lock(&q.m);
                bool stop = q.stop;
                pthread_mutex_unlock(&q.m);
                if (stop)
                    return 0;
                fd_set set;
                FD_ZERO(&set);
                FD_SET(c->data, &set);
                timeval t = {0, 100000};
                select(c->data + 1, 0, &set, 0, &t);
                continue;
            }
            if (k < 0 && errno == EPIPE) {
                // Nobody reads the FIFO: the decoder chain ended (car 2026-11-11: the stock player gave up after a
                // stall and the whole session was ended, after which the phone refused to reconnect until replugged).
                // The session stays up; native_service starts a new decoder, which needs config + key frame.
                pthread_mutex_lock(&q.m);
                const bool stop = q.stop;
                if (!q.resync)
                    ++q.reader_losses;
                const unsigned freed = clear_items(q);
                q.dropping = true;
                q.resync = true;
                q.reader_lost = true;
                pthread_mutex_unlock(&q.m);
                if (stop)
                    return 0;
                grant(c, freed, true);
                usleep(100000);
                break; // drop the rest of this access unit
            }
            pthread_mutex_lock(&c->mutex);
            c->error = 1;
            pthread_mutex_unlock(&c->mutex);
            printf("AA_LIVE_WRITER_FAILED errno=%d\n", errno);
            return 0;
        }
        grant(c, item_acks, true); // written or given up: either way the phone may send the next picture
        if (blocked_since && off >= item.size()) {
            const long long waited = now_ms() - blocked_since;
            if (waited >= 500 && now_ms() - last_blocked_report >= 5000) {
                last_blocked_report = now_ms();
                printf("AA_LIVE_BLOCKED %lld ms (player did not read)\n", waited);
            }
        }
    }
}

// SIGUSR1 from native_service: a new decoder is connected, start the stream again with config + key frame
volatile sig_atomic_t g_force_resync = 0;

void force_resync(int)
{
    g_force_resync = 1;
}

volatile sig_atomic_t live_stop = 0;

void stop_live(int)
{
    live_stop = 1;
}

// Car day/night for Android Auto's night mode (dark maps at night; ported from valinet's fork). This NBT has no day/night
// car data property, so the headlights stand in: the HMI plugin writes CDS controls.headlights to this file as
// '{"headlights":N}'; 0 = day, anything else = night. Returns 1 night, 0 day, -1 unknown (no file, or an error answer:
// keep what the phone has).
const char* const kHeadlightsFile = NBT_RAM_HEADLIGHTS;
int car_night()
{
    char b[96];
    const int fd = open(kHeadlightsFile, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0)
        return -1;
    b[n] = 0;
    const char* p = strstr(b, "\"headlights\":");
    if (!p)
        return -1;
    p += 13;
    if (*p < '0' || *p > '9')
        return -1;
    return atoi(p) != 0 ? 1 : 0;
}


} // namespace

// ===== entry point (called by oneplus_aoa.c once the phone is in accessory mode) =======================================
//
// transfer: USB bulk transfer callback (direction 0 = to the phone, 1 = from the phone); context: its transport.
// prefix:   capture mode file prefix (must be under /fs/ram3/nbt-aa- when running as root).
// Returns 0 = session produced video, 2 = bad arguments / files, 3 = session failed.
extern "C" int nbt_video_capture_run(nbt_capture_transfer transfer, void* context, const char* prefix)
{
    if (!transfer || !prefix || !*prefix || strlen(prefix) > 200)
        return 2;
    if (geteuid() == 0 && strncmp(prefix, "/fs/ram3/nbt-aa-", sizeof("/fs/ram3/nbt-aa-") - 1))
        return 2;
    signal(SIGPIPE, SIG_IGN);
    Capture c;
    c.transfer = transfer;
    c.transport = context;
    unsigned seconds = 15;
    const char* live_fifo = getenv("NBT_AA_LIVE_FIFO");
    const char* requested = getenv("NBT_AA_CAPTURE_SECONDS");
    if (requested) {
        char* end = 0;
        long n = strtol(requested, &end, 10);
        if (!*requested || *end || n < 1 || n > 60)
            return 2;
        seconds = (unsigned)n;
        c.frame_limit = seconds * 30;
    }
    const std::string name(prefix);

    // ---- output: live FIFO (only the one native_service creates) or capture files ----
    if (live_fifo) {
        if (strcmp(live_fifo, NBT_RUNTIME_DIR "/annexb.fifo"))
            return 2;
        struct stat st;
        if (lstat(live_fifo, &st) || !S_ISFIFO(st.st_mode))
            return 2;
        c.data = open(live_fifo, O_WRONLY | O_NONBLOCK);
        if (c.data >= 0) {
            struct stat opened;
            if (fstat(c.data, &opened) || !S_ISFIFO(opened.st_mode)) {
                close(c.data);
                return 2;
            }
        }
        c.live = true;
        c.frame_limit = ~0u;
        seconds = 0;
        live_stop = 0;
        signal(SIGTERM, stop_live);
        signal(SIGINT, stop_live);
        g_force_resync = 0;
        signal(SIGUSR1, force_resync);
        setvbuf(stdout, 0, _IOLBF, 0); // the session log is read while the session runs
    } else
        c.data = open((name + ".h264").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (c.data < 0)
        return 2;
    if (!c.live)
        c.index = open((name + ".csv").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (!c.live && c.index < 0) {
        close(c.data);
        return 2;
    }

    // ---- session over a socket pair: pair[0] for the session, pair[1] for our USB pump ----
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) {
        close(c.data);
        close(c.index);
        return 2;
    }
    c.socket = pair[1];
    nbt::AASession session;
    c.session = &session;
    session.setVideoFrameCallback(video, &c);
    session.setCodecConfigCallback(config, &c);
    if (c.live) {
        // video acks only after the picture went to the decoder (flow control); NBT_AA_VIDEO_GATE=0 = acks on arrival
        const char* gate = getenv("NBT_AA_VIDEO_GATE");
        session.setVideoAckGate(!(gate && gate[0] == '0'));
        session.setNavStatusCallback(aa_nav::on_message, 0);
        aa_media::reset();
        session.setMediaStatusCallback(aa_media::on_message, 0);
        aa_nav::remove_file();
        g_refocus_at = 0;
        session.setVideoFocusCallback(focus_request, 0);
        if (getenv("NBT_AA_AUDIO_FIFO"))
            aa_audio_fifo::start(session);
        // car microphone to the phone while it asks for it (Google Assistant, voice search), aa_mic.hpp (valinet's fork)
        nbt::mic::start(session);
    }
    // usb-sound (native_service sets NBT_AUDIO_MODE=browser): the NBT-AAD browser-audio mixer plays the phone's media,
    // guidance and system sound through the A2I output (PR #6); otherwise this does nothing and the FIFO path above runs
    const bool usb_audio = c.live && aa_audio::setup(session);
    setenv("NBT_VID_RES", "1", 0); // 800x480 unless the service asks for 1280x720 (res720)
    // Day/night before the session starts: the phone asks for the NIGHT_MODE sensor early and gets this value
    // (ported from valinet's fork; postNightMode is in patches/0001-nbt-aad-aa_session-byebye.patch)
    int night_posted = c.live ? car_night() : -1;
    if (night_posted >= 0) {
        session.postNightMode(night_posted != 0);
        printf("AA_NIGHT car is in %s mode at session start\n", night_posted ? "night" : "day");
    }
    long long next_night_check = 0;
    printf("AA_VIDEO_CAPTURE_BEGIN max_seconds=%u max_bytes=8388608 max_frames=%u no_display=1 no_audio_playback=1\n",
           seconds, c.frame_limit);
    if (!session.start(pair[0])) {
        if (usb_audio) aa_audio::shutdown();
        close(pair[1]);
        close(c.data);
        close(c.index);
        return 3;
    }
    pthread_t thread, writer;
    bool have_writer = false;
    if (c.live) {
        if (pthread_create(&writer, 0, live_writer, &c)) {
            session.stop();
            if (usb_audio) aa_audio::shutdown();
            close(pair[1]);
            close(c.data);
            return 3;
        }
        have_writer = true;
    }
    if (pthread_create(&thread, 0, reader, &c)) {
        if (have_writer) {
            pthread_mutex_lock(&c.queue.m);
            c.queue.stop = true;
            pthread_cond_signal(&c.queue.cv);
            pthread_mutex_unlock(&c.queue.m);
            pthread_join(writer, 0);
        }
        session.stop();
        if (usb_audio) aa_audio::shutdown();
        close(pair[1]);
        close(c.data);
        close(c.index);
        return 3;
    }
    int input = -1;
    aa_input::Lines lines;
    if (c.live) {
        input = aa_input::open_fifo();
        printf("AA_INPUT %s\n", input >= 0 ? "controller FIFO open" : "no controller FIFO (video only)");
    }
    // Optional (NBT_AA_BG_FOCUS=1, off until car-tested): while the Android Auto page is not on screen
    // (/fs/ram3/nbt-aa-hidden) tell the phone it lost the screen (video focus NATIVE): it pauses the video and sends a
    // fresh key frame when the page comes back. Off: the phone keeps streaming in the background (proven path).
    const char* bg = getenv("NBT_AA_BG_FOCUS");
    const bool bg_focus = c.live && bg && !strcmp(bg, "1");
    int shown_state = 1;
    long long next_focus_check = 0;
    const long long start = now_ms();
    // Clean end (car 2026-11-10): an abrupt end (service restart, decoder gone) left Android Auto on the phone stuck until
    // it was force-stopped ("Invalid channel ... premature encryption" right after the next VersionRequest). Before
    // stopping, a ByeByeRequest goes out and the session keeps pumping both directions for up to 1 s until the phone's
    // ByeByeResponse ends it.
    long long bye_until = 0;
    long long next_resync_check = 0, resync_since = 0, next_keyframe_request = 0;

    // ---- main loop: socket pair -> USB, controller FIFO -> session, focus and shutdown handling ----
    while (start >= 0 && session.isActive()) {
        pthread_mutex_lock(&c.mutex);
        const bool finished = c.error || c.frames >= c.frame_limit;
        pthread_mutex_unlock(&c.mutex);
        const bool want_stop = live_stop || (!c.live && now_ms() - start >= seconds * 1000LL) || finished;
        if (want_stop && !bye_until) {
            session.postByeBye();
            bye_until = now_ms() + 1000;
            printf("AA_BYEBYE requested\n");
        }
        if (bye_until && now_ms() >= bye_until) {
            printf("AA_BYEBYE no answer within 1 s\n");
            break;
        }
        // The decoder needs a key frame (restarted decoder, or frames were dropped): the phone sends one when it gets the
        // screen back, so the video focus goes NATIVE and 0.3 s later PROJECTED again. Repeated every 1.5 s until the key
        // frame is through; after 25 s without success the session ends the old way.
        if (!bye_until && c.live && usb_audio)
            aa_audio::poll();
        if (!bye_until && c.live && now_ms() >= next_night_check) {
            next_night_check = now_ms() + 1000;
            const int n = car_night();
            if (n >= 0 && n != night_posted) {
                night_posted = n;
                session.postNightMode(n != 0);
                printf("AA_NIGHT car switched to %s mode: Android Auto %s\n", n ? "night" : "day", n ? "dark" : "light");
            }
        }
        if (!bye_until && c.live && now_ms() >= next_resync_check) {
            next_resync_check = now_ms() + 100;
            pthread_mutex_lock(&c.queue.m);
            if (g_force_resync) {
                g_force_resync = 0;
                grant(&c, clear_items(c.queue), true);
                c.queue.dropping = true;
                c.queue.resync = true;
                c.queue.reader_lost = true;
                resync_since = next_keyframe_request = 0;
                printf("AA_RESYNC new decoder connected\n");
            }
            const bool resync = c.queue.resync;
            const unsigned losses = c.queue.reader_losses;
            pthread_mutex_unlock(&c.queue.m);
            if (!resync)
                resync_since = next_keyframe_request = 0;
            else if (now_ms() - start >= 3000) { // not during the session start
                if (!resync_since) {
                    resync_since = now_ms();
                    printf("AA_RESYNC key frame needed (decoder restarts so far: %u)\n", losses);
                }
                if (now_ms() - resync_since >= 25000) {
                    printf("AA_RESYNC no key frame reached the decoder within 25 s: ending the session\n");
                    pthread_mutex_lock(&c.mutex);
                    c.error = 1;
                    pthread_mutex_unlock(&c.mutex);
                } else if (now_ms() >= next_keyframe_request && !g_refocus_at) {
                    next_keyframe_request = now_ms() + 1500;
                    session.postVideoFocus(false);
                    g_refocus_at = now_ms() + 300;
                    printf("AA_RESYNC asked the phone for a key frame\n");
                }
            }
        }
        if (!bye_until && g_refocus_at && now_ms() >= g_refocus_at) {
            g_refocus_at = 0;
            session.postVideoFocus(true);
            printf("AA_FOCUS projection given back to the phone\n");
        }
        if (!bye_until && bg_focus && now_ms() >= next_focus_check && now_ms() - start >= 2000) {
            next_focus_check = now_ms() + 250;
            const int visible = access(NBT_RAM_HIDDEN, F_OK) != 0;
            if (visible != shown_state) {
                shown_state = visible;
                session.postVideoFocus(visible != 0);
                printf("AA_VIDEO_FOCUS %s\n", visible ? "PROJECTED (page on screen)" : "NATIVE (iDrive on screen)");
            }
        }
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(c.socket, &fds);
        if (input >= 0)
            FD_SET(input, &fds);
        struct timeval timeout = {0, 100000};
        int ready = select((input > c.socket ? input : c.socket) + 1, &fds, 0, 0, &timeout);
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready < 0)
            break;
        if (ready && input >= 0 && FD_ISSET(input, &fds))
            aa_input::handle(input, lines, session);
        if (ready && FD_ISSET(c.socket, &fds)) { // session -> phone
            unsigned char b[65536];
            ssize_t n = recv(c.socket, b, sizeof(b), 0);
            if (n <= 0)
                break;
            unsigned size = n;
            if (!transfer(context, 0, b, &size) || size != (unsigned)n)
                break;
        }
    }

    // ---- shutdown ----
    if (input >= 0)
        close(input);
    if (bye_until)
        printf("AA_BYEBYE %s\n", session.isActive() ? "session still open: closing it" : "session ended cleanly");
    shutdown(c.socket, SHUT_RDWR);
    nbt::mic::stop();        // before the session: the capture sends to it
    session.stop();
    if (usb_audio) aa_audio::shutdown(); // after the session thread ended: no more frames come in
    if (c.live) {
        aa_nav::remove_file();
        aa_media::remove_files();
    }
    // USB reader's individual transfer is bounded; no cancellation of a live URB.
    pthread_join(thread, 0);
    if (have_writer) {
        pthread_mutex_lock(&c.queue.m);
        c.queue.stop = true;
        pthread_cond_signal(&c.queue.cv);
        printf("AA_LIVE_QUEUE dropped=%u drop_runs=%u left=%u bytes\n", c.queue.dropped, c.queue.drops,
               (unsigned)c.queue.bytes);
        pthread_mutex_unlock(&c.queue.m);
        pthread_join(writer, 0);
    }
    close(c.socket);
    close(c.data);
    close(c.index);
    printf("AA_VIDEO_CAPTURE_END frames=%u configs=%u bytes=%u invalid=%d no_display=1\n", c.frames, c.configs,
           (unsigned)c.bytes, c.error);
    return !c.error && c.frames && c.configs ? 0 : 3;
}
