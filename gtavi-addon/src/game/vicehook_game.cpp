#include "game/vicehook_game.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "data/model_catalog.h"
#include "features/clock.h"
#include "game/handle_table.h"
#include "game/road_probe.h"

// The only file in the project that includes the ViceHook SDK.
#include "main.h"
#include "natives.h"

namespace gta6::game {
namespace {

HostInfo g_host{};
bool g_host_read = false;
char g_hook_text[32] = "unknown";

// Computed once from the header claims in native_gaps.h; never left default,
// which is what made the startup line always read 11/11.
const NativeGaps g_gaps = DetectNativeGaps();

// Installed by addon::Wiring after it reads Kerosene's vehicles.txt.
const ports::IModelCatalog* g_catalog = nullptr;

void LogOnce(const char* message) {
    static int budget = 24;
    if (budget-- <= 0) return;
    logLine(message);
}

// Raw 64-bit native ids. The SDK header types these with a 32-bit Hash (a GTA V
// leftover); GTA VI model keys are 64-bit, and Kerosene invokes the same ids as
// uint64 for exactly that reason (src/game.cpp, src/util.cpp). Reading them
// through the typed wrappers would truncate every key.
constexpr std::uint64_t kGetEntityModel = 0x6DEF2C9A2589560Cull;
constexpr std::uint64_t kRequestModel = 0x9DB903CF05D701C5ull;
constexpr std::uint64_t kHasModelLoaded = 0x622A2E49ED7C4747ull;
constexpr std::uint64_t kSetModelNoLongerNeeded = 0xD742B065B5269106ull;
constexpr std::uint64_t kSetEntityNoLongerNeeded = 0xE9D4698BB68E2D07ull;

// Kerosene's game::loadModel sequence: request, poll, re-request. The engine
// drops an unfulfilled request, so asking once and waiting is a coin flip on a
// cold start. Only valid on a fiber where waiting is allowed (a Kerosene job).
bool WaitForModel(std::uint64_t key) {
    vh::invoke<void>(kRequestModel, key, FALSE);
    for (int waited = 0; waited < 5000; waited += 50) {
        if (vh::invoke<std::uint64_t>(kHasModelLoaded, key) != 0) return true;
        WAIT(50);
        vh::invoke<void>(kRequestModel, key, FALSE);
    }
    return vh::invoke<std::uint64_t>(kHasModelLoaded, key) != 0;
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

HandleTable<Entity, kEntitySlots> g_handles;

int ToId(Entity entity) { return g_handles.ToId(entity); }

Entity FromId(int id) { return g_handles.FromId(id); }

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
    void SetMaxWantedLevel(int max_level) override {
        if (max_level < 0) max_level = 0;
        // SET_MAX_WANTED_LEVEL exists on 1.0.2.1 (natives.h:4926); this is the
        // cap the wanted controller pushes once at start.
        PLAYER::SET_MAX_WANTED_LEVEL(max_level);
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
    // Cars the player enters come and go, and every distinct one used to keep a
    // handle for the life of the process: ordinary car theft exhausted the
    // eight-slot table and personal-vehicle delivery began refusing. Only a slot
    // this object allocated is released — one the garage owns (its delivered car,
    // or an id that already existed) is left alone.
    int Track(const Entity& entity) {
        if (!entity.valid()) return 0;
        const int existing = g_handles.Find(entity);
        if (existing != 0) return existing;
        if (target_owned_ && target_id_ != 0) g_handles.Release(target_id_);
        target_id_ = g_handles.Allocate(entity);
        target_owned_ = target_id_ != 0;
        return target_id_;
    }

    int GetTargetVehicleHandle() override {
        const Entity ped = PlayerPed();
        if (!ped.valid()) return 0;

        const Entity entering = PED::GET_VEHICLE_PED_IS_ENTERING(ped, 0);
        if (entering.valid() && ENTITY::DOES_ENTITY_EXIST(entering)) return Track(entering);

        const Entity using_ = PED::GET_VEHICLE_PED_IS_USING(ped, 0);
        if (using_.valid() && ENTITY::DOES_ENTITY_EXIST(using_)) return Track(using_);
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
        return Track(PED::GET_VEHICLE_PED_IS_USING(ped, 0));
    }

    bool IsPlayerOccupyingVehicle(int vehicle_handle) override {
        const Entity ped = PlayerPed();
        const Entity v = FromId(vehicle_handle);
        if (!ped.valid() || !v.valid()) return false;
        return PED::GET_VEHICLE_PED_IS_USING(ped, 0) == v;
    }

    // ---- garage / personal vehicle ---------------------------------------
    // Both capabilities are real now: the 64-bit model key comes from
    // vehicles.txt (data::ModelKey), and the spawn verb is ViceHook's
    // spawnVehicle, the SDK's own create path. Whether that path succeeds on
    // this build is an in-game fact, not a compile-time one: Kerosene documents
    // ViceHook's TLS script-program lookup failing on some 1.0.2.1 builds and
    // ships a replacement. Every refusal here logs its cause instead of
    // reporting a generic failure, and the garage reports it to the player.
    bool SupportsSpawn() override { return true; }
    bool SupportsModelIdentity() override { return true; }

    bool IsVehicleAliveWithModel(int vehicle_handle, const char* model_id) override {
        const Entity v = FromId(vehicle_handle);
        if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return false;
        if (model_id == nullptr || model_id[0] == '\0') return true;
        std::uint64_t want = 0;
        // Through the table when one is installed: the spawn used its key, which
        // for an explicit third-column row is not MurmurHash3(name). Deriving the
        // hash here deleted a correctly spawned car and blamed the engine.
        if (!data::ResolveExpectedKey(g_catalog, model_id, &want) || want == 0) return false;
        // GET_ENTITY_MODEL returns the game's 64-bit key. The SDK header types it
        // Hash (32-bit) and ENTITY::GET_ENTITY_MODEL would therefore truncate it
        // — that truncation is the handle-recycling hole C# test 169 covers.
        // Kerosene reads the same id as uint64 (src/game.cpp modelOf).
        const std::uint64_t have = vh::invoke<std::uint64_t>(kGetEntityModel, v);
        return have == want;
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

    bool TryGetRoadSpawnNearPlayer(float min_distance, float max_distance,
                                   ports::RoadSpawn* out) override {
        if (out == nullptr) return false;
        const Entity ped = PlayerPed();
        if (!ped.valid()) {
            LogOnce("restoration: road probe: no player");
            return false;
        }

        const Vector3 p = ENTITY::GET_ENTITY_COORDS(ped, 1);
        const Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(ped);
        // Probe 12 m ahead: the node nearest the player is sometimes the one
        // under their feet, which has no useful heading.
        const Vector3 probe{p.x + f.x * 12.0f, p.y + f.y * 12.0f, p.z, 0.0f};

        // Kerosene's exact call shape (vehicles.cpp:186-190): two 16-byte
        // aligned float buffers, node type 1, 3 m search, no driving side. The
        // header types the out-params as Any because the SDK cannot say.
        alignas(16) float pos[8] = {};
        alignas(16) float hdg[4] = {};
        const BOOL found = PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(
            probe, reinterpret_cast<Any>(pos), reinterpret_cast<Any>(hdg), 1, 3.0f, FALSE);
        if (found == FALSE) {
            LogOnce("restoration: road probe: no vehicle node within 3 m of the probe point");
            return false;
        }

        ports::RoadSpawn spawn;
        spawn.x = pos[0];
        spawn.y = pos[1];
        spawn.z = pos[2];
        // The native usually returns radians; NormalizeHeadingToRadians converts
        // only a degree-shaped value. The old code converted the radian case
        // (<= 6.3) instead, which flattened every delivered car towards north.
        spawn.heading = NormalizeHeadingToRadians(hdg[0]);

        // Calibration: one line per call with the raw and passed heading and the
        // node's distance. A nose pointing the wrong way is then a number, not a
        // guess about the unit or the node's convention.
        char probe_line[192];
        std::snprintf(probe_line, sizeof probe_line,
                      "restoration: road probe raw %.3f -> %.3f, node %.1f m away, player %.3f",
                      hdg[0], spawn.heading, std::hypot(spawn.x - p.x, spawn.y - p.y),
                      ENTITY::GET_ENTITY_HEADING(ped));
        LogOnce(probe_line);

        const char* reason = nullptr;
        if (!AcceptRoadSpawn(p.x, p.y, spawn, min_distance, max_distance, &reason)) {
            char line[192];
            std::snprintf(line, sizeof line, "restoration: road probe refused: %s", reason);
            LogOnce(line);
            return false;
        }
        *out = spawn;
        return true;
    }

    // Calibration only: the heading the engine actually applied, next to the one
    // requested. Defined outside SpawnPersonalVehicle because the source guard
    // forbids reading a heading inside that function (that was the player-heading
    // bug); a wrong unit or a road-direction offset is then a number in the log.
    void LogDeliveredHeading(const Entity& v, float requested) {
        char line[128];
        std::snprintf(line, sizeof line, "restoration: delivered heading %.3f (requested %.3f)",
                      ENTITY::GET_ENTITY_HEADING(v), requested);
        LogOnce(line);
    }

    bool SpawnPersonalVehicle(const char* model_id, const ports::RoadSpawn& spawn,
                              int* out_handle) override {
        if (out_handle == nullptr) return false;
        std::uint64_t key = 0;
        if (!data::ParseModelId(model_id, &key) || key == 0) {
            LogOnce("restoration: delivery refused: the ledger token is neither a model name nor a 0x key");
            return false;
        }

        // ParseModelId hashes any string, so a typo in the ledger would reach
        // the engine as a plausible key and fail there with no usable cause.
        // Resolve the token against Kerosene's table first: names by name,
        // stored keys by key, and the two must agree on the key.
        if (g_catalog == nullptr || !g_catalog->Ready()) {
            LogOnce("restoration: delivery refused: no vehicle table; cannot resolve the model");
            return false;
        }
        const bool by_key = model_id[0] == '0' && (model_id[1] == 'x' || model_id[1] == 'X');
        const ports::ModelEntry* entry =
            by_key ? g_catalog->FindByKey(key) : g_catalog->Find(model_id);
        if (entry == nullptr) {
            LogOnce("restoration: delivery refused: the model is not in the menu host's vehicles.txt");
            return false;
        }
        if (by_key && entry->key != key) {
            LogOnce("restoration: delivery refused: the stored key does not match the table");
            return false;
        }
        // For a name, the table's key is authoritative: an explicit third-column
        // override need not equal MurmurHash3(name), and re-deriving it here made
        // such a car buyable but undeliverable.
        key = entry->key;

        // This runs on Kerosene's worker fiber (the delivery is posted as a job),
        // which is the only place waiting is allowed. Kerosene's own spawn button
        // documents the same requirement.
        if (!WaitForModel(key)) {
            // Every exit after REQUEST_MODEL must release the request, or the
            // engine keeps a model loaded for a car that never spawned.
            vh::invoke<void>(kSetModelNoLongerNeeded, key);
            LogOnce("restoration: delivery refused: the model did not report loaded within 5 s");
            return false;
        }

        // The road node's heading is the direction traffic faces there. Reading
        // the player's heading here instead made every delivered car face the
        // player, which looked like a spawn bug and was a plumbing bug.
        Vehicle vehicle{};
        const Vector3 pos{spawn.x, spawn.y, spawn.z, 0.0f};
        const BOOL made = spawnVehicle(key, pos, spawn.heading, &vehicle);
        vh::invoke<void>(kSetModelNoLongerNeeded, key);
        if (made == FALSE || !vehicle.valid()) {
            LogOnce(
                "restoration: delivery refused: ViceHook spawnVehicle returned FALSE (script-program "
                "lookup; the menu host documents the TLS-slot mismatch on 1.0.2.1)");
            return false;
        }
        LogDeliveredHeading(vehicle, spawn.heading);

        const int handle = ToId(vehicle);
        if (handle <= 0) {
            // The fixed handle table is full. The entity exists, so releasing it
            // is the only clean end: a car nobody tracks would be left behind.
            vh::invoke<void>(kSetEntityNoLongerNeeded, vehicle);
            LogOnce("restoration: delivery made but the handle table is full; the car was released");
            return false;
        }
        *out_handle = handle;
        return true;
    }

    bool TryGetCurrentPlayerVehicleInfo(int* out_handle, char* model_out,
                                       std::size_t model_capacity, bool* out_is_bike) override {
        if (out_handle == nullptr || model_out == nullptr || model_capacity == 0) return false;
        const Entity ped = PlayerPed();
        if (!ped.valid()) return false;
        const Entity v = PED::GET_VEHICLE_PED_IS_USING(ped, 0);
        if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v)) return false;

        *out_handle = Track(v);
        // The game's 64-bit model key, in hex: the engine exposes a key, not a
        // name. The garage maps it back to the catalogue's name when the table
        // knows it, so the normal case still reads like data.
        const std::uint64_t model = vh::invoke<std::uint64_t>(kGetEntityModel, v);
        std::snprintf(model_out, model_capacity, "0x%016llX",
                      static_cast<unsigned long long>(model));
        if (out_is_bike != nullptr) *out_is_bike = false;  // the garage knows the category
        return true;
    }

    void DeleteEntity(int vehicle_handle) override {
        Entity v = FromId(vehicle_handle);
        if (v.valid()) {
            // ViceHook takes the address of the reference, as Script Hook V did.
            ENTITY::DELETE_ENTITY(static_cast<Any>(reinterpret_cast<std::uintptr_t>(&v)));
        }
        // The slot goes whether or not the entity still resolved: a handle that
        // is never released exhausts the eight-slot table permanently.
        g_handles.Release(vehicle_handle);
    }

    void MarkNoLongerNeeded(int vehicle_handle) override {
        Entity v = FromId(vehicle_handle);
        if (v.valid()) {
            ENTITY::SET_ENTITY_AS_NO_LONGER_NEEDED(
                static_cast<Any>(reinterpret_cast<std::uintptr_t>(&v)));
        }
        g_handles.Release(vehicle_handle);
    }

    void ReleaseHandleSlot(int vehicle_handle) override { g_handles.Release(vehicle_handle); }

    void ResetHandles() override {
        g_handles.ReleaseAll();
        target_id_ = 0;
        target_owned_ = false;
    }

private:
    // The last slot Track allocated for a target car, and whether this object
    // owns it. Borrowed ids (the garage's) are never released here.
    int target_id_ = 0;
    bool target_owned_ = false;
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
    void SetClockHours(double hours) override {
        int minutes = 0;
        if (!features::ToClockMinutes(hours, &minutes)) {
            LogOnce("restoration: clock refused: the requested hour is not finite");
            return;
        }
        const int h = minutes / 60;
        const int m = minutes % 60;
        CLOCK::SET_CLOCK_TIME(h, m, 0, FALSE);
        // Always logged, and not through LogOnce: the acceptance run reads this
        // line to prove the clock call happened at all.
        char line[96];
        std::snprintf(line, sizeof line, "restoration: clock set to %02d:%02d", h, m);
        logLine(line);
    }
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
    g_host.available =
        g_host.hook_version != 0 && IsSupportedGameBuild(g_host.game_build);

    const std::uint32_t v = g_host.hook_version;
    std::snprintf(g_hook_text, sizeof g_hook_text, "%u.%u.%u", (v >> 16) & 0xFFu, (v >> 8) & 0xFFu,
                  v & 0xFFu);

    char line[192];
    if (!IsSupportedGameBuild(g_host.game_build)) {
        std::snprintf(line, sizeof line,
                      "restoration: unsupported game build %u (pinned 1.0.2.1 is %u); game services "
                      "disabled",
                      g_host.game_build, kPinnedGameBuild);
    } else {
        std::snprintf(line, sizeof line, "restoration: ViceHook %s, game build %u, %d/%d native gaps",
                      g_hook_text, g_host.game_build, g_gaps.Missing(), NativeGaps::kTotal);
    }
    logLine(line);

    return g_host;
}

const char* HookVersionText() { return g_hook_text; }

void SetNotifyBridge(ports::INotify* notify) { g_notify = notify; }

void SetModelCatalog(const ports::IModelCatalog* catalog) { g_catalog = catalog; }

ports::Services InstallViceHookServices() {
    const HostInfo host = ReadHostInfo();
    if (!host.available) {
        // Refuse to expose native-backed ports on an unpinned or unhooked host;
        // install no game services rather than guessing native ids.
        return ports::Services{};
    }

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
