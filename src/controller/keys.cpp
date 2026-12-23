// nbt_knob: the controller's keys
#include "knob.hpp"

namespace knob {

// --- keys for iDrive on the TerminalUI hold state ---
// The hold state is a TerminalUI page in full screen (aa_entry_plugin): iDrive gives it the controller (HmiMain3D
// CTerminalUIState::changeToFullscreeenView registers its view events, changeToNormalView unregisters them). Of the
// hard keys, MENU and BACK no longer reached iDrive (car: OPTION, COM, MEDIA, NAV, MAP still do).
//   BACK: goes to the phone, on the release, however long it was held; without a session it is iDrive's.
//   MENU: the picture hides (nbt-aa-leave, nbt-aa-hidden) and MENU is remembered.
// For a remembered key nbt_knob writes /fs/ram3/nbt-aa-tuikey; the plugin then puts the page back to normal view and
// answers with /fs/ram3/nbt-aa-rekey, on which the same key is sent to iDrive (within 3 s), which acts on it as usual.
static uint8_t g_rekeyBit = 0;          // under g_backMx: the hard key's sensor bit (MENU 01, BACK 02)

static const char* g_rekeyName = "";

static long long g_rekeyAt = 0;

static bool g_rekeyReady = false;       // under g_backMx: the plugin answered (normal view), the key can go

// MENU (second try): the full screen page keeps it from iDrive too, and iDrive acts on MENU on the press.
// The first try sent MENU again while the driver still held it, and iDrive did nothing (guess: a second press while
// its MENU is still down counts for nothing; BACK, which iDrive acts on at the release, worked the same way). So the
// MENU for iDrive goes only after the driver's MENU is released (or 3 s after the press, if no release comes).
static bool g_menuHeld = false;         // under g_backMx

static bool g_backHeld = false;         // under g_backMx: the driver's BACK is down on our page, not sent yet

static void leaveForIdrive(uint8_t bit, const char* name) {   // with g_backMx held
    g_rekeyBit = bit; g_rekeyName = name; g_rekeyAt = nowMs();
    int fd = open(NBT_RAM_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    fd = open(NBT_RAM_HIDDEN, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
    fd = open(NBT_RAM_TUIKEY, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0) close(fd);
}

// main thread, every loop: the plugin's answer -> the key to iDrive
void tuiKeysIfNeeded(nbt::most::Client& most) {
    if (unlink(NBT_RAM_REKEY) == 0) {
        pthread_mutex_lock(&g_backMx);
        const bool fresh = g_rekeyBit && nowMs() - g_rekeyAt < 3000;
        if (fresh) g_rekeyReady = true; else g_rekeyBit = 0;
        pthread_mutex_unlock(&g_backMx);
        if (!fresh) printf("[Knob] rekey asked, but no key for iDrive in the last 3 s\n");
    }
    pthread_mutex_lock(&g_backMx);
    if (!g_rekeyReady || (g_rekeyBit == 0x01 && g_menuHeld && nowMs() - g_rekeyAt < 3000)) {
        pthread_mutex_unlock(&g_backMx);
        return;
    }
    const uint8_t bit = g_rekeyBit;
    const char* const name = g_rekeyName;
    g_rekeyReady = false;
    g_rekeyBit = 0;
    pthread_mutex_unlock(&g_backMx);
    sendHmiKey(most, bit, name);
}

// The car's icon: the phone's "exit to car" (aa_video_capture) writes /fs/ram3/nbt-aa-oem: BACK for iDrive, the way the
// driver's MENU on our page goes (the
// plugin lets it through the full screen page, then it goes to iDrive: iDrive's menu).
void oemIfNeeded(nbt::most::Client& most) {
    if (unlink(NBT_RAM_OEM) != 0) return;
    pthread_mutex_lock(&g_backMx);
    leaveForIdrive(0x02, "BACK");
    pthread_mutex_unlock(&g_backMx);
    printf("[Knob] exit icon: leave Android Auto (BACK to iDrive)\n");
}

// main thread: one hard key press + release to iDrive, as the controller sends it
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what) {
    pthread_mutex_lock(&g_backMx);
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
    g_ownKey = bit == 0x01 ? "MENU" : bit == 0x02 ? "BACK" : "?";
    pthread_mutex_unlock(&g_backMx);
    printf("[Knob] %s to iDrive for the HMI plugin (%04X->%04X from the %s, counters %02x %02x%s)\n", what, src, dst, from,
           c1, c2, known ? "" : ", controller silent since boot: ff first");
    if (!known) { most.send(rebaseMsg(src, dst)); usleep(100000); }
    most.send(hardKeyMsg(src, dst, c1, true, bit));
    usleep(100000);
    most.send(hardKeyMsg(src, dst, c2, false, bit));
}

// our own key coming back (see g_e5): from our own device, or within 1 s of sendHmiKey the very key it sent
static bool ownKey(const nbt::car::CcsEvent& ev) {
    if (g_e5.valid && g_selfDev && g_e5.src == g_selfDev) return true;
    return nowMs() < g_ownC20Until && !strcmp(ev.what, g_ownKey);
}

void onKnob(const nbt::car::CcsEvent& ev, void*) {
    char line[48];
    int n;
    // a key, push or tilt: from the controller only (see g_e5); a hard key's message to the log
    if (ev.kind == 1 && !ev.cancel && g_e5.valid) {
        if (nbt::car::CcsDecoder::slotByName(ev.what) >= 0) {
            printf("[Knob]   %s %s from E5/%02X %03X op %X %04X->%04X:", ev.what, ev.down ? "down" : "up", g_e5.inst,
                   g_e5.fkt, g_e5.op, g_e5.src, g_e5.dst);
            for (unsigned i = 0; i < g_e5.len && i < sizeof(g_e5.d); ++i) printf(" %02x", g_e5.d[i]);
            printf("\n");
        }
        const int proto = g_e5.fkt == 0xC10 || g_e5.fkt == 0xC20 ? 1 : 2;
        if (g_ctrlProto && !(g_selfDev && g_e5.src == g_selfDev) && (g_e5.src != g_ctrlSrc || proto != g_ctrlProto)) {
            printf("[Knob] %s %s ignored: not the controller's (its knob turns: %04X, %s)\n", ev.what,
                   ev.down ? "down" : "up", g_ctrlSrc, g_ctrlProto == 1 ? "C10" : "C46");
            return;
        }
    }
    // BACK on the Android Auto page: the phone's (on the release)
    // BACK elsewhere: iDrive's
    if (ev.keycode == nbt::AAK_BACK && ev.kind == 1) {
        // our own BACK (sendHmiKey, for the HMI plugin) comes back here too: iDrive's, never the phone's (car
        // 2026-12-03: the plugin's BACK after a call also went to the phone as a BACK of the driver's)
        if (ownKey(ev)) {
            printf("[Knob] BACK %s: our own (HMI plugin), not for the phone\n", ev.down ? "down" : "up");
            pthread_mutex_lock(&g_backMx);
            g_backHeld = false;
            pthread_mutex_unlock(&g_backMx);
            return;
        }
        const bool hidden = access(NBT_RAM_HIDDEN, F_OK) == 0;
        pthread_mutex_lock(&g_backMx);
        if (ev.down && !ev.cancel && !hidden) {
            g_backHeld = true;
            pthread_mutex_unlock(&g_backMx);
            return;
        }
        if (!ev.down && g_backHeld) {
            g_backHeld = false;
            pthread_mutex_unlock(&g_backMx);
            if (ev.cancel) return;
            // no session (the main page is in full screen without one too, which keeps BACK from
            // iDrive): BACK is iDrive's, sent to it again (no phone to take it)
            if (!sessionRunning()) {
                pthread_mutex_lock(&g_backMx);
                leaveForIdrive(0x02, "BACK");
                pthread_mutex_unlock(&g_backMx);
                printf("[Knob] BACK, no session: for iDrive\n");
                return;
            }
            wheelKeyLine(nbt::AAK_BACK, 1, "BACK");
            wheelKeyLine(nbt::AAK_BACK, 0, "BACK");
            return;
        }
        pthread_mutex_unlock(&g_backMx);
    }
    if (!ev.keycode && ev.kind == 1 && !ev.down && !strcmp(ev.what, "MENU")) {   // MENU released: iDrive's MENU may go
        pthread_mutex_lock(&g_backMx);
        g_menuHeld = false;
        pthread_mutex_unlock(&g_backMx);
    }
    // our own hard key (sendHmiKey: MENU for iDrive's call screens, the driver's MENU sent again) comes back here too:
    // not the driver's, so no leave (car: the plugin took it for "the driver chose iDrive" and dropped its
    // show). Only that key (ownKey; car test: the driver's NAV right after our BACK was dropped as ours).
    if (!ev.keycode && ev.kind == 1 && ownKey(ev)) {
        printf("[Knob] %s %s: our own (HMI plugin), not the driver's\n", ev.what, ev.down ? "down" : "up");
        return;
    }
    // With a phone connected (see redirectKey) the controller's keys open Android Auto's own apps: MEDIA and RADIO (called
    // COM here) Now Playing, TEL (bit 40, "MAP" in ccs_decoder's names; car test: the key after NAV) the Phone
    // app, NAV the maps app. MENU (iDrive's main menu) and OPTION stay with iDrive.
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel) {
        // RADIO (COM) with the plugin's hook in: on the Android Auto page iDrive never sees it, so only the phone gets it;
        // anywhere else it is just the radio. Without the hook: as MEDIA.
        if (!strcmp(ev.what, "COM") && access(NBT_RAM_RADIO_HOOK, F_OK) == 0) {
            if (access(NBT_RAM_RADIO_OURS, F_OK) == 0) {
                wheelKeyLine(nbt::AAK_MEDIA, 1, "RADIO");
                wheelKeyLine(nbt::AAK_MEDIA, 0, "RADIO");
                printf("[Knob] RADIO: Android Auto's Now Playing (kept from iDrive)\n");
                return;
            }
        } else if ((!strcmp(ev.what, "MEDIA") || !strcmp(ev.what, "COM")) && redirectKey("MEDIA", nbt::AAK_MEDIA)) return;
        if (!strcmp(ev.what, "MAP") && redirectKey("TEL", nbt::AAK_TEL)) return;
        if (!strcmp(ev.what, "NAV") && redirectKey("NAV", nbt::AAK_NAVIGATION)) return;
    }
    // a hard key that stays with iDrive (MENU, OPTION, COM, MEDIA, NAV, MAP: keycode 0) while Android Auto is on
    // screen: tell the HMI page (aa_entry_plugin) that the driver wants iDrive, so it does not pull the page back
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel && access(NBT_RAM_HIDDEN, F_OK) != 0) {
        int fd = open(NBT_RAM_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        // and hide the picture at once: the plugin only reacts to a focus CHANGE of its hold state, which does not come
        // when the state had already lost the focus (car: MENU without effect after a while)
        fd = open(NBT_RAM_HIDDEN, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
        if (!strcmp(ev.what, "MENU")) {   // the full screen page keeps MENU from iDrive: sent again on its release
            pthread_mutex_lock(&g_backMx);
            leaveForIdrive(0x01, "MENU");
            g_menuHeld = true;
            pthread_mutex_unlock(&g_backMx);
        }
        printf("[Knob] %s: leave Android Auto (iDrive key)\n", ev.what);
        return;
    }
    // the same key while the picture is hidden (seen in the car): a show request may still be pending in the HMI plugin
    // (its retry after an ignored focus event), which must not pull Android Auto back over the iDrive screen chosen now
    if (!ev.keycode && ev.kind == 1 && ev.down && !ev.cancel) {
        int fd = open(NBT_RAM_LEAVE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) close(fd);
    }
    if (!ev.keycode) return;
    const bool release = ev.kind == 1 && !ev.down;
    if (!release && access(NBT_RAM_HIDDEN, F_OK) == 0) {
        printf("[Knob] %s ignored: Android Auto page not on screen\n", ev.what);
        return;
    }
    if (ev.kind == 2) n = snprintf(line, sizeof(line), "R %u %d\n", (unsigned)ev.keycode, ev.delta);
    else n = snprintf(line, sizeof(line), "K %u %d\n", (unsigned)ev.keycode, ev.down ? 1 : 0);
    if (n <= 0 || n >= (int)sizeof(line)) return;
    printf("[Knob->AA] %s %s", ev.what, line);
    forward(line, (size_t)n);
}

}  // namespace knob
