#pragma once
// ---------------------------------------------------------------------------
// The game seam.
//
// These interfaces mirror the C# seams one-for-one, method names included, so
// that a C++ test can be read side by side with the C# test it replaces. That
// parity is the whole point of the port: the behaviour is re-implemented, the
// contract is not.
//
// Rules:
//   * src/features and src/kerosene may include this header, never ViceHook.
//   * src/game implements it against ViceHook natives.
//   * tests implement it with recording fakes.
//
// A port that is not wired yet must answer "no" AND have its capability flag
// false, so the menu shows "ports N/8" instead of pretending to work.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

namespace gta6::data {
class LeonidaData;
class VehicleCatalogue;
}

namespace gta6::ports {

// Mirrors the C# ProtagonistId. GTA VI's leads are Jason and Lucia; Shared and
// Unknown exist so ported logic keeps its three-way meaning.
enum class Protagonist : int { Unknown = 0, Jason = 1, Lucia = 2, Shared = 4 };

// The wall-clock source every timer uses. C# used Game.GameTime (ms) and every
// throttle had to survive a wrap or a save-load reset.
struct Capabilities {
    bool player = false;
    bool vehicle = false;
    bool weapon = false;
    bool economy = false;
    bool world = false;
    bool blip = false;
    bool persistence = false;
    bool notify = false;

    int Wired() const {
        return (player ? 1 : 0) + (vehicle ? 1 : 0) + (weapon ? 1 : 0) + (economy ? 1 : 0) +
               (world ? 1 : 0) + (blip ? 1 : 0) + (persistence ? 1 : 0) + (notify ? 1 : 0);
    }
    static constexpr int kTotal = 8;
};

// ---- IGameContext + IWantedSystemAdapter -----------------------------------
// Folded into one service because both answer questions about the local player,
// and every module that gates on one gates on the other.
struct IPlayerService {
    virtual ~IPlayerService() = default;

    // IGameContext (11 members, same names as C#)
    virtual bool IsPlayerReady() = 0;
    virtual int PlayerHandle() = 0;
    virtual bool IsInCutscene() = 0;
    virtual bool IsPaused() = 0;
    virtual bool IsLoading() = 0;
    virtual bool IsOnlineSession() = 0;
    virtual bool IsInVehicle() = 0;
    virtual bool IsScreenFadedOut() = 0;
    virtual bool IsMissionActive() = 0;
    virtual Protagonist CurrentProtagonist() = 0;
    virtual int GameTimeMs() = 0;

    // IWantedSystemAdapter
    virtual int WantedLevel() = 0;
    virtual void SetWantedLevel(int level) = 0;
    virtual void SetMaxWantedLevel(int max_level) = 0;
    virtual bool ArePoliceSpottingPlayer() = 0;
    virtual void ClearCriminalProfileHeat() = 0;
};

// A road node and the direction traffic faces there. Position and heading travel
// together: recomputing the heading from the player at spawn time is what made
// every delivered car face the wrong way.
struct RoadSpawn {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float heading = 0.0f;  // radians, the game's native unit for spawn calls
};

// ---- ICarTheftAdapter ------------------------------------------------------
// The vehicle half. PV/garage methods land here in Phase 2.
struct IVehicleService {
    virtual ~IVehicleService() = default;

    // ICarTheftAdapter
    virtual int GetTargetVehicleHandle() = 0;
    virtual bool IsVehicleLocked(int vehicle_handle) = 0;
    virtual bool UnlockVehicle(int vehicle_handle) = 0;
    virtual void DisableAlarm(int vehicle_handle) = 0;
    virtual void PacifyDriver(int vehicle_handle) = 0;

    // Needed by the theft guard: never treat the player's own car as a target.
    virtual int PlayerVehicle() = 0;
    virtual bool IsPlayerOccupyingVehicle(int vehicle_handle) = 0;

    // ---- garage and personal vehicle (phase 2) ----------------------------
    // Survival is model-aware because GTA V (and VI) recycle handles: a reused
    // handle holding a different car must read as "gone", not "alive".
    // Spawning needs a model name -> 64-bit key table, which this build does not
    // give us. Asking first lets the garage refuse with a reason instead of a
    // generic "delivery failed".
    virtual bool SupportsSpawn() = 0;
    virtual bool SupportsModelIdentity() = 0;

