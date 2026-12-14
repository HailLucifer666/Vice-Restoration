#pragma once
// ---------------------------------------------------------------------------
// ViceHook-backed implementation of the game seam.
//
// This header must stay free of <windows.h> and the ViceHook SDK so that
// translation units which are not game-facing can include it. Only
// vicehook_game.cpp pulls in the SDK.
//
// Honest by construction: every primitive this game build does not provide is
// named in NativeGaps and reported in the menu, so "not supported" can never
// read as "worked".
// ---------------------------------------------------------------------------

#include <cstdint>

#include "ports/services.h"

namespace gta6::game {

struct HostInfo {
    std::uint32_t hook_version = 0;  // 0xMMmmpp, from ViceHook
    std::uint32_t game_build = 0;    // the game's PE timestamp ViceHook reports
    bool available = false;
};

// What build 1.0.2.1 does not give us. Each false here is a real hole in the
// port, listed in the self-test row rather than papered over.
struct NativeGaps {
    bool cutscene_probe = false;     // no IS_CUTSCENE_ACTIVE
    bool pause_probe = false;        // no IS_PAUSE_MENU_ACTIVE
    bool online_probe = false;       // no NETWORK_IS_SESSION_STARTED / IN_SESSION
    bool mission_probe = false;      // no IS_MISSION_ACTIVE
    bool protagonist_probe = false;  // no reliable model->character mapping yet
    bool set_wanted_level = false;   // only CLEAR_* exists
    bool max_wanted_level = false;   // no setter
    bool police_los = false;         // no nearby-ped + LOS probe wired yet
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

HostInfo ReadHostInfo();
const char* HookVersionText();
const NativeGaps& Gaps();

// Notifications belong to Kerosene, not ViceHook. The addon shell installs a
// Kerosene-backed sink here before the services are handed out.
void SetNotifyBridge(ports::INotify* notify);

// The model table is installed by addon::Wiring after it reads Kerosene's
// vehicles.txt. The spawn path uses it to refuse a ledger token the game cannot
// turn into a key, before any entity is created.
void SetModelCatalog(const ports::IModelCatalog* catalog);

ports::Services InstallViceHookServices();

}  // namespace gta6::game
