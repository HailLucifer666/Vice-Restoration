#include "game/vicehook_game.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

// The only file in the project that includes the ViceHook SDK.
#include "main.h"
#include "natives.h"

namespace gta6::game {
namespace {

HostInfo g_host{};
bool g_host_read = false;
char g_hook_text[32] = "unknown";
NativeGaps g_gaps{};

void LogOnce(const char* message) {
    static int budget = 24;
    if (budget-- <= 0) return;
    logLine(message);
}

// ---------------------------------------------------------------------------
// Entity <-> int handle.
//
// GTA VI entities are 16-byte opaque references (types.h: `struct Entity`), which
// cannot fit the `int` handle the port seam uses. That seam exists because the C#
// controllers used ints, and keeping it means the ported logic and its tests read
// like the originals.
//
// This table is the bridge. It is deliberately tiny and fixed-size: Phase 1 only
// ever holds the player, the target vehicle and the vehicle in use. A full table
// returns 0 ("no handle") rather than a stale or truncated value.
// ---------------------------------------------------------------------------
constexpr int kEntitySlots = 8;

struct EntitySlot {
    int id = 0;
    Entity entity{};
};

EntitySlot g_slots[kEntitySlots];
int g_next_entity_id = 1;

int ToId(Entity entity) {
    if (!entity.valid()) return 0;
    for (const EntitySlot& slot : g_slots) {
        if (slot.id != 0 && slot.entity == entity) return slot.id;
    }
    for (EntitySlot& slot : g_slots) {
        if (slot.id == 0) {
            slot.id = g_next_entity_id++;
            if (g_next_entity_id <= 0) g_next_entity_id = 1;
            slot.entity = entity;
            return slot.id;
        }
    }
    return 0;
}

Entity FromId(int id) {
    if (id <= 0) return Entity{};
    for (const EntitySlot& slot : g_slots) {
        if (slot.id == id) return slot.entity;
    }
    return Entity{};
}

Entity PlayerPed() { return PLAYER::PLAYER_PED_ID(); }

// Named apart from the member function so it cannot recurse into it.
int CurrentPlayerHandle() {
    const Entity ped = PlayerPed();
    return (ped.valid() && ENTITY::DOES_ENTITY_EXIST(ped)) ? ToId(ped) : 0;
}

// ---- Player ---------------------------------------------------------------

struct PlayerImpl final : ports::IPlayerService {
    bool IsPlayerReady() override {
        const Entity ped = PlayerPed();
        return ped.valid() && ENTITY::DOES_ENTITY_EXIST(ped) && !ENTITY::IS_ENTITY_DEAD(ped);
    }
    int PlayerHandle() override { return CurrentPlayerHandle(); }

    // No IS_CUTSCENE_ACTIVE on this build. Returning false is a known hole: an
    // effect can fire during a cutscene. Listed in NativeGaps, not hidden.
    bool IsInCutscene() override { return false; }

    // Same hole for the pause menu.
    bool IsPaused() override { return false; }

    bool IsLoading() override { return DLC::GET_IS_LOADING_SCREEN_ACTIVE() != 0; }

    // Larp runs story mode only and Kerosene is offline-only, and this build has
    // no session native. Treated as offline, and reported in the self-test.
    bool IsOnlineSession() override { return false; }

    bool IsInVehicle() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return false;
        return PED::IS_PED_IN_ANY_VEHICLE(ped, 0, 0, 0) != 0;
    }
    bool IsScreenFadedOut() override { return CAM::IS_SCREEN_FADED_OUT() != 0; }
    bool IsMissionActive() override { return false; }

    ports::Protagonist CurrentProtagonist() override { return ports::Protagonist::Unknown; }
    int GameTimeMs() override { return MISC::GET_GAME_TIMER(); }

