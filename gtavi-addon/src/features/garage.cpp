#include "features/garage.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "data/model_catalog.h"

namespace gta6::features {
namespace {

void Copy(char* out, std::size_t capacity, const char* text) {
    if (out == nullptr || capacity == 0) return;
    if (text == nullptr) {
        out[0] = '\0';
        return;
    }
    std::snprintf(out, capacity, "%s", text);
}

bool EqualsIgnoreCase(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        char ca = *a >= 'A' && *a <= 'Z' ? static_cast<char>(*a - 'A' + 'a') : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? static_cast<char>(*b - 'A' + 'a') : *b;
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

// A ledger token read off the current vehicle is a 0x key, because the engine
// exposes a model key and not a name. Map it back to the catalogue's name when
// the table knows it: the ledger then reads like data, and a later delivery
// hashes the same string the save wrote. Unknown keys are kept as they are.
void NormalizeModelToken(const ports::IModelCatalog* catalog, const char* in, char* out,
                         std::size_t capacity) {    if (in != nullptr && in[0] == '0' && (in[1] == 'x' || in[1] == 'X') && catalog != nullptr &&
        catalog->Ready()) {
        std::uint64_t key = 0;
        if (data::ParseModelId(in, &key)) {
            if (const ports::ModelEntry* entry = catalog->FindByKey(key)) {
                Copy(out, capacity, entry->name);
                return;
            }
        }
    }
    Copy(out, capacity, in);
}

bool IsValidModelToken(const char* model) {
    if (model == nullptr) return false;
    const std::size_t n = std::strlen(model);
    if (n == 0 || n > GarageLedger::kMaxModelToken) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const char c = model[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '_';
        if (!ok) return false;
    }
    return true;
}

// A ledger token must resolve to a key the game actually has. A name is looked
// up in Kerosene's table; a stored 0x key is looked up by key. ParseModelId
// alone mints a Murmur hash for any string, so without this gate a typo in the
// ledger reaches the engine and fails there with no usable cause.
bool ModelKnown(const ports::IModelCatalog& catalog, const char* token) {
    if (token == nullptr || !catalog.Ready()) return false;
    if (catalog.Find(token) != nullptr) return true;
    std::uint64_t key = 0;
    return data::ParseModelId(token, &key) && key != 0 && catalog.FindByKey(key) != nullptr;
}

const char* StateName(VehicleState state) {
    switch (state) {
        case VehicleState::Stored: return "Stored";
        case VehicleState::Out: return "Out";
        case VehicleState::Destroyed: return "Destroyed";
    }
    return "Stored";
}

bool ParseState(const char* text, VehicleState* out) {
    if (EqualsIgnoreCase(text, "Stored")) {
        *out = VehicleState::Stored;
        return true;
    }
    if (EqualsIgnoreCase(text, "Out")) {
        *out = VehicleState::Out;
        return true;
    }
    if (EqualsIgnoreCase(text, "Destroyed")) {
        *out = VehicleState::Destroyed;
        return true;
    }
    return false;
}

const char* OwnerName(Owner owner) {
    switch (owner) {
        case Owner::Jason: return "Jason";
        case Owner::Lucia: return "Lucia";
        case Owner::Shared: return "Shared";
        case Owner::Unknown: return "Unknown";
    }
    return "Shared";
}

bool ParseOwner(const char* text, Owner* out) {
    if (EqualsIgnoreCase(text, "Jason")) {
        *out = Owner::Jason;
        return true;
    }
    if (EqualsIgnoreCase(text, "Lucia")) {
        *out = Owner::Lucia;
        return true;
    }
    if (EqualsIgnoreCase(text, "Shared")) {
        *out = Owner::Shared;
        return true;
    }
    return false;  // Unknown is never persisted
}

}  // namespace

// ---- registration ----------------------------------------------------------

bool GarageLedger::RegisterGarage(const char* content_id, const char* name, float x, float y,
                                  float z, float radius, int slots, int price,
                                  bool height_known) {
    if (content_id == nullptr || content_id[0] == '\0') return false;
    if (name == nullptr || name[0] == '\0') return false;
    if (radius <= 0.0f || slots < 1 || slots > kMaxGarageSlots || price < 0) return false;
    if (garage_count_ >= kMaxGarages) return false;
    // Unlike the C# engine (which allowed it), a duplicate id here is a bug:
    // two garages with one id would share slots and corrupt the ledger.
    if (FindGarage(content_id) != nullptr) return false;

    GarageDef& g = garages_[garage_count_++];
    Copy(g.content_id, sizeof g.content_id, content_id);
    Copy(g.name, sizeof g.name, name);
    g.x = x;
    g.y = y;
    g.z = z;
    g.radius = radius;
    g.slots = slots;
    g.price = price;
    g.owned = false;
    g.height_known = height_known;
    return true;
}

const GarageDef* GarageLedger::GarageAt(int index) const {
    return (index >= 0 && index < garage_count_) ? &garages_[index] : nullptr;
}

const GarageDef* GarageLedger::FindGarage(const char* content_id) const {
    if (content_id == nullptr) return nullptr;
    for (int i = 0; i < garage_count_; ++i) {
        if (EqualsIgnoreCase(garages_[i].content_id, content_id)) return &garages_[i];
    }
    return nullptr;
}

bool GarageLedger::RegisterVehicleModel(const char* model_id, const char* name, int price,
                                        Category category) {
    if (model_id == nullptr || name == nullptr || name[0] == '\0') return false;
    if (!IsValidModelToken(model_id) || price < 0) return false;
    if (listing_count_ >= kMaxListings) return false;
    if (FindListing(model_id) != nullptr) return false;

    Listing& l = listings_[listing_count_++];
    Copy(l.model_id, sizeof l.model_id, model_id);
    Copy(l.name, sizeof l.name, name);
    l.price = price;
    l.category = category;
    return true;
}

const Listing* GarageLedger::ListingAt(int index) const {
    return (index >= 0 && index < listing_count_) ? &listings_[index] : nullptr;
}

const Listing* GarageLedger::FindListing(const char* model_id) const {
    if (model_id == nullptr) return nullptr;
    for (int i = 0; i < listing_count_; ++i) {
        if (EqualsIgnoreCase(listings_[i].model_id, model_id)) return &listings_[i];
    }
    return nullptr;
}

bool GarageLedger::DeliverySupported() const {
    if (services_.catalog == nullptr || !services_.catalog->Ready()) return false;
    if (services_.vehicle == nullptr || !services_.vehicle->SupportsSpawn()) return false;
    return true;
}

bool GarageLedger::IsGarageOwned(const char* content_id) const {
    const GarageDef* g = FindGarage(content_id);
    return g != nullptr && g->owned;
}

void GarageLedger::SetViewer(Owner owner, bool share_across_characters) {
    viewer_ = owner;
    share_across_characters_ = share_across_characters;
}

// ---- helpers ---------------------------------------------------------------

OpResult GarageLedger::Fail(OpStatus status, const char* message) {
    OpResult r;
    r.status = status;
    Copy(r.message, sizeof r.message, message);
    return r;
}

const Record* GarageLedger::RecordAt(int index) const {
    return (index >= 0 && index < record_count_) ? &records_[index] : nullptr;
}

Record* GarageLedger::FindOutRecord() {
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Out) return &records_[i];
    }
    return nullptr;
}

