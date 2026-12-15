#pragma once
// ---------------------------------------------------------------------------
// Recording fakes for the game seam.
//
// They answer with settable state and count every call, so a test can assert
// both the outcome and that no native-equivalent was touched when it shouldn't
// have been. Same role as the fakes in the C# suite.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "data/leonida_data.h"
#include "data/model_catalog.h"
#include "data/vehicle_catalogue.h"
#include "ports/services.h"

namespace fake {

// The property table the logic rigs use. Same ids and coordinates the old
// hardcoded SeedCatalogue used, so existing behaviour tests keep their meaning
// while production reads the CSV instead. Numeric z = a measured height.
inline constexpr const char* kFixtureLocations =
    "# fixture property table (tests)\n"
    "id,source_id,name,x,y,z_source,radius_m,slots,price\n"
    "garage.port_gellhorn,L2423,Port Gellhorn Garage,100,-200,30,40,6,30000\n"
    "safehouse.leonida_keys,L2731,Leonida Keys Safehouse,-800,1200,10,40,4,150000\n"
    "garage.grassrivers,L1495,Grassrivers Garage,400,900,25,40,4,34900\n";

// The priced catalogue the logic rigs use. Order and prices match the old
// per-category seeding, so the same listing index buys the same model.
inline constexpr const char* kFixtureCatalogue =
    "# fixture catalogue (tests)\n"
    "model,name,category,price\n"
    "cheetah,Cheetah,Supercar,650000\n"
    "sultan,Sultan,Sports,60000\n"
    "bati,Bati,Motorcycle,25000\n"
    "tailgater,Tailgater,Standard,40000\n";

struct Player final : gta6::ports::IPlayerService {
    bool ready = true;
    int handle = 1;
    bool cutscene = false;
    bool paused = false;
    bool loading = false;
    bool online = false;
    bool in_vehicle = false;
    bool faded = false;
    bool mission = false;
    int game_time_ms = 0;

    int wanted = 0;
    int max_wanted_set = -1;
    bool police_spotting = false;

    int set_wanted_calls = 0;
    int clear_heat_calls = 0;
    int set_max_calls = 0;

    bool IsPlayerReady() override { return ready; }
    int PlayerHandle() override { return handle; }
    bool IsInCutscene() override { return cutscene; }
    bool IsPaused() override { return paused; }
    bool IsLoading() override { return loading; }
    bool IsOnlineSession() override { return online; }
    bool IsInVehicle() override { return in_vehicle; }
    bool IsScreenFadedOut() override { return faded; }
    bool IsMissionActive() override { return mission; }
    gta6::ports::Protagonist CurrentProtagonist() override {
        return gta6::ports::Protagonist::Unknown;
    }
    int GameTimeMs() override { return game_time_ms; }

    int WantedLevel() override { return wanted; }
    void SetWantedLevel(int level) override {
        ++set_wanted_calls;
        wanted = level;
    }
    void SetMaxWantedLevel(int max_level) override {
        ++set_max_calls;
        max_wanted_set = max_level;
    }
    bool ArePoliceSpottingPlayer() override { return police_spotting; }
    void ClearCriminalProfileHeat() override { ++clear_heat_calls; }
};

struct Vehicle final : gta6::ports::IVehicleService {
    int target = 0;
    int player_vehicle = 0;
    bool locked = true;
    int unlock_result = -1;  // -1: succeed

    int target_calls = 0;
    int unlock_calls = 0;
    int alarm_calls = 0;
    int pacify_calls = 0;
    int last_pacified = 0;

    int GetTargetVehicleHandle() override {
        ++target_calls;
        return target;
    }
    bool IsVehicleLocked(int) override { return locked; }
    bool UnlockVehicle(int) override {
        ++unlock_calls;
        return unlock_result < 0 ? true : (unlock_result != 0);
    }
    void DisableAlarm(int) override { ++alarm_calls; }
    void PacifyDriver(int handle) override {
        ++pacify_calls;
        last_pacified = handle;
    }
    int PlayerVehicle() override { return player_vehicle; }
    bool IsPlayerOccupyingVehicle(int handle) override { return player_vehicle == handle; }

    // ---- garage / personal vehicle ---------------------------------------
    bool alive = true;
    bool alive_model_matches = true;
    bool spawn_ok = true;
    int spawn_handle = 600;
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    bool road_ok = true;
    float road_heading = 0.0f;               // what the "road node" says
    gta6::ports::RoadSpawn last_spawn{};     // what the spawn call received
    int road_calls = 0;
    int position_calls = 0;
    bool in_vehicle = false;
    int current_vehicle = 0;
    std::string current_model = "sultan";
    bool current_is_bike = false;

