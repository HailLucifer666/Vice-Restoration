#include "addon_core.h"

#include <cstdio>
#include <new>

#include "data/leonida_data.h"

namespace gta6::addon {

const char* const Instance::kId = "com.classicgta.gtavi-restoration";
const char* const Instance::kName = "Vice Restoration";
const char* const Instance::kVersion = "1.0.0";

Instance::~Instance() { TearDown(); }

int32_t Instance::Info(KeroseneAddonInfoV1* out) const {
    if (out == nullptr) return KEROSENE_BAD_ARG;

    // Set size so a newer Kerosene can tell which fields we filled in.
    out->size = sizeof(KeroseneAddonInfoV1);
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = KEROSENE_ADDON_ABI_MINOR;
    out->flags = 0;

    std::snprintf(out->id, sizeof out->id, "%s", kId);
    std::snprintf(out->name, sizeof out->name, "%s", kName);
    std::snprintf(out->version, sizeof out->version, "%s", kVersion);
    return KEROSENE_OK;
}

int32_t Instance::Init(const KeroseneApiV1* api, const ports::Services& services) {
    const kerosene::Api next(api);
    if (!next.usable()) {
        // Nothing can be reported through Kerosene here: the table is unusable.
        // Kerosene itself logs "kerosene_addon_init returned N".
        return KEROSENE_UNSUPPORTED_ABI;
    }

    // TearDown must use the OLD api_ to unsubscribe any subscriptions from a
    // previous init, so assign the new table only after it returns.
    TearDown();
    api_ = next;

    restoration_ = new (restoration_storage_) features::Restoration(services);

    // Restore once, before the page reads anything. Without this the garage
    // starts empty on every launch no matter what is on disk - the defect that
    // made a bought garage and car vanish on the second launch. With an
    // unusable property table the ledger is neither loaded nor written: there
    // is nothing that could act on it, and loading would quarantine every row.
    const bool data_ready = services.leonida != nullptr && services.leonida->valid();
    const features::LoadOutcome load =
        data_ready ? restoration_->Restore() : features::LoadOutcome::Unavailable;

    page_ = kerosene::PageContext{};
    page_.restoration = restoration_;
    deliveries_.Attach(restoration_, &api_);
    page_.delivery = &deliveries_;

    {
        const features::GarageLedger& garage = restoration_->garage();
        int owned = 0;
        for (int i = 0; i < garage.GarageCount(); ++i) {
            const features::GarageDef* def = garage.GarageAt(i);
            if (def != nullptr && def->owned) ++owned;
        }
        char line[KEROSENE_MAX_DESCRIPTION];
        if (!data_ready) {
            std::snprintf(line, sizeof line,
                          "restoration: garage unavailable: %s; ledger not loaded",
                          services.leonida != nullptr ? services.leonida->Error()
                                                      : "property data not installed");
            api_.Log(KEROSENE_LOG_ERROR, line);
        } else {
            const char* detail =
                garage.LastLoadDetail()[0] != '\0' ? garage.LastLoadDetail() : "ok";
            std::snprintf(line, sizeof line,
                          "restoration: garage ledger %s (%s); owned %d, stored %d, rejected %d",
                          features::LoadOutcomeName(load), detail, owned,
                          garage.StoredCount(features::Owner::Unknown, true),
                          garage.QuarantinedCount());
            api_.Log(load == features::LoadOutcome::Blocked ? KEROSENE_LOG_ERROR
                                                            : KEROSENE_LOG_INFO,
                     line);
        }
    }

    handles_ = kerosene::BuildRestorationPage(api_, &page_);
    if (!handles_.ok()) {
        api_.Log(KEROSENE_LOG_ERROR, "restoration: could not create its page, refusing to start");
        TearDown();
        return KEROSENE_ERROR;
    }

    if (api_.RegisterTick(&Instance::OnTick, this) == KEROSENE_OK) {
        tick_registered_ = true;
    } else {
        api_.Log(KEROSENE_LOG_WARNING,
                 "restoration: could not register its tick; readouts will freeze");
    }

    if (api_.has_events()) {
        sub_spawned_ = api_.Subscribe(KEROSENE_EVENT_ENTITY_SPAWNED, &Instance::OnSpawned, this);
        sub_teleported_ =
            api_.Subscribe(KEROSENE_EVENT_TELEPORTED, &Instance::OnTeleported, this);
        sub_effects_off_ = api_.Subscribe(KEROSENE_EVENT_EFFECTS_OFF, &Instance::OnEffectsOff, this);
        if (subscription_count() != 3) {
            api_.Log(KEROSENE_LOG_WARNING,
                     "restoration: the menu host refused an event subscription; some counters will stay "
                     "at zero");
        }
    } else {
        api_.Log(KEROSENE_LOG_WARNING,
                 "restoration: this menu host has no addon events; spawn/teleport counters stay at "
                 "zero");
    }

    char line[KEROSENE_MAX_DESCRIPTION];
    std::snprintf(line, sizeof line, "restoration: started, 1 page, %d subscription(s), events %s",
                  subscription_count(), api_.has_events() ? "on" : "off");
    api_.Log(KEROSENE_LOG_INFO, line);

    return KEROSENE_OK;
}

void Instance::Shutdown() {
    if (api_.usable()) api_.Log(KEROSENE_LOG_INFO, "restoration: stopped");
    TearDown();
}

int Instance::subscription_count() const {
    int n = 0;
    if (sub_spawned_ > 0) ++n;
    if (sub_teleported_ > 0) ++n;
    if (sub_effects_off_ > 0) ++n;
    return n;
}

void Instance::TearDown() {
    tick_registered_ = false;

    // Kerosene keeps delivering events to handles left alive, so a re-init or
    // shutdown must unsubscribe through the table that issued them.
    if (api_.usable() && api_.has_events()) {
        if (sub_spawned_ > 0) api_.Unsubscribe(sub_spawned_);
        if (sub_teleported_ > 0) api_.Unsubscribe(sub_teleported_);
        if (sub_effects_off_ > 0) api_.Unsubscribe(sub_effects_off_);
    }
    sub_spawned_ = 0;
    sub_teleported_ = 0;
    sub_effects_off_ = 0;

    // Cancel queued delivery work before the Restoration it was prepared against
    // disappears; the worker holds only its own task copy from here on.
    deliveries_.Detach();
    if (restoration_ != nullptr && restoration_->services().vehicle != nullptr) {
        // Global handle slots belong to this session; a re-init starts empty.
        restoration_->services().vehicle->ResetHandles();
    }
    handles_ = {};
    page_ = {};

    if (restoration_ != nullptr) {
        restoration_->~Restoration();
        restoration_ = nullptr;
    }
    api_ = kerosene::Api(nullptr);
}

// ---- Kerosene callbacks (UI fiber: return immediately) ---------------------

void Instance::OnTick(void* user, double dt_seconds) {
    if (auto* self = static_cast<Instance*>(user); self != nullptr && self->restoration_ != nullptr) {
        self->deliveries_.Poll();
        if (self->restoration_ != nullptr) self->restoration_->Tick(dt_seconds);
    }
}

void Instance::OnSpawned(void* user, const KeroEventV1* event) {
    auto* self = static_cast<Instance*>(user);
    if (self == nullptr || self->restoration_ == nullptr || event == nullptr) return;
    if (event->data == nullptr || event->data_size < sizeof(KeroEntitySpawnedV1)) return;

    const auto* spawned = static_cast<const KeroEntitySpawnedV1*>(event->data);
    self->restoration_->OnEntitySpawned(static_cast<int>(spawned->kind), spawned->model);
}

void Instance::OnTeleported(void* user, const KeroEventV1* event) {
    auto* self = static_cast<Instance*>(user);
    if (self == nullptr || self->restoration_ == nullptr || event == nullptr) return;
    if (event->data == nullptr || event->data_size < sizeof(KeroTeleportedV1)) return;

    const auto* tp = static_cast<const KeroTeleportedV1*>(event->data);
    self->restoration_->OnTeleported(tp->x, tp->y, tp->z, tp->water != 0);
}

void Instance::OnEffectsOff(void* user, const KeroEventV1* /*event*/) {
    if (auto* self = static_cast<Instance*>(user); self != nullptr && self->restoration_ != nullptr) {
        self->restoration_->ApplyEffectsOff();
    }
}

}  // namespace gta6::addon