bool GarageLedger::IsAccessible(const Record& record) const {
    if (share_across_characters_) return true;
    if (record.owner == Owner::Shared || record.owner == Owner::Unknown) return true;
    if (viewer_ == Owner::Unknown) return true;
    return record.owner == viewer_;
}

Record* GarageLedger::FindDestroyedForViewer() {
    // Prefer the current character's own wreck over another's.
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Destroyed && IsAccessible(records_[i])) {
            return &records_[i];
        }
    }
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Destroyed) return &records_[i];
    }
    return nullptr;
}

int GarageLedger::FindFreeSlot(const GarageDef& garage) const {
    for (int slot = 0; slot < garage.slots; ++slot) {
        bool taken = false;
        for (int i = 0; i < record_count_; ++i) {
            if (records_[i].slot == slot && EqualsIgnoreCase(records_[i].garage_id, garage.content_id)) {
                taken = true;
                break;
            }
        }
        if (!taken) return slot;
    }
    return -1;
}

Record* GarageLedger::AddRecord() {
    if (record_count_ >= kMaxRecords) return nullptr;
    records_[record_count_] = Record{};
    return &records_[record_count_++];
}

void GarageLedger::ClearRecords() {
    record_count_ = 0;
    active_out_handle_ = 0;
    active_out_model_[0] = '\0';
    pending_delivery_token_ = 0;
}

bool GarageLedger::SplitVehicleFields(const char* line, std::size_t len, char (*parts)[64]) {
    if (line == nullptr || parts == nullptr) return false;
    int part = 0;
    std::size_t field = 0;
    for (std::size_t cursor = 0; cursor <= len; ++cursor) {
        // Bound the field index before reading or writing anything: characters
        // of a seventh field arrive before its delimiter.
        if (part >= 6) return false;
        const char c = (cursor < len) ? line[cursor] : '|';
        if (c == '|') {
            if (field >= sizeof parts[0] - 1) return false;
            parts[part][field] = '\0';
            ++part;
            field = 0;
        } else {
            // The store is bounded per character. Checking only at the
            // delimiter let a 63+ character field write past its row.
            if (field >= sizeof parts[0] - 1) return false;
            parts[part][field++] = c;
        }
    }
    return part == 6;
}

bool GarageLedger::ParseSlotText(const char* text, int* out) {
    if (text == nullptr || out == nullptr) return false;
    if (*text == '\0') return false;  // an empty field is not a slot
    int slot = 0;
    for (const char* s = text; *s != '\0'; ++s) {
        if (*s < '0' || *s > '9') return false;
        slot = slot * 10 + (*s - '0');
        if (slot > 99) return false;  // bounded before it can overflow
    }
    *out = slot;
    return true;
}

int GarageLedger::InsuranceFeeFor(int price) {
    if (price < 0) return kMinInsuranceFee;
    const int fee = price / 10;
    return fee < kMinInsuranceFee ? kMinInsuranceFee : fee;
}

int GarageLedger::StoredCount(Owner /*viewer*/, bool /*share*/) const {
    int n = 0;
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Stored && IsAccessible(records_[i])) ++n;
    }
    return n;
}

int GarageLedger::DestroyedCount() const {
    int n = 0;
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Destroyed) ++n;
    }
    return n;
}

int GarageLedger::PendingClaimFee() const {
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Destroyed) {
            const Listing* l = FindListing(records_[i].model_id);
            return l != nullptr ? InsuranceFeeFor(l->price) : kMinInsuranceFee;
        }
    }
    return 0;
}

// ---- ownership -------------------------------------------------------------

