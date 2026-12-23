// nbt_knob's shared state and functions, one section of declarations after another, as its .cpp files use them.
#ifndef KNOB_HPP
#define KNOB_HPP

// nbt_knob - iDrive controller -> Android Auto key events for the original NBT (in the installed package, car-proven
// since 2026-11-07).
//
// Observe-only: it registers one DSI client on the MOST server and receives COPIES of the controller's status messages
// (FBlock 0xE5). Nothing is ever sent to the controller or any other function block; the HMI keeps receiving every event.
// The MOST/DSI client and the decoder are the NBT-AAD reference code (src/platform, PolyForm Noncommercial,
// notices kept), adapted for this NBT: libsys_dsi_colibry.so.3, MOSTSubSystemIntel.DSYSMOSTServer 4.4.
//
// Mapping wanted by the user:
//   turn            -> rotary (keycode 65536, delta)   = focus forward / back in Android Auto
//   tilt up/down/left/right -> DPAD_UP/DOWN/LEFT/RIGHT (19..22)
//   push            -> DPAD_CENTER (23)
//   BACK key        -> BACK (4)
//   MEDIA, COM (RADIO), NAV, MAP (TEL) -> the phone's own apps while a session runs (app_keys.cpp)
//   MENU, OPTION    -> iDrive's (they leave the Android Auto page)
// Each event is one text line written to the FIFO the Android Auto session reads (nbt_androidauto, aa_video_capture.cpp):
//   "R <keycode> <delta>\n"   or   "K <keycode> <1 down|0 up>\n"
// While /fs/ram3/nbt-aa-hidden exists (Android Auto page not on screen) presses are not forwarded; releases always are,
// so the phone never keeps a key held down.
//
// The hold state is iDrive's TerminalUI page in full screen (aa_entry_plugin): iDrive gives it the
// controller, so tilts and BACK no longer move iDrive; the tricks this program used to keep iDrive on the page (BACK
// after a tilt right, the BACK guard and the tilt left guard: C20 messages sent to the HMI) are gone. It still sends a
// hard key to the HMI for the HMI plugin (NAV after the parking assistant). Car-tested with nbt_key: this controller
// speaks the older CCS protocol, E5/01 fkt C20 from 3002 to 2025, one event per message, [2] = message counter; ours
// copy the controller's addresses and continue its counter. Only for C20 controllers (C46/C47 ones: not implemented).
//
// Steering wheel roller (user: phone audio over AUX, so the wheel's skip buttons did nothing): MOST FBlock
// 0x15 instance 02, op Status, src 3002, one byte each (car trace 2026-11-12, every message arrives twice, once per HMI
// receiver):
//   fkt C30  0x80 = one step up, 0x7e = one step down, 0x7f = no step (also sent with every press)
//   fkt C31  01 pressed, 00 released
// Startup NEXT (once per start, Android Auto skipped to the next song; knob.log of that boot showed one
// WHEEL_UP ~30-60 s after start with nobody touching the roller): the first C30 after nbt_knob starts is a status
// report, not a turn, and is only taken as the baseline now; and only 0x80 / 0x7e count as one step (before, any value
// above / below 0x7f did). The raw value is logged.
// Phone list (the roller also skipped songs while scrolling the contact list opened with the steering
// wheel phone button). Car trace 2026-11-17: the phone button = 15/02 fkt 400 (01 pressed, 00 released); nothing on MOST
// marks the list closing. So after the phone button the roller stays with iDrive until it has been still for
// NBT_LIST_HOLD_S seconds (default 4, the list's own timeout: user request, it closes 4 s after the last turn;
// every step inside the list restarts the time). 0 = off.
// Forwarded as Android Auto media keys, also while the Android Auto page is not on screen: up -> NEXT 87,
// down -> PREVIOUS 88 (as the cluster's track list shows them: next on top; 2026-11-28 to 12-03 the
// other way round), press -> PLAY_PAUSE 85. Override / switch off with NBT_WHEEL_UP / _DOWN / _PUSH = keycode / 0.
// iDrive still gets the roller too.
// 2026-11-13 (user): only while the audio source is AUX (the phone's audio); on Bluetooth / radio the roller is left to
// iDrive alone. Source from the C03 status below (asked for at start); still unknown = treated as AUX.
// NBT_WHEEL_AUX_ONLY=0: always forward, as before.
//
// AUX source + Android Auto in front (user: phone audio over AUX; favourite button 7 = the AUX page, which
// switches the source; favourite button 8 = the Android Auto entry, which leads straight to the picture while the
// session runs): when the first session of this service is running, nbt_knob presses favourite 7, waits 1.5 s, then
// presses favourite 8. So the car starts into Android Auto with AUX as the source. Later sessions (replug, drop-out)
// press nothing. Car trace 2026-11-12: favourite keypad = FBlock 15 instance 0C fkt C02 op Status, from 3002 to the
// HMI, 8 bytes = one per button, byte N-1: 02 -> 01 (~110 ms) -> 00 (~60 ms). The HMI's address is the destination of
// the controller's periodic E5/0F C06 (every 2 s). NBT_AUX_FAVORITE / NBT_AA_FAVORITE = button 1..8, 0 = off
// (defaults 7 / 8: what these buttons hold in THIS car; a favourite can also hold a phone number).
// 2026-11-13 (user): only favourite 8, as soon as the session runs - AUX is usually the source already, and another
// source may be wanted. NBT_AUX_FAVORITE now defaults to 0 (set it to 7 for the old AUX press).
// Switch ("Start at boot" in the Android Auto menu): only once per boot (marker /fs/ram3/nbt-aa-fav-done,
// so restarting Android Auto presses nothing), and not while the file start-at-boot.off exists in the package
// (/var/opt/hmi/data/rw/NbtWiredAutoRT; the menu creates / deletes it, read when the session starts).
// 2026-11-17: no favourite button any more (user: free favourite 8). nbt_knob creates /fs/ram3/nbt-aa-show and the HMI
// plugin brings the picture to the front with its focus event (car: works while another screen is in front).
// The favourite code stays for NBT_AUX_FAVORITE (off by default).
//
// Pause on source change (user: phone audio over AUX; music should stop when iDrive switches away from AUX).
// Car trace 2026-11-12 (AUX -> Bluetooth -> AUX -> Radio -> AUX): on every source switch 100E sends FBlock 03 inst 00
// fkt C03 op Status to the HMI (and 2011 / 2038): first "00 00" (2 bytes, the old source off), then 5 bytes with the new
// source in byte 3: BB = AUX, C7 = Bluetooth audio, 01 = radio. When the source leaves AUX while Android Auto runs,
// nbt_knob sends PLAY_PAUSE (85) to the phone; when it comes back to AUX and that pause was ours, PLAY_PAUSE again.
// Not MEDIA_PAUSE 127 / MEDIA_PLAY 126: car test, after a 127 the phone dropped the session and reconnected; 85 is
// the key the steering wheel push has sent without trouble. Drawback: 85 toggles, so music that was already paused when
// AUX was left starts (unheard, the source is not AUX) and is paused again on the way back. So the key goes out only
// while the phone reports "playing": the session writes the phone's media state to /fs/ram3/nbt-aa-media (2 = playing,
// 3 = paused, car test); no file = unknown = as before.
// Current source at start (car: nbt_key source): a Get of 03/00 C03 is refused (Error 05), but a
// notification registration with 100E (03/00 fkt 001 Set {01, our device id, 0C 03}) is answered at once with the
// current C03 status, and later switches come to us as well. nbt_knob registers whenever its MOST link comes up and
// clears the registration (02 ...) when it ends normally.
// Source switch (car: nbt_key cm): 03/00 fkt 053 op StartResultAck to 100E, data {handle hi, handle lo,
// source hi, source lo}: "00 10 00 bb" switched the car to AUX (C03 to the HMI, then ResultAck "00 10"); with 2 or 3
// bytes 100E answers ErrorAck "06 01" (parameter 1 wrong). No HMI page change, the picture stays.
// Play -> AUX: when the phone's media state changes to playing (2) while a session runs and the known
// source is not AUX, nbt_knob switches the source to AUX that way. Only on the change to "playing" (session start with
// autoplay, play on the phone / wheel / in Android Auto), so leaving AUX while music plays is not undone.
// NBT_PLAY_AUX=0 off.
// NBT_AUX_SOURCE = source byte of AUX (hex, default BB), NBT_AUX_PAUSE=0 off, NBT_AUX_RESUME=0 pause only.
// 2026-11-18: with Android Auto sound in the car (aa_media_out) native_service sets NBT_AUX_SOURCE=f6 (main source
// f6, io-amp input input_stereo_1; since 2026-12-06 f3, input_multich_0, and NBT_AUX_OPENS_AA=1) and NBT_AUX_OPENS_AA=0:
// everything above that says AUX then means f6 (now f3), and iDrive's
// own AUX stays factory. Without NBT_AUX_SOURCE the phone's source is AUX.
//
// usage: nbt_knob --probe                 only dlopen the DSI library and resolve its symbols (no connection)
//        nbt_knob [--seconds N] [--fifo PATH]   observe and forward (default FIFO /fs/ram3/nbt-aa-native/input.fifo)
// Environment: NBT_MOST_ROLE / NBT_MOST_MAJOR / NBT_MOST_MINOR, NBT_DSI_LIB, NBT_KNOB_INST, NBT_KNOB_CCS_INST,
//              NBT_KNOB_INVERT=1, NBT_KEY_<MENU|BACK|OPTIONS|COM|MEDIA|NAV|MAP>=keycode (0 = keep for iDrive)
#include "../common/nbt_paths.h"
#include "most/client.hpp"
#include "kombi_list.hpp"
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
#include <string>
#include <vector>

