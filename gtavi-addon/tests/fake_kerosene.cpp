#include "fake_kerosene.h"

#include <cstdio>
#include <cstring>

namespace fake {
namespace {

// Every function pointer below receives the FakeKerosene* as Kerosene's
// `context`, exactly like the real table.
FakeKerosene* F(void* ctx) { return static_cast<FakeKerosene*>(ctx); }

ItemRecord* FindItem(void* ctx, KeroItem handle) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return nullptr;
    for (ItemRecord& item : fake->items) {
        if (item.handle == handle) return &item;
    }
    return nullptr;
}

MenuRecord* FindMenu(void* ctx, KeroMenu handle) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return nullptr;
    for (MenuRecord& menu : fake->menus) {
        if (menu.handle == handle) return &menu;
    }
    return nullptr;
}

KeroItem PushItem(void* ctx, KeroMenu menu, ItemKind kind, const char* label, const char* desc,
                  void* user) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr || FindMenu(ctx, menu) == nullptr) return 0;
    ItemRecord rec;
    rec.handle = static_cast<KeroItem>(fake->items.size() + 1);
    rec.menu = menu;
    rec.kind = kind;
    rec.label = label != nullptr ? label : "";
    rec.raw_label = label;
    rec.description = desc != nullptr ? desc : "";
    rec.user = user;
    fake->items.push_back(rec);
    return rec.handle;
}

// ---- table functions ------------------------------------------------------

int32_t RegisterTick(void* ctx, KeroTickFn fn, void* user) {
    if (ctx == nullptr) return KEROSENE_BAD_ARG;
    F(ctx)->tick = {fn, user};
    return KEROSENE_OK;
}

int32_t UnregisterAddon(void* ctx) {
    if (ctx == nullptr) return KEROSENE_BAD_ARG;
    F(ctx)->unregistered = true;
    return KEROSENE_OK;
}

int32_t PostJob(void* ctx, const char* /*label*/, KeroJobFn fn, void* user) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return KEROSENE_BAD_ARG;
    ++fake->jobs;
    if (fake->fail_post_job) return KEROSENE_ERROR;
    if (fake->defer_jobs) {
        if (fn != nullptr) fake->queued_jobs.emplace_back(fn, user);
        return KEROSENE_OK;
    }
    // Inline by default so existing menu tests see the job outcome at once. A
    // concurrency test flips defer_jobs and drives the queue explicitly.
    if (fn != nullptr) fn(user);
    return KEROSENE_OK;
}

KeroMenu MenuCreate(void* ctx, const char* title) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr || fake->fail_menu_create) return 0;
    if (fake->menus.size() >= static_cast<size_t>(KEROSENE_MAX_MENUS)) return 0;
    MenuRecord rec;
    rec.handle = static_cast<KeroMenu>(fake->menus.size() + 1);
    rec.title = title != nullptr ? title : "";
    fake->menus.push_back(rec);
    return rec.handle;
}

int32_t MenuSetVisible(void* ctx, KeroMenu menu, int32_t visible) {
    MenuRecord* m = FindMenu(ctx, menu);
    if (m == nullptr) return KEROSENE_BAD_HANDLE;
    m->visible = visible != 0;
    return KEROSENE_OK;
}

KeroItem AddAction(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroActionFn fn,
                   void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::Action, label, desc, user);
    if (handle != 0) FindItem(ctx, handle)->action = fn;
    return handle;
}

KeroItem AddToggle(void* ctx, KeroMenu menu, const char* label, const char* desc, int32_t initial,
                   KeroToggleFn fn, void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::Toggle, label, desc, user);
    if (handle != 0) {
        ItemRecord* rec = FindItem(ctx, handle);
        rec->toggle = fn;
        rec->value = initial != 0 ? 1 : 0;
    }
    return handle;
}

