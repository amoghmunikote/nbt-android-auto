// nbt_knob: the phone's Bluetooth paired with and connected to the car's telephone while Android Auto runs over USB
#include "knob.hpp"

namespace knob {

// --- Bluetooth for the phone's calls ---
// Android Auto brings its own way to pair: the session offers the phone the car's Bluetooth address (channel 15). The
// phone then switches its Bluetooth on, asks the car to get ready (PairingRequest with its own address), pairs, and
// connects its hands-free profile. The session (nbt_androidauto, aa_video_capture.cpp) and this file talk through RAM:
//   NBT_RAM_BT_REQUEST  session -> here   "AA:BB:CC:DD:EE:FF <method>", removed when the session ends
//   NBT_RAM_BT_REPLY    here -> session   "<status> <already paired 0|1>": the car is ready
//   NBT_RAM_BT_CODE     here -> session   the six digits the car shows; the phone compares them with its own
// The head unit's side is FBlock 54 inst 00, the messages iDrive's own Bluetooth menu sends (HmiMain3D's CPxyBluetooth,
// firmware 003_009_004, read 2026-12-23):
//   200 BluetoothEnable, 420 DiscoverableMode, 421 PairableMode: Set / Status, one byte 0|1
//   201 BD_Address: Status, 6 bytes, the car's own address
//   C01 SSPStatus: Status {active 0|1, method, MOST string with the digits, address (6)}; method 4 numeric comparison,
//       5 just works, 1 the old PIN pairing (not answered here: every Android Auto phone has the other two)
//   C02 SSPConfirmation: StartResultAck {handle (2), 1 just works | 2 numeric comparison, MOST string with the digits}
//   C10 device list: the paired devices' addresses are in it
//   C11 BTDConnectAs: StartResultAck {handle (2), address (6), profiles (1)}; 01 telephone
// Only the phone on the USB cable is confirmed: its address must be the one it gave over USB. Pairing mode is on only
// from its request until it is connected, 90 s at most, and what was on before stays on.
// The answers C10, C11 and 201 are known from the car; pairing itself (420, 421, C01, C02) is not car-tested.
// The file bt-pair-off in the package: nothing of this.
static pthread_mutex_t g_btMx = PTHREAD_MUTEX_INITIALIZER;   // the messages come on the MOST thread

static volatile unsigned g_btUnit = 0x204C;    // the Bluetooth unit's address is not the same on every boot: learned

static volatile bool g_btUnitKnown = false;

static volatile unsigned g_telUnit = 0x204E;   // the telephone's (FBlock 50), learned too

// under g_btMx
static int g_enabled = -1, g_discoverable = -1, g_pairable = -1;   // -1 not known yet
static bool g_ownSeen = false, g_listSeen = false;
static std::vector<uint8_t> g_list;
static int g_tel[3] = { -1, -1, -1 };          // 50/01, 50/02 PhoneConnectionStatus: -1 not known, 0 none, else connected
static bool g_sspNew = false;
static unsigned g_sspMethod = 0;
static std::string g_sspCode;
static uint8_t g_sspAddr[6];
static unsigned g_ackHandle = 0, g_ackFkt = 0;
static int g_ack = 0;                          // our last StartResultAck: 1 done, -1 refused, 0 no answer yet

static bool parseAddr(const char* t, uint8_t a[6]) {
    unsigned v[6];
    if (sscanf(t, "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
    for (int i = 0; i < 6; ++i) a[i] = (uint8_t)v[i];
    return true;
}

static std::string addrText(const uint8_t* a) {
    char t[20];
    snprintf(t, sizeof(t), "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
    return t;
}

static void writeFile(const char* path, const std::string& text) {
    const std::string tmp = std::string(path) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "w");
    if (!f) return;
    fputs(text.c_str(), f);
    fclose(f);
    rename(tmp.c_str(), path);
}

static bool send(nbt::most::Client& most, unsigned dst, uint8_t fblock, uint8_t inst, unsigned fkt, uint8_t op,
                 const std::vector<uint8_t>& data) {
    nbt::most::Msg m;
    m.txType = 0; m.varTag = 1; m.varVal = 0; m.hdrTag = 0xFFFFu;
    m.dst = (uint16_t)dst; m.src = (uint16_t)most.deviceId();
    m.fblock = fblock; m.inst = inst; m.fkt = (uint16_t)fkt; m.opType = op;
    m.data = data;
    return most.send(m);
}

static void ask(nbt::most::Client& most, unsigned fkt) { send(most, g_btUnit, 0x54, 0x00, fkt, 0x1, std::vector<uint8_t>()); }

static void setMode(nbt::most::Client& most, unsigned fkt, bool on, const char* what) {
    const bool ok = send(most, g_btUnit, 0x54, 0x00, fkt, 0x0, std::vector<uint8_t>(1, on ? 1 : 0));
    printf("[BT] %s %s: %s\n", what, on ? "on" : "off", ok ? "sent" : "FAILED");
    ask(most, fkt);
}

// a StartResultAck with our handle in front; its answer comes in g_ack
static void start(nbt::most::Client& most, unsigned fkt, const std::vector<uint8_t>& rest, const char* what) {
    static unsigned handle = 0x0200;                             // clear of the HMI's small handles
    if (++handle > 0xFFF0) handle = 0x0200;
    std::vector<uint8_t> d;
    d.push_back((uint8_t)(handle >> 8));
    d.push_back((uint8_t)handle);
    d.insert(d.end(), rest.begin(), rest.end());
    pthread_mutex_lock(&g_btMx);
    g_ackHandle = handle; g_ackFkt = fkt; g_ack = 0;
    pthread_mutex_unlock(&g_btMx);
    const bool ok = send(most, g_btUnit, 0x54, 0x00, fkt, 0x6, d);
    printf("[BT] %s (handle %04X): %s\n", what, handle, ok ? "sent" : "FAILED");
}

// FBlock 54 inst 00: the unit's answers and status messages, also those meant for iDrive
void onBtUnit(const nbt::most::View& m, void*) {
    const bool server = m.op == 0xC || m.op == 0xD;
    if (server && m.src >= 0x2000 && m.src <= 0x2FFF && (!g_btUnitKnown || m.src != g_btUnit)) {
        printf("[BT] the Bluetooth unit is at %04X\n", m.src);
        g_btUnit = m.src;
        g_btUnitKnown = true;
    }
    if (m.src != g_btUnit) return;
    pthread_mutex_lock(&g_btMx);
    if (m.op == 0xC && m.len >= 1 && (m.fkt == 0x200 || m.fkt == 0x420 || m.fkt == 0x421)) {
        int& v = m.fkt == 0x200 ? g_enabled : m.fkt == 0x420 ? g_discoverable : g_pairable;
        const int now = m.data[0] ? 1 : 0;
        if (v != now)
            printf("[BT] %s: %s\n", m.fkt == 0x200 ? "Bluetooth" : m.fkt == 0x420 ? "discoverable" : "pairable",
                   now ? "on" : "off");
        v = now;
    } else if (m.fkt == 0x201 && m.op == 0xC && m.len >= 6) {
        if (!g_ownSeen) {
            g_ownSeen = true;
            const std::string own = addrText(m.data) + "\n";
            writeFile(NBT_RAM_BT_OWN_ADDR, own);
            char kept[24] = "";                                  // flash: only when it differs
            if (FILE* f = fopen(NBT_SET_BT_OWN_ADDR, "r")) { if (!fgets(kept, sizeof(kept), f)) kept[0] = 0; fclose(f); }
            if (own != kept) writeFile(NBT_SET_BT_OWN_ADDR, own);
            printf("[BT] the car's own Bluetooth address: known\n");
        }
    } else if (m.fkt == 0xC10 && server && m.len >= 1) {
        if (!g_listSeen || g_list.size() != m.len || memcmp(&g_list[0], m.data, m.len))
            printf("[BT] device list: %u bytes\n", (unsigned)m.len);
        g_list.assign(m.data, m.data + m.len);
        g_listSeen = true;
    } else if (m.fkt == 0xC01 && m.op == 0xC && m.len >= 2) {
        printf("[BT] SSPStatus: active %u, method %u, %u bytes\n", m.data[0], m.data[1], (unsigned)m.len);
        if (m.data[0] == 1 && m.len >= 9) {
            g_sspCode.clear();
            for (size_t i = 3; i + 6 < m.len; ++i)               // [2] is the string's encoding
                if (m.data[i] >= '0' && m.data[i] <= '9') g_sspCode += (char)m.data[i];
            memcpy(g_sspAddr, m.data + m.len - 6, 6);
            g_sspMethod = m.data[1];
            g_sspNew = true;
        } else if (m.data[0] != 1) {
            g_sspNew = false;
        }
    }
    if ((m.op == 0xD || m.op == 0x9 || m.op == 0xF) && m.len >= 2 && g_ackHandle && m.fkt == g_ackFkt &&
        ((unsigned)m.data[0] << 8 | m.data[1]) == g_ackHandle && !g_ack) {
        g_ack = m.op == 0xD ? 1 : -1;
        printf("[BT] handle %04X (fkt %03X): %s", g_ackHandle, (unsigned)m.fkt, g_ack == 1 ? "answered" : "refused");
        for (size_t i = 2; i < m.len && i < 10; ++i) printf(" %02x", m.data[i]);
        printf("\n");
    }
    pthread_mutex_unlock(&g_btMx);
}

// FBlock 50 inst 01 / 02 fkt 700 PhoneConnectionStatus: a phone is the car's telephone
void onTelephone(const nbt::most::View& m, void*) {
    if ((m.op == 0xC || m.op == 0xD) && m.src >= 0x2000 && m.src <= 0x2FFF) g_telUnit = m.src;
    if (m.src != g_telUnit || m.fkt != 0x700 || m.inst < 1 || m.inst > 2) return;
    int v;
    if (m.op == 0xC && m.len >= 1) v = m.data[0];
    else if (m.op == 0xF || m.op == 0x9) v = 0;                  // no such instance
    else return;
    pthread_mutex_lock(&g_btMx);
    if (g_tel[m.inst] != v) printf("[BT] telephone %u: %s\n", m.inst, v ? "a phone is connected" : "no phone");
    g_tel[m.inst] = v;
    pthread_mutex_unlock(&g_btMx);
}

static void askTelephone(nbt::most::Client& most) {
    for (uint8_t inst = 1; inst <= 2; ++inst) send(most, g_telUnit, 0x50, inst, 0x700, 0x1, std::vector<uint8_t>());
}

// main thread: status messages wanted from both units, and the car's own address (the unit may answer only a minute
// after a boot; asked until it does)
static void subscribe(nbt::most::Client& most) {
    static unsigned bt = 0, tel = 0;
    static long long next = 0, began = 0;
    static bool searched = false;
    const long long now = nowMs();
    const uint16_t me = (uint16_t)most.deviceId();
    if (!me) return;
    if (!began) began = now;
    if (tel != g_telUnit) {
        tel = g_telUnit;
        const uint8_t reg[5] = { 0x01, (uint8_t)(me >> 8), (uint8_t)me, 0x07, 0x00 };
        for (uint8_t inst = 1; inst <= 2; ++inst)
            send(most, tel, 0x50, inst, 0x001, 0x0, std::vector<uint8_t>(reg, reg + 5));
        askTelephone(most);
    }
    if (g_btUnitKnown && bt != g_btUnit) {
        bt = g_btUnit;
        const uint8_t reg[13] = { 0x01, (uint8_t)(me >> 8), (uint8_t)me, 0x02, 0x00, 0x04, 0x20, 0x04, 0x21, 0x0C, 0x01,
                                  0x0C, 0x10 };
        send(most, bt, 0x54, 0x00, 0x001, 0x0, std::vector<uint8_t>(reg, reg + 13));
        ask(most, 0x200); ask(most, 0x420); ask(most, 0x421); ask(most, 0xC10);
        next = 0;
    }
    pthread_mutex_lock(&g_btMx);
    const bool own = g_ownSeen;
    pthread_mutex_unlock(&g_btMx);
    if (own || now < next) return;
    next = now + 10000;
    ask(most, 0x201);
    if (!g_btUnitKnown && !searched && now - began >= 5000) {     // nothing heard: who has 54/00?
        searched = true;
        for (unsigned a = 0x2040; a <= 0x205F; ++a) send(most, a, 0x54, 0x00, 0x201, 0x1, std::vector<uint8_t>());
    }
}

static bool listed(const uint8_t a[6]) {                          // under g_btMx
    for (size_t i = 0; i + 6 <= g_list.size(); ++i) if (!memcmp(&g_list[i], a, 6)) return true;
    return false;
}

// main thread: pairing mode, on by us
static bool g_open = false, g_setDisc = false, g_setPair = false;

static void closePairing(nbt::most::Client& most) {
    if (!g_open) return;
    g_open = false;
    if (g_setPair) setMode(most, 0x421, false, "pairable");
    if (g_setDisc) setMode(most, 0x420, false, "discoverable");
    g_setPair = g_setDisc = false;
}

void bluetoothFinish(nbt::most::Client& most) { closePairing(most); }

// main thread, every loop
void bluetoothIfNeeded(nbt::most::Client& most) {
    static long long next = 0;
    static bool active = false, replied = false;
    static std::string request;
    static uint8_t phone[6];
    static long long since = 0, connectAt = 0, confirmAt = 0;
    static int connects = 0, confirms = 0;
    static unsigned method = 0;
    static std::string code;
    const long long now = nowMs();
    if (now < next || most.state() != nbt::most::kUp) return;
    next = now + 200;
    if (access(NBT_SET_BT_PAIR_OFF, F_OK) == 0) { closePairing(most); return; }
    subscribe(most);

    char line[64] = "";
    if (FILE* f = fopen(NBT_RAM_BT_REQUEST, "r")) { if (!fgets(line, sizeof(line), f)) line[0] = 0; fclose(f); }
    pthread_mutex_lock(&g_btMx);
    const int enabled = g_enabled, disc = g_discoverable, pair = g_pairable, ack = g_ack;
    const bool connected = g_tel[1] > 0 || g_tel[2] > 0;
    const bool ssp = g_sspNew;
    const unsigned sspMethod = g_sspMethod;
    const std::string sspCode = g_sspCode;
    uint8_t sspAddr[6];
    memcpy(sspAddr, g_sspAddr, 6);
    g_sspNew = false;
    const bool paired = active && listed(phone);
    pthread_mutex_unlock(&g_btMx);

    // pairing mode off again: connected, too long, or the session is over
    if (g_open && (!line[0] || (connected && paired) || now - since > 90000)) {
        closePairing(most);
        confirmAt = 0;
    }
    if (!line[0]) { active = false; request.clear(); return; }
    if (line != request) {                                        // the phone asks
        request = line;
        active = parseAddr(line, phone) && strncmp(line, "02:00:00:00:00:00", 17);   // Android's "not telling"
        if (!active) { closePairing(most); writeFile(NBT_RAM_BT_REPLY, "-12 0\n"); return; }   // STATUS_BLUETOOTH_INVALID_ADDRESS
        replied = false;
        since = now;
        connects = confirms = 0;
        connectAt = confirmAt = 0;
        pthread_mutex_lock(&g_btMx);
        const bool known = listed(phone);
        pthread_mutex_unlock(&g_btMx);
        printf("[BT] the phone on the USB cable asks for Bluetooth: %s, %s\n", known ? "paired with the car" : "not paired",
               connected ? "a phone is the car's telephone" : "no phone connected");
        if (enabled == 0) setMode(most, 0x200, true, "Bluetooth");
        // paired and a phone connected: nothing to prepare. Paired only: pairable, should the phone have lost its key
        if (!known || !connected) {
            g_open = true;                                        // may be open already: the phone asked again
            if (pair != 1) { g_setPair = true; setMode(most, 0x421, true, "pairable"); }
            if (!known && disc != 1) { g_setDisc = true; setMode(most, 0x420, true, "discoverable"); }
        }
        askTelephone(most);
        ask(most, 0xC10);
        return;
    }
    if (!active) return;
    if (!replied) {
        const bool ready = enabled != 0 && (!g_open || (pair == 1 && (disc == 1 || !g_setDisc)));
        if (!ready && now - since < 4000) return;                 // the phone waits 2 minutes, but why let it
        replied = true;
        connectAt = now + 15000;                                  // the phone connects by itself first
        writeFile(NBT_RAM_BT_REPLY, paired ? "0 1\n" : "0 0\n");
        printf("[BT] ready for the phone (%s)%s\n", paired ? "already paired" : "to be paired",
               ready ? "" : ": the car did not confirm its mode");
    }
    // the car reports a pairing: the digits to the phone, and our yes to the car, as iDrive's own page
    if (ssp && g_open) {
        if (memcmp(sspAddr, phone, 6)) printf("[BT] a pairing of another device: left to the driver\n");
        else if (sspMethod != 4 && sspMethod != 5) printf("[BT] pairing method %u: left to the driver\n", sspMethod);
        else {
            method = sspMethod == 5 ? 1 : 2;
            code = sspCode;
            confirms = 0;
            confirmAt = now;
            if (!code.empty()) writeFile(NBT_RAM_BT_CODE, code + "\n");
        }
    }
    if (confirmAt && now >= confirmAt) {
        if (confirms && ack == 1) confirmAt = 0;
        else if (confirms >= 3) { confirmAt = 0; printf("[BT] the car did not take the confirmation\n"); }
        else {
            ++confirms;
            confirmAt = now + 2000;
            std::vector<uint8_t> d(1, (uint8_t)method);
            d.push_back(0x01);                                    // iDrive's encoding for digits
            d.insert(d.end(), code.begin(), code.end());
            d.push_back(0x00);
            start(most, 0xC02, d, "pairing confirmed");
        }
    }
    // paired, but no phone connected: the car connects it (six tries, 20 s apart)
    if (connectAt && !confirmAt && now >= connectAt) {
        if (connected || connects >= 6) connectAt = 0;
        else if (!paired) connectAt = now + 2000;                 // still pairing
        else {
            ++connects;
            connectAt = now + 20000;
            std::vector<uint8_t> d(phone, phone + 6);
            d.push_back(0x01);
            start(most, 0xC11, d, "connect the phone as the telephone");
        }
    }
}

}  // namespace knob
