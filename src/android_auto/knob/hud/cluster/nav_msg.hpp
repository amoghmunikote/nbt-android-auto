// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// The small part of NBT-AAD's cluster/nav_msg.hpp that the HUD drawing code needs (the maneuver direction and the lane
// types); the rest of that file (the phone's navigation messages) is not used here, nbt_cluster reads nav.state.
#ifndef CLUSTER_NAV_MSG_HPP
#define CLUSTER_NAV_MSG_HPP
#include <stdint.h>
#include <string>
#include <vector>
namespace nbt {
namespace kombinav {


// ---- view: the next maneuver in Android Auto terms ----------------------------------------------------------------
// One direction of an AA lane (NavigationStep.lanes[].lane_directions[]): shape (LaneDirection.Shape: 0 UNKNOWN,
// 1 STRAIGHT, 2/3 SLIGHT_LEFT/RIGHT, 4/5 NORMAL_LEFT/RIGHT, 6/7 SHARP_LEFT/RIGHT, 8/9 U_TURN_LEFT/RIGHT) and whether
// the phone highlights it (the lane to take).
struct LaneDirection {
    int shape;
    bool highlighted;
    LaneDirection() : shape(0), highlighted(false) {}
    LaneDirection(int s, bool h) : shape(s), highlighted(h) {}
};
typedef std::vector<LaneDirection> AaLane;

// Maneuver type -> KOMBI direction enum (BMW.IC.Guidance ManeuverDescription). LEFT 6 / RIGHT 7 and the destination
// flag 10 are car-verified; the others follow the KOMBI enum names: 1 STRAIGHT_ON, 2/3 HALF_LEFT/RIGHT, 4/5
// TIGHT_LEFT/RIGHT, 8/9 UTURN_LEFT/RIGHT, 14/15 ROUNDABOUT_CW/CCW, 25/26 HIGHWAY_IN_LEFT/RIGHT, 28/29
// HIGHWAY_OUT_LEFT/RIGHT, 32/33 LANE_CHANGE_LEFT/RIGHT, 37/38 FORK_LEFT/RIGHT.
inline int kombiDirection(int aa_type) {
    switch (aa_type) {
        case 3: case 5: return 2;            // KEEP_LEFT, TURN_SLIGHT_LEFT
        case 4: case 6: return 3;            // KEEP_RIGHT, TURN_SLIGHT_RIGHT
        case 7: return 6;                    // TURN_NORMAL_LEFT
        case 8: return 7;                    // TURN_NORMAL_RIGHT
        case 9: return 4;                    // TURN_SHARP_LEFT
        case 10: return 5;                   // TURN_SHARP_RIGHT
        case 11: return 8;                   // U_TURN_LEFT
        case 12: return 9;                   // U_TURN_RIGHT
        case 13: case 15: case 17: case 19: return 25;   // ON_RAMP_*_LEFT
        case 14: case 16: case 18: case 20: return 26;   // ON_RAMP_*_RIGHT
        case 21: case 23: return 28;         // OFF_RAMP_*_LEFT
        case 22: case 24: return 29;         // OFF_RAMP_*_RIGHT
        case 25: return 37;                  // FORK_LEFT
        case 26: return 38;                  // FORK_RIGHT
        case 27: return 32;                  // MERGE_LEFT
        case 28: return 33;                  // MERGE_RIGHT
        case 32: case 33: case 43: case 44: return 14;   // clockwise roundabouts (left-hand traffic)
        case 30: case 31: case 34: case 35: case 45: case 46: return 15;   // the others: counter-clockwise
        case 39: case 40: case 41: case 42: return 10;   // DESTINATION*: checkered flag
        default: return 1;                   // depart, straight, name change, ferry, unknown
    }
}

} // namespace kombinav
} // namespace nbt

#endif
