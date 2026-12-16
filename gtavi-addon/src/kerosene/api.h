#pragma once
// ---------------------------------------------------------------------------
// Thin wrapper over Kerosene's KeroseneApiV1 table.
//
// Why wrap it: the raw table is a struct of bare function pointers with a
// context argument on every call, which is easy to misuse. This class:
//   * refuses to run if the ABI is not one we understand,
//   * checks newer calls with KEROSENE_API_HAS so we still load on old Kerosene,
//   * never dereferences a missing function pointer.
//
// No behaviour lives here. It is a calling surface only.
// ---------------------------------------------------------------------------

#include <cstdint>

#include "kerosene_addon.h"

namespace gta6::kerosene {

class Api {
public:
    static constexpr std::uint32_t kRequiredMajor = KEROSENE_ADDON_ABI_MAJOR;
    static constexpr std::uint32_t kUsedMinor = 1;  // events are ABI 1.1

    explicit Api(const KeroseneApiV1* raw) : raw_(raw) {}

    // False when the table is missing or reports an ABI we cannot speak.
    bool usable() const {
        return raw_ != nullptr && raw_->context != nullptr &&
               raw_->abi_major == kRequiredMajor;
    }
    bool has_events() const {
        return usable() && KEROSENE_API_HAS(raw_, subscribe) && KEROSENE_API_HAS(raw_, unsubscribe);
    }
    const KeroseneApiV1* raw() const { return raw_; }
    void* ctx() const { return raw_ == nullptr ? nullptr : raw_->context; }

    const char* kerosene_version() const {
        return (raw_ != nullptr && raw_->kerosene_version != nullptr) ? raw_->kerosene_version : "?";
    }

    // ---- pages and rows ---------------------------------------------------
    KeroMenu AddMenu(const char* title) const {
        return usable() ? raw_->menu_create(ctx(), title) : 0;
    }
    KeroItem AddHeader(KeroMenu menu, const char* label) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, add_header)) return 0;
        return raw_->add_header(ctx(), menu, label);
    }
    KeroItem AddAction(KeroMenu menu, const char* label, const char* description, KeroActionFn fn,
                       void* user) const {
        return usable() ? raw_->add_action(ctx(), menu, label, description, fn, user) : 0;
    }
    KeroItem AddToggle(KeroMenu menu, const char* label, const char* description, int32_t initial,
                       KeroToggleFn fn, void* user) const {
        return usable() ? raw_->add_toggle(ctx(), menu, label, description, initial, fn, user) : 0;
    }
    KeroItem AddList(KeroMenu menu, const char* label, const char* description,
                     const char* const* options, uint32_t option_count, int32_t initial,
                     KeroIntFn fn, void* user) const {
        if (!usable()) return 0;
        return raw_->add_list(ctx(), menu, label, description, options, option_count, initial, fn, user);
    }
    int32_t SetBadge(KeroItem item, int32_t badge) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, item_set_badge)) return KEROSENE_ERROR;
        return raw_->item_set_badge(ctx(), item, badge);
    }

    KeroItem AddInfo(KeroMenu menu, const char* label, const char* description, KeroTextFn fn,
                     void* user) const {
        return usable() ? raw_->add_info(ctx(), menu, label, description, fn, user) : 0;
    }
    KeroItem AddLink(KeroMenu menu, const char* label, const char* description, KeroMenu target) const {
        return usable() ? raw_->add_link(ctx(), menu, label, description, target) : 0;
    }

    int32_t SetSaved(KeroItem item, bool saved) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, item_set_saved)) return KEROSENE_ERROR;
        return raw_->item_set_saved(ctx(), item, saved ? 1 : 0);
    }
    int32_t SetToggle(KeroItem item, bool value) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, item_set_toggle)) return KEROSENE_ERROR;
        return raw_->item_set_toggle(ctx(), item, value ? 1 : 0);
    }
    int32_t SetLabel(KeroItem item, const char* label) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, item_set_label)) return KEROSENE_ERROR;
        return raw_->item_set_label(ctx(), item, label);
    }

    // ---- runtime ----------------------------------------------------------
    int32_t RegisterTick(KeroTickFn fn, void* user) const {
        return usable() ? raw_->register_tick(ctx(), fn, user) : KEROSENE_ERROR;
    }
    int32_t Subscribe(std::uint32_t event_type, KeroEventFn fn, void* user) const {
        if (!has_events()) return KEROSENE_ERROR;
        return raw_->subscribe(ctx(), event_type, fn, user);
    }
    int32_t Unsubscribe(std::int32_t handle) const {
        if (handle <= 0) return KEROSENE_OK;
        if (!has_events()) return KEROSENE_ERROR;
        return raw_->unsubscribe(ctx(), handle);
    }
    std::uint32_t State() const {
        if (!usable() || !KEROSENE_API_HAS(raw_, get_state)) return 0;
        return raw_->get_state(ctx());
    }

    // Runs fn on Kerosene's worker fiber, where the game may be waited on. A
    // menu callback must return at once, so anything that loads a model belongs
    // in a job.
    int32_t PostJob(const char* label, KeroJobFn fn, void* user) const {
        if (!usable() || !KEROSENE_API_HAS(raw_, post_job)) return KEROSENE_ERROR;
        return raw_->post_job(ctx(), label, fn, user);
    }

    // ---- data folder ------------------------------------------------------
    // Kerosene creates mods\Kerosene\addons\<id>\ for us and hands back the
    // path with a trailing backslash. Empty when the call is unavailable.
    int32_t GetDataDir(char* out, uint32_t capacity) const {
        if (out == nullptr || capacity == 0) return KEROSENE_BAD_ARG;
        out[0] = '\0';
        if (!usable() || !KEROSENE_API_HAS(raw_, get_data_dir)) return KEROSENE_ERROR;
        return raw_->get_data_dir(ctx(), out, capacity);
    }

    // ---- messaging --------------------------------------------------------
    void Notify(const char* utf8) const {
        if (usable() && raw_->notify != nullptr) raw_->notify(ctx(), utf8);
    }
    void Log(int32_t level, const char* utf8) const {
        if (usable() && raw_->log != nullptr) raw_->log(ctx(), level, utf8);
    }

private:
    const KeroseneApiV1* raw_ = nullptr;
};

}  // namespace gta6::kerosene