OpResult GarageLedger::TryBuyGarage(const char* content_id) {
    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");
    if (purchases_blocked_) {
        return Fail(OpStatus::PersistenceFailed,
                    "An earlier purchase could not be refunded; buying stays blocked this session.");
    }

    const GarageDef* g = FindGarage(content_id);
    if (g == nullptr) return Fail(OpStatus::UnknownGarage, "Unknown garage.");
    if (g->owned) return Fail(OpStatus::UnknownGarage, "You already own this garage.");

    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) return Fail(OpStatus::InsufficientFunds, "No wallet available.");
    if (economy->Cash() < g->price) {
        return Fail(OpStatus::InsufficientFunds, "Not enough cash for this garage.");
    }

    // Record what is about to happen before the debit. A crash between the two
    // writes is then a refund at next launch, not a silent loss.
    if (!WritePurchaseIntent("GARAGE", content_id, "", -1, g->price, "PENDING")) {
        return Fail(OpStatus::PersistenceFailed,
                    "Could not record the purchase; nothing was charged.");
    }
    if (!economy->TrySpend(g->price, "BuyGarage")) {
        if (services_.persistence != nullptr) services_.persistence->Remove(kIntentFileName);
        return Fail(OpStatus::PersistenceFailed,
                    "Wallet could not be saved; the garage was not bought.");
    }
    if (!WritePurchaseIntent("GARAGE", content_id, "", -1, g->price, "DEBITED")) {
        const ports::RefundResult undo = RefundDebit(g->price, "RefundGarage");
        if (undo == ports::RefundResult::Refunded) {
            const bool terminal = FinishRefundedIntent("GARAGE", content_id, "", -1, g->price);
            return Fail(OpStatus::PersistenceFailed,
                        terminal ? "Could not record the debit; the charge was refunded."
                                 : "Could not record the debit; the charge was refunded but the "
                                   "intent could not be cleared; buying is blocked.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    "Could not record the debit and the refund failed; buying is blocked.");
    }

    // owned is a live flag on the definition; find the mutable one.
    for (int i = 0; i < garage_count_; ++i) {
        if (EqualsIgnoreCase(garages_[i].content_id, content_id)) {
            garages_[i].owned = true;
            break;
        }
    }

    if (!SaveState()) {
        for (int i = 0; i < garage_count_; ++i) {
            if (EqualsIgnoreCase(garages_[i].content_id, content_id)) garages_[i].owned = false;
        }
        const ports::RefundResult refund = RefundDebit(g->price, "RefundGarage");
        if (refund == ports::RefundResult::Refunded) {
            const bool terminal = FinishRefundedIntent("GARAGE", content_id, "", -1, g->price);
            return Fail(OpStatus::PersistenceFailed,
                        terminal ? "Save failed; cash refunded."
                                 : "Save failed; cash refunded but the intent could not be cleared; "
                                   "buying is blocked.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    "Save failed and the refund could not be written; buying is blocked.");
    }

    // Committed. A stale intent would be replayed as "already owned" and
    // deleted next launch, so a failed remove here is harmless.
    if (services_.persistence != nullptr) services_.persistence->Remove(kIntentFileName);

    OpResult ok;
    std::snprintf(ok.message, sizeof ok.message, "Bought %s.", g->name);
    ok.amount_charged = g->price;
    return ok;
}

// ---- buy -------------------------------------------------------------------

OpResult GarageLedger::TryBuyVehicle(const char* model_id) {
    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");
    if (purchases_blocked_) {
        return Fail(OpStatus::PersistenceFailed,
                    "An earlier purchase could not be refunded; buying stays blocked this session.");
    }

    const Listing* listing = FindListing(model_id);
    if (listing == nullptr) return Fail(OpStatus::UnknownVehicleModel, "Unknown vehicle model.");

    // Sales need both halves: a listing to price it and a game key to spawn it.
    const ports::IModelCatalog* catalog = services_.catalog;
    if (catalog == nullptr || !catalog->Ready()) {
        return Fail(OpStatus::UnknownVehicleModel,
                    "Vehicle data missing (Kerosene's vehicles.txt); sales are disabled.");
    }
    if (!ModelKnown(*catalog, listing->model_id)) {
        return Fail(OpStatus::UnknownVehicleModel,
                    "That model is not in the game's vehicle table; it cannot be sold.");
    }

    // Purchase needs an owned garage with a free slot.
    const GarageDef* target = nullptr;
    int slot = -1;
    bool any_owned = false;
    for (int i = 0; i < garage_count_; ++i) {
        if (!garages_[i].owned) continue;
        any_owned = true;
        const int free_slot = FindFreeSlot(garages_[i]);
        if (free_slot >= 0) {
            target = &garages_[i];
            slot = free_slot;
            break;
        }
    }
    if (target == nullptr) {
        return any_owned ? Fail(OpStatus::GarageFull, "All your garages are full.")
                         : Fail(OpStatus::NoOwnedGarage, "Buy a garage first.");
    }

    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) return Fail(OpStatus::InsufficientFunds, "No wallet available.");
    if (economy->Cash() < listing->price) {
        return Fail(OpStatus::InsufficientFunds, "Not enough cash for this vehicle.");
    }

    // Garage, slot and model are the identity the replay will look for.
    if (!WritePurchaseIntent("VEHICLE", listing->model_id, target->content_id, slot,
                             listing->price, "PENDING")) {
        return Fail(OpStatus::PersistenceFailed,
                    "Could not record the purchase; nothing was charged.");
    }
    if (!economy->TrySpend(listing->price, "BuyVehicle")) {
        if (services_.persistence != nullptr) services_.persistence->Remove(kIntentFileName);
        return Fail(OpStatus::PersistenceFailed,
                    "Wallet could not be saved; the vehicle was not bought.");
    }
    if (!WritePurchaseIntent("VEHICLE", listing->model_id, target->content_id, slot,
                             listing->price, "DEBITED")) {
        const ports::RefundResult undo = RefundDebit(listing->price, "RefundVehicle");
        if (undo == ports::RefundResult::Refunded) {
            const bool terminal = FinishRefundedIntent("VEHICLE", listing->model_id,
                                                       target->content_id, slot, listing->price);
            return Fail(OpStatus::PersistenceFailed,
                        terminal ? "Could not record the debit; the charge was refunded."
                                 : "Could not record the debit; the charge was refunded but the "
                                   "intent could not be cleared; buying is blocked.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    "Could not record the debit and the refund failed; buying is blocked.");
    }

    Record* record = AddRecord();
    if (record == nullptr) {
        const ports::RefundResult refund = RefundDebit(listing->price, "RefundVehicle");
        if (refund == ports::RefundResult::Refunded) {
            (void)FinishRefundedIntent("VEHICLE", listing->model_id, target->content_id, slot,
                                       listing->price);
            return Fail(OpStatus::GarageFull, "Garage ledger is full.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::GarageFull,
                    "Garage ledger is full and the refund failed; buying is blocked.");
    }
    Copy(record->garage_id, sizeof record->garage_id, target->content_id);
    record->slot = slot;
    Copy(record->model_id, sizeof record->model_id, listing->model_id);
    record->state = VehicleState::Stored;
    record->owner = (viewer_ == Owner::Jason || viewer_ == Owner::Lucia) ? viewer_ : Owner::Shared;
    record->is_bike = listing->category == Category::Motorcycle;

    if (!SaveState()) {
        --record_count_;  // roll back the just-added record
        const ports::RefundResult refund = RefundDebit(listing->price, "RefundVehicle");
        if (refund == ports::RefundResult::Refunded) {
            const bool terminal = FinishRefundedIntent("VEHICLE", listing->model_id,
                                                       target->content_id, slot, listing->price);
            return Fail(OpStatus::PersistenceFailed,
                        terminal ? "Save failed; cash refunded."
                                 : "Save failed; cash refunded but the intent could not be cleared; "
                                   "buying is blocked.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    "Save failed and the refund could not be written; buying is blocked.");
    }

    if (services_.persistence != nullptr) services_.persistence->Remove(kIntentFileName);

    OpResult ok;
    ok.amount_charged = listing->price;
    std::snprintf(ok.message, sizeof ok.message, "%s delivered to %s (slot %d).", listing->name,
                  target->name, slot + 1);
    return ok;
}

// ---- save current vehicle --------------------------------------------------

OpResult GarageLedger::TrySaveCurrentVehicleToGarage() {
    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");

    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return Fail(OpStatus::NotInVehicle, "Vehicle service unavailable.");

    int handle = 0;
    char model[48] = {};
    bool is_bike = false;
    if (!v->TryGetCurrentPlayerVehicleInfo(&handle, model, sizeof model, &is_bike) || handle <= 0) {
        return Fail(OpStatus::NotInVehicle, "Sit inside the vehicle you want to save.");
    }
    if (active_out_handle_ != 0 && handle == active_out_handle_) {
        return Fail(OpStatus::AlreadyTracked, "This vehicle is already registered in your garage.");
    }

    ports::IModelCatalog* catalog = services_.catalog;
    if (catalog == nullptr || !catalog->Ready()) {
        return Fail(OpStatus::UnknownVehicleModel,
                    "Vehicle data missing; cannot verify this model.");
    }

    // The engine reports a 0x key; store the name when the table knows it.
    char normalized[48];
    NormalizeModelToken(catalog, model, normalized, sizeof normalized);
    Copy(model, sizeof model, normalized);

    if (!IsValidModelToken(model)) {
        return Fail(OpStatus::UnknownVehicleModel, "Could not identify this vehicle model.");
    }
    if (!ModelKnown(*catalog, model)) {
        return Fail(OpStatus::UnknownVehicleModel,
                    "This model is not in the game's vehicle table; it cannot be saved.");
    }
    // Saving the same car repeatedly must not fill every free slot with copies.
    for (int i = 0; i < record_count_; ++i) {
        if (EqualsIgnoreCase(records_[i].model_id, model)) {
            return Fail(OpStatus::AlreadyTracked, "This vehicle is already in your garage.");
        }
    }

    // Replace the engine's is_bike hint with the table's category when known:
    // the engine cannot answer it (no vehicle table on its side) and a bike
    // stored as a car breaks the slot/insurance split later.
    if (const ports::ModelEntry* entry = catalog->Find(model)) {
        is_bike = std::strstr(entry->category, "Motorcycle") != nullptr;
    }

    const GarageDef* target = nullptr;
    int slot = -1;
    bool any_owned = false;
    for (int i = 0; i < garage_count_; ++i) {
        if (!garages_[i].owned) continue;
        any_owned = true;
        const int free_slot = FindFreeSlot(garages_[i]);
        if (free_slot >= 0) {
            target = &garages_[i];
            slot = free_slot;
            break;
        }
    }
    if (target == nullptr) {
        return any_owned ? Fail(OpStatus::GarageFull, "All your garages are full.")
                         : Fail(OpStatus::NoOwnedGarage, "Buy a garage first.");
    }

    Record* record = AddRecord();
    if (record == nullptr) return Fail(OpStatus::GarageFull, "Garage ledger is full.");
    Copy(record->garage_id, sizeof record->garage_id, target->content_id);
    record->slot = slot;
    Copy(record->model_id, sizeof record->model_id, model);
    record->state = VehicleState::Stored;
    record->owner = (viewer_ == Owner::Jason || viewer_ == Owner::Lucia) ? viewer_ : Owner::Shared;
    record->is_bike = is_bike;

    if (!SaveState()) {
        --record_count_;
        return Fail(OpStatus::PersistenceFailed, "Save failed; vehicle not registered.");
    }

    OpResult ok;
    std::snprintf(ok.message, sizeof ok.message, "Saved %s to %s (slot %d).", model, target->name,
                  slot + 1);
    return ok;
}

// ---- call ------------------------------------------------------------------

OpResult GarageLedger::BeginPersonalVehicleDelivery(DeliveryPlan* out) {
    if (out == nullptr) return Fail(OpStatus::SpawnFailed, "No delivery plan.");
    *out = DeliveryPlan{};

    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");
    if (pending_delivery_token_ != 0) {
        return Fail(OpStatus::DeliveryInProgress, "A delivery is already in progress.");
    }
    if (FindOutRecord() != nullptr) {
        return Fail(OpStatus::AlreadyOut, "Your personal vehicle is already out.");
    }

    Record* chosen = nullptr;
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Stored && IsAccessible(records_[i])) {
            chosen = &records_[i];
            break;
        }
    }
    if (chosen == nullptr) return Fail(OpStatus::NothingStored, "No vehicle stored in your garages yet.");

    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return Fail(OpStatus::SpawnFailed, "Vehicle service unavailable.");

    // Two doors, told apart so the refusal names the real problem: missing data
    // (no key table) versus a missing spawn verb (engine). One message for both
    // would send the player to fix the wrong thing.
    if (services_.catalog == nullptr || !services_.catalog->Ready()) {
        return Fail(OpStatus::SpawnFailed,
                    "Delivery unavailable: Kerosene's vehicles.txt was not found "
                    "(see ViceHook.log).");
    }
    if (!ModelKnown(*services_.catalog, chosen->model_id)) {
        return Fail(OpStatus::SpawnFailed,
                    "This car's model is not in the game's vehicle table; delivery refused.");
    }
    if (!v->SupportsSpawn()) {
        return Fail(OpStatus::SpawnFailed,
                    "Delivery unavailable: this game build cannot spawn vehicles.");
    }

    ports::RoadSpawn spawn;
    if (!v->TryGetRoadSpawnNearPlayer(10.0f, 40.0f, &spawn)) {
        return Fail(OpStatus::SpawnFailed, "No clear road nearby; move to a street and retry.");
    }

    Copy(out->garage_id, sizeof out->garage_id, chosen->garage_id);
    Copy(out->model_id, sizeof out->model_id, chosen->model_id);
    out->slot = chosen->slot;
    out->spawn = spawn;
    std::uint64_t token = next_delivery_token_++;
    if (token == 0) token = next_delivery_token_++;
    if (next_delivery_token_ == 0) next_delivery_token_ = 1;
    out->token = token;
    pending_delivery_token_ = token;
    return OpResult{};
}

OpResult GarageLedger::CommitPersonalVehicleDelivery(const DeliveryPlan& plan, int handle) {
    if (plan.token == 0 || plan.token != pending_delivery_token_) {
        return Fail(OpStatus::SpawnFailed, "Delivery was cancelled or superseded.");
    }
    // The attempt is terminal from here: a failure must not leave the token
    // reserved or a retry could spawn a second car for the same record.
    pending_delivery_token_ = 0;
    if (handle <= 0) return Fail(OpStatus::SpawnFailed, "The engine returned no vehicle handle.");

    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");
    if (FindOutRecord() != nullptr) return Fail(OpStatus::AlreadyOut, "Your personal vehicle is already out.");

    Record* chosen = nullptr;
    for (int i = 0; i < record_count_; ++i) {
        if (records_[i].state == VehicleState::Stored && IsAccessible(records_[i]) &&
            records_[i].slot == plan.slot &&
            EqualsIgnoreCase(records_[i].garage_id, plan.garage_id) &&
            EqualsIgnoreCase(records_[i].model_id, plan.model_id)) {
            chosen = &records_[i];
            break;
        }
    }
    if (chosen == nullptr) {
        return Fail(OpStatus::NothingStored, "The stored vehicle changed before delivery finished.");
    }
    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return Fail(OpStatus::SpawnFailed, "Vehicle service unavailable.");
    if (services_.catalog == nullptr || !services_.catalog->Ready() ||
        !ModelKnown(*services_.catalog, chosen->model_id)) {
        return Fail(OpStatus::SpawnFailed,
                    "This car's model is not in the game's vehicle table; delivery refused.");
    }
    if (!v->IsVehicleAliveWithModel(handle, chosen->model_id)) {
        return Fail(OpStatus::SpawnFailed,
                    "The engine returned a different vehicle; delivery cancelled.");
    }

    chosen->state = VehicleState::Out;
    active_out_handle_ = handle;
    Copy(active_out_model_, sizeof active_out_model_, chosen->model_id);

    if (!SaveState()) {
        chosen->state = VehicleState::Stored;
        active_out_handle_ = 0;
        active_out_model_[0] = '\0';
        return Fail(OpStatus::PersistenceFailed, "Save failed; delivery rolled back.");
    }

    const Listing* listing = FindListing(chosen->model_id);
    OpResult ok;
    std::snprintf(ok.message, sizeof ok.message, "Mechanic delivered your %s.",
                  listing != nullptr ? listing->name : chosen->model_id);
    return ok;
}

void GarageLedger::CancelPersonalVehicleDelivery(const DeliveryPlan& plan) {
    if (plan.token != 0 && plan.token == pending_delivery_token_) pending_delivery_token_ = 0;
}

OpResult GarageLedger::TryCallPersonalVehicle() {
    DeliveryPlan plan;
    OpResult begun = BeginPersonalVehicleDelivery(&plan);
    if (!begun.ok()) return begun;

    ports::IVehicleService* v = services_.vehicle;
    int handle = 0;
    if (!v->SpawnPersonalVehicle(plan.model_id, plan.spawn, &handle) || handle <= 0) {
        CancelPersonalVehicleDelivery(plan);
        return Fail(OpStatus::SpawnFailed, "The engine refused the spawn; see ViceHook.log.");
    }

    // The engine can return a different model than the one requested (a fallback
    // or a recycled handle). Accepting it would book the wrong car as "out" and
    // leave the real one unreachable, so the delivery is cancelled instead.
    if (!v->IsVehicleAliveWithModel(handle, plan.model_id)) {
        v->DeleteEntity(handle);
        CancelPersonalVehicleDelivery(plan);
        return Fail(OpStatus::SpawnFailed,
                    "The engine returned a different vehicle; delivery cancelled.");
    }

    const OpResult committed = CommitPersonalVehicleDelivery(plan, handle);
    if (!committed.ok()) v->DeleteEntity(handle);
    return committed;
}

// ---- store -----------------------------------------------------------------

OpResult GarageLedger::TryStoreActiveVehicle() {
    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");

    Record* record = FindOutRecord();
    if (record == nullptr || active_out_handle_ == 0) {
        return Fail(OpStatus::NoVehicleOut, "No personal vehicle is out. Call it first.");
    }

    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return Fail(OpStatus::NotNearGarage, "Vehicle service unavailable.");

    // A dead or recycled handle may now name another car. Refuse before reading
    // its position or committing; release only our slot, never the entity.
    if (!v->IsVehicleAliveWithModel(active_out_handle_, record->model_id)) {
        v->ReleaseHandleSlot(active_out_handle_);
        return Fail(OpStatus::VehicleGone, "Your personal vehicle is no longer in the world.");
    }

    if (v->IsPlayerOccupyingVehicle(active_out_handle_)) {
        return Fail(OpStatus::PlayerInsideVehicle, "Step out of the vehicle first, then store it.");
    }

    float x = 0, y = 0, z = 0;
    if (!v->GetVehiclePosition(active_out_handle_, &x, &y, &z)) {
        return Fail(OpStatus::NotNearGarage, "Cannot read the vehicle position.");
    }

    const GarageDef* near = nullptr;
    for (int i = 0; i < garage_count_; ++i) {
        if (!garages_[i].owned) continue;
        const float dx = x - garages_[i].x;
        const float dy = y - garages_[i].y;
        const float dz = z - garages_[i].z;
        const float r = garages_[i].radius;
        // Horizontal always. Vertical only when the data measured it: the
        // source's z=0 means "find the ground", and treating that as a height
        // rejects a car parked on a slope above the marker.
        const float vertical = garages_[i].height_known ? dz * dz : 0.0f;
        if (dx * dx + dy * dy + vertical <= r * r) {
            near = &garages_[i];
            break;
        }
    }
    if (near == nullptr) {
        return Fail(OpStatus::NotNearGarage, "Drive the vehicle to one of your garages, then store it.");
    }

    const int previous_handle = active_out_handle_;
    char previous_model[48];
    Copy(previous_model, sizeof previous_model, active_out_model_);

    record->state = VehicleState::Stored;
    active_out_handle_ = 0;
    active_out_model_[0] = '\0';

    if (!SaveState()) {
        record->state = VehicleState::Out;
        active_out_handle_ = previous_handle;
        Copy(active_out_model_, sizeof active_out_model_, previous_model);
        return Fail(OpStatus::PersistenceFailed, "Save failed; store rolled back.");
    }

    // Only after the ledger commits: delete the world entity so a stored car
    // cannot remain in the world and be duplicated alongside its garage record.
    v->DeleteEntity(previous_handle);

    OpResult ok;
    std::snprintf(ok.message, sizeof ok.message, "Stored at %s.", near->name);
    return ok;
}

// ---- insurance -------------------------------------------------------------

OpResult GarageLedger::TryPayInsuranceClaim() {
    ports::IPlayerService* p = services_.player;
    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, "Blocked in an Online session.");
    if (garage_count_ == 0) {
        return Fail(OpStatus::LocationDataMissing,
                    "Property data is missing or invalid; garages are disabled (see ViceHook.log).");
    }
    if (ledger_corrupt_) return Fail(OpStatus::LedgerCorrupt, "Garage ledger is unreadable; refusing to touch it.");

    Record* record = FindDestroyedForViewer();
    if (record == nullptr) return Fail(OpStatus::VehicleNotDestroyed, "No destroyed vehicle to claim.");

    const Listing* listing = FindListing(record->model_id);
    const int fee = listing != nullptr ? InsuranceFeeFor(listing->price) : kMinInsuranceFee;

    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) return Fail(OpStatus::InsufficientFunds, "No wallet available.");
    if (economy->Cash() < fee) {
        return Fail(OpStatus::InsufficientFunds, "Not enough cash for the insurance claim.");
    }
    if (!economy->TrySpend(fee, "InsuranceClaim")) {
        return Fail(OpStatus::PersistenceFailed,
                    "Wallet could not be saved; the claim was not paid.");
    }

    record->state = VehicleState::Stored;
    if (!SaveState()) {
        record->state = VehicleState::Destroyed;
        const ports::RefundResult refund = RefundDebit(fee, "RefundClaim");
        if (refund == ports::RefundResult::Refunded) {
            return Fail(OpStatus::PersistenceFailed, "Save failed; claim fee refunded.");
        }
        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    "Save failed and the claim fee could not be refunded; buying is blocked.");
    }

    OpResult ok;
    ok.amount_charged = fee;
    std::snprintf(ok.message, sizeof ok.message, "Insurance paid ($%d). Your %s is back.", fee,
                  listing != nullptr ? listing->name : record->model_id);
    return ok;
}

// ---- tick ------------------------------------------------------------------

void GarageLedger::SlowTick(int /*game_time_ms*/) {
    ports::IPlayerService* p = services_.player;

    // Online: drop the runtime handle without deleting anything, and leave the
    // ledger's Out record alone; it normalises on the next offline tick.
    if (p != nullptr && p->IsOnlineSession()) {
        if (active_out_handle_ != 0 && services_.vehicle != nullptr) {
            services_.vehicle->ReleaseHandleSlot(active_out_handle_);
        }
        active_out_handle_ = 0;
        active_out_model_[0] = '\0';
        return;
    }
    if (ledger_corrupt_) return;

    Record* out = FindOutRecord();
    if (out == nullptr) return;

    // An Out record with no live handle is a restart or an Online transition.
    // Normalise it to Stored and never charge for it. If the write fails, put
    // the record back: memory must not say Stored while disk says Out.
    if (active_out_handle_ == 0) {
        out->state = VehicleState::Stored;
        if (!SaveState()) {
            out->state = VehicleState::Out;
            return;
        }
        return;
    }

    ports::IVehicleService* v = services_.vehicle;
    if (v == nullptr) return;

    if (!v->IsVehicleAliveWithModel(active_out_handle_, out->model_id)) {
        const char* model = out->model_id;
        char keep[48];
        Copy(keep, sizeof keep, model);

        out->state = VehicleState::Destroyed;
        const int released = active_out_handle_;
        active_out_handle_ = 0;
        active_out_model_[0] = '\0';

        if (!SaveState()) {
            out->state = VehicleState::Out;
            active_out_handle_ = released;
            Copy(active_out_model_, sizeof active_out_model_, keep);
            return;
        }
        // Detection only frees our slot. The handle is stale and may now point
        // at an unrelated recycled vehicle, so never call an entity verb on it.
        v->ReleaseHandleSlot(released);
    }
}

// ---- persistence -----------------------------------------------------------

bool GarageLedger::Serialize(char* out, std::size_t capacity, std::size_t* written) const {
    if (out == nullptr || capacity == 0) return false;

    std::size_t used = 0;
    const int n = std::snprintf(out, capacity, "%s\nSLOT=%s\n", kSchema, "addon_default");
    if (n <= 0 || static_cast<std::size_t>(n) >= capacity) return false;
    used = static_cast<std::size_t>(n);

    int body = 1;  // the SLOT line counts as a body line

    for (int i = 0; i < garage_count_; ++i) {
        if (!garages_[i].owned) continue;
        const int m = std::snprintf(out + used, capacity - used, "GARAGE=%s\n", garages_[i].content_id);
        if (m <= 0 || used + static_cast<std::size_t>(m) >= capacity) return false;
        used += static_cast<std::size_t>(m);
        ++body;
    }

    for (int i = 0; i < record_count_; ++i) {
        const Record& r = records_[i];
        const int m = std::snprintf(out + used, capacity - used, "VEH=%s|%d|%s|%s|%s|%d\n", r.garage_id,
                                    r.slot, r.model_id, StateName(r.state), OwnerName(r.owner),
                                    r.is_bike ? 1 : 0);
        if (m <= 0 || used + static_cast<std::size_t>(m) >= capacity) return false;
        used += static_cast<std::size_t>(m);
        ++body;
    }

    const int tail = std::snprintf(out + used, capacity - used, "RECORD_COUNT=%d\nEND_OF_FILE\n", body);
    if (tail <= 0 || used + static_cast<std::size_t>(tail) >= capacity) return false;
    used += static_cast<std::size_t>(tail);

    if (written != nullptr) *written = used;
    return true;
}

bool GarageLedger::Parse(const char* text, std::size_t bytes, char (*rejected)[96],
                         int* rejected_count) {
    if (text == nullptr || bytes == 0) return false;
    if (rejected_count != nullptr) *rejected_count = 0;

    // Split into lines without allocating.
    constexpr int kMaxLines = 160;
    const char* line_start[kMaxLines];
    std::size_t line_len[kMaxLines];
    int line_count = 0;

    std::size_t i = 0;
    while (i < bytes && line_count < kMaxLines) {
        std::size_t start = i;
        while (i < bytes && text[i] != '\n' && text[i] != '\r') ++i;
        const std::size_t len = i - start;
        if (len > 0) {
            line_start[line_count] = text + start;
            line_len[line_count] = len;
            ++line_count;
        }
        while (i < bytes && (text[i] == '\n' || text[i] == '\r')) ++i;
    }

    // Hit the line cap with bytes still unread: refuse rather than parse a
    // prefix and call the rest of the file corrupt.
    if (i < bytes) return false;

    if (line_count < 3) return false;
    // Schema 2 is the format before quarantine existed; it is identical on
    // disk, so an older save loads rather than reading as corrupt.
    const bool schema_ok = line_len[0] == 15 &&
                           (std::memcmp(line_start[0], "GARAGE_SCHEMA=2", 15) == 0 ||
                            std::memcmp(line_start[0], "GARAGE_SCHEMA=3", 15) == 0);
    if (!schema_ok) return false;
    const char* last = line_start[line_count - 1];
    if (line_len[line_count - 1] != 11 || std::memcmp(last, "END_OF_FILE", 11) != 0) return false;

    const char* count_line = line_start[line_count - 2];
    if (line_len[line_count - 2] < 13 || std::memcmp(count_line, "RECORD_COUNT=", 13) != 0) return false;
    int declared = 0;
    for (std::size_t k = 13; k < line_len[line_count - 2]; ++k) {
        const char c = count_line[k];
        if (c < '0' || c > '9') return false;
        declared = declared * 10 + (c - '0');
        if (declared > 10000) return false;
    }

    const int body = line_count - 3;
    if (body != declared) return false;

    // Parse into a scratch copy so a failure cannot half-apply.
    GarageDef garages[kMaxGarages];
    int garage_n = garage_count_;
    for (int g = 0; g < garage_count_; ++g) garages[g] = garages_[g];

    Record records[kMaxRecords];
    int record_n = 0;

    for (int k = 1; k <= body; ++k) {
        const char* line = line_start[k];
        const std::size_t len = line_len[k];

        // One unknown id must not cost the player every other car. The line is
        // set aside in garage.rejected and the rest of the ledger loads.
        auto quarantine = [&](const char* rejected_line, std::size_t rejected_len) {
            if (rejected == nullptr || rejected_count == nullptr) return;
            if (*rejected_count >= 8) return;
            const std::size_t copy = rejected_len < 95 ? rejected_len : 95;
            std::memcpy(rejected[*rejected_count], rejected_line, copy);
            rejected[*rejected_count][copy] = '\0';
            ++*rejected_count;
        };

        if (len > 5 && std::memcmp(line, "SLOT=", 5) == 0) {
            // One slot fingerprint is all this addon has; accept and move on.
            continue;
        }
        if (len > 7 && std::memcmp(line, "GARAGE=", 7) == 0) {
            char id[48];
            const std::size_t copy = (len - 7) < sizeof id - 1 ? (len - 7) : sizeof id - 1;
            std::memcpy(id, line + 7, copy);
            id[copy] = '\0';
            bool found = false;
            for (int g = 0; g < garage_n; ++g) {
                if (EqualsIgnoreCase(garages[g].content_id, id)) {
                    garages[g].owned = true;
                    found = true;
                    break;
                }
            }
            if (!found) quarantine(line, len);
            continue;
        }
        if (len > 4 && std::memcmp(line, "VEH=", 4) == 0) {
            if (record_n >= kMaxRecords) return false;
            // garage|slot|model|state|owner|bike
            char parts[6][64];
            if (!SplitVehicleFields(line + 4, len - 4, parts)) return false;

            Record r;
            Copy(r.garage_id, sizeof r.garage_id, parts[0]);
            Copy(r.model_id, sizeof r.model_id, parts[2]);

            if (parts[0][0] == '\0' || parts[2][0] == '\0') return false;
            if (!IsValidModelToken(parts[2])) return false;

            const GarageDef* g = nullptr;
            for (int gi = 0; gi < garage_n; ++gi) {
                if (EqualsIgnoreCase(garages[gi].content_id, parts[0])) g = &garages[gi];
            }
            if (g == nullptr) {
                quarantine(line, len);
                continue;
            }

            int slot = 0;
            if (!ParseSlotText(parts[1], &slot)) return false;
            if (slot < 0 || slot >= g->slots) return false;
            r.slot = slot;

            if (!ParseState(parts[3], &r.state)) return false;
            if (!ParseOwner(parts[4], &r.owner)) return false;
            if (parts[5][0] == '1' && parts[5][1] == '\0') {
                r.is_bike = true;
            } else if (parts[5][0] == '0' && parts[5][1] == '\0') {
                r.is_bike = false;
            } else {
                return false;
            }

            // No duplicate (garage, slot).
            for (int q = 0; q < record_n; ++q) {
                if (records[q].slot == r.slot && EqualsIgnoreCase(records[q].garage_id, r.garage_id)) {
                    return false;
                }
            }
            records[record_n++] = r;
            continue;
        }
        return false;  // unknown line kind
    }

    // At most one Out.
    int out_count = 0;
    for (int q = 0; q < record_n; ++q) {
        if (records[q].state == VehicleState::Out) ++out_count;
    }
    if (out_count > 1) return false;

    // Commit.
    for (int g = 0; g < garage_n; ++g) garages_[g] = garages[g];
    record_count_ = record_n;
    for (int q = 0; q < record_n; ++q) records_[q] = records[q];
    quarantined_count_ = rejected_count != nullptr ? *rejected_count : 0;

    // An Out record with no live handle cannot be out after a restart.
    for (int q = 0; q < record_n; ++q) {
        if (records_[q].state == VehicleState::Out) records_[q].state = VehicleState::Stored;
    }
    active_out_handle_ = 0;
    active_out_model_[0] = '\0';
    return true;
}

bool GarageLedger::SaveState() {
    if (ledger_corrupt_) return false;
    ports::IPersistence* store = services_.persistence;
    if (store == nullptr) return false;

    char text[16 * 1024];
    std::size_t written = 0;
    if (!Serialize(text, sizeof text, &written)) return false;
    return store->Write(kFileName, text, written);
}

ports::RefundResult GarageLedger::RefundDebit(int amount, const char* reason) {
    if (services_.economy == nullptr) return ports::RefundResult::Refused;
    return services_.economy->Refund(amount, reason);
}

bool GarageLedger::FinishRefundedIntent(const char* op, const char* item, const char* garage_id,
                                        int slot, int price) {
    ports::IPersistence* store = services_.persistence;
    if (store == nullptr) {
        purchases_blocked_ = true;
        Copy(load_detail_, sizeof load_detail_, "refunded intent has no persistence");
        return false;
    }
    // Terminal marker first: if the delete fails, the next launch reads
    // REFUNDED and must not credit the same debit a second time.
    const bool marked = WritePurchaseIntent(op, item, garage_id, slot, price, "REFUNDED");
    const bool removed = store->Remove(kIntentFileName);
    if (marked || removed) return true;
    purchases_blocked_ = true;
    Copy(load_detail_, sizeof load_detail_, "refunded intent could not be cleared");
    return false;
}

bool GarageLedger::WritePurchaseIntent(const char* op, const char* item, const char* garage_id,
                                       int slot, int price, const char* state) {
    ports::IPersistence* store = services_.persistence;
    if (store == nullptr || op == nullptr || item == nullptr) return false;

    char text[256];
    const int n = std::snprintf(text, sizeof text,
                                "PURCHASE_SCHEMA=1\nSTATE=%s\nOP=%s\nITEM=%s\nGARAGE=%s\nSLOT=%d\n"
                                "PRICE=%d\n",
                                state != nullptr ? state : "PENDING", op, item,
                                garage_id != nullptr ? garage_id : "", slot, price);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return false;
    return store->Write(kIntentFileName, text, static_cast<std::size_t>(n));
}

void GarageLedger::ReplayPurchaseIntent() {
    ports::IPersistence* store = services_.persistence;
    if (store == nullptr) return;

    char text[256];
    std::size_t read = 0;
    bool from_backup = false;
    if (store->Read(kIntentFileName, text, sizeof text - 1, &read, &from_backup) !=
            ports::ReadStatus::Ok ||
        read == 0) {
        return;
    }
    // A .bak is a previous version of some intent, never the current one. Only
    // the primary may authorise a refund.
    if (from_backup) return;
    text[read] = '\0';

    char state[16] = {};
    char op[16] = {};
    char item[48] = {};
    char garage_id[48] = {};
    int slot = -1;
    int price = 0;
    const char* cursor = text;
    while (cursor != nullptr && *cursor != '\0') {
        const char* line_end = std::strchr(cursor, '\n');
        const std::size_t len = line_end != nullptr ? static_cast<std::size_t>(line_end - cursor)
                                                    : std::strlen(cursor);
        auto value_after = [&](const char* prefix) -> const char* {
            const std::size_t prefix_len = std::strlen(prefix);
            if (len <= prefix_len || std::memcmp(cursor, prefix, prefix_len) != 0) return nullptr;
            return cursor + prefix_len;
        };
        auto copy_value = [&](const char* prefix, char* out, std::size_t capacity) {
            const char* value = value_after(prefix);
            if (value == nullptr) return;
            const std::size_t value_len = len - std::strlen(prefix);
            const std::size_t take = value_len < capacity - 1 ? value_len : capacity - 1;
            std::memcpy(out, value, take);
            out[take] = '\0';
        };
        copy_value("STATE=", state, sizeof state);
        copy_value("OP=", op, sizeof op);
        copy_value("ITEM=", item, sizeof item);
        copy_value("GARAGE=", garage_id, sizeof garage_id);
        if (value_after("SLOT=") != nullptr) slot = std::atoi(value_after("SLOT="));
        if (value_after("PRICE=") != nullptr) price = std::atoi(value_after("PRICE="));

        cursor = line_end != nullptr ? line_end + 1 : nullptr;
    }

    // A REFUNDED record is terminal: cleanup may fail, but no later launch may
    // hold or credit the same debit again.
    if (std::strcmp(state, "REFUNDED") == 0) {
        store->Remove(kIntentFileName);
        return;
    }
    // PENDING means the debit never landed. Delete the record; refund nothing.
    if (std::strcmp(state, "DEBITED") != 0) {
        store->Remove(kIntentFileName);
        return;
    }

    bool completed = false;
    if (std::strcmp(op, "GARAGE") == 0) {
        completed = IsGarageOwned(item);
    } else if (std::strcmp(op, "VEHICLE") == 0) {
        for (int i = 0; i < record_count_; ++i) {
            if (records_[i].slot == slot && EqualsIgnoreCase(records_[i].garage_id, garage_id) &&
                EqualsIgnoreCase(records_[i].model_id, item)) {
                completed = true;
                break;
            }
        }
    } else {
        // An intent this build cannot read must not be refunded blindly.
        purchases_blocked_ = true;
        Copy(load_detail_, sizeof load_detail_, "unreadable purchase intent");
        return;
    }

    if (completed) {
        // The purchase landed; only the delete was lost.
        store->Remove(kIntentFileName);
        return;
    }

    if (price <= 0) {
        store->Remove(kIntentFileName);  // nothing to refund
        return;
    }

    const ports::RefundResult refund = RefundDebit(price, "RefundInterruptedPurchase");
    if (refund == ports::RefundResult::Refunded) {
        (void)FinishRefundedIntent(op, item, garage_id, slot, price);
        return;
    }
    purchases_blocked_ = true;
    Copy(load_detail_, sizeof load_detail_, "purchase refund could not be written");
}

bool GarageLedger::SaveRejected(const char (*rejected)[96], int rejected_count) {
    ports::IPersistence* store = services_.persistence;
    if (store == nullptr) return false;
    if (rejected_count <= 0) {
        store->Remove(kRejectedFileName);
        return true;
    }

    char text[1024];
    int used = std::snprintf(text, sizeof text, "GARAGE_REJECTED_SCHEMA=1\n");
    if (used <= 0 || static_cast<std::size_t>(used) >= sizeof text) return false;
    for (int i = 0; i < rejected_count; ++i) {
        const int n = std::snprintf(text + used, sizeof text - static_cast<std::size_t>(used), "%s\n",
                                    rejected[i]);
        if (n <= 0 || static_cast<std::size_t>(used + n) >= sizeof text) break;
        used += n;
    }
    return store->Write(kRejectedFileName, text, static_cast<std::size_t>(used));
}

LoadOutcome GarageLedger::LoadState() {
    ledger_corrupt_ = false;
    purchases_blocked_ = false;
    quarantined_count_ = 0;
    load_detail_[0] = '\0';
    last_load_ = LoadOutcome::Unavailable;
    // A load replaces the record table; any staged delivery from the previous
    // table must not be able to commit against numbers with the same names.
    pending_delivery_token_ = 0;

    ports::IPersistence* store = services_.persistence;
    if (store == nullptr) {
        Copy(load_detail_, sizeof load_detail_, "no save folder");
        return last_load_;
    }

    char text[16 * 1024];
    std::size_t read = 0;
    bool from_backup = false;
    const ports::ReadStatus status =
        store->Read(kFileName, text, sizeof text - 1, &read, &from_backup);

    if (status == ports::ReadStatus::Absent) {
        // No file is a fresh start. A purchase intent may still be waiting from
        // a crash before the first ledger write.
        last_load_ = LoadOutcome::Fresh;
        ReplayPurchaseIntent();
        return last_load_;
    }

    if (status == ports::ReadStatus::Ok && read > 0) {
        text[read] = '\0';
        char rejected[8][96] = {};
        int rejected_count = 0;
        if (Parse(text, read, rejected, &rejected_count)) {
            SaveRejected(rejected, rejected_count);
            last_load_ = from_backup ? LoadOutcome::Recovered : LoadOutcome::Loaded;
            if (from_backup) {
                // The bad primary must go, or the next write copies it over the
                // backup that just saved the player's garage. A failed delete
                // leaves the poison in place, so refuse rather than continue.
                if (!store->Remove(kFileName)) {
                    ledger_corrupt_ = true;
                    last_load_ = LoadOutcome::Blocked;
                    Copy(load_detail_, sizeof load_detail_,
                         "could not discard the recovered primary");
                    return last_load_;
                }
            }
            ReplayPurchaseIntent();
            return last_load_;
        }
    }

    // The primary read but did not parse. A crash-truncated write leaves a
    // valid-looking prefix, so this is not corruption until the backup also
    // fails.
    if (!from_backup) {
        std::size_t backup_read = 0;
        if (store->ReadBackup(kFileName, text, sizeof text - 1, &backup_read) ==
                ports::ReadStatus::Ok &&
            backup_read > 0) {
            text[backup_read] = '\0';
            char rejected[8][96] = {};
            int rejected_count = 0;
            if (Parse(text, backup_read, rejected, &rejected_count)) {
                SaveRejected(rejected, rejected_count);
                if (!store->Remove(kFileName)) {
                    ledger_corrupt_ = true;
                    last_load_ = LoadOutcome::Blocked;
                    Copy(load_detail_, sizeof load_detail_,
                         "could not discard the corrupt primary");
                    return last_load_;
                }
                last_load_ = LoadOutcome::Recovered;
                ReplayPurchaseIntent();
                return last_load_;
            }
        }
    }

    // A file exists that neither copy can be read from. Never overwrite it.
    ledger_corrupt_ = true;
    last_load_ = LoadOutcome::Blocked;
    if (status == ports::ReadStatus::TooLarge) {
        Copy(load_detail_, sizeof load_detail_, "ledger too large to read whole");
    } else if (status == ports::ReadStatus::Unreadable) {
        Copy(load_detail_, sizeof load_detail_, "ledger unreadable");
    } else {
        Copy(load_detail_, sizeof load_detail_, "ledger and backup both unparseable");
    }
    return last_load_;
}

}  // namespace gta6::features
