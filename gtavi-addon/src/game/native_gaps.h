#pragma once
// ---------------------------------------------------------------------------
// What build 1.0.2.1 does and does not give the port.
//
// True = the primitive is available to the port; false = a real hole, counted
// by Missing(). The startup log prints Missing()/kTotal from this struct;
// before 2026-12-15 the struct was never assigned, so every field stayed false
// and the line always claimed 11/11, two of which were false.
//
// Header-only so the test target can pin the count and the two corrections
// without loading ViceHook.
// ---------------------------------------------------------------------------

namespace gta6::game {

struct NativeGaps {
    bool cutscene_probe = false;     // no IS_CUTSCENE_ACTIVE
    bool pause_probe = false;        // no IS_PAUSE_MENU_ACTIVE
    bool online_probe = false;       // no NETWORK_IS_SESSION_STARTED / IN_SESSION
    bool mission_probe = false;      // no IS_MISSION_ACTIVE
    bool protagonist_probe = false;  // no reliable model->character mapping yet
    bool set_wanted_level = false;   // no SET_WANTED_LEVEL / SET_PLAYER_WANTED_LEVEL
    bool max_wanted_level = false;   // SET_MAX_WANTED_LEVEL exists (natives.h:4926)
    bool police_los = false;         // no nearby-ped + line-of-sight probe wired
    bool equip_all_weapons = false;  // no SET_CAN_PED_EQUIP_ALL_WEAPONS
    bool bulk_grant = false;         // no give-weapon-by-hash native
    bool combat_controls = false;    // no control-hash table yet

    int Missing() const {
        return (cutscene_probe ? 0 : 1) + (pause_probe ? 0 : 1) + (online_probe ? 0 : 1) +
               (mission_probe ? 0 : 1) + (protagonist_probe ? 0 : 1) + (set_wanted_level ? 0 : 1) +
               (max_wanted_level ? 0 : 1) + (police_los ? 0 : 1) + (equip_all_weapons ? 0 : 1) +
               (bulk_grant ? 0 : 1) + (combat_controls ? 0 : 1);
    }
    static constexpr int kTotal = 11;
};

// Each value is a claim about the bundled SDK header, checked 2026-12-15.
inline NativeGaps DetectNativeGaps() {
    NativeGaps gaps;
    gaps.cutscene_probe = false;     // no IS_CUTSCENE_ACTIVE anywhere in natives.h
    gaps.pause_probe = false;        // no IS_PAUSE_MENU_ACTIVE
    gaps.online_probe = false;       // no NETWORK_IS_SESSION_STARTED / IN_SESSION
    gaps.mission_probe = false;      // no IS_MISSION_ACTIVE
    gaps.protagonist_probe = false;  // no reliable model->character mapping yet
    gaps.set_wanted_level = false;   // no SET_WANTED_LEVEL / SET_PLAYER_WANTED_LEVEL
    gaps.max_wanted_level = true;    // PLAYER::SET_MAX_WANTED_LEVEL exists (4926)
    gaps.police_los = false;         // no nearby-ped + line-of-sight probe wired
    gaps.equip_all_weapons = false;  // no SET_CAN_PED_EQUIP_ALL_WEAPONS
    gaps.bulk_grant = false;         // no give-weapon-by-hash native
    gaps.combat_controls = false;    // no control-hash table
    return gaps;
}

}  // namespace gta6::game
