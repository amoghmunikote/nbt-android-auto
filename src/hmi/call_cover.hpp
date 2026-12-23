// The Android Auto picture over iDrive's call screens (after valinet/nbt-aacp PR 257, EdoKrajcir).
//
// The phone's calls run over the car's Bluetooth telephone, so iDrive brings its own call screen when a call comes, is
// answered and ends, and takes the focus from our page each time. The picture was hidden 150 ms later and came back only
// with the MENU and show request (~3.4 s): iDrive's phone menu was seen. The picture is a window of its own in front of
// iDrive's: it now stays there while our page is brought back under it. Until then the controller also reaches iDrive's
// call screen, so the time is limited and our page is asked for early (kCallTryMs), before the MENU.
#ifndef CALL_COVER_HPP
#define CALL_COVER_HPP

enum {
    kCallCoverMaxMs = 10000,  // our page not back by then: iDrive's page is shown
    kCallTryMs = 400,         // the first show request, after iDrive took the focus
    kCallWaitMs = 600,        // focus lost without a key: the call's connection may follow (0.3 .. 0.4 s, MINI F56)
    kCallInfoMs = 1000        // the same when iDrive's currentCallInfo changed around the loss of focus
};

struct CallCover {
    bool running;             // an Android Auto session runs
    bool camera;              // the parking assistant or reverse: never over it
    bool cameraKnown;         // iDrive's opening of a camera display is seen at once (oe_hooks): waiting is safe
    bool focused;             // our page has the focus: nothing to cover
    bool leaveKey;            // the driver pressed an iDrive key, not handled yet
    bool callNow;             // nbt_knob's call flag, as it is now
    bool callUp, overUs;      // the plugin's state of it (up to 250 ms behind): a call; over Android Auto until 6 s after it
    long long infoMs;         // iDrive's currentCallInfo changed last (0: never)
    long long now, lostMs;    // our page lost the focus (0: not known)
    long long driverLeftMs;   // the driver last left with an iDrive key
};

// a call over Android Auto is known, not only awaited: our page may be asked for
inline bool callKnown(const CallCover& c) { return c.callUp || c.overUs ? c.overUs : c.callNow; }

inline bool callCovers(const CallCover& c)
{
    if (!c.running || c.camera || c.focused || c.leaveKey || !c.lostMs || c.driverLeftMs >= c.lostMs)
        return false;
    const long long away = c.now - c.lostMs;
    if (c.callUp || c.overUs || c.callNow)
        return callKnown(c) && away < kCallCoverMaxMs;
    if (!c.cameraKnown)
        return false;
    return away < (c.infoMs && c.infoMs >= c.lostMs - kCallInfoMs ? kCallInfoMs : kCallWaitMs);
}

#endif