// knob.log: every line begins with the time since the head unit started (log_stamp.hpp). Off for --trace (those lines
// carry their own time) and for --probe.
#include "log_stamp.hpp"
#include "panel_keys.hpp"

namespace knob {
#define printf stamped
extern volatile sig_atomic_t g_stop;
void onSignal(int);
extern const char* g_fifo;
extern pthread_mutex_t g_mx;
extern unsigned g_sent, g_dropped;
void forward(const char* line, size_t n);
long long nowMs();
extern pthread_mutex_t g_backMx;
extern uint16_t g_ccsSrc, g_ccsDst;
extern uint16_t g_selfDev;
extern bool g_counterKnown;
extern uint8_t g_ccsCounter;
extern long long g_ownC20Until;
extern const char* g_ownKey;
// The message a key event comes from (onE5, registered before CcsInput: it runs first for every E5 message, CcsInput's
// decoder right after it in the same dispatch). Car 2026-12-04, NAV to Android Auto:
//   - a driver's NAV within 1 s of a BACK of ours was taken for our own key and dropped (the rule then: every key
//     within 1 s of one of ours). Now our own is a key from our own device, or within 1 s the very key we sent.
//   - ~1-3 s after NAV over Android Auto, as iDrive opened its navigation, a "MAP" key (TEL on this controller) came that
//     nobody pressed: the phone app was asked for and the plugin sent BACK. A key counts as the driver's only
//     from the controller: the source and protocol of its knob turns (C10: the older CCS protocol, keys in C20; C46:
//     CCS35up, keys in C47 / C4F). Every hard key's message goes to the log (which one that MAP was is not known yet).
struct E5Msg { bool valid; uint16_t src, dst, fkt; uint8_t inst, op, len, d[8]; };
extern E5Msg g_e5;
extern uint16_t g_ctrlSrc;
extern int g_ctrlProto;
bool sessionRunning();
bool aaActive();
void onE5(const nbt::most::View& m, void* user);
uint8_t nextCounter(uint8_t c);
nbt::most::Msg hardKeyMsg(uint16_t src, uint16_t dst, uint8_t counter, bool down, uint8_t bit);
nbt::most::Msg rebaseMsg(uint16_t src, uint16_t dst);
unsigned wheelKey(const char* name, unsigned dflt);
extern unsigned g_wheelUp, g_wheelDown, g_wheelPush;
extern int g_pushLongMs;
void wheelKeyLine(unsigned key, int down, const char* what);
extern unsigned g_auxSource;
extern int g_lastSource;
extern bool g_wheelAuxOnly;
bool wheelAllowed(const char* what);
namespace kl {

enum Ev { kTurn, kPush };
void event(int ev, int arg);
}  // namespace
extern unsigned g_listHoldMs;
void onVoiceButton(const nbt::most::View& m);   // below, with the audio source
void onWheelVolume(const nbt::most::View& m);
void onWheel(const nbt::most::View& m, void*);
extern bool g_auxPause, g_auxResume;
extern bool g_wePaused;
extern long long g_auxLeftMs;
extern pthread_mutex_t g_auxMx;
int mediaState();
bool sourceNotification(nbt::most::Client& most, bool set);
extern long long g_ourSourceRequestMs;
extern int g_sourceBeforeOurSwitch;
extern bool g_auxOpensAa;
unsigned connectionCmd(nbt::most::Client& most, unsigned fkt, unsigned conn);
const char* const kOutWant = NBT_RAM_OUT_WANT;
bool requestSource(nbt::most::Client& most, unsigned source);
void auxPendingIfNeeded(nbt::most::Client& most);

// --- Android Auto prompts while another source plays (aa_media_out) ---
// The session writes prompts that come while the main source is not the phone's into io-amp input_stereo_3 and
// creates kPromptReq; nbt_knob then builds connection b8 (the browser: interrupting, mutes the main source, plays
// input_stereo_3; car-tested with nbt_key + nbt_a2i_beep), writes kPromptReady when 100E has built it and removes it
// (054) once kPromptReq is gone. kSourceFile tells the session the current main source.
const char* const kSourceFile = NBT_RAM_SOURCE;
const char* const kPromptReady = NBT_RAM_PROMPT_READY;
extern unsigned g_promptConn;
extern bool g_promptBuilt;

// The Google Assistant: from the phone's voice session START to its STOP (the session creates and removes
// kVoice; aa_mic creates kMicOpen while the microphone is open), while another source plays (radio, Bluetooth, ...),
// b8 is built as for a prompt: the main source is muted, so the Assistant hears the driver and its answer is heard,
// however long listening, thinking and answering take. Not on the phone's own source: the phone handles its music.
const char* const kVoice = NBT_RAM_VOICE;
void promptRouteIfNeeded(nbt::most::Client& most);
void promptRouteEnd(nbt::most::Client& most);   // at our exit: the mute back, b8 gone
void onSourceResult(const nbt::most::View& m, void*);
extern volatile bool g_bmwMicBusy;
bool isBmwMicConnection(unsigned id);
bool noPlayInCall(const char* what);
struct RedirectState { bool active; const char* key; long long t0, backAt; unsigned changes0, s0; bool backSent; };
void onScrInfo(uint32_t id, const uint8_t* p, uint32_t len, void*);
void onScrStatus(const nbt::most::View& m, void*);
void screenIfNeeded(nbt::most::Client& most);
extern long long g_sourceBackUntil;
bool redirectKey(const char* key, unsigned aaKey);
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what);
void redirectIfNeeded(nbt::most::Client& most);
extern bool g_callPause;
extern bool g_callActive, g_callPaused;
bool isCallConnection(unsigned id);
extern bool g_voicePaused, g_voiceMuted;
extern int g_auxState;
extern pthread_mutex_t g_voiceMx;
void voiceResume(const char* why);
void onVoiceButton(const nbt::most::View& m);
void voiceIfNeeded();
extern long long g_callGoneMs;
void callOver();
void callState(int call, bool other);
void callIfNeeded();

