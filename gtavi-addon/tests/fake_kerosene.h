#pragma once
// ---------------------------------------------------------------------------
// A faithful in-memory stand-in for Kerosene's KeroseneApiV1.
//
// It implements every function pointer in the real table and records what the
// addon did, so tests exercise the same code the game runs. Nothing here is
// game-specific; it is the addon-API contract, not GTA VI.
// ---------------------------------------------------------------------------

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "kerosene_addon.h"

namespace fake {

enum class ItemKind { Action, Toggle, Int, Float, List, Link, Info, Header, TextInput };

struct ItemRecord {
    KeroItem handle = 0;
    KeroMenu menu = 0;
    ItemKind kind = ItemKind::Action;
    std::string label;
    std::string description;
    // The pointers Kerosene was actually handed. The copies above keep the text
    // readable; these keep the ownership question answerable. A page that keeps
    // its labels in a file-static buffer shows different text here as soon as a
    // second instance is built.
    const char* raw_label = nullptr;
    const char* const* raw_options = nullptr;
    uint32_t raw_option_count = 0;
    void* user = nullptr;

    KeroActionFn action = nullptr;
    KeroToggleFn toggle = nullptr;
    KeroIntFn int_fn = nullptr;
    KeroFloatFn float_fn = nullptr;
    KeroTextFn text = nullptr;
    KeroStringFn string_fn = nullptr;

    int32_t value = 0;
    int32_t badge = KEROSENE_BADGE_NONE;
    bool saved = false;
    bool visible = true;
};

struct MenuRecord {
    KeroMenu handle = 0;
    std::string title;
    bool visible = true;
};

struct Subscription {
    int32_t handle = 0;
    std::uint32_t type = 0;
    KeroEventFn fn = nullptr;
    void* user = nullptr;
};

class FakeKerosene {
public:
    FakeKerosene();

    // The table to hand to kerosene_addon_init().
    KeroseneApiV1 api{};

    // ---- what the addon did ----------------------------------------------
    std::vector<MenuRecord> menus;
    std::vector<ItemRecord> items;
    std::vector<std::string> notifications;
    std::vector<std::string> logs;
    std::vector<Subscription> subscriptions;
    int ActiveSubscriptions() const;
    std::vector<std::pair<uint32_t, uint64_t>> added_data;  // kind, key
    std::pair<KeroTickFn, void*> tick{nullptr, nullptr};
    bool unregistered = false;
    std::uint32_t state_flags = 0;

    // Jobs run inline by default, so a test sees the outcome of a posted action
    // at once. Set defer_jobs to model Kerosene's real worker fiber and call
    // RunJobs() when the test wants the worker to run.
    int jobs = 0;
    bool fail_post_job = false;
    bool defer_jobs = false;
    std::vector<std::pair<KeroJobFn, void*>> queued_jobs;
    void RunJobs();

    // ---- helpers used by tests -------------------------------------------
    const ItemRecord* Find(const std::string& label) const;
    ItemRecord* FindMutable(const std::string& label);
    int CountKind(ItemKind kind) const;
    std::vector<std::string> ItemLabelsInOrder() const;

    // Fire a row as the player would.
    void Press(const std::string& label);
    void SetToggle(const std::string& label, bool on);
    // Ask a read-only row for its text.
    std::string TextOf(const std::string& label) const;

    // Advance Kerosene's tick.
    void RunTick(double dt);

    // Deliver an event the way Kerosene would.
    void FireEvent(std::uint32_t type, const void* data, std::uint32_t data_size);

    // Make the next menu_create fail, to exercise the refusal path.
    bool fail_menu_create = false;

    // Make get_data_dir refuse, to exercise the "no writable folder" path.
    bool fail_get_data_dir = false;
    // Where Kerosene says the addon may write. Tests that touch the real disk
    // replace this with a scratch folder; the default never exists.
    std::string data_dir = "mods\\Kerosene\\addons\\com.classicgta.gtavi-restoration\\";

private:
    KeroMenu NextMenu();
    KeroItem NextItem();

    KeroMenu next_menu_ = 1;
    KeroItem next_item_ = 1;
};

}  // namespace fake
