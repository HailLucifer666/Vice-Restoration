#pragma once
// ---------------------------------------------------------------------------
// Garages, personal vehicle, mechanic, insurance — the ledger half of
// Economy/PersonalVehicleGarageEngine.cs.
//
// C# tests answered: 139-156, 164-169 (the state machine and persistence parts).
//
// What is here is pure logic: records, slots, ownership, insurance maths,
// purchase/claim transactions and a strict on-disk schema. What is NOT here is
// the spawn and cleanup side, which needs verbs this game build does not have
// confirmed (see game::NativeGaps) and is left behind ports::IVehicleService.
//
// Ledger invariants, all enforced on load:
//   * at most one record is Out
//   * no two records share (garage, slot)
//   * a record in any state occupies its slot
//   * an unparseable or mismatched ledger is never overwritten
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

#include "ports/services.h"

namespace gta6::features {

enum class VehicleState : int { Stored = 0, Out = 1, Destroyed = 2 };
enum class Owner : int { Unknown = 0, Jason = 1, Lucia = 2, Shared = 4 };
enum class Category : int { Standard = 0, Supercar = 1, Sports = 2, Motorcycle = 3, Classic = 4 };

// What startup found on disk. The page and the log both name this, so a player
// whose garage came back from .bak can tell that from a clean load.
enum class LoadOutcome : int {
    Unavailable = 0,  // no persistence service: nothing can be read or written
    Fresh = 1,        // no file: first launch
    Loaded = 2,       // primary parsed
    Recovered = 3,    // primary unusable, backup parsed
    Blocked = 4,      // a file exists but neither copy parses: never overwrite
};

inline const char* LoadOutcomeName(LoadOutcome outcome) {
    switch (outcome) {
        case LoadOutcome::Unavailable: return "unavailable (no save folder)";
        case LoadOutcome::Fresh: return "fresh";
        case LoadOutcome::Loaded: return "loaded";
        case LoadOutcome::Recovered: return "recovered from backup";
        case LoadOutcome::Blocked: return "BLOCKED";
    }
    return "?";
}

// Mirrors the C# GarageOpStatus numbering so the two suites can be read together.
enum class OpStatus : int {
    Succeeded = 0,
    BlockedInOnline = 1,
    LedgerCorrupt = 2,
    UnknownVehicleModel = 3,
    NoOwnedGarage = 4,
    GarageFull = 5,
    InsufficientFunds = 6,
    PersistenceFailed = 7,
    NoVehicleOut = 8,
    AlreadyOut = 9,
    PlayerInsideVehicle = 10,
    NotNearGarage = 11,
    SpawnFailed = 12,
    VehicleNotDestroyed = 14,
    NothingStored = 15,
    UnknownLocation = 16,
    NotInVehicle = 17,
    AlreadyTracked = 18,
    UnknownGarage = 19,
    // The property table is missing or malformed. Distinct from UnknownGarage:
    // this is "the addon has no data", not "that id is not one of ours".
    LocationDataMissing = 20,
    // A worker is already loading/spawning a car or a staged result is in flight.
    DeliveryInProgress = 21,
    // The tracked vehicle handle no longer names the stored model (dead or
    // recycled); the caller must not read its position or commit a store.
    VehicleGone = 22,
};

struct OpResult {
    OpStatus status = OpStatus::Succeeded;
    int amount_charged = 0;
    char message[192] = {};