KeroItem AddInt(void* ctx, KeroMenu menu, const char* label, const char* desc, int32_t initial,
                int32_t /*min*/, int32_t /*max*/, int32_t /*step*/, const char* /*fmt*/,
                KeroIntFn fn, void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::Int, label, desc, user);
    if (handle != 0) {
        ItemRecord* rec = FindItem(ctx, handle);
        rec->int_fn = fn;
        rec->value = initial;
    }
    return handle;
}

KeroItem AddFloat(void* ctx, KeroMenu menu, const char* label, const char* desc, float initial,
                  float /*min*/, float /*max*/, float /*step*/, const char* /*fmt*/,
                  KeroFloatFn fn, void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::Float, label, desc, user);
    if (handle != 0) {
        ItemRecord* rec = FindItem(ctx, handle);
        rec->float_fn = fn;
        rec->value = static_cast<int32_t>(initial);
    }
    return handle;
}

KeroItem AddList(void* ctx, KeroMenu menu, const char* label, const char* desc,
                 const char* const* options, uint32_t count, int32_t initial, KeroIntFn fn,
                 void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::List, label, desc, user);
    if (handle != 0) {
        ItemRecord* rec = FindItem(ctx, handle);
        rec->int_fn = fn;
        rec->value = initial;
        rec->raw_options = options;
        rec->raw_option_count = count;
    }
    return handle;
}

KeroItem AddLink(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroMenu /*target*/) {
    return PushItem(ctx, menu, ItemKind::Link, label, desc, nullptr);
}

KeroItem AddInfo(void* ctx, KeroMenu menu, const char* label, const char* desc, KeroTextFn fn,
                 void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::Info, label, desc, user);
    if (handle != 0) FindItem(ctx, handle)->text = fn;
    return handle;
}

KeroItem AddHeader(void* ctx, KeroMenu menu, const char* label) {
    return PushItem(ctx, menu, ItemKind::Header, label, "", nullptr);
}

KeroItem AddTextInput(void* ctx, KeroMenu menu, const char* label, const char* desc,
                      const char* /*prompt*/, const char* /*initial*/, KeroStringFn fn, void* user) {
    const KeroItem handle = PushItem(ctx, menu, ItemKind::TextInput, label, desc, user);
    if (handle != 0) FindItem(ctx, handle)->string_fn = fn;
    return handle;
}

int32_t ItemSetLabel(void* ctx, KeroItem item, const char* label) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->label = label != nullptr ? label : "";
    return KEROSENE_OK;
}

int32_t ItemSetBadge(void* ctx, KeroItem item, int32_t badge) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->badge = badge;
    return KEROSENE_OK;
}

int32_t ItemSetToggle(void* ctx, KeroItem item, int32_t value) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->value = value != 0 ? 1 : 0;
    return KEROSENE_OK;
}

int32_t ItemSetInt(void* ctx, KeroItem item, int32_t value) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->value = value;
    return KEROSENE_OK;
}

int32_t ItemSetFloat(void* ctx, KeroItem item, float value) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->value = static_cast<int32_t>(value);
    return KEROSENE_OK;
}

int32_t ItemSetList(void* ctx, KeroItem item, int32_t index) { return ItemSetInt(ctx, item, index); }

int32_t ItemRemove(void* ctx, KeroItem item) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->visible = false;
    return KEROSENE_OK;
}

void Notify(void* ctx, const char* utf8) {
    if (F(ctx) == nullptr || utf8 == nullptr) return;
    F(ctx)->notifications.emplace_back(utf8);
}

void Log(void* ctx, int32_t /*level*/, const char* utf8) {
    if (F(ctx) == nullptr || utf8 == nullptr) return;
    F(ctx)->logs.emplace_back(utf8);
}

int32_t Subscribe(void* ctx, uint32_t type, KeroEventFn fn, void* user) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return 0;
    if (fake->subscriptions.size() >= static_cast<size_t>(KEROSENE_MAX_SUBSCRIPTIONS)) return 0;
    Subscription sub;
    sub.handle = static_cast<int32_t>(fake->subscriptions.size() + 1);
    sub.type = type;
    sub.fn = fn;
    sub.user = user;
    fake->subscriptions.push_back(sub);
    return sub.handle;
}

