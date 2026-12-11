#pragma once
// ---------------------------------------------------------------------------
// Instant Car Theft — mirrors ClassicGTA.Core/Arcade/ClassicCarTheftController.cs
//
// C# tests answered: 117, 118, 119, and 136 (Online safety).
//
// The C# controller is a latch, not a timer: it remembers the last vehicle it
// worked on and does nothing more for that handle. Reproduced exactly, because
// the C# test asserts that re-locking the same car does NOT trigger a second
// unlock.
// ---------------------------------------------------------------------------

#include "ports/services.h"

namespace gta6::features {

class CarTheft {
public:
    explicit CarTheft(ports::Services services) : services_(services) {}

    void Start();
    void Stop();

    // Runs on the 250 ms slow path, exactly as the C# controller did.
    void SlowTick(int game_time_ms);

    bool enabled() const { return enabled_; }
    void set_enabled(bool on) { enabled_ = on; }
    bool instant_unlock() const { return instant_unlock_; }
    void set_instant_unlock(bool on) { instant_unlock_ = on; }
    bool disable_alarms() const { return disable_alarms_; }
    bool pacify_drivers() const { return pacify_drivers_; }

    int unlocked_count() const { return unlocked_; }
    int latched_handle() const { return last_handle_; }
    const char* last_message() const { return last_message_; }

    // The C# CanOperate(): every one of these must hold.
    bool CanOperate() const;

private:
    void SetMessage(const char* text);

    ports::Services services_{};
    bool started_ = false;
    bool enabled_ = true;
    bool instant_unlock_ = true;
    bool disable_alarms_ = true;
    bool pacify_drivers_ = true;

    int last_handle_ = 0;  // 0 = idle
    int unlocked_ = 0;
    char last_message_[128] = {};
};

}  // namespace gta6::features