    int WantedLevel() override {
        const Entity ped = PlayerPed();
        return ped.valid() ? PLAYER::GET_PLAYER_WANTED_LEVEL(ped) : 0;
    }
    void SetWantedLevel(int level) override {
        // Only clearing exists on this build; there is no setter. A caller asking
        // for a non-zero level gets a log line, not silence.
        if (level != 0) {
            LogOnce("restoration: SetWantedLevel(non-zero) unsupported on this game build");
            return;
        }
        const Entity ped = PlayerPed();
        if (ped.valid()) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(ped);
    }
    void SetMaxWantedLevel(int) override {
        LogOnce("restoration: SetMaxWantedLevel unsupported on this game build");
    }
    bool ArePoliceSpottingPlayer() override {
        // Needs a nearby-ped walk plus a LOS native not confirmed here. Returning
        // false lets the timer decay while police can see you: the permissive
        // direction, and a real gap rather than a guess.
        return false;
    }
    void ClearCriminalProfileHeat() override {
        // No Criminal Profile Heat on this build; clearing the stars is all of it.
        const Entity ped = PlayerPed();
        if (ped.valid()) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(ped);
    }
};

// ---- Vehicles -------------------------------------------------------------

struct VehicleImpl final : ports::IVehicleService {
    int GetTargetVehicleHandle() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return 0;

        const Entity entering = PED::GET_VEHICLE_PED_IS_ENTERING(ped, 0);
        if (entering.valid() && ENTITY::DOES_ENTITY_EXIST(entering)) return ToId(entering);

        const Entity using_ = PED::GET_VEHICLE_PED_IS_USING(ped, 0);
        if (using_.valid() && ENTITY::DOES_ENTITY_EXIST(using_)) return ToId(using_);
        return 0;
    }

    bool IsVehicleLocked(int vehicle_handle) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid()) return false;
        // 1 = unlocked in the door-lock enum; anything else is not enterable.
        return VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(v) != 1;
    }

    bool UnlockVehicle(int vehicle_handle) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid()) return false;
        VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
        return true;
    }

    void DisableAlarm(int vehicle_handle) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid()) return;
        VEHICLE::SET_VEHICLE_ALARM(v, 0);
    }

    void PacifyDriver(int vehicle_handle) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid()) return;
        const Entity ped = PlayerPed();
        if (!ped.valid()) return;

        // Seat -1 is the driver.
        const Entity driver = VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
        if (!driver.valid() || driver == ped) return;
        if (!ENTITY::DOES_ENTITY_EXIST(driver) || ENTITY::IS_ENTITY_DEAD(driver)) return;

        TASK::TASK_FLEE_PED(driver, ped, 0, 0);
    }

    int PlayerVehicle() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return 0;
        return ToId(PED::GET_VEHICLE_PED_IS_USING(ped, 0));
    }

    bool IsPlayerOccupyingVehicle(int vehicle_handle) override {
        const Entity ped = PlayerPed();
        const Entity v = FromId(vehicle_handle);
        if (!ped.valid() || !v.valid()) return false;
        return PED::GET_VEHICLE_PED_IS_USING(ped, 0) == v;
    }

    // ---- garage / personal vehicle ---------------------------------------
    // Both capabilities are false for the same missing piece: a table mapping a
    // model name to GTA VI's 64-bit model key. Kerosene ships one (vehicles.txt),
    // so wiring that file in is the next step, not a rewrite.
    bool SupportsSpawn() override { return false; }
    bool SupportsModelIdentity() override { return false; }

    bool IsVehicleAliveWithModel(int vehicle_handle, const char* model_id) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return false;
        if (model_id == nullptr || model_id[0] == '\0') return true;
        // Alive is all we can honestly assert without the key table. This is the
        // handle-recycling hole C# test 169 covers; it stays open until the table
        // lands, and it is named in NativeGaps.
        LogOnce("restoration: vehicle model identity unverified (no model-key table)");
        return true;
    }

    bool GetVehiclePosition(int vehicle_handle, float* x, float* y, float* z) override {
        if (x == nullptr || y == nullptr || z == nullptr) return false;
        const Entity v = FromId(vehicle_handle);
        if (!v.valid()) return false;
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(v, 1);
        *x = p.x;
        *y = p.y;
        *z = p.z;
        return true;
    }

    bool TryGetRoadSpawnNearPlayer(float /*min_distance*/, float /*max_distance*/, float* x,
                                  float* y, float* z) override {
        // NOT a road query: this offsets from the player along their facing. A
        // real implementation needs a ground/road probe that is not confirmed on
        // this build. Labelled so nobody mistakes it for one.
        if (x == nullptr || y == nullptr || z == nullptr) return false;
        const Entity ped = PlayerPed();
        if (!ped.valid()) return false;
        const Vector3 p = ENTITY::GET_ENTITY_COORDS(ped, 1);
        const Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(ped);
        *x = p.x + f.x * 12.0f;
        *y = p.y + f.y * 12.0f;
        *z = p.z;
        return true;
    }

    bool SpawnPersonalVehicle(const char*, float, float, float, int*) override {
        LogOnce("restoration: SpawnPersonalVehicle unavailable (no model-key table on this build)");
        return false;
    }

    bool TryGetCurrentPlayerVehicleInfo(int* out_handle, char* model_out,
                                       std::size_t model_capacity, bool* out_is_bike) override {
        if (out_handle == nullptr || model_out == nullptr || model_capacity == 0) return false;
        const Entity ped = PlayerPed();
        if (!ped.valid()) return false;
        const Entity v = PED::GET_VEHICLE_PED_IS_USING(ped, 0);
        if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return false;

        *out_handle = ToId(v);
        // The build exposes a 32-bit model hash, not a name. Persisting the number
        // keeps save/restore working and round-trippable; it is not a model name.
        const Hash model = ENTITY::GET_ENTITY_MODEL(v);
        std::snprintf(model_out, model_capacity, "%u", static_cast<unsigned>(model));
        if (out_is_bike != nullptr) *out_is_bike = false;  // needs a vehicle table
        return true;
    }

    void DeleteEntity(int vehicle_handle) override {
        Entity v = FromId(vehicle_handle);
        if (!v.valid()) return;
        // ViceHook takes the address of the reference, as Script Hook V did.
        ENTITY::DELETE_ENTITY(static_cast<Any>(reinterpret_cast<std::uintptr_t>(&v)));
    }

    void MarkNoLongerNeeded(int vehicle_handle) override {
        Entity v = FromId(vehicle_handle);
        if (!v.valid()) return;
        ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(static_cast<Any>(reinterpret_cast<std::uintptr_t>(&v)));
    }
};

