// nbt_knob: volume, mute and the radio panel's keys
#include "knob.hpp"

namespace knob {

unsigned be16(const uint8_t* p) { return (unsigned)p[0] << 8 | p[1]; }

// Volume (car trace 2026-11-27, nbt_knob --trace: knob right / left, mute, steering wheel + / -). The audio master
// 100F sends the HMI FBlock 20/00 fkt C08 Status, 5 bytes, once per step, also on mute (level 0) and unmute:
//   01 00 LL 00 64   [0] 01 (always in the trace: the entertainment volume, assumed), [1..2] the level, [3..4] 100
//                    (its maximum), big endian; e.g. 0x25 .. 0x32 for 8 steps up
// (C30 to 2011 carries the raw step, 0x16 .. 0x1d.) The keys, for reference: knob 15/0C C01 (02 01 right, 01 01 left,
// 00 00 released), mute 15/0C C04 (01 pressed, 00 released), wheel 15/02 401 (00 00 02 01 up, 00 00 01 01 down).
// During a call (car: the call connection 090) the keys set the telephone volume:
//   01 00 3d 19 64   [3] 19 instead of 00, [4] the maximum (100) alone: read as 16 bits it was 0x1964 = 6500, so the
//                    popup showed "Entertainment" almost empty. So: the level [1..2], the kind [3] (00 entertainment,
//                    19 seen only in calls: the telephone), the maximum [4].
// Each C08 -> one line in /fs/ram3/nbt-aa-volume for nbt_decoder's volume popup: "<n> <level> <max> <muted> <type>"
// (n counts up; type 1 entertainment, 2 telephone, 0x100 + the kind byte for others). Muted: the level 0 within 1 s after the mute key, until a level above 0 (level 0 from turning down is
// not muted). Not in a --trace copy.
static const char* const kVolumeFile = NBT_RAM_VOLUME;

static long long g_muteKeyAt = -100000;

static long long g_volKeyAt = -100000;

static long long g_volKnobHeldAt = -100000;

static long long g_volWheelHeldAt = -100000;

static long long g_telVolAt = -100000;

static bool g_volKnobHeld = false;

static bool g_volWheelHeld = false;

static bool g_muted = false;

// The radio's mute is on the music (entertainment volume 0 after the key). Music that starts playing under it takes it
// off again (unmuteIfNeeded): the panel's own mute key once more, so iDrive restores the volume it had. The panel sends
// each receiver its own copy of a key, and iDrive's program (HmiMain3D, its handler read on 2026-12-23) only shows the
// volume popup on it: the muting is the audio master's, whose program is not in the OS image we have. So every copy of
// the last press is repeated, to each address it went to.
static bool g_mediaMuted = false, g_sawSilent = false;   // silent: the phone's music not playing since the mute
enum { kMuteCopies = 6 };
static nbt::most::Msg g_muteKeyMsg[kMuteCopies];         // the panel's last mute press, one per address it went to
static int g_muteKeyCount = 0;
static long long g_muteCopyAt = -100000;
static pthread_mutex_t g_muteMx = PTHREAD_MUTEX_INITIALIZER;

// The mute key (the radio's on / off button) also pauses the phone, and unmuting plays again: muting alone left the
// song running. Only while the car's source is Android Auto's and no call is up, and play only after a pause of ours.
// Both callers (onVolume, onSource) run on the MOST thread.
static bool g_mutePaused = false;

static long long g_mutePlayAt = -100000, g_mutePauseAt = -100000;

bool takeMutePause() {
    const bool was = g_mutePaused;
    g_mutePaused = false;
    return was;
}

static void mutePauseIfNeeded(long long now) {
    if (g_muted == g_mutePaused) return;
    if (g_muted) {
        if (!sessionRunning() || g_lastSource != (int)g_auxSource || g_bmwMicBusy) return;
        // just after our own play the phone's state still reads "paused"
        if (mediaState() == 3 && now - g_mutePlayAt >= 3000) return;
        // the Assistant is listening or talking: the phone has paused the music itself, and the key would be its own
        if (access(NBT_RAM_VOICE, F_OK) == 0 || access(NBT_RAM_MIC_OPEN, F_OK) == 0) return;
        g_mutePaused = true;
        g_mutePauseAt = now;
        wheelKeyLine(85, 1, "MUTE_PAUSE");
        wheelKeyLine(85, 0, "MUTE_PAUSE");
    } else {
        g_mutePaused = false;
        if (!sessionRunning() || noPlayInCall("UNMUTE_PLAY")) return;
        // 85 toggles: not when it plays again already (just after our pause the state still reads "playing")
        if (mediaState() == 2 && now - g_mutePauseAt >= 1500) return;
        g_mutePlayAt = now;
        wheelKeyLine(85, 1, "UNMUTE_PLAY");
        wheelKeyLine(85, 0, "UNMUTE_PLAY");
    }
}

// Steering wheel volume +/- (15/02 401: 00 00 02 01 up, 00 00 01 01 down, 00 00 00 00 released)
void onWheelVolume(const nbt::most::View& m) {
    if (m.len < 2) return;
    const long long now = nowMs();
    bool active = false;
    if (m.len >= 4) active = (m.data[2] == 0x01 || m.data[2] == 0x02) && m.data[3] != 0;
    else {
        for (size_t i = 0; i < m.len; ++i)
            if (m.data[i]) { active = true; break; }
    }
    if (active) {
        g_volKeyAt = now;
        g_volWheelHeld = true;
        g_volWheelHeldAt = now;
    } else if (g_volWheelHeld) {
        g_volWheelHeld = false;
        g_volKeyAt = now;
    }
}

// The radio panel's other keys (discussion 40: its next / previous buttons do nothing with Android Auto): which
// 15/0C function they send is not known yet, so every other function is logged with its bytes, the first 20 messages
// of each (C02 is the favourite keypad, above).
static void logPanelKey(const nbt::most::View& m) {
    static unsigned fkts[16], counts[16];
    static int n = 0;
    int i = 0;
    while (i < n && fkts[i] != m.fkt) ++i;
    if (i == n) {
        if (n == 16) return;
        fkts[n] = m.fkt;
        counts[n++] = 0;
    }
    if (++counts[i] > 20) return;
    char hex[3 * 16 + 1] = "";
    for (size_t k = 0; k < m.len && k < 16; ++k) snprintf(hex + 3 * k, 4, " %02X", m.data[k]);
    printf("[Panel] 15/0C fkt %03X, %u bytes:%s\n", (unsigned)m.fkt, (unsigned)m.len, hex);
}

static void panelSkip(const nbt::most::View& m) {
    static int last = 0;
    const int dir = panel::skip(m.data, m.len, last);
    if (!dir) return;
    const char* const what = dir > 0 ? "PANEL_NEXT" : "PANEL_PREVIOUS";
    if (!panel::toPhone(sessionRunning(), g_lastSource, g_auxSource, g_callActive)) {
        printf("[Panel] %s: left to iDrive (session %d, source %02X, call %d)\n", what, sessionRunning() ? 1 : 0,
               g_lastSource < 0 ? 0xFF : g_lastSource, g_callActive ? 1 : 0);
        return;
    }
    const unsigned key = dir > 0 ? 87 : 88;   // KEYCODE_MEDIA_NEXT / _PREVIOUS
    wheelKeyLine(key, 1, what);
    wheelKeyLine(key, 0, what);
}

// Dashboard volume knob (15/0C C01: 02 01 right, 01 01 left, 00 00 released) and mute button (15/0C C04: 01 pressed)
void onVolKnob(const nbt::most::View& m, void*) {
    if (m.fkt != 0xC01 && m.fkt != 0xC04) logPanelKey(m);
    if (m.fkt == panel::kFkt) { panelSkip(m); return; }
    if (m.len < 1) return;
    const long long now = nowMs();
    if (m.fkt == 0xC04) {
        if (m.data[0] == 0x01) {
            g_muteKeyAt = g_volKeyAt = now;
            pthread_mutex_lock(&g_muteMx);
            if (now - g_muteCopyAt > 300) g_muteKeyCount = 0;   // a new press
            g_muteCopyAt = now;
            int i = 0;
            while (i < g_muteKeyCount && g_muteKeyMsg[i].dst != m.dst) ++i;
            if (i == g_muteKeyCount && i < kMuteCopies) {
                nbt::most::Msg& c = g_muteKeyMsg[g_muteKeyCount++];
                c.txType = 0; c.varTag = 1; c.varVal = 0; c.hdrTag = 0xFFFFu;
                c.dst = m.dst; c.src = m.src; c.fblock = m.fblock; c.inst = m.inst; c.fkt = m.fkt; c.opType = m.op;
                printf("[Volume] mute key %04X->%04X\n", m.src, m.dst);
            }
            pthread_mutex_unlock(&g_muteMx);
        }
    } else if (m.fkt == 0xC01) {
        if (m.data[0] == 0x01 || m.data[0] == 0x02) {
            g_volKeyAt = now;
            g_volKnobHeld = true;
            g_volKnobHeldAt = now;
        } else if (m.data[0] == 0x00 && g_volKnobHeld) {
            g_volKnobHeld = false;
            g_volKeyAt = now;
        }
    }
}

void onVolume(const nbt::most::View& m, void*) {
    static unsigned long n = 0, ignored = 0;
    if (m.len < 5) return;
    const long long now = nowMs();
    const unsigned level = be16(m.data + 1), kind = m.data[3], max = m.data[4] ? m.data[4] : 100;
    const unsigned type = kind == 0 ? 1 : kind == 0x19 ? 2 : 0x100 + kind;
    if (level == 0 && now - g_muteKeyAt < 1000) g_muted = true;
    else if (level > 0) g_muted = false;
    // an entertainment volume above 0 by itself (a source switch) also ends the mute, but not while our prompt
    // connection is up: what the car reports then is not known to be the music's
    if (kind == 0 && level > 0 && !g_promptBuilt && g_mediaMuted) {
        pthread_mutex_lock(&g_muteMx);
        g_mediaMuted = false;
        pthread_mutex_unlock(&g_muteMx);
        unlink(NBT_RAM_MUTED);
    }
    // Only show the popup in response to user volume controls (knob, mute, wheel +/-); ignore unsolicited
    // C08 broadcasts that the audio master sends on source switches or prompt/call transitions.
    // Real volume steps arrive within ~150 ms; 100F sends a revert C08 (01 00 entertainment) ~500 ms after
    // telephone volume adjustments (seen in the car), so keep the post-key window tight (350 ms) and suppress
    // entertainment (kind 0) C08 while a telephone call is active or right after a telephone volume step.
    const bool userVol = (now - g_volKeyAt < 350) || (now - g_muteKeyAt < 600) ||
                         (g_volKnobHeld && now - g_volKnobHeldAt < 10000) ||
                         (g_volWheelHeld && now - g_volWheelHeldAt < 10000);
    if (!userVol) {
        if (++ignored <= 20)
            printf("[Volume] %u of %u (%02x %02x: ignored, no volume key)\n", level, max, m.data[0], kind);
        return;
    }
    if (kind == 0 && (g_bmwMicBusy || now - g_telVolAt < 1500)) {
        if (++ignored <= 40)
            printf("[Volume] %u of %u (%02x %02x: ignored, entertainment during call)\n", level, max, m.data[0], kind);
        return;
    }
    if (kind == 0x19) g_telVolAt = now;
    else if (kind == 0) {
        mutePauseIfNeeded(now);
        // for aa_media_out: the mute is for the music only, navigation and the Assistant go over b8 while it is on
        pthread_mutex_lock(&g_muteMx);
        if (g_muted && !g_mediaMuted) g_sawSilent = false;
        g_mediaMuted = g_muted;
        pthread_mutex_unlock(&g_muteMx);
        if (!g_muted) unlink(NBT_RAM_MUTED);
        else if (FILE* f = fopen(NBT_RAM_MUTED, "w")) fclose(f);
    }
    char line[64], tmp[64];
    const int k = snprintf(line, sizeof(line), "%lu %u %u %d %u\n", ++n, level, max, g_muted ? 1 : 0, type);
    snprintf(tmp, sizeof(tmp), "%s.tmp", kVolumeFile);
    const int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    const bool ok = write(fd, line, (size_t)k) == k;
    close(fd);
    if (ok) rename(tmp, kVolumeFile);
    if (n <= 20 || (kind && n <= 200))
        printf("[Volume] %u of %u%s (%02x %02x: %s)\n", level, max, g_muted ? ", muted" : "", m.data[0], kind,
               type == 1 ? "entertainment" : type == 2 ? "telephone" : "other");
}

// main thread: the phone's music started under the radio's mute (played on the phone, by the Assistant): the mute off.
// Once per mute, and only after the music was seen not playing under it (a phone that ignored our pause stays muted).
void unmuteIfNeeded(nbt::most::Client& most) {
    pthread_mutex_lock(&g_muteMx);
    int copies = 0;
    nbt::most::Msg m[kMuteCopies];
    if (g_mediaMuted && g_muteKeyCount && sessionRunning() && g_lastSource == (int)g_auxSource && !g_bmwMicBusy &&
        access(NBT_RAM_CAR_CALL, F_OK) != 0 && access(NBT_RAM_VOICE, F_OK) != 0 && access(NBT_RAM_MIC_OPEN, F_OK) != 0) {
        if (mediaState() != 2) g_sawSilent = true;
        else if (g_sawSilent) {
            copies = g_muteKeyCount;
            for (int i = 0; i < copies; ++i) m[i] = g_muteKeyMsg[i];
            g_mediaMuted = false;
            g_mutePaused = false;                     // it plays already: no play key from the unmute
            g_muteKeyAt = g_volKeyAt = nowMs();       // the volume coming back is the popup's, as after the key
        }
    }
    pthread_mutex_unlock(&g_muteMx);
    if (!copies) return;
    printf("[Volume] the music plays under the mute: mute key to take it off, to %d address(es)\n", copies);
    for (uint8_t down = 1;; down = 0) {
        for (int i = 0; i < copies; ++i) {
            m[i].data.assign(1, down);
            most.send(m[i]);
        }
        if (!down) break;
        usleep(100000);
    }
}

}  // namespace knob