int32_t Unsubscribe(void* ctx, int32_t handle) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return KEROSENE_BAD_ARG;
    for (Subscription& sub : fake->subscriptions) {
        if (sub.handle == handle) {
            sub.fn = nullptr;
            return KEROSENE_OK;
        }
    }
    return KEROSENE_BAD_HANDLE;
}

int32_t MenuClear(void* ctx, KeroMenu menu) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr || FindMenu(ctx, menu) == nullptr) return KEROSENE_BAD_HANDLE;
    for (ItemRecord& item : fake->items) {
        if (item.menu == menu) item.visible = false;
    }
    return KEROSENE_OK;
}

int32_t ItemSetVisible(void* ctx, KeroItem item, int32_t visible) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->visible = visible != 0;
    return KEROSENE_OK;
}

int32_t ItemSetDescription(void* ctx, KeroItem item, const char* desc) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->description = desc != nullptr ? desc : "";
    return KEROSENE_OK;
}

int32_t GetDataDir(void* ctx, char* out, uint32_t capacity) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr || out == nullptr) return KEROSENE_BAD_ARG;
    if (fake->fail_get_data_dir) {
        out[0] = '\0';
        return KEROSENE_ERROR;
    }
    const size_t need = fake->data_dir.size() + 1;
    if (capacity < need) return KEROSENE_LIMIT;
    std::snprintf(out, capacity, "%s", fake->data_dir.c_str());
    return KEROSENE_OK;
}

uint32_t GetState(void* ctx) {
    FakeKerosene* fake = F(ctx);
    return fake != nullptr ? fake->state_flags : 0;
}

int32_t AddData(void* ctx, int32_t kind, const char* /*category*/, const char* /*name*/,
                uint64_t key) {
    FakeKerosene* fake = F(ctx);
    if (fake == nullptr) return KEROSENE_BAD_ARG;
    fake->added_data.emplace_back(static_cast<uint32_t>(kind), key);
    return KEROSENE_OK;
}

int32_t AddLocation(void* ctx, const char* /*name*/, float /*x*/, float /*y*/, float /*z*/,
                    const char* /*region*/, const char* /*district*/, const char* /*category*/) {
    return F(ctx) != nullptr ? KEROSENE_OK : KEROSENE_BAD_ARG;
}

int32_t ItemSetText(void* ctx, KeroItem item, const char* /*text*/) {
    return FindItem(ctx, item) != nullptr ? KEROSENE_OK : KEROSENE_BAD_HANDLE;
}

int32_t ItemSetSaved(void* ctx, KeroItem item, int32_t saved) {
    ItemRecord* rec = FindItem(ctx, item);
    if (rec == nullptr) return KEROSENE_BAD_HANDLE;
    rec->saved = saved != 0;
    return KEROSENE_OK;
}

}  // namespace

