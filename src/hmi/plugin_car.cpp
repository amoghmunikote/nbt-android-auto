// iDrive plugin: the car's values: gear, headlights
#include "plugin.hpp"

namespace plug __attribute__((visibility("hidden"))) {

// Early start: car log of 2026-11-17 - nothing post()ed ran before the page was first opened (the HMI calls
// PluginApp::start() only then), so the show request did nothing at boot. create() now calls start() itself (a later
// start() from the HMI finds state 1 and just returns true; init()/onInit still come from the HMI as before).
// Car data: CDS properties driving.gear and sensors.PDCStatus (names from NBT-AAD's EVO app), subscribed 3 s after
// create; every change goes to the plugin log and to /fs/ram3/nbt-aa-gear / nbt-aa-pdc. Car 2026-11-17: both exist on
// this NBT; '{"PDCStatus":1}' = parking assistant on screen, 2 = off; gear read '{"gear":15}' in P.
// Back after parking (after the parking assistant iDrive returned to its last screen, not to our picture
// Auto): when PDCStatus becomes 1 while the picture is on screen (no nbt-aa-hidden yet: the PDC value comes ~150 ms
// before the page loses focus), its end (2) creates the show request, so Android Auto comes back.
void cdsText(const bmw::BasicString<unsigned short>& v,char* out,size_t size) {
    const unsigned short* p=*reinterpret_cast<const unsigned short* const*>(&v);   // data_ = the UTF-16 text itself
    size_t n=0;
    while(p&&p[n]&&n<size-1){out[n]=p[n]<0x80?(char)p[n]:'?';++n;}
    out[n]=0;
}

void cdsLog(const char* name,const char* file,const bmw::BasicString<unsigned short>& v) {
    char text[160];cdsText(v,text,sizeof(text));
    char line[200];snprintf(line,sizeof(line),"CDS %s = '%s'",name,text);
    plog(line,0);
    int fd=open(file,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){size_t l=strlen(text);text[l]='\n';write(fd,text,l+1);close(fd);}
}

volatile int g_gear=-1;   // the last driving.gear number (pdc_state.hpp), -1 not known yet

bool onGear(void*,const bmw::BasicString<unsigned short>& v){
    cdsLog("driving.gear",NBT_RAM_GEAR,v);
    char text[160];cdsText(v,text,sizeof(text));
    const int g=carNumber(text);
    if(g>=0)g_gear=g;
    return true;
}

// Night mode (Waze stayed white at night): the core advertises the NIGHT_MODE sensor but nothing fed it,
// so the phone always got day. NBT-AAD's vehicle.dayNightChangeOver answers '{"error":400}' on this NBT: HmiMain3D's CDS
// table has no day/night property (seen in the car). controls.headlights ('{"headlights":%d}') is used instead and goes
// to /fs/ram3/nbt-aa-headlights, read by the session: headlights on = night.
bool onHeadlights(void*,const bmw::BasicString<unsigned short>& v){cdsLog("controls.headlights",NBT_RAM_HEADLIGHTS,v);return true;}

// The car's GPS for Android Auto (after valinet/nbt-aacp; Rainer Tok's): CDS navigation.GPSPosition,
// navigation.GPSExtendedInfo and driving.speedActual become one line in NBT_RAM_GPS at each change, which the session
// gives the phone as the car's location (aa_video_capture.cpp car_position). On unless the package has car-gps-off.
// The position is never logged. The position comes in degrees or, on some NBT software, in WGS84 32-bit units
// (degrees x 2^32 / 360); the heading counts counter-clockwise (90 = west).
static char g_gpsPos[256],g_gpsExt[256],g_gpsSpeed[64];

// the number of "key" in a CDS value
static bool gpsNumber(const char* text,const char* key,double* out) {
    char want[32];snprintf(want,sizeof want,"\"%s\":",key);
    const char* p=strstr(text,want);
    if(!p)return false;
    p+=strlen(want);
    char* end=0;
    const double v=strtod(p,&end);
    if(end==p)return false;
    *out=v;
    return true;
}

static long gpsRound(double x){return (long)(x<0?x-0.5:x+0.5);}

// "latE7 lonE7 speed(mm/s, -1 unknown) bearingE6 hasBearing altitude(cm) hasAltitude"; nothing without a position (none,
// out of range or 0 / 0). Written whole: the session reads it at any time
static void gpsWrite() {
    double la=0,lo=0,s=0,h=0,a=0;
    if(!gpsNumber(g_gpsPos,"latitude",&la)||!gpsNumber(g_gpsPos,"longitude",&lo))return;
    if(la>360||la<-360)la*=360/4294967296.0;
    if(lo>360||lo<-360)lo*=360/4294967296.0;
    if(!(la>=-90&&la<=90&&lo>=-180&&lo<=180)||(la>-0.001&&la<0.001&&lo>-0.001&&lo<0.001))return;
    const bool hs=gpsNumber(g_gpsSpeed,"speedActual",&s)&&s>=0&&s<=400,
               hh=gpsNumber(g_gpsExt,"heading",&h)&&h>=0&&h<=360,
               ha=gpsNumber(g_gpsExt,"altitude",&a)&&a>-500&&a<9000;
    char line[128];
    const int n=snprintf(line,sizeof line,"%ld %ld %ld %ld %d %ld %d\n",gpsRound(la*1e7),gpsRound(lo*1e7),
             hs?gpsRound(s/0.0036):-1L,hh&&h>0?gpsRound((360-h)*1e6):0L,hh?1:0,ha?gpsRound(a*100):0L,ha?1:0);
    const int fd=open(NBT_RAM_GPS ".new",O_WRONLY|O_CREAT|O_TRUNC,0600);
    if(fd<0)return;
    const bool whole=write(fd,line,(size_t)n)==n;
    close(fd);
    if(whole)rename(NBT_RAM_GPS ".new",NBT_RAM_GPS);
}

bool onGpsPosition(void*,const bmw::BasicString<unsigned short>& v){
    static bool told=false;
    if(!told){told=true;plog("car GPS: the car gives its position",0);}
    cdsText(v,g_gpsPos,sizeof g_gpsPos);gpsWrite();return true;}
bool onGpsExtended(void*,const bmw::BasicString<unsigned short>& v){cdsText(v,g_gpsExt,sizeof g_gpsExt);gpsWrite();return true;}
bool onSpeed(void*,const bmw::BasicString<unsigned short>& v){cdsText(v,g_gpsSpeed,sizeof g_gpsSpeed);gpsWrite();return true;}

bool carGpsOn(){return access(NBT_SET_CAR_GPS_OFF,F_OK)!=0;}

CdsSubscribe g_cds;

}  // namespace plug