// ---- Weapons --------------------------------------------------------------
// The read/select half works. Both bulk operations have no native on this build,
// so SupportsBulkGrant/SupportsEquipAllow are false and the feature layer refuses
// with a stated reason instead of reporting a silent zero.

struct WeaponImpl final : ports::IWeaponService {
    bool SupportsBulkGrant() override { return false; }
    bool SupportsEquipAllow() override { return false; }

    // No unarmed hash on this build; 0 is our sentinel for holstered.
    std::uint64_t UnarmedWeaponId() override { return 0; }

    std::uint64_t CurrentWeaponId() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return 0;
        // Signature is (ped, out-pointer, int, BOOL): only arg 2 is an out.
        // A zero hash means nothing is equipped, which is our holstered sentinel.
        Hash weapon = 0;
        const Any out = static_cast<Any>(reinterpret_cast<std::uintptr_t>(&weapon));
        WEAPON::GET_CURRENT_PED_WEAPON(ped, out, 0, 0);
        return static_cast<std::uint64_t>(weapon);
    }

    int GetPlayerInteriorId() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return 0;
        return INTERIOR::GET_INTERIOR_FROM_ENTITY(ped);
    }

    bool HasWeapon(std::uint64_t weapon_id) override {
        const Entity ped = PlayerPed();
        if (!ped.valid() || weapon_id == 0) return false;
        return WEAPON::HAS_PED_GOT_WEAPON(ped, static_cast<Hash>(weapon_id), 0, 0) != 0;
    }

    bool SelectWeapon(std::uint64_t weapon_id) override {
        const Entity ped = PlayerPed();
        if (!ped.valid() || weapon_id == 0) return false;
        if (!HasWeapon(weapon_id)) return false;
        WEAPON::SET_CURRENT_PED_WEAPON(ped, static_cast<Hash>(weapon_id), 1, 0, 0, 0, 0);
        return true;
    }

    void EnableCombatControlsThisFrame() override {
        // Needs this build's control-hash table; not wired. Listed as a gap.
    }
    void SetDisablePlayerFiring(bool) override {
        // DISABLE_PLAYER_FIRING exists, but its first argument's meaning is not
        // confirmed on this build. Left alone rather than guessed.
    }
    void SetCanEquipAllWeapons(bool allow) override {
        if (!allow) {
            LogOnce("restoration: refusing SetCanEquipAllWeapons(false) - would forbid every weapon");
            return;
        }
        // No native on this build. The feature layer asks SupportsEquipAllow().
    }

    const std::uint64_t* AllValidWeaponIds(std::size_t* count) override {
        if (count != nullptr) *count = 0;
        return nullptr;
    }
    bool GiveWeaponWithMaxAmmo(std::uint64_t) override { return false; }
};

