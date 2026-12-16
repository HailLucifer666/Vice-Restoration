#pragma once
// ---------------------------------------------------------------------------
// The Kerosene page layout.
//
// Kept apart from src/features so the behaviour can be tested without any
// Kerosene, and the menu can be re-laid out without touching behaviour.
// ---------------------------------------------------------------------------

#include "features/restoration.h"
#include "kerosene/api.h"

namespace gta6::kerosene {

class DeliveryCoordinator;

// What every row callback receives. Owned by the caller (the addon, or a test),
// so nothing here has to live in a global and tests can build several pages.
struct PageContext {
    features::Restoration* restoration = nullptr;
    const Api* api = nullptr;
    // Owner-managed delivery pipeline; null in tests that build a page alone.
    DeliveryCoordinator* delivery = nullptr;

    // Kerosene may hold label and option pointers across frames, so the page
    // owns every string it hands over. This struct is owned by Instance, so
    // TearDown clears them; nothing here may outlive its instance. The old code
    // used file-static arrays, which two instances overwrote for each other.
    char garage_labels[features::GarageLedger::kMaxGarages][96] = {};
    struct GarageButton {
        PageContext* page = nullptr;
        int index = -1;
    };
    GarageButton garage_buttons[features::GarageLedger::kMaxGarages] = {};
    const char* vehicle_options[features::GarageLedger::kMaxListings] = {};
    char vehicle_labels[features::GarageLedger::kMaxListings][96] = {};
    uint32_t vehicle_count = 0;
    const char* ticker_options[features::Stocks::kMaxTickers] = {};
    uint32_t ticker_count = 0;
};

// Handles for the rows we may want to change later.
struct PageHandles {
    KeroMenu root = 0;
    KeroItem info_status = 0;
    KeroItem toggle_master = 0;
    KeroItem toggle_car_theft = 0;
    KeroItem toggle_wanted = 0;
    KeroItem toggle_arsenal = 0;
    KeroItem action_grant_arsenal = 0;
    KeroItem action_bribe = 0;
    KeroItem info_garage = 0;
    KeroItem action_buy_garage[features::GarageLedger::kMaxGarages] = {};
    KeroItem list_vehicle = 0;
    KeroItem action_call_vehicle = 0;
    KeroItem action_store_vehicle = 0;
    KeroItem action_save_vehicle = 0;
    KeroItem action_claim = 0;
    KeroItem info_blackjack = 0;
    KeroItem info_stocks = 0;
    KeroItem list_stock = 0;
    KeroItem info_wallet = 0;
    KeroItem action_add_100k = 0;
    KeroItem action_add_1m = 0;
    KeroItem action_selftest = 0;

    bool ok() const { return root != 0; }
};

// Builds "Vice Restoration". Returns zeroed handles when the API is unusable.
// `context` must outlive the page.
PageHandles BuildRestorationPage(const Api& api, PageContext* context);

// Row labels, in one place so tests and the page cannot drift apart.
namespace labels {
inline constexpr const char* kPageTitle = "Vice Restoration";

inline constexpr const char* kSectionAbout = "About";
inline constexpr const char* kStatus = "Status";

inline constexpr const char* kSectionSwitches = "Switches";
inline constexpr const char* kMaster = "Restoration Enabled";
inline constexpr const char* kCarTheft = "Instant Car Theft";
inline constexpr const char* kWanted = "Classic Wanted + Pay 'n' Spray";
inline constexpr const char* kArsenal = "Pocket Arsenal + Safe-Zone";

inline constexpr const char* kSectionActions = "Actions";
inline constexpr const char* kGrantArsenal = "Grant Pocket Arsenal";
inline constexpr const char* kBribe = "Pay 'n' Spray Bribe ($500)";

inline constexpr const char* kSectionWorld = "World";
inline constexpr const char* kMorning = "Set Morning (07:00)";
inline constexpr const char* kSunset = "Set Sunset (19:00)";

inline constexpr const char* kSectionGarage = "Garages";
inline constexpr const char* kGarageStatus = "Garage Status";
inline constexpr const char* kBuyVehicle = "Buy Vehicle";
inline constexpr const char* kCallVehicle = "Call Personal Vehicle";
inline constexpr const char* kStoreVehicle = "Store Personal Vehicle";
inline constexpr const char* kSaveVehicle = "Save Current Vehicle";
inline constexpr const char* kClaim = "Pay Insurance Claim";

inline constexpr const char* kSectionBlackjack = "Blackjack";
inline constexpr const char* kBlackjackStatus = "Hand";
inline constexpr const char* kDeal100 = "Deal $100 Hand";
inline constexpr const char* kDeal500 = "Deal $500 Hand";
inline constexpr const char* kHit = "Hit";
inline constexpr const char* kStand = "Stand";
inline constexpr const char* kDouble = "Double Down";

inline constexpr const char* kSectionStocks = "Stocks";
inline constexpr const char* kStocksStatus = "Market";
inline constexpr const char* kBuyStockList = "Buy 10 Shares Of";
inline constexpr const char* kSellStock = "Sell 10 Shares Of First";
inline constexpr const char* kAdvanceMarket = "Advance Market Tick";

inline constexpr const char* kSectionWallet = "Mod Wallet";
inline constexpr const char* kWalletStatus = "Balance";
inline constexpr const char* kAdd100k = "Add $100,000 To Wallet";
inline constexpr const char* kAdd1m = "Add $1,000,000 To Wallet";

inline constexpr const char* kSectionTools = "Diagnostics";
inline constexpr const char* kSelfTest = "Self-test";
}  // namespace labels

}  // namespace gta6::kerosene