FakeKerosene::FakeKerosene() {
    api.size = sizeof(KeroseneApiV1);
    api.abi_major = KEROSENE_ADDON_ABI_MAJOR;
    api.abi_minor = KEROSENE_ADDON_ABI_MINOR;
    api.init_reason = KEROSENE_INIT_FIRST_START;
    api.kerosene_major = 0;
    api.kerosene_minor = 10;
    api.kerosene_patch = 2;
    api.game_build = 1794606036u;
    api.kerosene_version = "0.10.2-alpha";
    api.context = this;

    api.register_tick = &RegisterTick;
    api.unregister_addon = &UnregisterAddon;
    api.post_job = &PostJob;
    api.menu_create = &MenuCreate;
    api.menu_set_visible = &MenuSetVisible;
    api.add_action = &AddAction;
    api.add_toggle = &AddToggle;
    api.add_int = &AddInt;
    api.add_float = &AddFloat;
    api.add_list = &AddList;
    api.add_link = &AddLink;
    api.add_info = &AddInfo;
    api.item_set_label = &ItemSetLabel;
    api.item_set_badge = &ItemSetBadge;
    api.item_set_toggle = &ItemSetToggle;
    api.item_set_int = &ItemSetInt;
    api.item_set_float = &ItemSetFloat;
    api.item_set_list = &ItemSetList;
    api.item_remove = &ItemRemove;
    api.notify = &Notify;
    api.log = &Log;
    api.subscribe = &Subscribe;
    api.unsubscribe = &Unsubscribe;
    api.menu_clear = &MenuClear;
    api.item_set_visible = &ItemSetVisible;
    api.item_set_description = &ItemSetDescription;
    api.get_data_dir = &GetDataDir;
    api.get_state = &GetState;
    api.add_data = &AddData;
    api.add_location = &AddLocation;
    api.add_header = &AddHeader;
    api.add_text_input = &AddTextInput;
    api.item_set_text = &ItemSetText;
    api.item_set_saved = &ItemSetSaved;
}

const ItemRecord* FakeKerosene::Find(const std::string& label) const {
    for (const ItemRecord& item : items) {
        if (item.label == label) return &item;
    }
    return nullptr;
}

ItemRecord* FakeKerosene::FindMutable(const std::string& label) {
    for (ItemRecord& item : items) {
        if (item.label == label) return &item;
    }
    return nullptr;
}

int FakeKerosene::CountKind(ItemKind kind) const {
    int n = 0;
    for (const ItemRecord& item : items) n += (item.kind == kind) ? 1 : 0;
    return n;
}

std::vector<std::string> FakeKerosene::ItemLabelsInOrder() const {
    std::vector<std::string> out;
    out.reserve(items.size());
    for (const ItemRecord& item : items) out.push_back(item.label);
    return out;
}

int FakeKerosene::ActiveSubscriptions() const {
    int active = 0;
    for (const Subscription& sub : subscriptions) active += sub.fn != nullptr ? 1 : 0;
    return active;
}

void FakeKerosene::Press(const std::string& label) {
    if (ItemRecord* item = FindMutable(label); item != nullptr && item->action != nullptr) {
        item->action(item->user);
    }
}

void FakeKerosene::SetToggle(const std::string& label, bool on) {
    if (ItemRecord* item = FindMutable(label); item != nullptr) {
        item->value = on ? 1 : 0;
        if (item->toggle != nullptr) item->toggle(item->user, on ? 1 : 0);
    }
}

std::string FakeKerosene::TextOf(const std::string& label) const {
    const ItemRecord* item = Find(label);
    if (item == nullptr || item->text == nullptr) return {};
    char buffer[KEROSENE_MAX_DESCRIPTION] = {};
    item->text(item->user, buffer, sizeof buffer);
    return std::string(buffer);
}

void FakeKerosene::RunJobs() {
    // Move the current queue out first so a job that posts another job stays
    // queued for the next pump instead of running recursively.
    std::vector<std::pair<KeroJobFn, void*>> jobs_now;
    jobs_now.swap(queued_jobs);
    for (const auto& job : jobs_now) {
        if (job.first != nullptr) job.first(job.second);
    }
}

void FakeKerosene::RunTick(double dt) {
    if (tick.first != nullptr) tick.first(tick.second, dt);
}

void FakeKerosene::FireEvent(std::uint32_t type, const void* data, std::uint32_t data_size) {
    KeroEventV1 event{};
    event.size = sizeof(KeroEventV1);
    event.type = type;
    event.time = 0.0;
    event.data = data;
    event.data_size = data_size;

    for (const Subscription& sub : subscriptions) {
        if (sub.type == type && sub.fn != nullptr) sub.fn(sub.user, &event);
    }
}

}  // namespace fake