    bool ok() const { return status == OpStatus::Succeeded; }
};

// A delivery split across the UI and worker fibers. The UI prepares the plan
// and reserves its own record identity; the worker only waits/spawns; the UI
// commits the plan when the result comes back. The token makes a stale result
// from a cancelled, superseded, reloaded or re-initialised session harmless.
struct DeliveryPlan {
    char garage_id[48] = {};
    char model_id[48] = {};
    int slot = -1;
    ports::RoadSpawn spawn{};
    std::uint64_t token = 0;
};

struct GarageDef {
    char content_id[48] = {};
    char name[48] = {};
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float radius = 40.0f;
    int slots = 4;
    bool owned = false;
    int price = 0;
    // False when the data says z=0 means "find the ground". The vertical
    // distance is then unknown, and applying it would reject valid parking.
    bool height_known = true;
};

struct Listing {
    char model_id[48] = {};
    char name[64] = {};
    int price = 0;
    Category category = Category::Standard;
};

struct Record {
    char garage_id[48] = {};
    int slot = 0;
    char model_id[48] = {};
    VehicleState state = VehicleState::Stored;
    Owner owner = Owner::Shared;
    bool is_bike = false;
};

class GarageLedger {
public:
    static constexpr int kMinInsuranceFee = 500;
    static constexpr int kMaxRecords = 64;
    static constexpr int kMaxGarages = 8;
    static constexpr int kMaxListings = 64;
    // One token rule for every stored model field: a 48-byte record can hold 47
    // characters plus NUL. Saving 64 characters used to truncate silently.
    static constexpr std::size_t kMaxModelToken = sizeof(Record::model_id) - 1;
    // Must equal data::kMaxSlots: a CSV row the parser accepts and this refuses
    // would register nothing and blame the row.
    static constexpr int kMaxGarageSlots = 20;

    explicit GarageLedger(ports::Services services) : services_(services) {}

    // ---- registration ------------------------------------------------------
    // Returns false (and registers nothing) on an invalid or duplicate id.
    bool RegisterGarage(const char* content_id, const char* name, float x, float y, float z,
                        float radius, int slots, int price, bool height_known = true);
    bool RegisterVehicleModel(const char* model_id, const char* name, int price, Category category);
    int GarageCount() const { return garage_count_; }
    const GarageDef* GarageAt(int index) const;
    const GarageDef* FindGarage(const char* content_id) const;

    int ListingCount() const { return listing_count_; }
    const Listing* ListingAt(int index) const;
    const Listing* FindListing(const char* model_id) const;

    // True when a delivery can be attempted at all: the model table loaded and
    // the vehicle service can spawn. Both halves are required — a key without a
    // spawn verb, or a spawn verb without a key, is the same dead end with a
    // different excuse, so the menu asks one question instead of two.
    bool DeliverySupported() const;

    // ---- ownership ---------------------------------------------------------
    OpResult TryBuyGarage(const char* content_id);
    bool IsGarageOwned(const char* content_id) const;

    // ---- operations --------------------------------------------------------
    OpResult TryBuyVehicle(const char* model_id);
    OpResult TrySaveCurrentVehicleToGarage();
    OpResult TryCallPersonalVehicle();
    OpResult TryStoreActiveVehicle();
    OpResult TryPayInsuranceClaim();

    // Worker/UI split used by the delivery job (added 2026-12-15 after the
    // re-init race audit). Begin validates and reserves the exact garage/slot
    // on the UI fiber; the worker only spawns; Commit applies the result on the
    // UI fiber if the reservation is still current.
    OpResult BeginPersonalVehicleDelivery(DeliveryPlan* out);
    OpResult CommitPersonalVehicleDelivery(const DeliveryPlan& plan, int handle);
    void CancelPersonalVehicleDelivery(const DeliveryPlan& plan);
    bool DeliveryPending() const { return pending_delivery_token_ != 0; }

    // Advances the personal-vehicle reconciliation. Idempotent.
    void SlowTick(int game_time_ms);

    // 10% of price, integer truncation, floored at $500. Negative price -> 500.
    static int InsuranceFeeFor(int price);

    // Slot text as written by Serialize: digits only, bounded before it can
    // overflow. Public so the bound itself can be tested; the ledger parser is
    // the only production caller.
    static bool ParseSlotText(const char* text, int* out);

    // Six '|'-separated VEH fields as Serialize writes them, each bounded at 62
    // characters. Fails instead of writing past a row; the write guard runs per
    // character, not only at the delimiter, because a long field used to reach
    // `parts[5][64]` before its delimiter was seen. Public so the bound can be
    // tested with guards around the buffer; the parser is the only caller.
    static bool SplitVehicleFields(const char* line, std::size_t len, char (*parts)[64]);

