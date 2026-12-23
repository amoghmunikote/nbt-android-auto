// iDrive plugin: the Android Auto menu entry, its timers, and what the HMI loads
#include "plugin.hpp"

namespace plug __attribute__((visibility("hidden"))) {

void TargetPoll::run() {
    if(!app||!e||e->stopping){active=false;return;}
    pttTick();
    oeDeferredTick();   // deferred OE hold-state registration & text-id row label once integration finishes
    oeProcessLeaveBack(e);
    bool running=false;
    readStatus(&running);
    {   // after the parking assistant (see g_pdcFromUs): iDrive comes back into our app by itself, on the hold state
        const long long now=now_ms();
        if(g_pdcBack){
            g_pdcBack=false;
            // already back on the hold page (its focus came before the parking assistant's off; with the focus after it,
            // holdFocus shows the picture): the picture again
            if(running&&e->holdFocused()){if(unlink(kHidden)==0)plog("parking assistant off: iDrive is back on our page by itself, picture shown",0);}
            else if(running){
                g_pdcReturnUntil=now+6000;
                plog("parking assistant off: waiting for iDrive to bring our page back",0);
            }
        }
        if(g_pdcReturnUntil&&(e->holdFocused()||now>g_pdcReturnUntil)){
            plog(e->holdFocused()?"parking assistant off: iDrive brought our page back":
                 "parking assistant off: iDrive did not bring our page back within 6 s",0);
            g_pdcReturnUntil=0;
        }
    }
    {   // iDrive's call screens (see kCall)
        const long long now=now_ms();
        const bool up=access(kCall,F_OK)==0;
        if(up!=g_callUp){
            g_callUp=up;
            plog(up?"call: connection up":"call: connection gone",0);
            if(up){
                g_callStartMs=now;
                g_callOverUs=running&&(access(kHidden,F_OK)!=0||now-g_pageLeftMs<3000);
                if(g_callOverUs)plog("call over Android Auto: iDrive's call screens are sent back until 6 s after it",0);
                if(access(kHidden,F_OK)==0&&callCover(running)){   // its screen came long before the connection
                    unlink(kHidden);
                    plog("call: iDrive's call screen came first, Android Auto's picture over it again",0);
                }
            }
            else g_callEndMs=now;
        }
        if(running&&!e->holdFocused()){if(!g_lostSinceMs)g_lostSinceMs=now;}
        else g_lostSinceMs=0;
        callCoverStep(e,now,running);
        if(g_backKeyAtMs&&now>=g_backKeyAtMs){
            g_backKeyAtMs=0;
            int fd=open(NBT_RAM_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
            if(fd>=0){write(fd,"02\n",3);close(fd);}
            g_ownBackMs=now;
            plog("BACK to iDrive (nbt_knob sends it)",0);
        }
        if(g_callShowAtMs&&now>=g_callShowAtMs){g_callShowAtMs=0;touch(kShowRequest);plog("call screen: show request after the MENU",0);}
        if(g_callOverUs){
            if(g_driverLeftMs>g_callStartMs){g_callOverUs=false;g_callShowAtMs=0;plog("call screen: the driver chose iDrive",0);}
            else if(!g_callUp&&now-g_callEndMs>6000){g_callOverUs=false;plog("call screens: over",0);}
            else if(running&&!g_pdcActive&&g_lostSinceMs&&now-g_lostSinceMs>=kCallMenuAfterMs&&now-g_callShowMs>=3000){
                g_callShowMs=now;
                if(!g_covering)touch(kHidden);   // the call screen is on screen
                unlink(kLeave);
                int fd=open(NBT_RAM_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
                if(fd>=0){write(fd,"01\n",3);close(fd);}
                g_callShowAtMs=now+900;
                plog("call screen over Android Auto -> MENU to iDrive",0);
            }
        }
    }
    // the display / key state changed (see g_powerChangeMs): iDrive's pages over the picture the driver had
    {
    const long long now=now_ms();
    if(running&&e->holdFocused())g_lastWantMs=now;
    if(g_powerChangeMs){
        if(now-g_powerChangeMs>12000){
            g_powerChangeMs=0;
            plog(g_powerShows?"display / key state: window over, the picture brought back this many times":"display / key state: window over, nothing to do",g_powerShows);
        }else if(running&&!e->holdFocused()&&!g_pdcActive&&g_lastWantMs>0&&g_lastWantMs>g_driverLeftMs&&
                 access(kLeave,F_OK)!=0&&g_powerShows<3&&now-g_powerShowMs>=2000&&access(kShowRequest,F_OK)!=0){
            ++g_powerShows;g_powerShowMs=now;
            touch(kShowRequest);
            plog("display / key state: iDrive's page over the picture the driver had -> show request",(int)(now-g_powerChangeMs));
        }
    }
    }
    char showWhy[16]={0};   // "redirect" and its end
    if(access(kShowRequest,F_OK)==0&&!showTooEarly()){
        const int sfd=open(kShowRequest,O_RDONLY);
        if(sfd>=0){if(read(sfd,showWhy,sizeof(showWhy)-1)<0)showWhy[0]=0;close(sfd);}
    }
    if(access(kShowRequest,F_OK)==0&&!showTooEarly()&&unlink(kShowRequest)==0){
        // NAV (seen in the car): iDrive opens its navigation ~1.3 s after the key, after the show request has already
        // brought our picture back, and so took the screen again; with it already on screen (NAV pressed in
        // Android Auto) it always did. For 4 s the Checker takes the focus back once more.
        if(running)e->showUntilMs=!strncmp(showWhy,"redirect",8)?0:now_ms()+4000;   // redirect: see redirectJump
        unlink(kLeave);                    // an iDrive key from before this request (written also while hidden)
        if(!running)plog("show request ignored: Android Auto not running",0);
        else if(e->holdFocused()){
            if(!g_pdcActive&&unlink(kHidden)==0)plog("show request: page still focused, picture shown again",0);
            else plog("show request: already on screen",0);
        }
        else{
            e->showHold("show request");
        }
    }

    if(e->showRetryAtMs&&now_ms()>=e->showRetryAtMs){
        e->showRetryAtMs=0;
        // the driver left our page with an iDrive key in between (car: RADIO right after NAV was pulled
        // back): no retry, no follow-up
        if(access(kLeave,F_OK)==0){e->showUntilMs=0;plog("show request retry dropped: Android Auto left",0);}
        else if(running&&!e->holdFocused())
            e->showHold("show request not taken -> action event once more",false);
    }
    app->post(this,250);   // 250 ms: show requests (NAV key, parking assistant) take effect quickly
}

void KeyWatch::start() { if(!pending&&e&&e->app&&!e->stopping){pending=true;e->app->post(this,100);} }

void KeyWatch::run() {
    pending=false;
    if(!e||e->stopping||!e->app||!e->holdFocused())return;
    oeProcessLeaveBack(e);
    if(unlink(kTuiKey)==0){
        static bmw::Parcel* off=new bmw::Parcel(false);
        e->app->setProperty(kHoldState,kTuiFullscreenProperty,*off);
        touch(kRekey);
        plog("TerminalUI: a key for iDrive, normal view, nbt_knob sends the key again",0);
    }
    start();
}

void Checker::run() {
    pending=false;
    if(!e||e->stopping||!e->app||e->holdFocused())return;    // BACK only climbed one hold level: nothing to do
    readStatus(&e->running);
    if(unlink(kLeave)==0){plog("check: leave key");g_driverLeftMs=now_ms();touch(kHidden);e->showUntilMs=0;e->showRetryAtMs=0;return;}
    if(e->running&&now_ms()<e->showUntilMs){
        const long long wait=1000-(now_ms()-e->lastHoldMs);       // hold() sends at most one event per second
        if(wait>0){e->check((unsigned)wait+50);plog("check: focus taken after a show request, hold in ms",(int)wait);return;}
        e->showUntilMs=0;
        e->showHold("check: focus taken after a show request (NAV: iDrive navigation) -> hold");
        return;
    }
    bool known=false;
    if(callCover(e->running,&known)){
        if(known){g_covering=true;plog("check: iDrive's call screen, Android Auto's picture stays");}   // callCoverStep from here
        else e->check(100);   // focus lost without a key: it may be a call, its connection is waited for shortly
        return;
    }
    plog("check: page left");
    touch(kHidden);                                        // the page was left: hide the picture
}

void RedirectCheck::go(unsigned delay) { if(!pending&&e&&e->app&&!e->stopping){pending=true;e->app->post(this,delay);} }

void RedirectCheck::run() {
    pending=false;
    if(!e||e->stopping||!e->app)return;
    if(e->holdFocused()){plog("redirect: our page back after BACK",0);return;}
    if(access(kLeave,F_OK)==0){plog("redirect: the driver chose iDrive meanwhile",0);return;}
    e->showHold("redirect: our page not back 1 s after BACK -> action event",false);
}

void Verifier::run() {
    pending=false;
    if(!e||e->stopping||!e->app||e->holdFocused())return;
    bool running=false;
    readStatus(&running);
    if(callCover(running)){plog("verify: our page not back yet, the picture stays over iDrive's call screen");return;}
    plog("verify: no hold state focused -> hide");
    touch(kHidden);
}

void BackTo::run() {
    if(!app)return;
    if(checking){
        checking=false;
        plog(name,e&&(e->menuMask&bit)?1:0);
        return;
    }
    int fd=open(NBT_RAM_HMI_KEY,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){if(write(fd,"02\n",3)!=3){}close(fd);}
    checking=true;
    app->post(this,1200);
}

// Run the first OE takeover attempt asynchronously on PluginApp's thread so create() returns immediately and never
// stalls HmiMain3D startup or boot.sh launch.
class OeStart : public bmw::Runnable {
public:
    void run() { if(!entry.stopping) oeDeferredTick(); }
};

static OeStart g_oeStart;

bmw::IPluginApp* create(bmw::IDispatcher& d,const char* name,const bmw::Bundle& p,const bmw::Bundle& c) {
    if(created)return 0;
    g_stopping=0;
    unlink(kHmiDown);
    slotFind();
    bmw::PluginApp* app=new bmw::PluginApp(d,bmw::BasicString<char>(name),p,c);
    entry.app=app;entry.stopping=false;entry.polling=false;entry.checker.e=&entry;entry.checker.pending=false;entry.verifier.e=&entry;entry.verifier.pending=false;
    entry.focusMask=entry.visibleMask=0;
    entry.backAdvanced.app=app;entry.backAbout.app=app;
    entry.target.app=app;entry.target.e=&entry;entry.target.active=false;
    bmw::ActionDelegate onSettings={&entry,&Entry::settingsFocus};
    bmw::ActionDelegate onAdvanced={&entry,&Entry::advancedFocus};
    bmw::ActionDelegate onReset={&entry,&Entry::resetFocus};
    app->addHandler(kSettingsState,kFocus,onSettings);
    app->addHandler(kAdvancedState,kFocus,onAdvanced);
    app->addHandler(kResetState,kFocus,onReset);
    for(int i=0;i<kBoxCount;++i){
        bmw::ActionDelegate onBox={&entry.boxSlots[i],&Entry::boxAction};
        app->addHandler(kBoxes[i].action,onBox);
    }
    bmw::ActionDelegate onListen={&entry,&Entry::listenAction};
    bmw::ActionDelegate onYes={&entry,&Entry::resetYes};
    bmw::ActionDelegate onNo={&entry,&Entry::resetNo};
    app->addHandler(kListenAction,onListen);
    bmw::ActionDelegate onOpenApp={&entry,&Entry::openAppAction};
    app->addHandler(kOpenAppAction,onOpenApp);
    bmw::ActionDelegate onTui={&entry,&Entry::tuiAction};
    app->addHandler(kTuiAction,onTui);
    app->addHandler(kResetYes,onYes);
    app->addHandler(kResetNo,onNo);
    {
        int k=0;
        for(int c=0;c<kChoiceCount;++c)
            for(int i=0;i<kChoices[c].n;++i,++k){
                bmw::ActionDelegate onChoice={&entry.choiceSlots[k],&Entry::choiceAction};
                app->addHandler(kChoices[c].firstAction+i,onChoice);
            }
    }
    bmw::ActionDelegate onRebootNo={&entry,&Entry::rebootNo};
    app->addHandler(kRebootNo,onRebootNo);
    bmw::ActionDelegate onGain={&entry,&Entry::gainAction};
    app->addHandler(kGainAction,onGain);
    bmw::ActionDelegate onGainChange={&entry,&Entry::gainChangeAction};
    app->addHandler(kGainChangeAction,onGainChange);
    bmw::ActionDelegate onDpi={&entry,&Entry::dpiAction};
    app->addHandler(kDpiAction,onDpi);
    bmw::ActionDelegate onAbout={&entry,&Entry::aboutFocus};
    app->addHandler(kAboutState,kFocus,onAbout);
    bmw::ActionDelegate onSlotNo={&entry,&Entry::slotNo};
    app->addHandler(kSlotNo,onSlotNo);
    bmw::ActionDelegate onLogging={&entry,&Entry::loggingFocus};
    app->addHandler(kLogState,kFocus,onLogging);
    for(unsigned i=0;i<kHoldCount;++i){
        bmw::ActionDelegate onHold={&entry.slots[i],&Entry::holdFocus};
        bmw::ActionDelegate onHoldVisible={&entry.slots[i],&Entry::holdVisibility};
        app->addHandler(kHoldState+i,kFocus,onHold);
        app->addHandler(kHoldState+i,kVisible,onHoldVisible);  // type 11 = VISIBLE, as BMW's ActiveSeating registers it
    }
    g_sysApp=app;
    bmw::ActionDelegate onSysAsk={&g_sysHandlerObject,&sysAskFocus};
    bmw::ActionDelegate onSysGo={&g_sysHandlerObject,&sysGoFocus};
    app->addHandler(kSysAskState,kFocus,onSysAsk);
    app->addHandler(kSysGoState,kFocus,onSysGo);
    bmw::ActionDelegate onSlotAsk={&g_sysHandlerObject,&slotAskFocus};
    app->addHandler(kSlotAskState,kFocus,onSlotAsk);
    created=true;
    touch(kHidden);   // nothing is shown before the page is opened
    unlink(kShowRequest);                       // a request left from before this HMI start
    plog("app start at create",app->start()?1:0);
    app->post(&g_oeStart,200);   // run OE takeover off the plugin-load thread so HmiMain3D & boot.sh start without delay
    entry.target.active=true;app->post(&entry.target,5000);   // show requests (Start at boot) before the page is opened
    g_cds.registered=false;g_cds.app=app;app->post(&g_cds,3000);
    {
        pthread_attr_t at; pthread_t th;
        pthread_attr_init(&at); pthread_attr_setdetachstate(&at,PTHREAD_CREATE_DETACHED);
        pthread_create(&th,&at,autostartThread,0);
        plog("loaded from slot",g_slot);
        pthread_attr_destroy(&at);
    }
    return reinterpret_cast<bmw::IPluginApp*>(app);
}

void destroy(bmw::IPluginApp* p) {
    if(!created)return;
    plog("destroy()",0);
    g_stopping=1;
    entry.stopping=true;
    pttRestore();
    oeRestoreVtables();
    touch(kHidden);
    touch(kHmiDown);
    g_cds.unsubscribe();
    g_cds.app=0;
    entry.checker.e=0;entry.verifier.e=0;entry.redirectCheck.e=0;entry.keyWatch.e=0;
    entry.backAdvanced.app=0;entry.backAbout.app=0;entry.target.active=false;entry.target.app=0;g_sysApp=0;
    bmw::PluginApp* app=reinterpret_cast<bmw::PluginApp*>(p);
    // BMW's PluginApp::~PluginApp() only calls deactivate() in state 2 (active) and skips stop(); call stop()
    // explicitly so PluginAppHandler drains and dispatcher->unregister() always runs (no-op if already stopped).
    app->stop();
    delete app;
    entry.app=0;
    created=false;
}

}  // namespace plug

using namespace plug;

// the one symbol iDrive looks up (explicitly exported: its type is in our hidden namespace)
extern "C" { __attribute__((visibility("default"))) PluginAppInfo pluginAppInfo={1,0,"NbtWiredAuto","NBT-Project",create,destroy}; }
