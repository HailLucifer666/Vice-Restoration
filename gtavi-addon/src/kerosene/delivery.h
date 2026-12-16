#pragma once
// ---------------------------------------------------------------------------
// Personal-vehicle delivery across Kerosene's two fibers.
//
// The UI fiber owns every mutation (ledger, wallet, persistence, notifications).
// A worker job only waits for the model and spawns the entity. Its result is
// applied by Poll() on the next UI tick, and only if the job still belongs to
// the current attach generation and the ledger reservation token still matches.
//
// Why this exists: before 2026-12-15 the posted job called the garage directly
// on Kerosene's worker fiber, racing the UI tick, teardown and re-init over the
// same ledger and persistence. The fake ran jobs inline, so no test could see it.
// ---------------------------------------------------------------------------

#include <cstdint>

#include "features/restoration.h"
#include "kerosene/api.h"

namespace gta6::kerosene {

class DeliveryCoordinator {
public:
    DeliveryCoordinator() = default;
    ~DeliveryCoordinator();
    DeliveryCoordinator(const DeliveryCoordinator&) = delete;
    DeliveryCoordinator& operator=(const DeliveryCoordinator&) = delete;

    // Called on the UI fiber after a Restoration exists and again before it is
    // destroyed. Attach and Detach are the generation boundary for late jobs.
    void Attach(features::Restoration* restoration, const Api* api);
    void Detach();

    // Prepare on the UI fiber and queue the wait/spawn work on Kerosene's
    // worker fiber. Messages for immediate refusal are notified here; worker
    // outcomes are notified once Poll() applies them.
    bool PostPersonalVehicle();

    // Call on every UI tick. Applies at most one completed delivery.
    void Poll();

private:
    struct Task;

    static void Worker(void* user);
    void Notify(const char* text) const;

    features::Restoration* restoration_ = nullptr;
    const Api* api_ = nullptr;
    std::uint64_t generation_ = 0;
    Task* pending_ = nullptr;
    bool attached_ = false;
};

}  // namespace gta6::kerosene