    virtual bool IsVehicleAliveWithModel(int vehicle_handle, const char* model_id) = 0;
    virtual bool GetVehiclePosition(int vehicle_handle, float* x, float* y, float* z) = 0;
    virtual bool TryGetRoadSpawnNearPlayer(float min_distance, float max_distance,
                                          RoadSpawn* out) = 0;
    virtual bool SpawnPersonalVehicle(const char* model_id, const RoadSpawn& spawn,
                                      int* out_handle) = 0;
    virtual bool TryGetCurrentPlayerVehicleInfo(int* out_handle, char* model_out,
                                               std::size_t model_capacity, bool* out_is_bike) = 0;
    // Ownership-aware cleanup. Deleting a borrowed or tracked entity is a bug, so
    // the engine only ever asks for these on entities it spawned itself.
    virtual void DeleteEntity(int vehicle_handle) = 0;
    virtual void MarkNoLongerNeeded(int vehicle_handle) = 0;
    // Frees only the port's slot mapping; never touches the game entity. Used
    // for stale/recycled handles where the handle may now name another car.
    virtual void ReleaseHandleSlot(int vehicle_handle) = 0;
    // Drops every slot at addon teardown so a re-init starts with a clean table.
    virtual void ResetHandles() = 0;
};

// ---- IWeaponService --------------------------------------------------------
struct IWeaponService {
    virtual ~IWeaponService() = default;

    // ---- what this game build can actually do ------------------------------
    // Build 1.0.2.1 has no SET_CAN_PED_EQUIP_ALL_WEAPONS and no bulk
    // give-weapon native. Rather than pretend, the two operations that need
    // them ask first and the feature refuses with a stated reason.
    virtual bool SupportsBulkGrant() = 0;
    virtual bool SupportsEquipAllow() = 0;

    virtual std::uint64_t UnarmedWeaponId() = 0;
    virtual std::uint64_t CurrentWeaponId() = 0;
    virtual int GetPlayerInteriorId() = 0;
    virtual bool HasWeapon(std::uint64_t weapon_id) = 0;
    virtual bool SelectWeapon(std::uint64_t weapon_id) = 0;
    virtual void EnableCombatControlsThisFrame() = 0;
    virtual void SetDisablePlayerFiring(bool disable) = 0;
    // Must never be called with false: that forbids every weapon. See the
    // 2026-11-29 weapon-wheel incident and C# tests 137/138.
    virtual void SetCanEquipAllWeapons(bool allow) = 0;
    virtual const std::uint64_t* AllValidWeaponIds(std::size_t* count) = 0;
    virtual bool GiveWeaponWithMaxAmmo(std::uint64_t weapon_id) = 0;
};

// ---- IEconomyService -------------------------------------------------------
// Refund is separate from Credit on purpose: Credit is income and moves
// TotalEarned, a refund reverses a debit and must not.
enum class RefundResult : int { Refunded = 0, WalletWriteFailed = 1, Refused = 2 };
enum class CreditResult : int { Credited = 0, WalletWriteFailed = 1, Refused = 2 };

struct IEconomyService {
    // One ceiling for writer and reader. A balance above this saves and then
    // fails to parse on the next launch, which latches every money action off.
    static constexpr int kMaxBalance = 100000000;

