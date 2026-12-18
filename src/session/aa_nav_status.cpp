// aa_nav_status: Android Auto navigation status (channel 10) -> nav.state for nbt_cluster. Part of oneplus_native.
#include "aa_nav_status.hpp"
#include "aa_protobuf.hpp"
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <string>
#include "nbt_common.h"

namespace {

const char* const kNavStateFile = NBT_RUNTIME_DIR "/nav.state";

// Message ids and protobuf field numbers (aasdk navigationstatus):
//   0x8003 NavigationStatus          {1 status: 1 active, 2 inactive, 3 rerouting}
//   0x8006 NavigationState           {1 steps[] {1 maneuver {1 type, 2 exit_number, 3 exit_angle}, 2 road {1 name},
//                                                3 lanes[] {1 directions[] {1 shape, 2 highlighted}}}}
//   0x8007 NavigationCurrentPosition {1 step_distance {1 distance {1 meters, 2 display_value, 3 display_units}}}
// older phones:
//   0x8004 NextTurnEvent             {1 road, 2 turn_side, 3 event, 6 exit_angle}
//   0x8005 NextTurnDistanceEvent     {1 distance_m, 3 display_distance_e3, 4 unit}
// Maneuver type = androidx.car.app.navigation.model.Maneuver TYPE_*.
// nav.state is written atomically (tmp + rename) whenever something changes; the file is small and in RAM.
enum NavMessage {
    kNavStatus = 0x8003,
    kNextTurnEvent = 0x8004,         // old phones
    kNextTurnDistanceEvent = 0x8005, // old phones
    kNavState = 0x8006,
    kNavCurrentPosition = 0x8007
};

struct NavInfo {
    int status;         // 1 active, 2 inactive, 3 rerouting (0 = nothing received yet)
    int type;           // maneuver type of the next step
    int unit;           // display unit of dist_text (1 m, 2/3 km, 4/5 mi, 6 ft, 7 yd)
    int type2;          // maneuver type of the step after (-1 = none)
    long long dist_m;   // distance to the next maneuver in metres (-1 = unknown)
    long long exit_angle;
    bool has_angle;
    std::string road, dist_text, road2, lanes; // lanes: "4h,1o,1o" (see on_message)
    unsigned seq;       // incremented on every write
    NavInfo() : status(0), type(0), unit(0), type2(-1), dist_m(-1), exit_angle(0), has_angle(false), seq(0) {}
};
NavInfo g_nav;

void nav_write()
{
    char buf[512];
    ++g_nav.seq;
    int n = snprintf(buf, sizeof(buf),
                     "seq=%u\nstatus=%d\ntype=%d\nangle=%lld\nhas_angle=%d\ndist_m=%lld\ndist_text=%s\nunit=%d\nroad=%s\n"
                     "type2=%d\nroad2=%s\nlanes=%s\n",
                     g_nav.seq, g_nav.status, g_nav.type, g_nav.exit_angle, g_nav.has_angle ? 1 : 0, g_nav.dist_m,
                     g_nav.dist_text.c_str(), g_nav.unit, g_nav.road.substr(0, 120).c_str(), g_nav.type2,
                     g_nav.road2.substr(0, 120).c_str(), g_nav.lanes.c_str());
    if (n <= 0)
        return;
    int fd = open(NBT_RUNTIME_DIR "/nav.state.tmp", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return;
    ssize_t w = write(fd, buf, (size_t)n);
    close(fd);
    if (w == n)
        rename(NBT_RUNTIME_DIR "/nav.state.tmp", kNavStateFile);
}

} // namespace

namespace aa_nav {

// AASession navigation callback: one message of the navigation status channel
void on_message(uint16_t id, const uint8_t* b, size_t len, void*)
{
    long long x;
    const uint8_t* d;
    size_t n;
    if (id == kNavStatus) {
        if (aa_pb::integer(b, len, 1, &x))
            g_nav.status = (int)x;
    } else if (id == kNavState) {
        // first step = the next maneuver
        const uint8_t* st;
        size_t sn;
        if (!aa_pb::sub(b, len, 1, &st, &sn))
            return;
        if (aa_pb::sub(st, sn, 1, &d, &n)) { // maneuver
            g_nav.type = 0;
            g_nav.has_angle = false;
            if (aa_pb::integer(d, n, 1, &x))
                g_nav.type = (int)x;
            if (aa_pb::integer(d, n, 3, &x)) {
                g_nav.exit_angle = x;
                g_nav.has_angle = true;
            }
        }
        if (aa_pb::sub(st, sn, 2, &d, &n)) // road
            g_nav.road = aa_pb::str(d, n, 1);
        // lanes of this step: field 3 repeated {1 repeated LaneDirection {1 shape, 2 highlighted}} -> "4h,1o,1o" (left to
        // right; per lane the highlighted direction, else the first; shape 1 straight, 2/3 slight, 4/5 normal, 6/7 sharp,
        // 8/9 u-turn left/right; h = highlighted, o = other)
        g_nav.lanes.clear();
        {
            const uint8_t* ln;
            size_t lnn;
            for (unsigned li = 0; li < 10 && aa_pb::sub_nth(st, sn, 3, li, &ln, &lnn); ++li) {
                int shape = -1;
                bool hl = false;
                const uint8_t* dd;
                size_t dn;
                for (unsigned di = 0; di < 6 && aa_pb::sub_nth(ln, lnn, 1, di, &dd, &dn); ++di) {
                    long long sh = 0, h = 0;
                    aa_pb::integer(dd, dn, 1, &sh);
                    aa_pb::integer(dd, dn, 2, &h);
                    if (h) {
                        shape = (int)sh;
                        hl = true;
                        break;
                    }
                    if (shape < 0)
                        shape = (int)sh;
                }
                char t[8];
                snprintf(t, sizeof(t), "%s%d%c", g_nav.lanes.empty() ? "" : ",", shape < 0 ? 0 : shape, hl ? 'h' : 'o');
                g_nav.lanes += t;
            }
        }
        // second step = the maneuver after the next one
        g_nav.type2 = -1;
        g_nav.road2.clear();
        const uint8_t* st2;
        size_t sn2;
        if (aa_pb::sub_nth(b, len, 1, 1, &st2, &sn2)) {
            g_nav.type2 = 0;
            if (aa_pb::sub(st2, sn2, 1, &d, &n) && aa_pb::integer(d, n, 1, &x))
                g_nav.type2 = (int)x;
            if (aa_pb::sub(st2, sn2, 2, &d, &n))
                g_nav.road2 = aa_pb::str(d, n, 1);
        }
        if (!g_nav.status)
            g_nav.status = 1;
    } else if (id == kNavCurrentPosition) {
        const uint8_t* sd;
        size_t sdn;
        if (aa_pb::sub(b, len, 1, &sd, &sdn) && aa_pb::sub(sd, sdn, 1, &d, &n)) { // step_distance.distance
            if (aa_pb::integer(d, n, 1, &x))
                g_nav.dist_m = x;
            g_nav.dist_text = aa_pb::str(d, n, 2);
            if (aa_pb::integer(d, n, 3, &x))
                g_nav.unit = (int)x;
        }
    } else if (id == kNextTurnEvent) {
        // old event numbers -> maneuver type for a left / right turn: {event, type if left, type if right}
        static const int legacy[][3] = {{1, 1, 1},    {2, 2, 2},    {3, 5, 6},    {4, 7, 8},    {5, 9, 10},
                                        {6, 11, 12},  {7, 15, 16},  {8, 23, 24},  {9, 25, 26},  {10, 27, 28},
                                        {11, 34, 32}, {12, 34, 32}, {13, 34, 32}, {14, 36, 36}, {16, 37, 37},
                                        {17, 38, 38}, {19, 39, 39}};
        long long side = 0, ev = 0;
        bool hs = aa_pb::integer(b, len, 2, &side); // turn_side: 1 left, 2 right
        int pl = 0, pr = 0;
        if (aa_pb::integer(b, len, 3, &ev))
            for (size_t i = 0; i < sizeof(legacy) / sizeof(legacy[0]); ++i)
                if (legacy[i][0] == ev) {
                    pl = legacy[i][1];
                    pr = legacy[i][2];
                }
        g_nav.type = hs && side == 1 ? pl : hs && side == 2 ? pr : (pl == pr ? pl : 0);
        g_nav.road = aa_pb::str(b, len, 1);
        g_nav.has_angle = aa_pb::integer(b, len, 6, &x);
        if (g_nav.has_angle)
            g_nav.exit_angle = x;
        if (!g_nav.status)
            g_nav.status = 1;
    } else if (id == kNextTurnDistanceEvent) {
        if (aa_pb::integer(b, len, 1, &x))
            g_nav.dist_m = x;
        if (aa_pb::integer(b, len, 4, &x))
            g_nav.unit = (int)x;
        if (aa_pb::integer(b, len, 3, &x)) { // display distance in 1/1000 of the unit
            char t[32];
            if (g_nav.unit == 3 || g_nav.unit == 5) // km / mi with one decimal
                snprintf(t, sizeof(t), "%lld.%lld", x / 1000, (x % 1000) / 100);
            else
                snprintf(t, sizeof(t), "%lld", (x + 500) / 1000);
            g_nav.dist_text = t;
        }
    } else
        return;
    printf("[NAV] msg 0x%04X status=%d type=%d angle=%lld dist=%lldm '%s' road='%s'\n", id, g_nav.status, g_nav.type,
           g_nav.has_angle ? g_nav.exit_angle : -1LL, g_nav.dist_m, g_nav.dist_text.c_str(), g_nav.road.c_str());
    nav_write();
}

void remove_file()
{
    unlink(kNavStateFile);
}

} // namespace aa_nav
