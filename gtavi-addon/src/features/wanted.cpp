#include "features/wanted.h"

#include <cstdio>
#include <cstring>

namespace gta6::features {
namespace {
void CopyTruncated(char* out, std::size_t capacity, const char* text) {
    if (out == nullptr || capacity == 0) return;
    if (text == nullptr) {
        out[0] = '\0';
        return;
    }
    const std::size_t n = std::strlen(text);
    const std::size_t take = (n < capacity - 1) ? n : capacity - 1;
    std::memcpy(out, text, take);
    out[take] = '\0';
}
}  // namespace

void Wanted::Start() {
    started_ = true;
    ResetTimer();

    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return;
    // The C# controller pushes the cap once, at start, and never re-pushes it.
    if (!p->IsOnlineSession() && p->IsPlayerReady()) p->SetMaxWantedLevel(max_wanted_stars_);
}

void Wanted::Stop() {
    started_ = false;
    ResetTimer();
}

void Wanted::ResetTimer() {
    has_last_tick_ = false;
    last_tick_ms_ = 0;
    accumulated_hidden_ms_ = 0;
}

void Wanted::SlowTick(int game_time_ms) {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return;

    // 1. Online: reset and never touch the game.
    if (p->IsOnlineSession()) {
        ResetTimer();
        return;
    }

    // 2. Not eligible. Deliberately does NOT reset or re-anchor: see the header.
    if (!enabled_ || !started_ || !p->IsPlayerReady() || p->IsLoading()) return;

    // 3. Pause and cutscene discard the interval but keep the progress.
    if (p->IsInCutscene() || p->IsPaused()) {
        has_last_tick_ = false;
        return;
    }

    // 4. Feature switch.
    if (!cooldown_enabled_) {
        ResetTimer();
        return;
    }

    // 5. No stars, nothing to decay.
    if (p->WantedLevel() <= 0) {
        ResetTimer();
        return;
    }

    // 6. Seen: the clock restarts.
    if (p->ArePoliceSpottingPlayer()) {
        ResetTimer();
        return;
    }

    // 7. First eligible tick, or the clock went backwards (wrap / save load).
    if (!has_last_tick_ || game_time_ms < last_tick_ms_) {
        has_last_tick_ = true;
        last_tick_ms_ = game_time_ms;
        return;
    }

    // 8. Accumulate time spent unseen.
    const int delta = game_time_ms - last_tick_ms_;
    last_tick_ms_ = game_time_ms;
    accumulated_hidden_ms_ += delta;

    // 9. Out of sight long enough.
    if (accumulated_hidden_ms_ >= cooldown_seconds_ * 1000) {
        p->SetWantedLevel(0);
        p->ClearCriminalProfileHeat();
        ResetTimer();
        SetMessage("Classic Wanted: Escaped police & cleared Heat.");
        if (services_.notify != nullptr) services_.notify->Show(last_message_);
    }
}

bool Wanted::TryPayNSprayBribe() {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return false;

    // Silent refusal in Online: no message, no native.
    if (p->IsOnlineSession()) return false;

    if (!p->IsPlayerReady()) return false;

    if (p->WantedLevel() <= 0) {
        SetMessage("No active wanted level to clear.");
        if (services_.notify != nullptr) services_.notify->Show(last_message_);
        return false;
    }

    if (bribe_cost_ > 0) {
        ports::IEconomyService* economy = services_.economy;
        if (economy == nullptr) {
            SetMessage("No wallet available.");
            if (services_.notify != nullptr) services_.notify->Show(last_message_);
            return false;
        }

        if (economy->Cash() < bribe_cost_) {
            char text[160];
            std::snprintf(text, sizeof text,
                          "Insufficient Mod Wallet cash for Pay 'n' Spray bribe ($%d).", bribe_cost_);
            SetMessage(text);
            if (services_.notify != nullptr) services_.notify->Show(last_message_);
            return false;
        }

        if (!economy->TrySpend(bribe_cost_, "PayNSprayBribe")) {
            SetMessage("Wallet could not be saved; the bribe was not charged.");
            if (services_.notify != nullptr) services_.notify->Show(last_message_);
            return false;
        }
    }

    p->SetWantedLevel(0);
    p->ClearCriminalProfileHeat();
    ResetTimer();

    char text[160];
    if (bribe_cost_ > 0) {
        std::snprintf(text, sizeof text,
                      "Pay 'n' Spray Bribe ($%d): Wanted & Heat cleared!", bribe_cost_);
    } else {
        std::snprintf(text, sizeof text, "Pay 'n' Spray Bribe: Wanted & Heat cleared!");
    }
    SetMessage(text);
    if (services_.notify != nullptr) services_.notify->Show(last_message_);
    return true;
}

void Wanted::SetMessage(const char* text) {
    CopyTruncated(last_message_, sizeof last_message_, text);
}

}  // namespace gta6::features
