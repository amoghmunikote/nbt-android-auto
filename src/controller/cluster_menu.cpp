// nbt_knob: the track list in the instrument cluster (the steering wheel's roller). The car's own telephone has its lists
// there too: they are iDrive's and stay as they are.
#include "knob.hpp"

namespace knob {

namespace kl {
static void position(nbt::most::Client& most);


pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;

static Event g_q[32];

static int g_qn = 0;

static long long g_hmiMs = 0;      // the HMI's last list or close to the cluster (a notification to us)

uint16_t g_hmiDev = 0;      // ... and the device it came from

static bool g_hmiHeard = false;    // any FBlock CA message from the HMI: the subscription works

void event(int ev, int arg) {
    pthread_mutex_lock(&g_mx);
    if (g_qn < 32) { g_q[g_qn].ev = ev; g_q[g_qn].arg = arg; ++g_qn; }
    pthread_mutex_unlock(&g_mx);
}

void onKombi(const nbt::most::View& m, void*) {
    if (m.src < 0x2000 || m.src > 0x20FF) return;   // the head unit's devices only (the HMI)
    pthread_mutex_lock(&g_mx);
    g_hmiHeard = true;
    g_hmiDev = m.src;
    pthread_mutex_unlock(&g_mx);
    if (m.fkt != kombi::kInfo && m.fkt != kombi::kContent) return;
    pthread_mutex_lock(&g_mx);
    g_hmiMs = nowMs();
    g_hmiDev = m.src;
    pthread_mutex_unlock(&g_mx);
}

static List g_cur;

static uint8_t g_nextId = 0x80;

static long long g_subscribeAt = 0;    // the next notification request (until the HMI answers)

static int g_subscribeTries = 0;

static long long g_titlePollMs = 0;

static std::string g_title;

static bool readText(const char* path, std::string& out) {
    out.clear();
    FILE* f = fopen(path, "r");
    if (!f) return false;
    char b[1024];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0 && out.size() < 16384) out.append(b, n);
    fclose(f);
    return true;
}

static std::vector<std::string> split(const std::string& s, char c) {
    std::vector<std::string> v;
    size_t a = 0;
    for (;;) {
        const size_t b = s.find(c, a);
        if (b == std::string::npos) { v.push_back(s.substr(a)); return v; }
        v.push_back(s.substr(a, b - a));
        a = b + 1;
    }
}

void send(nbt::most::Client& most, uint16_t fkt, const std::vector<uint8_t>& d, uint32_t tx) {
    nbt::most::Msg m;
    m.txType = tx; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
    m.dst = 0x0101; m.src = (uint16_t)most.deviceId(); m.fblock = 0xCA; m.inst = 0x00; m.fkt = fkt; m.opType = 0xC;
    m.data = d;
    most.send(m);
}

static uint8_t newId() {
    const uint8_t id = g_nextId;
    g_nextId = g_nextId >= 0xFE ? 0x80 : (uint8_t)(g_nextId + 1);
    return id;
}

// the whole list, under a new id, as the HMI: content (transmission type 1), position, info
void show(nbt::most::Client& most, const char* why) {
    List& c = g_cur;
    c.id = newId();
    send(most, kombi::kContent, kombi::content(c.id, c.rows), 1);
    send(most, kombi::kPosition, kombi::position(c.id, (unsigned)c.rows.size(), c.active, c.focus), 0);
    send(most, kombi::kInfo, kombi::info(c.id, c.info), 0);
    c.sentMs = nowMs();
    std::string t;
    for (size_t i = 0; i < c.rows.size(); ++i) {
        if (i) t += " | ";
        t += c.rows[i].text.empty() ? (c.rows[i].sym == 1 ? "<prev>" : c.rows[i].sym == 2 ? "<next>" : "") : c.rows[i].text;
    }
    printf("[Cluster] track (%s), list %02X: %s; focus %u%s\n", why, c.id, t.c_str(), c.focus,
           c.active ? ", marked" : "");
}

static void position(nbt::most::Client& most) {
    send(most, kombi::kPosition, kombi::position(g_cur.id, (unsigned)g_cur.rows.size(), g_cur.active, g_cur.focus), 0);
}

void close(nbt::most::Client& most, const char* why) {
    if (g_cur.kind == kNone) return;
    const uint8_t id = newId();
    send(most, kombi::kContent, kombi::content(id, std::vector<kombi::Row>()), 1);
    send(most, kombi::kPosition, kombi::position(id, 0, 0, 0), 0);
    send(most, kombi::kInfo, kombi::info(id, kombi::closedInfo(0)), 0);
    printf("[Cluster] track closed (%s)\n", why);
    g_cur.kind = kNone;
}

static void begin(const kombi::Info& info) {
    g_cur.kind = kMedia;
    g_cur.rows.clear();
    g_cur.act.clear();
    g_cur.info = info;
    g_cur.focus = g_cur.active = 0;
    g_cur.until = nowMs() + kMediaMs;
}

static void add(const kombi::Row& r, const std::string& act) { g_cur.rows.push_back(r); g_cur.act.push_back(act); }

static void extend() { g_cur.until = nowMs() + kMediaMs; }

// --- track ---
// the track playing: the session's file (title, artist, queue position)
static std::string nowTitle() {
    std::string s;
    readText(NBT_RAM_NOWPLAYING, s);
    return split(s, '\n')[0];
}

// the title as the track list shows it: "|| " before it while paused (the cluster's font has no
// play / pause signs, car test: ASCII is safe), nothing while playing; /fs/ram3/nbt-aa-media (2 playing,
// 3 paused) comes from the phone. A change of either redraws the list (step).
static std::string shownTitle() { return (mediaState() == 3 ? "|| " : "") + nowTitle(); }

// a track list can be shown: a session runs and the phone has said what plays
static bool trackList() { return sessionRunning() && access(NBT_RAM_NOWPLAYING, F_OK) == 0; }

// the track list: the cluster draws symbol 01 (top) as next, 02 (bottom) as previous (car: user); 10 s
// (user: a track change can take a while over the network)
static void mediaList(unsigned focus) {
    g_title = shownTitle();
    begin(kombi::skipListInfo());
    add(kombi::symbolRow(1, 2), "next");
    add(kombi::textRow(g_title, true), "playpause");
    add(kombi::symbolRow(2, 1), "prev");
    g_cur.focus = focus;
}

static void mediaKey(unsigned key, const char* what) {
    if (!key) return;
    wheelKeyLine(key, 1, what);
    wheelKeyLine(key, 0, what);
}

// --- the steering wheel ---
static bool moveFocus(int dir) {
    for (int i = (int)g_cur.focus - 1 + dir; i >= 0 && i < (int)g_cur.rows.size(); i += dir)
        if (!g_cur.act[i].empty()) { g_cur.focus = (unsigned)i + 1; return true; }
    return false;
}

static void act(const std::string& a) {
    printf("[Cluster] push on \"%s\"\n", a.c_str());
    if (a == "prev") mediaKey(88, "CLUSTER_PREVIOUS");
    else if (a == "next") mediaKey(87, "CLUSTER_NEXT");
    else if (a == "playpause") mediaKey(g_wheelPush, "CLUSTER_PLAY_PAUSE");
}

// dir +1 a step down (0x7e: the focus one row down), -1 up. In the list it moves
// the focus. With none open: the track list with the focus on the arrow of that direction (up:
// next, the top row; down: previous, the bottom one), no skip (a turn is a glance at the title; a
// push on the arrow skips). Without a track list (trackList): the skip at once.
static void onTurn(nbt::most::Client& most, int dir) {
    if (g_cur.kind != kNone) {
        if (moveFocus(dir)) position(most);
        extend();
        return;
    }
    if (g_callActive) return;   // no track skips during a call
    if (!wheelAllowed(dir > 0 ? "WHEEL_DOWN" : "WHEEL_UP")) return;
    if (trackList()) {
        mediaList(dir > 0 ? 3 : 1);
        show(most, "turn");
        return;
    }
    mediaKey(dir > 0 ? g_wheelDown : g_wheelUp, dir > 0 ? "WHEEL_DOWN" : "WHEEL_UP");
}

static void onPush(nbt::most::Client& most) {
    if (g_cur.kind != kNone && g_cur.focus && !g_cur.act[g_cur.focus - 1].empty()) {
        const std::string a = g_cur.act[g_cur.focus - 1];
        extend();
        act(a);
        return;
    }
    if (g_callActive) return;
    if (!wheelAllowed("WHEEL_PUSH")) return;
    if (trackList()) { mediaList(2); show(most, "push"); return; }
    mediaKey(g_wheelPush, "WHEEL_PUSH");
}

static void subscribe(nbt::most::Client& most, bool set) {
    const uint16_t me = (uint16_t)most.deviceId();
    for (unsigned dev = 0x2020; dev <= 0x202F; ++dev) {
        if (!set && g_hmiDev && dev != g_hmiDev) continue;
        nbt::most::Msg m;
        m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
        m.dst = (uint16_t)dev; m.src = me; m.fblock = 0xCA; m.inst = 0x00; m.fkt = 0x001; m.opType = 0x0;
        const uint8_t d[3] = { (uint8_t)(set ? 0x00 : 0x02), (uint8_t)(me >> 8), (uint8_t)me };
        m.data.assign(d, d + 3);
        most.send(m);
        usleep(20000);
    }
    printf("[Cluster] notification %s for the HMI's cluster lists (FBlock CA)\n", set ? "set" : "cleared");
}

void step(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) { g_subscribeAt = 0; g_subscribeTries = 0; return; }
    Event q[32];
    int n;
    long long hmi;
    bool heard;
    pthread_mutex_lock(&g_mx);
    n = g_qn;
    for (int i = 0; i < n; ++i) q[i] = g_q[i];
    g_qn = 0;
    hmi = g_hmiMs;
    heard = g_hmiHeard;
    pthread_mutex_unlock(&g_mx);
    const long long now = nowMs();
    // the HMI's notifications: asked for until it answers (it sends its lists' state at once), again every 10 s (car
    // 2026-12-03: asked once at start, right after boot, the HMI's own list stayed over ours)
    if (!heard && now >= g_subscribeAt) {
        if (g_subscribeAt) printf("[Cluster] the HMI has not answered the notification request yet: again\n");
        subscribe(most, true);
        // every 10 s for a minute, then once a minute: an HMI that never answers (JayJay3071/nbt-android-auto#104) got
        // 16 messages and ~0.36 s of this loop every 10 s for the whole drive; the others answered the first
        g_subscribeAt = now + (++g_subscribeTries < 6 ? kSubscribeMs : 6 * kSubscribeMs);
    }
    for (int i = 0; i < n; ++i) {
        if (q[i].ev == kTurn) onTurn(most, q[i].arg);
        else if (q[i].ev == kPush) onPush(most);
    }
    if (g_cur.kind == kNone) return;
    if (!sessionRunning()) { close(most, "no session"); return; }
    if (g_callActive) { close(most, "a call"); return; }   // iDrive's call list there
    if (now >= g_cur.until) { close(most, "time"); return; }
    if (now - g_titlePollMs >= 300) {
        g_titlePollMs = now;
        if (shownTitle() != g_title) {
            const long long until = g_cur.until;
            mediaList(g_cur.focus);
            g_cur.until = until;
            show(most, "title");
            return;
        }
    }
    if (hmi > g_cur.sentMs && now - hmi >= kHmiAfterMs) { show(most, "again, over the HMI's"); }
}

void finish(nbt::most::Client& most) {
    if (most.state() != nbt::most::kUp) return;
    close(most, "end");
    subscribe(most, false);
}

}

}  // namespace knob