// ===== bluetooth.cpp =====
void onBtUnit(const nbt::most::View& m, void*);
void onTelephone(const nbt::most::View& m, void*);
void bluetoothIfNeeded(nbt::most::Client& most);
void bluetoothFinish(nbt::most::Client& most);

void onSource(const nbt::most::View& m, void*);
extern uint16_t g_hmiDev, g_hmiSrc;
void onE5Periodic(const nbt::most::View& m, void*);
extern unsigned g_auxButton, g_aaButton;
extern long long g_favNextCheck;
const char* const kFavDone = NBT_RAM_FAV_DONE;                          // the first session of this boot
// "Connect automatically" unticked in the menu (replaces "Start at boot" / start-at-boot.off): the session
// only starts after the driver opened our page, which then is on screen already
const char* const kFavOff = NBT_SET_GATE_ON;
// A phone session starts (until then "start at boot", once per boot): each session native_service
// starts (session=N in /fs/ram3/nbt-aa-state, state=running, and its picture about to come) is taken once; the number taken is kept in
// kSessionDone, so a restarted nbt_knob does not take the same session again.
//   - "Open when connected" (Advanced, open-on-connect in the package: "never", "always"; none = "At startup", the
//     first session of this boot, as start at boot did): the show request. Not with "Connect automatically" unticked
//     (gate-on): that session only started because the driver opened our page.
//   - "Resume playback when connected" (Advanced, ticked unless resume-off): the car's source goes to
//     Android Auto's and the phone plays, exactly what "Play audio from ..." does (kListen, listenIfNeeded:
//     never a pause). Not while a call is up (nbt-aa-car-call).
//   - NBT_AUX_FAVORITE (by hand, off by default): favourite button N, as before.
const char* const kSessionDone = NBT_RAM_SESSION_DONE;
const char* const kOpenOnConnect = NBT_SET_OPEN_ON_CONNECT;
const char* const kResumeOff = NBT_SET_RESUME_OFF;
void pressFavourite(nbt::most::Client& most, uint16_t src, uint16_t dst, unsigned button);
extern bool g_playAux;
extern int g_prevMedia;
extern long long g_mediaNextCheck;
void playSwitchIfNeeded(nbt::most::Client& most);
void restoreSourceIfNeeded(nbt::most::Client& most);

