// nbt_knob - iDrive controller -> Android Auto key events for the original NBT (in the installed package, car-proven
// since 2026-11-07).
//
// Observe-only: it registers one DSI client on the MOST server and receives COPIES of the controller's status messages
// (FBlock 0xE5). Nothing is ever sent to the controller or any other function block; the HMI keeps receiving every event.
// The MOST/DSI client and the decoder are the NBT-AAD reference code (src/android_auto/knob/ref, PolyForm Noncommercial,
// notices kept), adapted for this NBT: libsys_dsi_colibry.so.3, MOSTSubSystemIntel.DSYSMOSTServer 4.4.
//
// Mapping wanted by the user (2026-11-06):
//   turn            -> AA rotary (keycode 65536, delta)   = focus forward / back in Android Auto
//   tilt up/down/left/right -> DPAD_UP/DOWN/LEFT/RIGHT (19..22)
//   push            -> DPAD_CENTER (23)
//   BACK key        -> BACK (4)
//   MENU, OPTION, COM, MEDIA, NAV, MAP -> NOT forwarded: they stay with iDrive (they leave the Android Auto page)
// Each event is one text line written to the FIFO the AA session reads (oneplus_native --capture-video, live mode):
//   "R <keycode> <delta>\n"   or   "K <keycode> <1 down|0 up>\n"
// While /fs/ram3/nbt-aa-hidden exists (Android Auto page not on screen) presses are not forwarded; releases always are,
// so the phone never keeps a key held down.
//
// usage: nbt_knob --probe                 only dlopen the DSI library and resolve its symbols (no connection)
//        nbt_knob [--seconds N] [--fifo PATH]   observe and forward (default FIFO /fs/ram3/nbt-aa-native/input.fifo)
// Environment: NBT_MOST_ROLE / NBT_MOST_MAJOR / NBT_MOST_MINOR, NBT_DSI_LIB, NBT_KNOB_INST, NBT_KNOB_CCS_INST,
//              NBT_KNOB_INVERT=1, NBT_KEY_<MENU|BACK|OPTIONS|COM|MEDIA|NAV|MAP>=keycode (0 = keep for iDrive)
#include "most/client.hpp"
#include "car/ccs_config.hpp"
#include "car/ccs_input.hpp"
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>

namespace {
volatile sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }
const char* g_fifo = "/fs/ram3/nbt-aa-native/input.fifo";
int g_fd = -1;
pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;
unsigned g_sent = 0, g_dropped = 0;

void forward(const char* line, size_t n) {
    // DSI callback thread: never block (non-blocking FIFO, a full or absent reader just drops the event)
    pthread_mutex_lock(&g_mx);
    if (g_fd < 0) g_fd = open(g_fifo, O_WRONLY | O_NONBLOCK);
    if (g_fd >= 0 && write(g_fd, line, n) == (ssize_t)n) ++g_sent;
    else {
        ++g_dropped;
        if (g_fd >= 0 && errno != EAGAIN) { close(g_fd); g_fd = -1; }
    }
    pthread_mutex_unlock(&g_mx);
}

// --- ported from valinet's fork (car-tested there on an F30), 2026-11-28 -----------------------------------------------
// Until now this program only listened. Two things need more, both only on request and never while idle:
//  1. After the parking assistant went off over Android Auto, iDrive stays on its inactive parking screen, which ignores
//     the HMI plugin's focus events; only a key of the controller gets it off. The plugin writes the sensor bit of the
//     key (01 = MENU) to /fs/ram3/nbt-aa-hmi-key and sendHmiKey sends it to iDrive as the controller would (E5/01 C20,
//     press + release). The addresses and the counter come from the controller's own traffic (onC20, onE5Periodic), as
//     iDrive drops a message whose counter is ff, and the first one after its start ("alive" mark: one ff message goes
//     first while the controller has been silent since boot).
//  2. "Hold BACK to show": BACK held NBT_BACK_LONG_MS (default 700) while the picture is not on screen and a session runs
//     creates /fs/ram3/nbt-aa-show; the plugin then brings the picture to the front. iDrive acts on BACK only on the
//     release. Off with the file hold-back-off in the package.
pthread_mutex_t g_keyMx = PTHREAD_MUTEX_INITIALIZER;
long long nowMs() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
uint16_t g_ccsSrc = 0, g_ccsDst = 0;     // last controller key message: controller -> HMI
uint16_t g_hmiSrc = 0, g_hmiDev = 0;     // from the controller's periodic E5/0F C06
uint16_t g_selfDev = 0;
bool g_counterKnown = false;
uint8_t g_ccsCounter = 0;
long long g_ownC20Until = 0;             // our own C20 comes back to onKnob: until then it is not the driver's
bool g_backOutHeld = false, g_backOutShown = false;   // under g_keyMx
long long g_backOutDownMs = 0;
int g_backLongMs = 700;

bool sessionRunning() {
    char buf[160];
    FILE* f = fopen("/fs/ram3/nbt-aa-state", "r");
    if (!f) return false;
    const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return strstr(buf, "state=running") != 0;
}

void onC20(const nbt::most::View& m, void*) {
    if (m.len < 7) return;
    pthread_mutex_lock(&g_keyMx);
    if (g_selfDev && m.dst == g_selfDev) {   // the answer to our Get: only its counter
        if (m.data[2] != 0xFF) { g_ccsCounter = m.data[2]; g_counterKnown = true; }
    } else if (m.data[2] != 0xFF && nowMs() >= g_ownC20Until) {
        g_ccsSrc = m.src; g_ccsDst = m.dst; g_ccsCounter = m.data[2]; g_counterKnown = true;
    }
    pthread_mutex_unlock(&g_keyMx);
}
void onE5Periodic(const nbt::most::View& m, void*) {
    pthread_mutex_lock(&g_keyMx);
    g_hmiDev = m.dst; g_hmiSrc = m.src;
    pthread_mutex_unlock(&g_keyMx);
}
uint8_t nextCounter(uint8_t c) { c = (uint8_t)(c + 1); return c == 0xFF ? 0 : c; }   // 0xFF = "ignore" (firmware)

