// iDrive plugin: calls: iDrive's call screen
#include "plugin.hpp"

namespace plug __attribute__((visibility("hidden"))) {

long long g_backKeyAtMs=0,g_ownBackMs=-100000;

long long g_callStartMs=0,g_callEndMs=0,g_callShowMs=-100000,g_driverLeftMs=-100000,g_callShowAtMs=0,g_lostSinceMs=0;

bool g_callUp=false,g_callOverUs=false;

bool onCallInfo(void*,const bmw::BasicString<unsigned short>&){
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
