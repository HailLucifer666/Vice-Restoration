#pragma once
// ---------------------------------------------------------------------------
// Restoration — the feature root.
//
// Mirrors ModuleScheduler: FastTick every frame, SlowTick every 250 ms, and
// every feature gated on the master switch plus the same context flags the C#
// modules used.
//
// Pure C++: no Kerosene types, no ViceHook types.
// ---------------------------------------------------------------------------

#include <cstdint>

#include "features/arsenal.h"
#include "features/blackjack.h"
#include "features/car_theft.h"
#include "features/garage.h"
#include "features/stocks.h"
#include "features/wanted.h"
#include "ports/services.h"

namespace gta6::features {

enum class Switch : int {
    CarTheft = 0,
    Wanted = 1,
    Arsenal = 2,
    _Count = 3,
};

struct State {
    bool master = false;
    bool switches[static_cast<int>(Switch::_Count)] = {false, false, false};

    double seconds_running = 0.0;
    int slow_ticks = 0;
    int spawns_seen = 0;
    int teleports_seen = 0;
    std::int64_t last_spawn_model = 0;
    int last_spawn_kind = -1;

    char last_error[160] = {};

    bool AnyEffectOn() const {
        if (!master) return false;
        for (int i = 0; i < static_cast<int>(Switch::_Count); ++i) {
            if (switches[i]) return true;
        }
        return false;
    }
    int EffectsOnCount() const {
        if (!master) return 0;
        int n = 0;
        for (int i = 0; i < static_cast<int>(Switch::_Count); ++i) n += switches[i] ? 1 : 0;
        return n;
    }
};

class Restoration {
public:
    static constexpr int kSlowIntervalMs = 250;

    explicit Restoration(ports::Services services);

    State& state() { return state_; }
    const State& state() const { return state_; }
    const ports::Services& services() const { return services_; }

    CarTheft& car_theft() { return car_theft_; }
    Wanted& wanted() { return wanted_; }
    Arsenal& arsenal() { return arsenal_; }
    GarageLedger& garage() { return garage_; }
    Blackjack& blackjack() { return blackjack_; }
    Stocks& stocks() { return stocks_; }

    // Menu callbacks.
    bool SetSwitch(Switch which, bool on);
    void SetMaster(bool on);

    // Startup restore. Called once by Instance::Init after the definitions are
    // registered and before the page is built, so every readout reflects disk.
    // Full restart only: a hot reload in the same process may still have a live
    // personal vehicle, and reconciling that needs a handle hand-off (out of
    // scope; the ledger normalises Out to Stored on load).
    LoadOutcome Restore() { return garage_.LoadState(); }

    // The scheduler, driven by the addon's per-frame tick.
    void Tick(double dt_seconds);

    // The two phases, callable directly so tests do not have to fake 250 ms.
    void FastTick();
    void SlowTick(int game_time_ms);

    int GameTimeMs() const;

    void ApplyEffectsOff();

    void OnEntitySpawned(int kind, std::uint64_t model);
    void OnTeleported(float x, float y, float z, bool water);

    void Describe(char* out, std::size_t capacity) const;
    // Why an effect will not run right now, or nullptr when it may.
    const char* BlockReason() const;

    // Why the property table is unusable, or "" when it loaded. Shown on the
    // garage row so a missing CSV is a stated cause, not an empty menu.
    const char* DataError() const { return data_error_; }
    // Why the priced catalogue is unusable, or "" when it loaded.
    const char* CatalogueError() const { return catalogue_error_; }

private:
    void SetError(const char* message);

    // Registers garages from data/leonida/locations.csv, the vehicle catalogue
    // from Kerosene's vehicles.txt, and three tickers. A missing or invalid
    // property table registers nothing: the garage refuses with DataError()
    // instead of selling invented locations.
    void SeedCatalogue();

    ports::Services services_{};
    State state_{};
    char data_error_[192] = {};
    char catalogue_error_[192] = {};

    CarTheft car_theft_;
    Wanted wanted_;
    Arsenal arsenal_;
    GarageLedger garage_;
    Blackjack blackjack_;
    Stocks stocks_;

    // Fallback clock when the player service is not wired. Mirrors Game.GameTime.
    int internal_time_ms_ = 0;
    int slow_accum_ms_ = 0;
    bool has_slow_run_ = false;
};

}  // namespace gta6::features
