#pragma once
// ---------------------------------------------------------------------------
// Pocket Arsenal + Safe-Zone — mirrors Module1/WeaponAndZoneController.cs
//
// C# tests answered: 01-12, 91, 97, 104, 105, 137, 138.
//
// The single most important invariant in this whole port:
//   SetCanEquipAllWeapons(false) is NEVER called.
// Writing false forbids every weapon — that was the 2026-11-29 weapon-wheel
// incident. Test 137 sweeps every interior/exterior/vehicle/toggle/protagonist/
// stop transition for a false write; test 138 additionally pins that Stop()
// writes true even in an Online session.
//
// Interior restore is a retry window, not a single shot: entering an interior
// arms 8 controller ticks, and a strip that happens a tick later is still
// repaired. C# test 91 exists precisely because a one-shot version broke.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

#include "ports/services.h"

namespace gta6::features {

class Arsenal {
public:
    static constexpr int kDefaultRestoreIntervalMs = 200;
    static constexpr int kInteriorRetryTicks = 8;

    explicit Arsenal(ports::Services services) : services_(services) {}

    void Start();
    void Stop();

    void FastTick();
    void SlowTick(int game_time_ms);

    // Returns how many weapons were actually granted.
    int GrantPocketArsenal();

    bool enabled() const { return enabled_; }
    void set_enabled(bool on) { enabled_ = on; }
    bool zone_restore_enabled() const { return zone_restore_enabled_; }
    void set_zone_restore_enabled(bool on) { zone_restore_enabled_ = on; }

    int restore_interval_ms() const { return restore_interval_ms_; }
    bool SetRestoreIntervalMs(int ms);  // false when out of the 50..5000 range

    bool IsSafeGameplayState() const;

    // Read-only views for the menu and the tests.
    bool was_in_interior() const { return was_in_interior_; }
    int retries_remaining() const { return retries_remaining_; }
    std::uint64_t last_equipped_weapon() const { return last_equipped_; }
    int tracked_player_handle() const { return tracked_player_handle_; }
    int last_restored_weapon() const { return last_restored_weapon_; }
    int restore_log_count() const { return restore_log_count_; }
    int equip_allow_true_writes() const { return equip_allow_true_writes_; }
    int equip_allow_false_writes() const { return equip_allow_false_writes_; }
    int equip_allow_unsupported_writes() const { return equip_allow_unsupported_writes_; }

    // The only place the equip flag is written. Counts true/false writes and
    // refuses false outright, so the incident cannot recur by accident.
    void WriteEquipAllow(bool allow);

private:
    void ResetStateForOnline();
    bool ShouldRunSlowTick(int game_time_ms);
    void SyncTrackedProtagonist();
    void ProcessInteriorRestoration(int game_time_ms);

    ports::Services services_{};
    bool running_ = false;
    bool enabled_ = true;
    bool zone_restore_enabled_ = true;

    int restore_interval_ms_ = kDefaultRestoreIntervalMs;
    bool has_slow_ticked_ = false;
    int last_slow_tick_ms_ = 0;

    int tracked_player_handle_ = 0;
    std::uint64_t last_equipped_ = 0;
    bool was_in_interior_ = false;
    int retries_remaining_ = 0;

    int last_restored_weapon_ = 0;
    int restore_log_count_ = 0;
    int equip_allow_true_writes_ = 0;
    int equip_allow_false_writes_ = 0;
    int equip_allow_unsupported_writes_ = 0;
};

}  // namespace gta6::features
