#pragma once
// ---------------------------------------------------------------------------
// The addon lifecycle, with no exports and no ViceHook.
//
// src/addon.cpp is a thin shell: it owns one Instance and forwards Kerosene's
// three exported functions to it. That split is what lets the tests drive the
// real start/stop sequence — page creation, tick registration, event
// subscriptions, re-enable — without a game or a compiler dialect difference.
// ---------------------------------------------------------------------------

#include <cstdint>

#include "features/restoration.h"
#include "kerosene/api.h"
#include "kerosene/delivery.h"
#include "kerosene/pages.h"
#include "kerosene_addon.h"
#include "ports/services.h"

namespace gta6::addon {

class Instance {
public:
    Instance() = default;
    ~Instance();
    Instance(const Instance&) = delete;
    Instance& operator=(const Instance&) = delete;

    // Fills the identity Kerosene asks for. Returns KEROSENE_BAD_ARG on null.
    int32_t Info(KeroseneAddonInfoV1* out) const;

    // Builds the pages and wires the tick/events. Safe to call again after
    // Shutdown(), and required to be, because Kerosene re-inits on re-enable.
    int32_t Init(const KeroseneApiV1* api, const ports::Services& services);

    void Shutdown();

    // ---- test and diagnostics access --------------------------------------
    bool started() const { return restoration_ != nullptr; }
    features::Restoration* restoration() { return restoration_; }
    const features::Restoration* restoration() const { return restoration_; }
    const kerosene::PageHandles& handles() const { return handles_; }
    int subscription_count() const;
    int32_t tick_registered() const { return tick_registered_ ? 1 : 0; }

    // The identity strings, exposed so tests pin them.
    static const char* const kId;
    static const char* const kName;
    static const char* const kVersion;

private:
    static void OnTick(void* user, double dt_seconds);
    static void OnSpawned(void* user, const KeroEventV1* event);
    static void OnTeleported(void* user, const KeroEventV1* event);
    static void OnEffectsOff(void* user, const KeroEventV1* event);

    void TearDown();

    alignas(features::Restoration) unsigned char restoration_storage_[sizeof(features::Restoration)]{};
    features::Restoration* restoration_ = nullptr;

    kerosene::Api api_{nullptr};
    kerosene::DeliveryCoordinator deliveries_{};
    kerosene::PageContext page_{};
    kerosene::PageHandles handles_{};
    bool tick_registered_ = false;

    // Real handles from subscribe(), so a refused subscription is visible as a
    // lower count rather than being assumed to have worked.
    int32_t sub_spawned_ = 0;
    int32_t sub_teleported_ = 0;
    int32_t sub_effects_off_ = 0;
};

}  // namespace gta6::addon