// ---- Remaining ports: later phases ---------------------------------------

struct WorldImpl final : ports::IWorldService {
    bool IsInterior() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return false;
        return INTERIOR::GET_INTERIOR_FROM_ENTITY(ped) != 0;
    }
    void SetClockHours(double) override { LogOnce("restoration: SetClockHours not wired yet"); }
};

struct BlipStub final : ports::IBlipService {
    bool SetWaypoint(float, float, float) override {
        LogOnce("restoration: blip service not wired yet (phase 2)");
        return false;
    }
};

// Notifications belong to Kerosene, not ViceHook, so the addon shell installs
// this bridge once it has the API table.
ports::INotify* g_notify = nullptr;

struct NotifyImpl final : ports::INotify {
    void Show(const char* utf8) override {
        if (g_notify != nullptr) g_notify->Show(utf8);
    }
    void Log(const char* utf8) override {
        logLine(utf8);
        if (g_notify != nullptr) g_notify->Log(utf8);
    }
};

PlayerImpl g_player;
VehicleImpl g_vehicle;
WeaponImpl g_weapon;
WorldImpl g_world;
BlipStub g_blip;
NotifyImpl g_notify_impl;

}  // namespace

HostInfo ReadHostInfo() {
    if (g_host_read) return g_host;
    g_host_read = true;

    g_host.hook_version = getHookVersion();
    g_host.game_build = getGameVersion();
    g_host.available = g_host.hook_version != 0;

    const std::uint32_t v = g_host.hook_version;
    std::snprintf(g_hook_text, sizeof g_hook_text, "%u.%u.%u", (v >> 16) & 0xFFu, (v >> 8) & 0xFFu,
                  v & 0xFFu);

    char line[192];
    std::snprintf(line, sizeof line, "restoration: ViceHook %s, game build %u, %d/%d native gaps",
                  g_hook_text, g_host.game_build, g_gaps.Missing(), NativeGaps::kTotal);
    logLine(line);

    return g_host;
}

const char* HookVersionText() { return g_hook_text; }
const NativeGaps& Gaps() { return g_gaps; }

void SetNotifyBridge(ports::INotify* notify) { g_notify = notify; }

ports::Services InstallViceHookServices() {
    ReadHostInfo();

    ports::Services s;
    s.player = &g_player;
    s.vehicle = &g_vehicle;
    s.weapon = &g_weapon;
    // Economy and persistence are installed by addon::Wiring, which alone can
    // ask Kerosene for the data folder. Leaving them null here is deliberate:
    // a stub that answers every call with false is how the garage shipped
    // "PersistenceFailed" for every purchase.
    s.economy = nullptr;
    s.world = &g_world;
    s.blip = &g_blip;
    s.persistence = nullptr;
    s.notify = &g_notify_impl;

    // Honest capability report. A port counts as wired only when its behaviour is
    // real; the weapon port is not, because both bulk operations are missing.
    s.capabilities.player = true;
    s.capabilities.vehicle = true;
    s.capabilities.weapon = false;
    s.capabilities.economy = false;
    s.capabilities.world = true;
    s.capabilities.blip = false;
    s.capabilities.persistence = false;
    s.capabilities.notify = true;

    return s;
}

}  // namespace gta6::game