    int spawn_calls = 0;
    int delete_calls = 0;
    int mark_calls = 0;
    int release_slot_calls = 0;
    int reset_handles_calls = 0;

    bool supports_spawn = true;
    bool supports_model_identity = true;
    bool SupportsSpawn() override { return supports_spawn; }
    bool SupportsModelIdentity() override { return supports_model_identity; }
    bool IsVehicleAliveWithModel(int, const char*) override { return alive && alive_model_matches; }
    bool GetVehiclePosition(int, float* x, float* y, float* z) override {
        ++position_calls;
        *x = px; *y = py; *z = pz;
        return true;
    }
    bool TryGetRoadSpawnNearPlayer(float, float, gta6::ports::RoadSpawn* out) override {
        ++road_calls;
        if (!road_ok || out == nullptr) return false;
        out->x = px;
        out->y = py;
        out->z = pz;
        out->heading = road_heading;
        return true;
    }
    bool SpawnPersonalVehicle(const char*, const gta6::ports::RoadSpawn& spawn,
                              int* out_handle) override {
        ++spawn_calls;
        last_spawn = spawn;
        if (!spawn_ok) return false;
        *out_handle = spawn_handle;
        return true;
    }
    bool TryGetCurrentPlayerVehicleInfo(int* out_handle, char* model_out,
                                        std::size_t model_capacity, bool* out_is_bike) override {
        if (!in_vehicle) return false;
        *out_handle = current_vehicle;
        std::snprintf(model_out, model_capacity, "%s", current_model.c_str());
        *out_is_bike = current_is_bike;
        return true;
    }
    void DeleteEntity(int) override { ++delete_calls; }
    void MarkNoLongerNeeded(int) override { ++mark_calls; }
    void ReleaseHandleSlot(int) override { ++release_slot_calls; }
    void ResetHandles() override { ++reset_handles_calls; }
};

// In-memory persistence. `fail_write` refuses every write; `fail_write_name`
// refuses one file, which is how a ledger write is failed while the wallet
// write in the same transaction still succeeds.
struct Persistence final : gta6::ports::IPersistence {
    std::map<std::string, std::string> files;
    bool fail_write = false;
    std::string fail_write_name;
    bool fail_remove = false;
    int writes = 0;

    bool Write(const char* name, const void* data, std::size_t bytes) override {
        ++writes;
        if (fail_write || name == nullptr) return false;
        if (!fail_write_name.empty() && fail_write_name == name) return false;
        // Mirrors FilePersistence: the previous primary becomes <name>.bak.
        const auto previous = files.find(name);
        if (previous != files.end()) files[std::string(name) + ".bak"] = previous->second;
        files[name] = std::string(static_cast<const char*>(data), bytes);
        return true;
    }
    gta6::ports::ReadStatus Read(const char* name, void* out, std::size_t bytes, std::size_t* read,
                                 bool* from_backup) override {
        if (read != nullptr) *read = 0;
        if (from_backup != nullptr) *from_backup = false;
        if (name == nullptr || out == nullptr) return gta6::ports::ReadStatus::Unreadable;

        const auto it = files.find(name);
        if (it == files.end() || it->second.empty()) {
            const gta6::ports::ReadStatus backup = ReadBackup(name, out, bytes, read);
            if (backup == gta6::ports::ReadStatus::Ok &&
                (read == nullptr || *read > 0)) {
                if (from_backup != nullptr) *from_backup = true;
            }
            return backup;
        }
        if (it->second.size() > bytes) return gta6::ports::ReadStatus::TooLarge;
        std::memcpy(out, it->second.data(), it->second.size());
        if (read != nullptr) *read = it->second.size();
        return gta6::ports::ReadStatus::Ok;
    }
    gta6::ports::ReadStatus ReadBackup(const char* name, void* out, std::size_t bytes,
                                       std::size_t* read) override {
        if (read != nullptr) *read = 0;
        if (name == nullptr || out == nullptr) return gta6::ports::ReadStatus::Unreadable;
        const auto it = files.find(std::string(name) + ".bak");
        if (it == files.end()) return gta6::ports::ReadStatus::Absent;
        if (it->second.size() > bytes) return gta6::ports::ReadStatus::TooLarge;
        std::memcpy(out, it->second.data(), it->second.size());
        if (read != nullptr) *read = it->second.size();
        return gta6::ports::ReadStatus::Ok;
    }
    bool Remove(const char* name) override {
        if (fail_remove || name == nullptr) return false;
        return files.erase(name) > 0;
    }
};

struct Weapon final : gta6::ports::IWeaponService {
    bool bulk_grant = true;
    bool equip_allow = true;

