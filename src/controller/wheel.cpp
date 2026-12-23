// nbt_knob: the steering wheel roller
#include "knob.hpp"

namespace knob {

// --- steering wheel roller -> media keys (see the header) ---
unsigned wheelKey(const char* name, unsigned dflt) {
    const char* v = getenv(name);
    return v && *v ? (unsigned)strtoul(v, 0, 10) : dflt;
}

unsigned g_wheelUp = 87, g_wheelDown = 88, g_wheelPush = 85;

static bool g_wheelPushDown = false;     // under g_backMx (callback thread and main loop)

static long long g_wheelPushDownMs = 0;

int g_pushLongMs = 700;

static uint16_t g_wheelLastFkt = 0;

static uint8_t g_wheelLastVal = 0;

static long long g_wheelLastMs = 0;

void wheelKeyLine(unsigned key, int down, const char* what) {
    char line[48];
    const int n = snprintf(line, sizeof(line), "K %u %d\n", key, down);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Wheel->AA] %s %s", what, line);
    forward(line, (size_t)n);
}

unsigned g_auxSource = 0xBB;

int g_lastSource = -1;          // -1 unknown until the first status, -2 no main source (empty table)

bool g_wheelAuxOnly = true;

bool wheelAllowed(const char* what) {
    if (!g_wheelAuxOnly || g_lastSource < 0 || g_lastSource == (int)g_auxSource) return true;
    printf("[Wheel] %s ignored: source %02X is not the Android Auto source %02X\n", what, g_lastSource, g_auxSource);
    return false;
}

static long long g_listUntil = 0;      // roller for iDrive's phone list until then

unsigned g_listHoldMs = 4000;

void onWheel(const nbt::most::View& m, void*) {
    if (m.fkt == 0x512) { onVoiceButton(m); return; }                    // voice button (PTTButton1)
    if (m.fkt == 0x401) { onWheelVolume(m); return; }                    // steering wheel volume + / -
    // phone button (01 pressed, 00 released; a copy per HMI receiver): iDrive's own, which answers / ends the calls of the
    // phone on the car's Bluetooth and opens its phone list in the cluster
    if (m.fkt == 0x400 && m.len >= 1 && m.data[0] == 1 && g_listHoldMs) {   // phone button pressed
        const bool copy = g_listUntil - (nowMs() + g_listHoldMs) > -200;   // the same press, once per HMI receiver
        g_listUntil = nowMs() + g_listHoldMs;
        if (!copy) printf("[Wheel] phone button: roller stays with iDrive (phone list) until %u s without a turn\n", g_listHoldMs / 1000);
        return;
    }
    if (m.len < 1 || (m.fkt != 0xC30 && m.fkt != 0xC31)) return;
    const uint8_t v = m.data[0];
    const long long t = nowMs();
    // the same message once per HMI receiver, ~1 ms apart: take the first copy only
    if (m.fkt == g_wheelLastFkt && v == g_wheelLastVal && t - g_wheelLastMs < 40) return;
    g_wheelLastFkt = m.fkt; g_wheelLastVal = v; g_wheelLastMs = t;
    static bool seenC30 = false;
    if (m.fkt == 0xC30 && !seenC30) {
        seenC30 = true;
        printf("[Wheel] first roller status %02x after start: baseline only, no key\n", v);
        return;
    }
    if (nowMs() < g_listUntil) {                                         // scrolling iDrive's phone list
        if (m.fkt == 0xC30) g_listUntil = nowMs() + g_listHoldMs;
        printf("[Wheel] %s %02x: phone list open, not for the phone\n", m.fkt == 0xC30 ? "roller" : "push", v);
        return;
    }
    // one step (up 0x80, down 0x7e) and the short push (on its release) go to the cluster's lists (kl, main thread),
    // which also send the media keys
    if (m.fkt == 0xC30) {
        if (v != 0x80 && v != 0x7e && v != 0x7f) printf("[Wheel] roller value %02x: not one step, ignored\n", v);
        if (v == 0x80 || v == 0x7e) kl::event(kl::kTurn, v == 0x7e ? 1 : -1);
    } else {
        // roller push (car: 01 pressed, 00 released, 3.4 s apart when held; the roller reports 7f once a second
        // meanwhile). Short: on the release. Held NBT_PUSH_LONG_MS (700) or longer: nothing.
        pthread_mutex_lock(&g_backMx);
        if (v == 1 && !g_wheelPushDown) {
            g_wheelPushDown = true;
            g_wheelPushDownMs = t;
            pthread_mutex_unlock(&g_backMx);
            return;
        }
        if (v != 0 || !g_wheelPushDown) { pthread_mutex_unlock(&g_backMx); return; }
        g_wheelPushDown = false;
        const bool wasLong = t - g_wheelPushDownMs >= g_pushLongMs;
        pthread_mutex_unlock(&g_backMx);
        if (!wasLong) kl::event(kl::kPush, 0);
    }
}

}  // namespace knob
