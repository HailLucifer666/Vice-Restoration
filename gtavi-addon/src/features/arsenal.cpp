#include "features/arsenal.h"

#include <cstdio>

namespace gta6::features {

void Arsenal::Start() {
    running_ = true;
    has_slow_ticked_ = false;
    tracked_player_handle_ = 0;
    was_in_interior_ = false;
    retries_remaining_ = 0;
    last_restored_weapon_ = 0;
    last_equipped_ = (services_.weapon != nullptr) ? services_.weapon->UnarmedWeaponId() : 0;
}

void Arsenal::Stop() {
    running_ = false;
    // C# writes allow=true unconditionally here — no player-ready guard, and
    // deliberately including an Online teardown (test 138 pins this).
    WriteEquipAllow(true);
    was_in_interior_ = false;
    retries_remaining_ = 0;
}

bool Arsenal::SetRestoreIntervalMs(int ms) {
    if (ms < 50 || ms > 5000) return false;
    restore_interval_ms_ = ms;
    return true;
}

void Arsenal::WriteEquipAllow(bool allow) {
    if (!allow) {
        // Refused on purpose. Nothing in this port may forbid equipping.
        ++equip_allow_false_writes_;
        return;
    }
    ports::IWeaponService* w = services_.weapon;
    if (w == nullptr || !w->SupportsEquipAllow()) {
        // The build has no SET_CAN_PED_EQUIP_ALL_WEAPONS. Count it as a
        // requested-but-unsupported write and say so once, so the menu readout
        // shows the gap instead of a silent success.
        ++equip_allow_unsupported_writes_;
        return;
    }
    ++equip_allow_true_writes_;
    services_.weapon->SetCanEquipAllWeapons(true);
}

bool Arsenal::IsSafeGameplayState() const {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return false;
    return !p->IsOnlineSession() && p->IsPlayerReady() && !p->IsPaused() && !p->IsInCutscene() &&
           !p->IsLoading() && !p->IsScreenFadedOut();
}

void Arsenal::ResetStateForOnline() {
    was_in_interior_ = false;
    retries_remaining_ = 0;
    last_equipped_ = (services_.weapon != nullptr) ? services_.weapon->UnarmedWeaponId() : 0;
}

void Arsenal::FastTick() {
    ports::IPlayerService* p = services_.player;
    ports::IWeaponService* w = services_.weapon;
    if (p == nullptr || w == nullptr) return;

    if (!running_ || !enabled_ || !zone_restore_enabled_) return;

    if (p->IsOnlineSession()) {
        ResetStateForOnline();
        return;
    }

    if (!IsSafeGameplayState() || p->IsInVehicle()) return;

    // I-03 gate: never override controls outdoors.
    if (!was_in_interior_ && w->GetPlayerInteriorId() == 0) return;

    w->SetDisablePlayerFiring(false);
    w->EnableCombatControlsThisFrame();
}

bool Arsenal::ShouldRunSlowTick(int game_time_ms) {
    // Last slow tick advances BEFORE the safety check, exactly as in C#.
    const bool due = ports::IntervalElapsed(has_slow_ticked_, game_time_ms, last_slow_tick_ms_,
                                           restore_interval_ms_);
    return due;
}

void Arsenal::SlowTick(int game_time_ms) {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr || services_.weapon == nullptr) return;

    if (!running_ || !enabled_) return;

    if (p->IsOnlineSession()) {
        ResetStateForOnline();
        return;
    }

    if (!ShouldRunSlowTick(game_time_ms)) return;
    last_slow_tick_ms_ = game_time_ms;
    has_slow_ticked_ = true;

    if (!IsSafeGameplayState()) return;

    SyncTrackedProtagonist();

    if (!zone_restore_enabled_ || p->IsInVehicle()) {
        if (was_in_interior_) {
            WriteEquipAllow(true);
            was_in_interior_ = false;
            retries_remaining_ = 0;
        }
        return;
    }

    ProcessInteriorRestoration(game_time_ms);
}

void Arsenal::SyncTrackedProtagonist() {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return;

    const int handle = p->PlayerHandle();
    if (handle == tracked_player_handle_) return;

    tracked_player_handle_ = handle;
    last_equipped_ = services_.weapon->UnarmedWeaponId();
    was_in_interior_ = false;
    retries_remaining_ = 0;
}

