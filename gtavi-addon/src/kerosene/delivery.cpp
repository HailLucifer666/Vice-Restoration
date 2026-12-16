#include "kerosene/delivery.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>

namespace gta6::kerosene {

struct DeliveryCoordinator::Task {
    // Two owners while in flight: the coordinator and the posted job callback.
    // Whichever drops the last reference destroys the task. A task whose job
    // was dropped after posting leaks by design; it is a few dozen bytes and
    // much safer than a worker writing into a freed task.
    std::atomic<int> refs{2};
    std::atomic<bool> canceled{false};

    ports::IVehicleService* vehicle = nullptr;
    features::DeliveryPlan plan{};
    std::uint64_t generation = 0;

    std::mutex mutex;
    bool done = false;
    bool spawned = false;
    int handle = 0;
    char message[192] = {};

    void Release() {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) delete this;
    }

    ~Task() {
        // A spawned entity not claimed by the UI (teardown, cancellation, or a
        // stale generation) is ours to release. Poll clears these before
        // committing, so a committed car is never deleted here.
        if (spawned && handle > 0 && vehicle != nullptr) vehicle->DeleteEntity(handle);
    }
};

namespace {
void CopyText(char* out, std::size_t capacity, const char* text) {
    if (out == nullptr || capacity == 0) return;
    if (text == nullptr) {
        out[0] = '\0';
        return;
    }
    const std::size_t n = std::strlen(text);
    const std::size_t take = n < capacity - 1 ? n : capacity - 1;
    std::memcpy(out, text, take);
    out[take] = '\0';
}
}  // namespace

DeliveryCoordinator::~DeliveryCoordinator() { Detach(); }

void DeliveryCoordinator::Attach(features::Restoration* restoration, const Api* api) {
    if (attached_ || pending_ != nullptr) Detach();
    restoration_ = restoration;
    api_ = api;
    attached_ = restoration_ != nullptr && api_ != nullptr;
    ++generation_;
}

void DeliveryCoordinator::Detach() {
    if (pending_ != nullptr) {
        // The task stays alive through its own job reference. Marking it
        // cancelled makes a not-yet-started worker return before touching the
        // vehicle service, and its destructor releases any entity already made.
        pending_->canceled.store(true);
        if (restoration_ != nullptr) {
            restoration_->garage().CancelPersonalVehicleDelivery(pending_->plan);
        }
        pending_->Release();
        pending_ = nullptr;
    }
    restoration_ = nullptr;
    api_ = nullptr;
    attached_ = false;
    ++generation_;
}

void DeliveryCoordinator::Notify(const char* text) const {
    if (api_ != nullptr && text != nullptr) api_->Notify(text);
}

void DeliveryCoordinator::Worker(void* user) {
    Task* task = static_cast<Task*>(user);
    if (task == nullptr) return;

    bool spawned = false;
    int handle = 0;
    char message[192] = {};

    if (task->canceled.load(std::memory_order_acquire)) {
        CopyText(message, sizeof message, "Delivery cancelled.");
    } else if (task->vehicle == nullptr ||
               !task->vehicle->SpawnPersonalVehicle(task->plan.model_id, task->plan.spawn, &handle) ||
               handle <= 0) {
        CopyText(message, sizeof message, "The engine refused the spawn; see ViceHook.log.");
        handle = 0;
    } else if (!task->vehicle->IsVehicleAliveWithModel(handle, task->plan.model_id)) {
        task->vehicle->DeleteEntity(handle);
        handle = 0;
        CopyText(message, sizeof message,
                 "The engine returned a different vehicle; delivery cancelled.");
    } else if (task->canceled.load(std::memory_order_acquire)) {
        task->vehicle->DeleteEntity(handle);
        handle = 0;
        CopyText(message, sizeof message, "Delivery cancelled.");
    } else {
        spawned = true;
    }

    {
        std::lock_guard<std::mutex> lock(task->mutex);
        task->done = true;
        task->spawned = spawned;
        task->handle = handle;
        CopyText(task->message, sizeof task->message, message);
    }
    task->Release();
}

bool DeliveryCoordinator::PostPersonalVehicle() {
    if (!attached_ || restoration_ == nullptr || api_ == nullptr) {
        Notify("Delivery unavailable: the addon is not active.");
        return false;
    }
    if (pending_ != nullptr) {
        Notify("A delivery is already in progress.");
        return false;
    }

    features::DeliveryPlan plan;
    const features::OpResult prepared =
        restoration_->garage().BeginPersonalVehicleDelivery(&plan);
    if (!prepared.ok()) {
        Notify(prepared.message);
        return false;
    }

    ports::IVehicleService* vehicle = restoration_->services().vehicle;
    if (vehicle == nullptr) {
        restoration_->garage().CancelPersonalVehicleDelivery(plan);
        Notify("Delivery unavailable: vehicle service is not wired.");
        return false;
    }

    Task* task = new (std::nothrow) Task();
    if (task == nullptr) {
        restoration_->garage().CancelPersonalVehicleDelivery(plan);
        Notify("Delivery unavailable: no memory for the worker request.");
        return false;
    }
    task->vehicle = vehicle;
    task->plan = plan;
    task->generation = generation_;

    if (api_->PostJob("Delivering the personal vehicle", &DeliveryCoordinator::Worker, task) !=
        KEROSENE_OK) {
        restoration_->garage().CancelPersonalVehicleDelivery(plan);
        task->canceled.store(true);
        task->Release();  // coordinator's reference
        task->Release();  // never-queued job's reference
        Notify("Delivery unavailable: the menu host refused the worker job.");
        return false;
    }

    // The fake can run the job inline before PostJob returns; the task is still
    // alive because the coordinator's reference is held until Poll consumes it.
    pending_ = task;
    return true;
}

void DeliveryCoordinator::Poll() {
    if (!attached_ || restoration_ == nullptr || pending_ == nullptr) return;

    Task* task = pending_;
    bool done = false;
    bool spawned = false;
    int handle = 0;
    char message[192] = {};
    {
        std::lock_guard<std::mutex> lock(task->mutex);
        done = task->done;
        if (done) {
            spawned = task->spawned;
            handle = task->handle;
            CopyText(message, sizeof message, task->message);
        }
    }
    if (!done) return;

    pending_ = nullptr;
    const bool stale =
        task->canceled.load(std::memory_order_acquire) || task->generation != generation_;

    if (stale) {
        // Leave spawned/handle on the task: its destructor releases the entity.
        task->Release();
        return;
    }

    if (!spawned || handle <= 0) {
        restoration_->garage().CancelPersonalVehicleDelivery(task->plan);
        Notify(message[0] != '\0' ? message : "Delivery failed.");
        task->Release();
        return;
    }

    {
        // Claim the entity before committing. A ledger commit failure deletes it
        // explicitly below; a successful commit leaves ownership with the ledger.
        std::lock_guard<std::mutex> lock(task->mutex);
        task->spawned = false;
        task->handle = 0;
    }

    const features::OpResult committed =
        restoration_->garage().CommitPersonalVehicleDelivery(task->plan, handle);
    if (!committed.ok() && task->vehicle != nullptr) task->vehicle->DeleteEntity(handle);
    Notify(committed.message);
    task->Release();
}

}  // namespace gta6::kerosene