    virtual ~IEconomyService() = default;
    virtual int Cash() = 0;
    virtual bool IsCorrupt() const = 0;
    virtual bool TrySpend(int amount, const char* reason) = 0;
    // Credits income. The result tells the caller whether the payout reached
    // disk; a failed credit must not be reported as a win or a sale.
    virtual CreditResult Credit(int amount, const char* reason) = 0;
    // Reverses a debit. Balance grows, TotalSpent shrinks, TotalEarned is
    // untouched. The result says whether the reversal reached disk.
    virtual RefundResult Refund(int amount, const char* reason) = 0;
    // Reverses a credit (a payout whose caller could not persist its own side):
    // balance and TotalEarned shrink, TotalSpent is untouched. The result says
    // whether the reversal reached disk.
    virtual RefundResult ReverseCredit(int amount, const char* reason) = 0;
};

// ---- IWorldService ---------------------------------------------------------
struct IWorldService {
    virtual ~IWorldService() = default;
    virtual bool IsInterior() = 0;
    virtual void SetClockHours(double hours) = 0;
};

// ---- IBlipService ----------------------------------------------------------
struct IBlipService {
    virtual ~IBlipService() = default;
    virtual bool SetWaypoint(float x, float y, float z) = 0;
};

// ---- IPersistence ----------------------------------------------------------
// A boolean read cannot tell "no file" from "I could not read it" from "it did
// not fit", and the garage has to treat those three differently.
enum class ReadStatus : int { Ok = 0, Absent = 1, Unreadable = 2, TooLarge = 3 };

struct IPersistence {
    virtual ~IPersistence() = default;
    // Relative to the addon's own data folder, mods\Kerosene\addons\<id>.
    virtual bool Write(const char* name, const void* data, std::size_t bytes) = 0;
    // Reads the primary, falling back to <name>.bak when the primary is
    // missing, unreadable, zero-byte or larger than `bytes`. `from_backup`
    // reports which file answered, so a recovered load can be named as one.
    virtual ReadStatus Read(const char* name, void* out, std::size_t bytes, std::size_t* read,
                            bool* from_backup) = 0;
    // Reads <name>.bak alone. A caller that cannot parse the primary uses this
    // to tell a corrupt file from a recoverable one.
    virtual ReadStatus ReadBackup(const char* name, void* out, std::size_t bytes,
                                  std::size_t* read) = 0;
    // Deletes the primary and leaves <name>.bak alone. After a recovery the bad
    // primary must go, or the next write copies it over the good backup.
    virtual bool Remove(const char* name) = 0;
};

// ---- INotificationService --------------------------------------------------
// C# had this seam too: modules announce outcomes themselves, not only through
// the menu handler.
struct INotify {
    virtual ~INotify() = default;
    virtual void Show(const char* utf8) = 0;
    virtual void Log(const char* utf8) = 0;
};

// ---- IModelCatalog ---------------------------------------------------------
// A model name to 64-bit game key table. Kerosene ships one as vehicles.txt;
// the addon reads it so a name in the ledger can be turned into the key the
// engine accepts, and a key read back off an entity can be turned into a name.
//
// Data, not a port: it is not counted in Capabilities. Without it the garage
// refuses delivery with a reason instead of attempting a spawn it cannot build.
struct ModelEntry {
    char category[24] = {};
    char name[48] = {};
    std::uint64_t key = 0;
};

struct IModelCatalog {
    virtual ~IModelCatalog() = default;
    virtual bool Ready() const = 0;
    virtual int Count() const = 0;
    virtual const ModelEntry* At(int index) const = 0;
    // Case-insensitive. Null when the name is not in the table.
    virtual const ModelEntry* Find(const char* name) const = 0;
    virtual const ModelEntry* FindByKey(std::uint64_t key) const = 0;
};

struct Services {
    IPlayerService* player = nullptr;
    IVehicleService* vehicle = nullptr;
    IWeaponService* weapon = nullptr;
    IEconomyService* economy = nullptr;
    IWorldService* world = nullptr;
    IBlipService* blip = nullptr;
    IPersistence* persistence = nullptr;
    INotify* notify = nullptr;
    IModelCatalog* catalog = nullptr;
    // Property data, not a port (like catalog). Production always installs it,
    // valid or not: a null pointer here would be indistinguishable from "no
    // data", and the old code answered that by inventing three properties.
    const data::LeonidaData* leonida = nullptr;
    // Priced listings. Separate from IModelCatalog on purpose: the catalogue
    // decides what is for sale, the model table decides whether the game has a
    // key for it. A name needs both before it can be bought or delivered.
    const data::VehicleCatalogue* catalogue = nullptr;
    Capabilities capabilities{};

    bool AnyWired() const { return capabilities.Wired() > 0; }
};

// ---- shared timing ---------------------------------------------------------
// The C# rule, copied exactly: run when there is no previous tick, when the
// clock went backwards (wrap or save-load), or when the interval has elapsed.
inline bool IntervalElapsed(bool has_run, int now_ms, int last_ms, int interval_ms) {
    return !has_run || now_ms < last_ms || (now_ms - last_ms) >= interval_ms;
}

}  // namespace gta6::ports