unsigned be16(const uint8_t* p);
void onWheelVolume(const nbt::most::View& m);
void onVolKnob(const nbt::most::View& m, void*);
void onVolume(const nbt::most::View& m, void*);
bool takeMutePause();   // true once if the phone is paused because of the mute key
const unsigned kMuteConn = 0x08;   // the audio master's connection that is the radio's mute
void carMute(bool on);          // from the connection table
void unmuteIfNeeded(nbt::most::Client& most);   // music playing under the radio's mute takes it off
const char* const kAuxSourceFile = NBT_RAM_AUXSOURCE;
void listenIfNeeded(nbt::most::Client& most);
void sourceBackIfNeeded(nbt::most::Client& most);
void resumeBackIfNeeded(nbt::most::Client& most);
void favouritesIfNeeded(nbt::most::Client& most);
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what);
void tuiKeysIfNeeded(nbt::most::Client& most);
void oemIfNeeded(nbt::most::Client& most);
void sendHmiKey(nbt::most::Client& most, uint8_t bit, const char* what);
void onKnob(const nbt::car::CcsEvent& ev, void*);
extern unsigned g_traced;
extern int g_filter[8], g_filter_n;
extern int g_notify[4], g_notify_n;
void notifyAll(nbt::most::Client& most, bool set);
extern unsigned g_mydev;
void onTap(const nbt::most::View& m, nbt::most::MsgClass, void*);
int probe();
namespace kl {
enum Kind { kNone, kMedia };
enum { kMediaMs = 10000, kHmiAfterMs = 40, kSubscribeMs = 10000 };
extern pthread_mutex_t g_mx;
struct Event { int ev, arg; };
extern uint16_t g_hmiDev;
void event(int ev, int arg);
void onKombi(const nbt::most::View& m, void*);

struct List {
    Kind kind;
    std::vector<kombi::Row> rows;
    std::vector<std::string> act;   // per row: what its push does ("" = not selectable)
    kombi::Info info;
    unsigned focus, active;         // 1-based, 0 none
    uint8_t id;
    long long until;                // it closes then
    long long sentMs;
};
void send(nbt::most::Client& most, uint16_t fkt, const std::vector<uint8_t>& d, uint32_t tx);
void show(nbt::most::Client& most, const char* why);
void close(nbt::most::Client& most, const char* why);
void step(nbt::most::Client& most);
void finish(nbt::most::Client& most);
}  // namespace

}  // namespace knob
#endif
