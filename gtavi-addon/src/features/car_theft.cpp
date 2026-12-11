#include "features/car_theft.h"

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

void CarTheft::Start() {
    started_ = true;
    last_handle_ = 0;
}

void CarTheft::Stop() {
    started_ = false;
    last_handle_ = 0;
}

bool CarTheft::CanOperate() const {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return false;

    // Order mirrors the C# expression exactly.
    if (p->IsOnlineSession()) return false;
    if (!enabled_) return false;
    if (!started_) return false;
    if (!p->IsPlayerReady()) return false;
    if (p->IsInCutscene()) return false;
    if (p->IsPaused()) return false;
    if (p->IsLoading()) return false;
    return true;
}

void CarTheft::SlowTick(int /*game_time_ms*/) {
    ports::IPlayerService* p = services_.player;
    if (p == nullptr) return;

    // 1. Guard. Online resets the latch; nothing else does — a target captured
    //    before a cutscene stays latched after it, which is the C# behaviour.
    if (!CanOperate()) {
        if (p->IsOnlineSession()) last_handle_ = 0;
        return;
    }

    // 2. Feature switch.
    if (!instant_unlock_) return;

    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return;

    // 3. Target.
    const int handle = v->GetTargetVehicleHandle();
    if (handle <= 0) {
        last_handle_ = 0;
        return;
    }

    // 4. Already handled this handle.
    if (handle == last_handle_) return;

    // 5. Your own car is not a theft target. The C# adapter kept it out of the
    //    nearby scan; we make it explicit so the intent survives the rewrite.
    //    Latch it so we do not re-probe the same handle every 250 ms.
    if (handle == v->PlayerVehicle()) {
        last_handle_ = handle;
        return;
    }

    // 5b. Only locked vehicles are interesting. Latch unlocked ones so the
    //     nearby scan is not repeated for a car you can already enter.
    if (!v->IsVehicleLocked(handle)) {
        last_handle_ = handle;
        return;
    }

    // 6. Do the work. On failure leave the latch alone so the next slow tick
    //    retries the same handle, exactly as C# did.
    if (!v->UnlockVehicle(handle)) return;

    ++unlocked_;
    if (disable_alarms_) v->DisableAlarm(handle);
    if (pacify_drivers_) v->PacifyDriver(handle);
    last_handle_ = handle;

    SetMessage("Classic Theft: Vehicle unlocked.");
    if (services_.notify != nullptr) services_.notify->Show(last_message_);
}

void CarTheft::SetMessage(const char* text) {
    CopyTruncated(last_message_, sizeof last_message_, text);
}

}  // namespace gta6::features