// hard key message as the controller sends it; sensor bit = slot of ccs_decoder.hpp (0x01 MENU, 0x02 BACK, ...)
nbt::most::Msg hardKeyMsg(uint16_t src, uint16_t dst, uint8_t counter, bool down, uint8_t bit) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;      // as nbt_hwvideo sends (vehicle-tested)
    m.dst = dst; m.src = src; m.fblock = 0xE5; m.inst = 0x01; m.fkt = 0xC20; m.opType = 0xC; m.hdrTag = 0xFFFFu;
    const uint8_t d[7] = { 0x01, 0x1D, counter, (uint8_t)(down ? 1 : 0), 0x00, 0x00, bit };
    m.data.assign(d, d + 7);
    return m;
}
// counter ff, status 3 (no change): dropped by iDrive, which marks the controller alive
nbt::most::Msg rebaseMsg(uint16_t src, uint16_t dst) {
    nbt::most::Msg m = hardKeyMsg(src, dst, 0xFF, false, 0x00);
    m.data[3] = 0x03;
    return m;
}
// main thread: one hard key press + release to iDrive, as the controller sends it
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what) {
    pthread_mutex_lock(&g_keyMx);
    uint16_t src = g_ccsSrc, dst = g_ccsDst;
    const char* from = "last controller key";
    if (!src || !dst) {
        src = g_hmiSrc; dst = g_hmiDev; from = "periodic C06";
        if (!src || !dst) { src = 0x3002; dst = 0x2021; from = "default"; }
    }
    const bool known = g_counterKnown;
    const uint8_t c1 = nextCounter(g_ccsCounter), c2 = nextCounter(c1);
    g_ccsCounter = c2;
    g_ownC20Until = nowMs() + 1000;
    pthread_mutex_unlock(&g_keyMx);
    printf("[Knob] %s to iDrive for the HMI plugin (%04X->%04X from the %s, counters %02x %02x%s)\n", what, src, dst, from,
           c1, c2, known ? "" : ", controller silent since boot: ff first");
    if (!known) { most.send(rebaseMsg(src, dst)); usleep(100000); }
    most.send(hardKeyMsg(src, dst, c1, true, bit));
    usleep(100000);
    most.send(hardKeyMsg(src, dst, c2, false, bit));
}
// main loop: ask the controller for its counter (at start, again after 5 s and 30 s while it has not answered), and send
// the key the plugin asked for
void hmiKeysIfNeeded(nbt::most::Client& most) {
    static int counterAsks = 0;
    static long long nextCounterAsk = 0;
    if (most.state() == nbt::most::kUp && counterAsks < 3 && nowMs() >= nextCounterAsk) {
        pthread_mutex_lock(&g_keyMx);
        const bool known = g_counterKnown;
        pthread_mutex_unlock(&g_keyMx);
        if (known) counterAsks = 3;
        else {
            g_selfDev = (uint16_t)most.deviceId();
            nbt::most::Msg q;
            q.txType = 0; q.varTag = 1; q.varVal = 0;
            q.dst = 0x3002; q.src = g_selfDev; q.fblock = 0xE5; q.inst = 0x01; q.fkt = 0xC20; q.opType = 0x1;
            q.hdrTag = 0xFFFFu;
            const bool ok = most.send(q);
            printf("[Knob] Get E5/01 C20 to the controller 3002 (counter): %s\n", ok ? "sent" : "FAILED");
            ++counterAsks;
            nextCounterAsk = nowMs() + (counterAsks == 1 ? 5000 : 25000);
        }
    }
    char kb[8] = "";
    if (FILE* kf = fopen("/fs/ram3/nbt-aa-hmi-key", "r")) {
        if (!fgets(kb, sizeof(kb), kf)) kb[0] = 0;
        fclose(kf);
        unlink("/fs/ram3/nbt-aa-hmi-key");
        const unsigned bit = (unsigned)strtoul(kb, 0, 16) & 0x7F;
        if (bit) sendHmiKey(most, (uint8_t)bit, bit == 0x02 ? "BACK" : bit == 0x01 ? "MENU" : "key");
    }
}
// --- the car's audio source, read only (ported from valinet's fork; step 1 of prompts over the radio / call pause) -------
// Registers once at the source master 100E (ConnectionMaster, FBlock 03) for its connection table (fkt C03: {00 00}, then
// {id hi, id lo, state} per connection) and only LOGS it: every change of the table, and every change of the main source
// ("[Source] 01 -> F6 (table: ...)"). Nothing is switched. Purpose: find out in a car which id the Apple entry that
// nbt_aa_ipod adds under Multimedia has (select it in iDrive, read "[Source]" in knob.log), and how a call shows up
// (connection 090 / 093: "[Source] call connection ..."). The current main source also goes to /fs/ram3/nbt-aa-source
// ("00f6", or "none" for an empty table), as valinet's session and cp_audio expect. NBT_SOURCE_LOG=0 turns all of it off.
bool g_sourceLog = true;
int g_lastSource = -1;          // -1 unknown until the first table, -2 no main source (empty table)
const uint16_t kMainSources[] = {
    0x001, 0x068, 0x062, 0x018, 0x020, 0x024, 0x027, 0x028, 0x086, 0x01b, 0x050, 0x053, 0x04d, 0x080, 0x07d,
    0x077, 0x09a, 0x09d, 0x0a0, 0x0b4, 0x0bb, 0x0be, 0x123, 0x0c1, 0x122, 0x1b0, 0x1b3, 0x088, 0x0c7, 0x150,
    0x153, 0x156, 0x159, 0x0ea, 0x0fc, 0x0ed, 0x0fd, 0x0f0, 0x0fe, 0x0f3, 0x0f6, 0x0f9, 0x1d0, 0x1d3, 0x1d6,
    0x0df, 0x100, 0x109, 0x110, 0x119, 0x124, 0x127, 0x12a, 0x12d, 0x200, 0x209, 0x20f, 0x212, 0x10c, 0x11c,
    0x20c, 0x2a0, 0x2a3, 0x166, 0x169, 0x16c, 0x16f, 0x071, 0x220, 0x221
};   // main sources (valinet's car 2026-11-17/18); a connection not in the list is an interrupting one (call, prompt, ...)
bool isMainSource(unsigned id) {
    for (size_t i = 0; i < sizeof(kMainSources) / sizeof(kMainSources[0]); ++i)
        if (kMainSources[i] == id) return true;
    return false;
}
bool sourceNotification(nbt::most::Client& most, bool set) {
    const uint16_t me = (uint16_t)most.deviceId();
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = 0x100E; m.src = me; m.fblock = 0x03; m.inst = 0x00; m.fkt = 0x001; m.opType = 0x0; m.hdrTag = 0xFFFFu;
    const uint8_t d[5] = { (uint8_t)(set ? 0x01 : 0x02), (uint8_t)(me >> 8), (uint8_t)me, 0x0C, 0x03 };
    m.data.assign(d, d + 5);
    const bool ok = most.send(m);
    printf("[Source] notification %s for %04X at 100E: %s\n", set ? "set" : "cleared", me, ok ? "sent" : "FAILED");
    return ok;
}
void onSource(const nbt::most::View& m, void*) {
    if (m.fkt != 0xC03 || m.len < 2) return;
    int s = -2, call = -1;
    for (size_t i = 2; i + 2 < (size_t)m.len && i < 2 + 3 * 8; i += 3) {
        const unsigned id = (unsigned)m.data[i] << 8 | m.data[i + 1];
        if (s == -2 && isMainSource(id)) s = (int)id;
        if (call < 0 && (id == 0x090 || id == 0x093)) call = (int)id;
    }
    static uint8_t lastTable[24];
    static size_t lastLen = 0;
    static int lastCall = -1;
    const size_t n = m.len - 2 < sizeof(lastTable) ? m.len - 2 : sizeof(lastTable);
    if (n != lastLen || memcmp(lastTable, m.data + 2, n)) {       // every change: calls and announcements show up here
        memcpy(lastTable, m.data + 2, n);
        lastLen = n;
        printf("[Source] table:");
        for (size_t i = 0; i < n; ++i) printf(" %02x", lastTable[i]);
        printf("\n");
    }
    if ((call >= 0) != (lastCall >= 0)) {
        printf("[Source] call connection %s%03X\n", call >= 0 ? "up: " : "gone: ", (unsigned)(call >= 0 ? call : lastCall));
        lastCall = call;
    }
    if (s == g_lastSource) return;
    printf("[Source] %02X -> %02X\n", g_lastSource < 0 ? 0xFF : g_lastSource, s < 0 ? 0xFF : s);
    g_lastSource = s;
    if (FILE* f = fopen("/fs/ram3/nbt-aa-source", "w")) {
        if (s >= 0) fprintf(f, "%04x\n", s); else fputs("none\n", f);
        fclose(f);
    }
}
// --- prompts while another source than the Apple entry plays (valinet's fork, car-tested there with nbt_key) ---------------
// NOTE (2026-11-29): the only writer of kPromptReq / kVoice / kAuxFile was nbt_carplay (removed with CarPlay). Nothing creates
// them now, so promptRouteIfNeeded never builds b8. Kept until it can be removed and checked in a car.
// nbt_carplay (cp_audio.c; only with the package file apple-source, see native_service) wrote prompt sound into io-amp
// input_stereo_3 and creates /fs/ram3/nbt-aa-prompt while a prompt waits. Here connection b8 (the browser: interrupting,
// it mutes the main source and plays input_stereo_3) is built through the source master 100E (ConnectionMaster fkt 053
// BuildHighSyncConnection, 054 Remove...), kPromptReady is written when 100E has built it, and b8 is removed (054) when
// kPromptReq is gone again. NBT_PROMPT_CONN=0 turns it off. This sends to the car, but only on that request.
const char* const kPromptReq = "/fs/ram3/nbt-aa-prompt";
const char* const kPromptReady = "/fs/ram3/nbt-aa-prompt-ready";
unsigned g_promptConn = 0xB8;
bool g_promptBuilt = false;
unsigned g_promptHandle = 0;
long long g_promptNext = 0;
// Siri and calls while another source plays (CarPlay; valinet's Google Assistant logic): from the speech state's start to its end
// (nbt_carplay creates kVoice, cp_mic / aa_mic kMicOpen while the microphone is open) b8 is built as for a prompt, so the main source
// is muted and the driver is heard and the answer is heard. Only when the car is on another source than the one our sound plays
// on: native_service writes that source id (hex) into kAuxFile while a CarPlay session runs.
const char* const kVoice = "/fs/ram3/nbt-aa-voice";
const char* const kMicOpen = "/fs/ram3/nbt-aa-mic";
const char* const kAuxFile = "/fs/ram3/nbt-aa-aux";
bool g_voiceMute = false;
int auxSource() {
    FILE* f = fopen(kAuxFile, "r");
    char t[16] = {0};
    if (!f) return -1;
    if (!fgets(t, sizeof(t), f)) t[0] = 0;
    fclose(f);
    return t[0] ? (int)strtoul(t, 0, 16) : -1;
}
// one ConnectionMaster command to 100E: op 6 StartResultAck, data {handle hi, lo, connection hi, lo}; returns the handle
unsigned connectionCmd(nbt::most::Client& most, unsigned fkt, unsigned conn) {
    static unsigned handle = 0x0100;
    handle = (handle + 1) & 0xFFFF;
    if (handle < 0x0100) handle = 0x0100;                         // keep clear of the HMI's small handles
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0;
    m.dst = 0x100E; m.src = (uint16_t)most.deviceId(); m.fblock = 0x03; m.inst = 0x00; m.fkt = (uint16_t)fkt; m.opType = 0x6;
    m.hdrTag = 0xFFFFu;
    const uint8_t d[4] = { (uint8_t)(handle >> 8), (uint8_t)handle, (uint8_t)(conn >> 8), (uint8_t)conn };
    m.data.assign(d, d + 4);
    return most.send(m) ? handle : 0;
}
void promptRouteIfNeeded(nbt::most::Client& most) {
    if (!g_promptConn) return;
    const long long now = nowMs();
    if (now < g_promptNext) return;
    g_promptNext = now + 50;
    const int aux = auxSource();
    const bool voice = (access(kVoice, F_OK) == 0 || access(kMicOpen, F_OK) == 0) && aux >= 0 && g_lastSource >= 0 &&
                       g_lastSource != aux && sessionRunning();
    if (voice != g_voiceMute) {
        g_voiceMute = voice;
        if (voice) printf("[Prompt] Siri / call while the source is %02X: mute it (%02X)\n", g_lastSource, g_promptConn);
        else printf("[Prompt] Siri / call over\n");
    }
    const bool want = (access(kPromptReq, F_OK) == 0 || voice) && sessionRunning();
    if (want && !g_promptBuilt) {
        unlink(kPromptReady);
        g_promptHandle = connectionCmd(most, 0x053, g_promptConn);
        g_promptBuilt = true;
        printf("[Prompt] prompt: build %02X (handle %04X)\n", g_promptConn, g_promptHandle);
    } else if (!want && g_promptBuilt) {
        const unsigned h = connectionCmd(most, 0x054, g_promptConn);
        g_promptBuilt = false;
        g_promptHandle = 0;
        unlink(kPromptReady);
        printf("[Prompt] prompt over: remove %02X (handle %04X)\n", g_promptConn, h);
    }
}
// --- steering wheel: phone button, and the roller while our sound plays on f6 (ported from valinet's fork, car 2026-11-23 / 27) ---
// MOST 15/02: fkt 400 phone button (01 pressed, 00 released; a copy per HMI receiver) -> key 79 (HEADSETHOOK), sent to the phone.
// fkt C30 roller (80 up, 7e down, 7f rest), fkt C31 roller push
// (01 pressed, 00 released). With sound on f6 (usb-sound.f6) f6 has no stock key handling, so while the file
// kRollerFile exists (native_service writes the source id) and the car is on that source: up = 88 previous, down = 87 next,
// push = 85 play / pause (NBT_WHEEL_UP / NBT_WHEEL_DOWN / NBT_WHEEL_PUSH change the codes). On the iPod path the iPod entry has the
// roller as before: nothing is sent then. NBT_WHEEL=0 turns the whole handler off.
const char* const kRollerFile = "/fs/ram3/nbt-aa-roller";
// the roller turns send no track skip any more (user, 2026-11-29): 0 = no key; NBT_WHEEL_UP=88 / NBT_WHEEL_DOWN=87 bring it back
unsigned g_wheelUp = 0, g_wheelDown = 0, g_wheelPush = 85;
bool g_phoneDown = false, g_pushDown = false, g_wheelSeen = false;
uint16_t g_wheelLastFkt = 0;
uint8_t g_wheelLastVal = 0xFF;
long long g_wheelLastMs = 0;
unsigned wheelCode(const char* name, unsigned dflt) {
    const char* v = getenv(name);
    return v && *v ? (unsigned)strtoul(v, 0, 10) : dflt;
}
void wheelKeyLine(unsigned key, int down, const char* what) {
    char line[48];
    const int n = snprintf(line, sizeof(line), "K %u %d\n", key, down);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Wheel] %s %s", what, line);
    forward(line, (size_t)n);
}
bool rollerHere() {   // our sound is on f6 and the car is on it (or not known yet)
    FILE* f = fopen(kRollerFile, "r");
    char t[16] = {0};
    if (!f) return false;
    if (!fgets(t, sizeof(t), f)) t[0] = 0;
    fclose(f);
    return t[0] && (g_lastSource < 0 || g_lastSource == (int)strtoul(t, 0, 16));
}
bool g_wheelF6On = true;   // NBT_WHEEL=0
// true = taken here (the phone button, or the roller while our sound is on f6): the key map below does not see it
bool wheelF6(const nbt::most::View& m) {
    if (!g_wheelF6On || m.len < 1 || m.inst != 0x02) return false;
    if (m.fkt == 0x400 && m.data[0] <= 1) {   // phone button
        if ((m.data[0] == 1) != g_phoneDown) {
            g_phoneDown = m.data[0] == 1;
            wheelKeyLine(79, g_phoneDown ? 1 : 0, "PHONE");
        }
        return true;
    }
    if (m.fkt != 0xC30 && m.fkt != 0xC31) return false;
    const uint8_t v = m.data[0];
    const long long t = nowMs();
    if (m.fkt == g_wheelLastFkt && v == g_wheelLastVal && t - g_wheelLastMs < 40) return true;   // the same message once per HMI receiver
    g_wheelLastFkt = m.fkt; g_wheelLastVal = v; g_wheelLastMs = t;
    if (m.fkt == 0xC30 && !g_wheelSeen) { g_wheelSeen = true; return rollerHere(); }   // the first status after the start is a baseline, no key
    if (!rollerHere()) return false;
    if (m.fkt == 0xC30) {
        const unsigned key = v == 0x80 ? g_wheelUp : v == 0x7e ? g_wheelDown : 0;
        if (!key) return true;
        wheelKeyLine(key, 1, v == 0x80 ? "ROLLER_UP" : "ROLLER_DOWN");
        wheelKeyLine(key, 0, v == 0x80 ? "ROLLER_UP" : "ROLLER_DOWN");
    } else if (v == 1 && !g_pushDown) {
        g_pushDown = true;
    } else if (v == 0 && g_pushDown) {
        g_pushDown = false;
        wheelKeyLine(g_wheelPush, 1, "ROLLER_PUSH");
        wheelKeyLine(g_wheelPush, 0, "ROLLER_PUSH");
    }
    return true;
}
// 100E's answer to our build / remove: ResultAck (D) or ErrorAck (9, "06 nn" = parameter nn wrong, 42 not available)
void onSourceResult(const nbt::most::View& m, void*) {
    if ((m.fkt != 0x053 && m.fkt != 0x054) || m.len < 2 || m.data[0] == 0x00) return;  // handles below 0x0100: the HMI's
    const unsigned handle = (unsigned)m.data[0] << 8 | m.data[1];
    printf("[Source] %s handle %04X: %s", m.fkt == 0x053 ? "build" : "remove", handle,
           m.op == 0xD ? "done" : m.op == 0x9 ? "ERROR" : "?");
    for (size_t i = 2; i < m.len && i < 8; ++i) printf(" %02x", m.data[i]);
    printf("\n");
    if (m.fkt == 0x053 && handle == g_promptHandle && g_promptBuilt && m.op == 0xD) {
        if (FILE* f = fopen(kPromptReady, "w")) fclose(f);
    }
}
// --- trip computer from the cluster and the volume, for nbt_decoder's overlays (valinet's fork, car-tested there) ----------
// iDrive's own trip computer page gets its data from the cluster over MOST: FBlock E0/00 at 0101 (valinet 2026-11-23).
// Status payloads (big endian):
//   509 BordcomputerAverage      00 00 01bd 01a5 0043 004a 01 01: u16, speed 1 / speed 2 / consumption 1 /
//                                consumption 2 (x0.1; 2 = the trip computer's), speed unit, consumption unit
//   510 BordcomputerTravelStart  00 00 07ea 17 0c 04 0b: u16, year, day, hour, minute, month
//   511 BordcomputerTravelData   00 00 0000 2c 001e 0000: u16, hours, minutes, km, s16
// A Get from our own device every 30 s keeps them fresh. Latest values go to /fs/ram3/nbt-aa-tripkombi (key=value lines)
// whenever one changes. NBT_TRIP=0 off. Without the overlay ("Show info overlay") nobody reads the file.
const char* const kTripKombi = "/fs/ram3/nbt-aa-tripkombi";
pthread_mutex_t g_tripMx = PTHREAD_MUTEX_INITIALIZER;
int g_tripStartH = -1, g_tripStartM = -1, g_tripHours = -1, g_tripMin = -1, g_tripKm = -1, g_tripCons = -1, g_tripSpeed = -1;
bool g_tripDirty = false;
bool g_trip = true;
long long g_tripNextGet = 0;
unsigned be16(const uint8_t* p) { return (unsigned)p[0] << 8 | p[1]; }
void setTrip(int& v, int x) { if (v != x) { v = x; g_tripDirty = true; } }