    std::uint64_t unarmed = 0;
    std::uint64_t current = 0;
    int interior = 0;
    std::vector<std::uint64_t> catalog;
    std::vector<std::uint64_t> owned;

    int select_calls = 0;
    int equip_allow_writes_true = 0;
    int equip_allow_writes_false = 0;
    int combat_control_calls = 0;
    int disable_firing_true = 0;
    int give_calls = 0;

    bool SupportsBulkGrant() override { return bulk_grant; }
    bool SupportsEquipAllow() override { return equip_allow; }

    std::uint64_t UnarmedWeaponId() override { return unarmed; }
    std::uint64_t CurrentWeaponId() override { return current; }
    int GetPlayerInteriorId() override { return interior; }

    bool HasWeapon(std::uint64_t id) override {
        for (std::uint64_t w : owned) {
            if (w == id) return true;
        }
        return false;
    }
    bool SelectWeapon(std::uint64_t id) override {
        ++select_calls;
        if (!HasWeapon(id)) return false;
        current = id;
        return true;
    }
    void EnableCombatControlsThisFrame() override { ++combat_control_calls; }
    void SetDisablePlayerFiring(bool disable) override {
        if (!disable) ++disable_firing_true;
    }
    void SetCanEquipAllWeapons(bool allow) override {
        if (allow) {
            ++equip_allow_writes_true;
        } else {
            ++equip_allow_writes_false;
        }
    }
    const std::uint64_t* AllValidWeaponIds(std::size_t* count) override {
        if (count != nullptr) *count = catalog.size();
        return catalog.empty() ? nullptr : catalog.data();
    }
    bool GiveWeaponWithMaxAmmo(std::uint64_t id) override {
        ++give_calls;
        owned.push_back(id);
        return true;
    }
};

struct WorldService final : gta6::ports::IWorldService {
    bool interior = false;
    int sets = 0;
    double last_hours = -1.0;

    bool IsInterior() override { return interior; }
    void SetClockHours(double hours) override {
        ++sets;
        last_hours = hours;
    }
};

struct Notify final : gta6::ports::INotify {    std::vector<std::string> shown;
    std::vector<std::string> logged;

    void Show(const char* utf8) override {
        if (utf8 != nullptr) shown.emplace_back(utf8);
    }
    void Log(const char* utf8) override {
        if (utf8 != nullptr) logged.emplace_back(utf8);
    }
    bool Showed(const char* needle) const {
        for (const std::string& s : shown) {
            if (s.find(needle) != std::string::npos) return true;
        }
        return false;
    }
};

// A complete, wired set of services with every capability true.
struct World {
    Player player;
    Vehicle vehicle;
    Weapon weapon;
    Notify notify;
    Persistence persistence;
    // A real ModelCatalog (core, no natives) over a stand-in table. The names
    // are ordered so first-of-category matches the ledger's historical
    // catalogue, which keeps the existing tests reading the same model ids
    // while the delivery path is live. Tests for "no data" empty it.
    gta6::data::ModelCatalog catalog;
    gta6::data::LeonidaData leonida;
    gta6::data::VehicleCatalogue catalogue;
    gta6::ports::Services services;

    World() {
        catalog.LoadText(
            "# stand-in model table (tests)\n"
            "Super|cheetah\n"
            "Sports|sultan\n"
            "Motorcycles & Bicycles|bati\n"
            "Coupes & Sedans|tailgater\n");
        leonida.LoadText(kFixtureLocations);
        catalogue.LoadText(kFixtureCatalogue);

        services.player = &player;
        services.vehicle = &vehicle;
        services.weapon = &weapon;
        services.economy = nullptr;
        services.world = nullptr;
        services.blip = nullptr;
        services.persistence = &persistence;
        services.notify = &notify;
        services.catalog = &catalog;
        services.leonida = &leonida;
        services.catalogue = &catalogue;
        services.capabilities.player = true;
        services.capabilities.vehicle = true;
        services.capabilities.weapon = true;
        services.capabilities.notify = true;
        services.capabilities.persistence = true;

        weapon.unarmed = 0;
        weapon.current = 0;
    }
};

}  // namespace fake