    // ---- state -------------------------------------------------------------
    int RecordCount() const { return record_count_; }
    const Record* RecordAt(int index) const;
    int StoredCount(Owner viewer, bool share_across_characters) const;
    int DestroyedCount() const;
    int PendingClaimFee() const;
    bool HasActiveOut() const { return active_out_handle_ != 0; }
    int ActiveOutHandle() const { return active_out_handle_; }
    bool LedgerCorrupt() const { return ledger_corrupt_; }
    void SetViewer(Owner owner, bool share_across_characters);

    // ---- persistence -------------------------------------------------------
    static constexpr const char* kFileName = "garage.dat";
    static constexpr const char* kSchema = "GARAGE_SCHEMA=3";
    static constexpr const char* kIntentFileName = "purchase.intent";
    static constexpr const char* kRejectedFileName = "garage.rejected";

    bool SaveState();
    // Reads the ledger at startup. A parse failure retries the .bak the previous
    // write left behind; only both failing latches corrupt. Never returns a
    // bare bool, because "fresh" and "unreadable" need different messages.
    LoadOutcome LoadState();
    LoadOutcome LastLoad() const { return last_load_; }
    const char* LastLoadDetail() const { return load_detail_; }
    int QuarantinedCount() const { return quarantined_count_; }
    // Set when a purchase intent could not be refunded. Buying stays blocked
    // until a later launch can finish the refund.
    bool PurchasesBlocked() const { return purchases_blocked_; }
    bool corrupt() const { return ledger_corrupt_; }

    // In-memory only, for tests that want a clean slate.
    void ClearRecords();

private:
    OpResult Fail(OpStatus status, const char* message);
    Record* FindOutRecord();
    Record* FindDestroyedForViewer();
    bool IsAccessible(const Record& record) const;
    int FindFreeSlot(const GarageDef& garage) const;
    Record* AddRecord();
    bool Serialize(char* out, std::size_t capacity, std::size_t* written) const;
    bool Parse(const char* text, std::size_t bytes, char (*rejected)[96], int* rejected_count);

    // The purchase intent closes the crash window between the wallet debit and
    // the ledger commit. Idempotent by construction: it is deleted only when
    // the thing it describes is on disk.
    // Two-phase on purpose: PENDING is written before the debit, DEBITED only
    // after TrySpend returned true. Replay refunds DEBITED records only, so a
    // crash before the debit (or a failed spend whose delete failed) cannot
    // create money.
    //
    // The opposite window remains and is the chosen trade: a crash after the
    // durable wallet write but before the DEBITED rewrite loses that charge.
    // Losing a narrowly-windowed debit is better than minting money, and the
    // first acceptance run uses disposable data. A record with no STATE line
    // (an older format) is treated as PENDING and dropped without a refund.
    bool WritePurchaseIntent(const char* op, const char* item, const char* garage_id, int slot,
                             int price, const char* state);
    void ReplayPurchaseIntent();
    bool SaveRejected(const char (*rejected)[96], int rejected_count);
    ports::RefundResult RefundDebit(int amount, const char* reason);
    // After a successful refund, make the intent terminal even if Remove fails.
    // Returns false and blocks further buying when neither terminal write nor
    // delete can reach disk.
    bool FinishRefundedIntent(const char* op, const char* item, const char* garage_id, int slot,
                              int price);

    ports::Services services_{};
    GarageDef garages_[kMaxGarages]{};
    int garage_count_ = 0;
    Listing listings_[kMaxListings]{};
    int listing_count_ = 0;
    Record records_[kMaxRecords]{};
    int record_count_ = 0;

    int active_out_handle_ = 0;
    char active_out_model_[48] = {};
    Owner viewer_ = Owner::Unknown;
    bool share_across_characters_ = false;
    bool ledger_corrupt_ = false;

    // Delivery cancellation/token state. Tokens never repeat within one ledger
    // instance; LoadState/ClearRecords drop any pending token.
    std::uint64_t next_delivery_token_ = 1;
    std::uint64_t pending_delivery_token_ = 0;

    LoadOutcome last_load_ = LoadOutcome::Fresh;
    char load_detail_[64] = {};
    int quarantined_count_ = 0;
    bool purchases_blocked_ = false;
};

}  // namespace gta6::features