void onTripStatus(const nbt::most::View& m, void*) {
    if (m.src != 0x0101 || m.op != 0xC) return;
    pthread_mutex_lock(&g_tripMx);
    if (m.fkt == 0x509 && m.len >= 10) {
        setTrip(g_tripSpeed, (int)be16(m.data + 4));
        setTrip(g_tripCons, (int)be16(m.data + 8));
    } else if (m.fkt == 0x510 && m.len >= 8) {
        setTrip(g_tripStartH, m.data[5] < 24 ? m.data[5] : -1);
        setTrip(g_tripStartM, m.data[6] < 60 ? m.data[6] : -1);
    } else if (m.fkt == 0x511 && m.len >= 7) {
        setTrip(g_tripHours, (int)be16(m.data + 2));
        setTrip(g_tripMin, m.data[4] < 60 ? m.data[4] : -1);
        setTrip(g_tripKm, (int)be16(m.data + 5));
    }
    pthread_mutex_unlock(&g_tripMx);
}

// Volume (valinet's car trace 2026-11-27): the audio master 100F sends the HMI FBlock 20/00 fkt C08 Status, 5 bytes, once
// per step, also on mute (level 0) and unmute: 01 00 LL 00 64 = type, level, maximum (big endian). The mute key is
// 15/0C C04 (01 pressed). Each C08 -> one line in /fs/ram3/nbt-aa-volume for nbt_decoder's volume popup:
// "<n> <level> <max> <muted> <type>" (n counts up). Muted: the level 0 within 1 s after the mute key, until a level
// above 0.
const char* const kVolumeFile = "/fs/ram3/nbt-aa-volume";
long long g_muteKeyAt = -100000;
bool g_muted = false;
void onMuteKey(const nbt::most::View& m, void*) {
    if (m.len >= 1 && m.data[0] == 0x01) g_muteKeyAt = nowMs();
}
void onVolume(const nbt::most::View& m, void*) {
    static unsigned long n = 0;
    if (m.len < 5) return;
    const unsigned level = be16(m.data + 1), max = be16(m.data + 3);
    if (level == 0 && nowMs() - g_muteKeyAt < 1000) g_muted = true;
    else if (level > 0) g_muted = false;
    char line[64], tmp[64];
    const int k = snprintf(line, sizeof(line), "%lu %u %u %d %u\n", ++n, level, max, g_muted ? 1 : 0, m.data[0]);
    snprintf(tmp, sizeof(tmp), "%s.tmp", kVolumeFile);
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool ok = write(fd, line, (size_t)k) == k;
    close(fd);
    if (ok) rename(tmp, kVolumeFile);
    if (n <= 20) printf("[Volume] %u of %u%s (type %u)\n", level, max, g_muted ? ", muted" : "", m.data[0]);
}

