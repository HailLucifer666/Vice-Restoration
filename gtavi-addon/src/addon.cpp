// ---------------------------------------------------------------------------
// GTA VI Restoration — Kerosene addon exports.
//
// A thin shell over addon::Instance. Production service assembly lives in
// addon::Wiring (src/wiring.h) so the tests can drive the real persistence and
// wallet install path instead of a copy of it; this file only bridges
// Kerosene's notifications and forwards the three exports.
// ---------------------------------------------------------------------------

#include "addon_core.h"
#include "game/vicehook_game.h"
#include "kerosene_addon.h"
#include "wiring.h"

namespace {

// Features ask the seam to `Show` a message; Kerosene is what actually shows it.
struct KeroseneNotify final : gta6::ports::INotify {
    const KeroseneApiV1* raw = nullptr;

    void Show(const char* utf8) override {
        if (raw == nullptr || utf8 == nullptr) return;
        gta6::kerosene::Api(raw).Notify(utf8);
    }
    void Log(const char* utf8) override {
        if (raw == nullptr || utf8 == nullptr) return;
        gta6::kerosene::Api(raw).Log(KEROSENE_LOG_INFO, utf8);
    }
};

KeroseneNotify g_kerosene_notify;
gta6::addon::Wiring g_wiring;

gta6::addon::Instance& Get() {
    static gta6::addon::Instance instance;
    return instance;
}

}  // namespace

extern "C" {

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    return Get().Info(out);
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    g_kerosene_notify.raw = api;
    gta6::game::SetNotifyBridge(&g_kerosene_notify);

    // The game layer reports the ports ViceHook can serve; Wiring replaces the
    // two Kerosene owns (persistence, economy) or leaves them honestly null.
    gta6::ports::Services services = gta6::game::InstallViceHookServices();
    const gta6::ports::Services built = g_wiring.Build(api, services);
    // The spawn path refuses a model token the table cannot resolve, so the
    // table must be visible to the adapter as well as to the ledger.
    gta6::game::SetModelCatalog(built.catalog);
    return Get().Init(api, built);
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) { Get().Shutdown(); }

}  // extern "C"
