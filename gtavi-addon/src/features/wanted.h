#pragma once
// ---------------------------------------------------------------------------
// Classic Wanted + Pay 'n' Spray — mirrors ClassicWantedController.cs
//
// C# tests answered: 120 (timer + spotted reset), 121 (pause/cutscene + wrap),
// 122/123 (bribe paid / refused), 124 (Online), 170 (setting default off).
//
// The timer is the subtle part. Reproduced exactly:
//   * pause and cutscene DISCARD the interval (re-anchor next eligible tick),
//   * loading and player-not-ready do NOT re-anchor, so their time is added to
//     the next delta,
//   * a clock that goes backwards (wrap or save load) re-anchors.
// ---------------------------------------------------------------------------

#include "ports/services.h"

namespace gta6::features {

class Wanted {
public:
    static constexpr int kDefaultCooldownSeconds = 20;
    static constexpr int kDefaultMaxWantedStars = 6;
    static constexpr int kDefaultBribeCost = 500;

    explicit Wanted(ports::Services services) : services_(services) {}

    void Start();
    void Stop();
    void SlowTick(int game_time_ms);

    // Returns true when the stars and heat were cleared.
    bool TryPayNSprayBribe();

    bool enabled() const { return enabled_; }
    void set_enabled(bool on) { enabled_ = on; }

    // Off on a fresh install, exactly like the C# setting's default.
    bool classic_cooldown_enabled() const { return cooldown_enabled_; }
    void set_classic_cooldown_enabled(bool on) { cooldown_enabled_ = on; }

    int cooldown_seconds() const { return cooldown_seconds_; }
    void set_cooldown_seconds(int seconds) { cooldown_seconds_ = seconds < 1 ? 1 : seconds; }

    int max_wanted_stars() const { return max_wanted_stars_; }
    void set_max_wanted_stars(int stars) {
        if (stars < 1) stars = 1;
        if (stars > 6) stars = 6;
        max_wanted_stars_ = stars;
    }

    int bribe_cost() const { return bribe_cost_; }
    void set_bribe_cost(int cost) { bribe_cost_ = cost < 0 ? 0 : cost; }

    int accumulated_hidden_ms() const { return accumulated_hidden_ms_; }
    bool timer_anchored() const { return has_last_tick_; }
    const char* last_message() const { return last_message_; }

private:
    void ResetTimer();
    void SetMessage(const char* text);

    ports::Services services_{};
    bool started_ = false;
    bool enabled_ = true;
    bool cooldown_enabled_ = false;

    int cooldown_seconds_ = kDefaultCooldownSeconds;
    int max_wanted_stars_ = kDefaultMaxWantedStars;
    int bribe_cost_ = kDefaultBribeCost;

    bool has_last_tick_ = false;
    int last_tick_ms_ = 0;
    int accumulated_hidden_ms_ = 0;

    char last_message_[160] = {};
};

}  // namespace gta6::features