void tripIfNeeded(nbt::most::Client& most) {
    if (!g_trip || most.state() != nbt::most::kUp) return;
    const long long now = nowMs();
    if (now >= g_tripNextGet) {
        g_tripNextGet = now + 30000;
        static const uint16_t fkts[] = { 0x509, 0x510, 0x511 };
        for (size_t i = 0; i < 3; ++i) {
            nbt::most::Msg q;
            q.txType = 0; q.varTag = 1; q.varVal = 0;
            q.dst = 0x0101; q.src = (uint16_t)most.deviceId(); q.fblock = 0xE0; q.inst = 0x00; q.fkt = fkts[i]; q.opType = 0x1;
            q.hdrTag = 0xFFFFu;
            most.send(q);
        }
    }
    pthread_mutex_lock(&g_tripMx);
    if (!g_tripDirty) { pthread_mutex_unlock(&g_tripMx); return; }
    g_tripDirty = false;
    char buf[200];
    const int n = snprintf(buf, sizeof(buf), "start=%d:%02d\nhours=%d\nminutes=%d\nkm=%d\ncons=%d\nspeed=%d\n", g_tripStartH,
                           g_tripStartM < 0 ? 0 : g_tripStartM, g_tripHours, g_tripMin, g_tripKm, g_tripCons, g_tripSpeed);
    pthread_mutex_unlock(&g_tripMx);
    const int fd = open("/fs/ram3/nbt-aa-tripkombi.new", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool ok = write(fd, buf, (size_t)n) == n;
    close(fd);
    if (ok) rename("/fs/ram3/nbt-aa-tripkombi.new", kTripKombi);
}
// main loop: (re-)register whenever the link comes up
void sourceIfNeeded(nbt::most::Client& most, bool& subscribed) {
    if (!g_sourceLog) return;
    if (most.state() != nbt::most::kUp) subscribed = false;
    else if (!subscribed) subscribed = sourceNotification(most, true);   // answered at once with the current table
    if (most.state() == nbt::most::kUp) promptRouteIfNeeded(most);
}
// main loop: BACK held long enough with the picture not on screen -> show request (once per press)
void holdBackIfNeeded() {
    pthread_mutex_lock(&g_keyMx);
    const bool fire = g_backOutHeld && !g_backOutShown && nowMs() - g_backOutDownMs >= g_backLongMs;
    if (fire) g_backOutShown = true;
    pthread_mutex_unlock(&g_keyMx);
    if (!fire) return;
    int fd = open("/fs/ram3/nbt-aa-show", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    printf("[Knob] BACK held %d ms: show request\n", g_backLongMs);
}

void onKnob(const nbt::car::CcsEvent& ev, void*) {
    char line[48];
    int n;
    const bool ownKey = nowMs() < g_ownC20Until;   // a key we sent to iDrive ourselves (sendHmiKey) comes back here
    // "Hold BACK to show": BACK down with the picture not on screen while a session runs starts the timer
    // (holdBackIfNeeded); the release of a BACK that has shown the picture is not forwarded to the phone
    if (ev.keycode == nbt::AAK_BACK && ev.kind == 1) {
        pthread_mutex_lock(&g_keyMx);
        if (ev.down && !ev.cancel && !ownKey && access("/fs/ram3/nbt-aa-hidden", F_OK) == 0 && sessionRunning() &&
            access("/var/opt/hmi/data/rw/NbtAndroidAutoRT/hold-back-off", F_OK) != 0) {
            g_backOutHeld = true; g_backOutShown = false; g_backOutDownMs = nowMs();
        } else if (!ev.down) {
            const bool shown = g_backOutShown;
            g_backOutHeld = false; g_backOutShown = false;
            if (shown) { pthread_mutex_unlock(&g_keyMx); return; }
        }
        pthread_mutex_unlock(&g_keyMx);
    }
    // a hard key that stays with iDrive (MENU, OPTION, COM, MEDIA, NAV, MAP: keycode 0) while Android Auto is on
    // screen: tell the HMI page (aa_entry_plugin) that the driver wants iDrive, so it does not pull the page back
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel && !ownKey && access("/fs/ram3/nbt-aa-hidden", F_OK) != 0) {
        int fd = open("/fs/ram3/nbt-aa-leave", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        // and hide the picture at once: the plugin only reacts to a focus CHANGE of its hold state, which does not come
        // when the state had already lost the focus (car 2026-11-07: MENU without effect after a while)
        fd = open("/fs/ram3/nbt-aa-hidden", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        printf("[Knob] %s: leave Android Auto (iDrive key)\n", ev.what);
        return;
    }
    if (!ev.keycode) return;
    const bool release = ev.kind == 1 && !ev.down;
    if (!release && access("/fs/ram3/nbt-aa-hidden", F_OK) == 0) {
        printf("[Knob] %s ignored: Android Auto page not on screen\n", ev.what);
        return;
    }
    if (ev.kind == 2) n = snprintf(line, sizeof(line), "R %u %d\n", (unsigned)ev.keycode, ev.delta);
    else n = snprintf(line, sizeof(line), "K %u %d\n", (unsigned)ev.keycode, ev.down ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Knob->AA] %s %s", ev.what, line);
    forward(line, (size_t)n);
}

// Steering wheel keys (MOST FBlock 0x15, observe only; 2026-11-12). Every change of a function's first payload bytes is
// logged ("[Wheel] 15/02 fkt=513 op=C: 01"), so one drive with the skip keys pressed shows which function they are (the
// 2026-11-07 trace only has 401 = periodic and 513 = MODE key). The file mfl.map then turns them into Android Auto media
// keys without a rebuild; one line per key:  <fkt hex> <first payload byte hex> <Android key code>
//   e.g.  514 01 87     (87 = MEDIA_NEXT, 88 = MEDIA_PREVIOUS, 85 = MEDIA_PLAY_PAUSE)
// A mapped key is sent as down + up when that value appears, also while the Android Auto page is not on screen (the
// music goes on then). Nothing is sent to MOST, and iDrive still gets the key as well.
//
// Car 2026-11-13: the skip key of the radio panel is 15/0C fkt C07 (02 while pressed, 00 released; 01 presumably the
// other direction), the thumb wheel of the steering wheel is 15/02 fkt C30 (80 at rest, above / below 80 while turned).
// Both belong to the stock source ("Musiksammlung"), which then opens its next track and hangs on the amplifier input
// that nbt_a2i_play holds. So the value may also be a comparison (">80", "<80"), a rule fires once when it starts to
// match, skip keys are only taken while Android Auto plays (media.state state=2), and one second after a forwarded key
// the stock player is told to stop again. The file is read again whenever it has changed.
const char* const kWheelMap = "/var/opt/hmi/data/rw/NbtAndroidAutoRT/mfl.map";
const char* const kMediaState = "/fs/ram3/nbt-aa-native/media.state";
struct WheelMap { unsigned fkt, value, key; char cmp; bool active; };
WheelMap g_wheel_map[16];
int g_wheel_map_n = 0;
time_t g_wheel_map_time = 0;
struct WheelSeen { unsigned fkt; unsigned char data[4]; unsigned len; unsigned logged; };
WheelSeen g_wheel_seen[24];
int g_wheel_seen_n = 0;

void loadWheelMap() {
    struct stat st;
    if (stat(kWheelMap, &st)) {
        if (g_wheel_map_n) printf("[Wheel] %s is gone: no key mappings\n", kWheelMap);
        g_wheel_map_n = 0;
        g_wheel_map_time = 0;
        return;
    }
    if (st.st_mtime == g_wheel_map_time) return;
    g_wheel_map_time = st.st_mtime;
    g_wheel_map_n = 0;
    FILE* f = fopen(kWheelMap, "r");
    char line[80];
    if (!f) return;
    while (g_wheel_map_n < 16 && fgets(line, sizeof(line), f)) {
        WheelMap m;
        char value[16];
        if (line[0] == '#' || sscanf(line, "%x %15s %u", &m.fkt, value, &m.key) != 3) continue;
        m.cmp = (value[0] == '<' || value[0] == '>') ? value[0] : '=';
        m.value = (unsigned)strtoul(value + (m.cmp == '=' ? 0 : 1), NULL, 16);
        m.active = false;
        if (m.key == 85 || m.key == 87 || m.key == 88 || m.key == 126 || m.key == 127) g_wheel_map[g_wheel_map_n++] = m;
    }
    fclose(f);
    printf("[Wheel] %d key mapping(s) from %s\n", g_wheel_map_n, kWheelMap);
}

// Android Auto is playing music right now (media.state from the session: "state=2")
bool aaPlaying() {
    char buf[400];
    int fd = open(kMediaState, O_RDONLY);
    if (fd < 0) return false;
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return false;
    buf[n] = 0;
    return strstr(buf, "\nstate=2\n") != NULL;
}

void onWheel(const nbt::most::View& m, void*) {
    WheelSeen* s = 0;
    for (int i = 0; i < g_wheel_seen_n && !s; ++i)
        if (g_wheel_seen[i].fkt == m.fkt) s = &g_wheel_seen[i];
    if (!s) {
        if (g_wheel_seen_n >= 24) return;
        s = &g_wheel_seen[g_wheel_seen_n++];
        s->fkt = m.fkt;
        s->len = ~0u;
        s->logged = 0;
    }
    const unsigned len = m.len < 4 ? (unsigned)m.len : 4u;
    if (s->len == len && !memcmp(s->data, m.data, len)) return;   // repeated status: nothing new
    s->len = len;
    memcpy(s->data, m.data, len);
    if (s->logged < 200) {
        char text[64]; int n = 0;
        ++s->logged;
        for (size_t i = 0; i < m.len && i < 12; ++i) n += snprintf(text + n, sizeof(text) - n, " %02x", m.data[i]);
        text[n] = 0;
        printf("[Wheel] 15/%02X fkt=%03X op=%X:%s\n", m.inst, m.fkt, m.op, text);
    }
    if (wheelF6(m)) return;
    if (!m.len) return;
    loadWheelMap();
    for (int i = 0; i < g_wheel_map_n; ++i) {
        WheelMap& r = g_wheel_map[i];
        char line[48];
        if (r.fkt != m.fkt) continue;
        const unsigned v = m.data[0];
        const bool match = r.cmp == '<' ? v < r.value : r.cmp == '>' ? v > r.value : v == r.value;
        const bool fire = match && !r.active;
        r.active = match;
        if (!fire) continue;
        if ((r.key == 87 || r.key == 88) && !aaPlaying()) {
            printf("[Wheel] key %u not taken: Android Auto is not playing\n", r.key);
            continue;
        }
        int n = snprintf(line, sizeof(line), "K %u 1\nK %u 0\n", r.key, r.key);
        printf("[Wheel->AA] media key %u\n", r.key);
        forward(line, (size_t)n);
        // the stock source got the same key and starts its own next track: stop it again (as nbt_a2i_play does at start)
        int rc = system("(sleep 1; LD_LIBRARY_PATH=/opt/mm/lib:/opt/sys/lib:/lib:/usr/lib /opt/mm/bin/mmecli -c "
                        "/dev/mme/multichannel stop >/dev/null 2>&1) &");
        (void)rc;
    }
}

// --trace: observe-only log of EVERY MOST message this client receives (header + first 48 payload bytes), to learn what the
// HMI sends to VideoApp's VideoConnectionMaster / VideoSink when a stock video page opens. Nothing is ever sent.
unsigned g_traced = 0;
int g_filter[8], g_filter_n = 0;          // --filter D7,D8: only these FBlocks (plus everything to/from our device)
unsigned g_mydev = 0;
void onTap(const nbt::most::View& m, nbt::most::MsgClass, void*) {
    char line[360]; int n;
    if (g_filter_n) {
        bool hit = g_mydev && (m.dst == g_mydev || m.src == g_mydev);
        for (int i = 0; i < g_filter_n && !hit; ++i) hit = m.fblock == g_filter[i];
        if (!hit) return;
    }
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    n = snprintf(line, sizeof(line), "%ld.%03ld %04X->%04X %02X/%02X fkt=%03X op=%X tx=%u var=%u/%u tag=%u len=%u:", (long)t.tv_sec,
                 t.tv_nsec / 1000000, m.src, m.dst, m.fblock, m.inst, m.fkt, m.op, m.txType, m.varTag, m.varVal, m.hdrTag,
                 (unsigned)m.len);
    for (size_t i = 0; i < m.len && i < 48 && n < (int)sizeof(line) - 4; ++i) n += snprintf(line + n, sizeof(line) - n, " %02x", m.data[i]);
    printf("%s\n", line);
    ++g_traced;
}

int probe() {
    const char* lib = getenv("NBT_DSI_LIB");
    if (!lib || !*lib) lib = "/opt/sys/lib/libsys_dsi_colibry.so.3";
    void* h = dlopen(lib, RTLD_NOW | RTLD_GLOBAL);
    printf("dlopen(%s) -> %s\n", lib, h ? "OK" : dlerror());
    if (!h) return 3;
    // each line: one symbol, or "a|b" = either the Evo name or the original-NBT name
    static const char* const syms[] = {
        "_ZN14CDSIConnectionC1Ev", "_ZN14CDSIConnection3addER10CDSIClient", "_ZN14CDSIConnection5startEv",
        "_ZN10CDSIClientC1EPKcS1_ii", "_ZN10CDSIClient15setNotificationEj",
        "_ZN11CDSIOStreamC1ER11CDSIChannelP13CDSITCPSocketiN3DSI11RequestTypeENS4_7CommandEjRK8SPartyIDS9_i|"
        "_ZN11CDSIOStreamC1ER11CDSIChannelR13CDSITCPSocketN3DSI11RequestTypeENS4_7CommandEjRK8SPartyIDS9_i",
        "_ZN11CDSIOStream5writeEPKvj|_ZN11CDSIOStream5writeIiEEvRKT_",
        "_ZN11CDSIOStream4sendEi", "_ZN11CDSIOStreamD1Ev", "_ZTV10CDSIClient", 0
    };
    int missing = 0;
    for (int i = 0; syms[i]; ++i) {
        char name[200]; snprintf(name, sizeof(name), "%s", syms[i]);
        char* alt = strchr(name, '|'); if (alt) *alt++ = 0;
        void* p = dlsym(h, name);
        const char* used = name;
        if (!p && alt) { p = dlsym(h, alt); used = alt; }
        printf("  %-100s %s\n", used, p ? "ok" : "MISSING");
        if (!p) ++missing;
    }
    printf(missing ? "NBT_KNOB_PROBE_MISSING %d\n" : "NBT_KNOB_PROBE_OK\n", missing);
    return missing ? 4 : 0;
}
}

int main(int argc, char** argv) {
    long seconds = 0;
    bool trace = false;
    // --send dst,fblock,inst,fkt,op,tx,varTag,varVal,tag[,hexbytes]   (hex, may be given several times; sent in order
    // 300 ms apart once the MOST link is up). src = our own device id.
    std::vector<nbt::most::Msg> sends;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--probe")) return probe();
        if (!strcmp(argv[i], "--trace")) trace = true;
        else if (!strcmp(argv[i], "--filter") && i + 1 < argc) {
            char* s = argv[++i];
            while (*s && g_filter_n < 8) { g_filter[g_filter_n++] = (int)strtoul(s, &s, 16); if (*s == ',') ++s; else break; }
        }
        else if (!strcmp(argv[i], "--send") && i + 1 < argc) {
            unsigned v[9]; char hex[400] = "";
            int k = sscanf(argv[++i], "%x,%x,%x,%x,%x,%x,%x,%x,%x,%399s", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], hex);
            if (k < 9) { fprintf(stderr, "bad --send %s\n", argv[i]); return 2; }
            nbt::most::Msg m;
            m.dst = (uint16_t)v[0]; m.src = 0; m.fblock = (uint8_t)v[1]; m.inst = (uint8_t)v[2]; m.fkt = (uint16_t)v[3];
            m.opType = (uint8_t)v[4]; m.txType = v[5]; m.varTag = v[6]; m.varVal = v[7]; m.hdrTag = v[8];
            for (size_t j = 0; k == 10 && hex[j] && hex[j + 1]; j += 2) { unsigned b; sscanf(hex + j, "%2x", &b); m.data.push_back((uint8_t)b); }
            sends.push_back(m);
        }
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atol(argv[++i]);
        else if (!strcmp(argv[i], "--fifo") && i + 1 < argc) g_fifo = argv[++i];
        else { fprintf(stderr, "usage: %s --probe | [--seconds N] [--fifo /fs/ram3/...]\n", argv[0]); return 2; }
    }
    if (strncmp(g_fifo, "/fs/ram3/", 9) || strstr(g_fifo, "..") || seconds < 0) return 2;
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGTERM, onSignal);
    signal(SIGINT, onSignal);
    signal(SIGPIPE, SIG_IGN);
    // The user's mapping: only BACK of the hard keys goes to the phone (unless overridden in the environment).
    // The user's mapping: only BACK of the hard keys goes to the phone (unless overridden in the environment). The car's
    // HMI reacts to MEDIA, NAV, COM, MAP and OPTIONS itself (it leaves the page), so sending them to the phone is pointless.
    setenv("NBT_KEY_MENU", "0", 0);
    setenv("NBT_KEY_OPTIONS", "0", 0);
    setenv("NBT_KEY_BACK", "4", 0);
    setenv("NBT_KEY_COM", "0", 0);
    setenv("NBT_KEY_MEDIA", "0", 0);
    setenv("NBT_KEY_NAV", "0", 0);
    setenv("NBT_KEY_MAP", "0", 0);

    static nbt::most::Client most;
    static nbt::car::CcsInput ccs;
    if (!ccs.attach(most, nbt::car::readCcsConfig(), &onKnob, NULL)) return 3;
    loadWheelMap();
    // the controller's own traffic: addresses and counter for the keys sent to iDrive (hmiKeysIfNeeded)
    if (!most.addRoute(0xE5, 0x01, 0xC20, 0xC, &onC20, NULL)) printf("[Knob] no room for the controller key route\n");
    if (!most.addRoute(0xE5, 0x0F, 0xC06, 0xC, &onE5Periodic, NULL)) printf("[Knob] no room for the HMI address route\n");
    g_sourceLog = !(getenv("NBT_SOURCE_LOG") && getenv("NBT_SOURCE_LOG")[0] == '0');
    if (g_sourceLog && !most.addRoute(0x03, 0x00, 0xC03, 0xC, &onSource, NULL)) printf("[Knob] no room for the audio source route\n");
    if (getenv("NBT_PROMPT_CONN")) g_promptConn = (unsigned)strtoul(getenv("NBT_PROMPT_CONN"), 0, 16);
    if (g_sourceLog && g_promptConn &&
        (!most.addRoute(0x03, 0x00, 0x053, nbt::most::kAny, &onSourceResult, NULL) ||
         !most.addRoute(0x03, 0x00, 0x054, nbt::most::kAny, &onSourceResult, NULL)))
        printf("[Knob] no room for the connection result routes\n");
    g_wheelF6On = !(getenv("NBT_WHEEL") && getenv("NBT_WHEEL")[0] == '0');
    g_wheelUp = wheelCode("NBT_WHEEL_UP", 0); g_wheelDown = wheelCode("NBT_WHEEL_DOWN", 0); g_wheelPush = wheelCode("NBT_WHEEL_PUSH", 85);
    g_trip = !(getenv("NBT_TRIP") && getenv("NBT_TRIP")[0] == '0');
    if (g_trip && !most.addRoute(0xE0, 0x00, nbt::most::kAny, 0xC, &onTripStatus, NULL)) printf("[Knob] no room for the trip route\n");
    if (!most.addRoute(0x20, 0x00, 0xC08, 0xC, &onVolume, NULL) || !most.addRoute(0x15, 0x0C, 0xC04, 0xC, &onMuteKey, NULL))
        printf("[Knob] no room for the volume routes\n");
    g_backLongMs = getenv("NBT_BACK_LONG_MS") ? atoi(getenv("NBT_BACK_LONG_MS")) : 700;
    if (!most.addRoute(0x15, nbt::most::kAny, nbt::most::kAny, nbt::most::kAny, &onWheel, NULL))
        printf("[Wheel] no room on the MOST client: steering wheel keys are not observed\n");
    if (trace && !most.setTap(&onTap, NULL)) return 3;
    if (!most.start("NBTPROJ_KNOB")) return 3;
    printf("nbt_knob: observing the iDrive controller, forwarding to %s%s\n", g_fifo, seconds ? "" : " until SIGTERM");
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    long last_report = 0;
    if (!sends.empty()) {
        for (int w = 0; w < 50 && most.state() != nbt::most::kUp; ++w) usleep(100000);
        g_mydev = most.deviceId();
        printf("nbt_knob: link %s, own device 0x%04X, sending %u message(s)\n", nbt::most::linkStateName(most.state()), g_mydev,
               (unsigned)sends.size());
        for (size_t i = 0; i < sends.size() && !g_stop; ++i) { most.send(sends[i]); usleep(300000); }
    } else {
        for (int w = 0; w < 50 && most.state() != nbt::most::kUp; ++w) usleep(100000);
        g_mydev = most.deviceId();
    }
    bool sourceSubscribed = false;
    long last_menu = -10;
    while (!g_stop) {
        usleep(50000);
        if (!trace) { hmiKeysIfNeeded(most); holdBackIfNeeded(); sourceIfNeeded(most, sourceSubscribed); tripIfNeeded(most); }
        clock_gettime(CLOCK_MONOTONIC, &t);
        long el = (long)(t.tv_sec - t0.tv_sec);
        // The phone asked for the car (the Android Auto exit icon): press MENU in the HMI,
        // as the iDrive controller would. The request is a flag file written by the session program.
        if (access("/fs/ram3/nbt-aa-menu", F_OK) == 0) {
            unlink("/fs/ram3/nbt-aa-menu");
            if (most.state() == nbt::most::kUp && el - last_menu >= 2) {
                last_menu = el;
                for (int down = 1; down >= 0; --down) {
                    uint8_t seq = (uint8_t)(nbt::car::ccsLastSeq() + 1);
                    if (seq == 0xFF) seq = 0;
                    nbt::car::ccsLastSeq() = seq;
                    nbt::most::Msg m;
                    m.dst = 0x2021; m.src = 0; m.fblock = 0xE5; m.inst = 0x01; m.fkt = 0xC20;
                    m.opType = 0xC; m.txType = 0; m.varTag = 2; m.varVal = 0; m.hdrTag = 2;
                    const uint8_t d[7] = { 0x01, 0x1D, seq, (uint8_t)down, 0x00, 0x00, 0x01 };
                    m.data.assign(d, d + 7);
                    most.send(m);
                    usleep(60000);
                }
                printf("[Knob] phone asked for the car: MENU sent to the HMI\n");
            }
        }
        if (seconds && el >= seconds) break;
        if (el - last_report >= 30) {
            last_report = el;
            pthread_mutex_lock(&g_mx);
            printf("[Knob] t=%lds link=%s forwarded=%u dropped=%u traced=%u\n", el, nbt::most::linkStateName(most.state()), g_sent,
                   g_dropped, g_traced);
            pthread_mutex_unlock(&g_mx);
        }
    }
    if (g_promptBuilt) { connectionCmd(most, 0x054, g_promptConn); unlink(kPromptReady); usleep(200000); }
    if (sourceSubscribed) { sourceNotification(most, false); usleep(200000); }
    printf("nbt_knob: end forwarded=%u dropped=%u\n", g_sent, g_dropped);
    fflush(stdout);
    _exit(0);   // the DSI library threads are not joined; leave without running their destructors
}