void Arsenal::ProcessInteriorRestoration(int game_time_ms) {
    ports::IWeaponService* w = services_.weapon;

    const int interior_id = w->GetPlayerInteriorId();
    const bool in_interior = interior_id != 0;
    const std::uint64_t unarmed = w->UnarmedWeaponId();
    const std::uint64_t current = w->CurrentWeaponId();

    if (in_interior && !was_in_interior_) {
        retries_remaining_ = kInteriorRetryTicks;
    } else if (!in_interior && was_in_interior_) {
        retries_remaining_ = 0;
        WriteEquipAllow(true);
    }

    if (in_interior) WriteEquipAllow(true);

    if (current != unarmed) {
        last_equipped_ = current;
        // V-11: the window decays even while armed, so a later deliberate
        // holster is respected rather than fought.
        if (in_interior && retries_remaining_ > 0) --retries_remaining_;
    } else if (in_interior && retries_remaining_ > 0 && last_equipped_ != unarmed) {
        --retries_remaining_;
        if (w->HasWeapon(last_equipped_)) {
            const bool selected = w->SelectWeapon(last_equipped_);
            retries_remaining_ = 0;
            ++restore_log_count_;
            last_restored_weapon_ = static_cast<int>(last_equipped_);

            if (services_.notify != nullptr) {
                char line[160];
                std::snprintf(line, sizeof line, "[RESTORE] t=%d ped=%d interior=%d weapon=%d ok=%d",
                              game_time_ms, tracked_player_handle_, interior_id,
                              static_cast<int>(last_equipped_), selected ? 1 : 0);
                services_.notify->Log(line);
            }
        }
        // If the weapon is gone (a mission confiscated it) we do not re-grant it;
        // the retry window simply keeps decaying. C# test 07 pins this.
    }

    was_in_interior_ = in_interior;
}

int Arsenal::GrantPocketArsenal() {
    ports::IPlayerService* p = services_.player;
    ports::IWeaponService* w = services_.weapon;
    if (p == nullptr || w == nullptr) return 0;

    if (!running_ || !enabled_ || !IsSafeGameplayState()) return 0;

    // This game build has no bulk give-weapon native. Refusing out loud beats
    // reporting "granted 0 weapons", which would look like a bug in the player's
    // inventory rather than a missing engine capability.
    if (!w->SupportsBulkGrant()) {
        if (services_.notify != nullptr) {
            services_.notify->Show("Pocket Arsenal unavailable: this game build has no bulk weapon grant.");
            services_.notify->Log(
                "[Module1] POCKET_ARSENAL unsupported: no bulk give-weapon native on build 1.0.2.1");
        }
        return 0;
    }

    const std::uint64_t unarmed = w->UnarmedWeaponId();
    const std::uint64_t previous = w->CurrentWeaponId();
    const bool in_interior_now = w->GetPlayerInteriorId() != 0;

    // Indoors only: outdoors vanilla already allows equipping, and writing the
    // flag there is how the old bug started.
    if (in_interior_now && zone_restore_enabled_) WriteEquipAllow(true);

    std::size_t count = 0;
    const std::uint64_t* ids = w->AllValidWeaponIds(&count);

    std::uint64_t seen[256];
    std::size_t seen_count = 0;
    int granted = 0;

    for (std::size_t i = 0; i < count; ++i) {
        const std::uint64_t id = ids[i];
        if (id == unarmed) continue;

        bool duplicate = false;
        for (std::size_t s = 0; s < seen_count; ++s) {
            if (seen[s] == id) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        if (seen_count < sizeof seen / sizeof seen[0]) seen[seen_count++] = id;

        if (w->GiveWeaponWithMaxAmmo(id)) ++granted;
    }

    // Put the held weapon back, but only if it is still one we own.
    if (previous != unarmed && w->HasWeapon(previous)) w->SelectWeapon(previous);

    char text[160];
    std::snprintf(text, sizeof text, "Classic GTA: Pocket Arsenal granted (%d weapons).", granted);
    if (services_.notify != nullptr) {
        services_.notify->Show(text);
        std::snprintf(text, sizeof text, "[Module1] POCKET_ARSENAL granted=%d", granted);
        services_.notify->Log(text);
    }
    return granted;
}

}  // namespace gta6::features
