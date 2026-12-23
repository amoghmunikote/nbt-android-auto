// iDrive plugin: calls: iDrive's call screen
#include "plugin.hpp"
#include "call_cover.hpp"

namespace plug __attribute__((visibility("hidden"))) {

long long g_backKeyAtMs=0,g_ownBackMs=-100000;

long long g_callStartMs=0,g_callEndMs=0,g_callShowMs=-100000,g_driverLeftMs=-100000,g_callShowAtMs=0,g_lostSinceMs=0;

bool g_callUp=false,g_callOverUs=false;

bool g_covering=false;

static long long g_callInfoMs=0;   // communication.currentCallInfo changed

static long long g_callTryMs=0;    // the loss of focus the early show request was sent for

static CallCover callNow(bool running) {
    CallCover c;
    c.running=running;c.focused=entry.holdFocused();
    c.camera=g_pdcActive||g_gear==kGearReverse;c.cameraKnown=g_oeAppMgrHooked;
    c.leaveKey=access(kLeave,F_OK)==0;c.callNow=access(kCall,F_OK)==0;
    c.callUp=g_callUp;c.overUs=g_callOverUs;c.infoMs=g_callInfoMs;
    c.now=now_ms();c.lostMs=g_lostSinceMs;c.driverLeftMs=g_driverLeftMs;
    return c;
}

bool callCover(bool running,bool* known) {
    const CallCover c=callNow(running);
    if(known)*known=callKnown(c);
    return callCovers(c);
}

// TargetPoll, every 250 ms: the picture over iDrive's call screen, our page asked for under it (call_cover.hpp)
void callCoverStep(Entry* e,long long now,bool running) {
    if(g_covering&&access(kLeave,F_OK)==0){g_driverLeftMs=now;e->check(10);}   // no change of focus brings the Checker
    const CallCover c=callNow(running);
    const bool known=callKnown(c);
    const bool cover=known&&access(kHidden,F_OK)!=0&&callCovers(c);
    if(cover!=g_covering){
        g_covering=cover;
        if(!cover&&!e->holdFocused())touch(kHidden);   // too long, a camera, or iDrive by the driver's choice
        plog(cover?"call: Android Auto's picture stays over iDrive's call screen":
             "call: the picture no longer covers iDrive (our page is back, a key, a camera or too long)",0);
    }
    if(cover&&g_callTryMs!=g_lostSinceMs&&now-g_lostSinceMs>=kCallTryMs){
        g_callTryMs=g_lostSinceMs;
        touch(kShowRequest);
        plog("call: our page asked for under the picture (show request)",0);
    }
}

bool onCallInfo(void*,const bmw::BasicString<unsigned short>&){
    g_callInfoMs=now_ms();
    plog("CDS communication.currentCallInfo changed",0);
    return true;
}

// Decoder mode at boot (seen in the car): shown before about 34-40 s of uptime, nbt_decoder's window stalls for good
// (boot timing). Only nbt_knob's "start at boot" waited; NAV at 33.5 s brought the picture up at 34.6 s and
// iDrive's own screen stayed. Every show request now waits until decoder.showdelay (default 40) s of uptime: the request
// file stays and is taken by the first poll after that.
bool showTooEarly() {
    if(access(NBT_RAM_NATIVE_DECODER_MODE,F_OK)!=0)return false;
    static long minUp=-1;
    if(minUp<0){
        minUp=40;
        if(FILE* d=fopen(NBT_SET_DECODER_SHOWDELAY,"r")){
            long v;
            if(fscanf(d,"%ld",&v)==1&&v>=0&&v<=300)minUp=v;
            fclose(d);
        }
    }
    if(now_s()>=minUp)return false;
    static bool told=false;
    if(!told){told=true;plog("show request held until this many s of uptime (decoder mode)",(int)minUp);}
    return true;
}

}  // namespace plug
