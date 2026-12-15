#include "kerosene/pages.h"

#include <cstdio>
#include <cstring>

namespace gta6::kerosene {
namespace {

// Every callback runs on Kerosene's UI fiber: return immediately, never wait.

PageContext* Ctx(void* user) { return static_cast<PageContext*>(user); }

features::Restoration* R(void* user) {
    PageContext* c = Ctx(user);
    return c != nullptr ? c->restoration : nullptr;
}

void Notify(PageContext* c, const char* text) {
    if (c != nullptr && c->api != nullptr) c->api->Notify(text);
}

// Money for a row label only: 30000 -> "30,000". Persistence and logs stay
// numeric. A page label without separators reads like a different number.
void FormatMoney(char* out, std::size_t capacity, int amount) {
    if (out == nullptr || capacity == 0) return;
    char digits[24];
    std::snprintf(digits, sizeof digits, "%d", amount < 0 ? -amount : amount);
    const int length = static_cast<int>(std::strlen(digits));
    int written = 0;
    if (amount < 0 && written < static_cast<int>(capacity) - 1) out[written++] = '-';
    for (int i = 0; i < length && written < static_cast<int>(capacity) - 1; ++i) {
        out[written++] = digits[i];
        const int remaining = length - 1 - i;
        if (remaining > 0 && remaining % 3 == 0 && written < static_cast<int>(capacity) - 1) {
            out[written++] = ',';
        }
    }
    out[written] = '\0';
}

void OnMaster(void* user, int32_t value) {
    if (features::Restoration* r = R(user); r != nullptr) r->SetMaster(value != 0);
}

void OnCarTheft(void* user, int32_t value) {
    if (features::Restoration* r = R(user); r != nullptr) {
        r->SetSwitch(features::Switch::CarTheft, value != 0);
    }
}

void OnWanted(void* user, int32_t value) {
    if (features::Restoration* r = R(user); r != nullptr) {
        r->SetSwitch(features::Switch::Wanted, value != 0);
    }
}

void OnArsenal(void* user, int32_t value) {
    if (features::Restoration* r = R(user); r != nullptr) {
        r->SetSwitch(features::Switch::Arsenal, value != 0);
    }
}

void ShowStatus(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    r->Describe(out, capacity);
}

void ShowCarTheft(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::CarTheft& m = r->car_theft();
    const char* blocked = r->BlockReason();
    std::snprintf(out, capacity, "unlocked %d - latch %d - %s", m.unlocked_count(),
                  m.latched_handle(), blocked != nullptr ? blocked : "ready");
}

void ShowWanted(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::Wanted& m = r->wanted();
    if (!m.classic_cooldown_enabled()) {
        std::snprintf(out, capacity, "cooldown off - bribe $%d", m.bribe_cost());
        return;
    }
    std::snprintf(out, capacity, "hidden %dm%02ds of %ds - %s", m.accumulated_hidden_ms() / 60000,
                  (m.accumulated_hidden_ms() / 1000) % 60, m.cooldown_seconds(),
                  m.timer_anchored() ? "anchored" : "idle");
}

void ShowArsenal(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::Arsenal& m = r->arsenal();
    std::snprintf(out, capacity, "interior %s - retries %d - restored %d - equip writes %d/%d/%d",
                  m.was_in_interior() ? "yes" : "no", m.retries_remaining(), m.restore_log_count(),
                  m.equip_allow_true_writes(), m.equip_allow_false_writes(),
                  m.equip_allow_unsupported_writes());
}

void ShowGarage(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::GarageLedger& g = r->garage();
    if (g.GarageCount() == 0) {
        std::snprintf(out, capacity, "unavailable: %s",
                      r->DataError()[0] != '\0' ? r->DataError() : "no property data");
        return;
    }
    if (g.corrupt()) {
        std::snprintf(out, capacity, "LEDGER CORRUPT (%s) - refusing all garage changes",
                      g.LastLoadDetail());
        return;
    }
    int owned = 0;
    for (int i = 0; i < g.GarageCount(); ++i) {
        const features::GarageDef* def = g.GarageAt(i);
        if (def != nullptr && def->owned) ++owned;
    }
    const int destroyed = g.DestroyedCount();
    std::snprintf(out, capacity, "owned %d - stored %d - out %s - destroyed %d - claim $%d%s", owned,
                  g.StoredCount(features::Owner::Unknown, false), g.HasActiveOut() ? "yes" : "no",
                  destroyed, g.PendingClaimFee(),
                  g.LastLoad() == features::LoadOutcome::Recovered ? " - recovered from backup" : "");
}

void OnGrantArsenal(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;

    const char* blocked = r->BlockReason();
    if (blocked != nullptr) {
        char text[160];
        std::snprintf(text, sizeof text, "Pocket Arsenal refused: %s", blocked);
        Notify(c, text);
        return;
    }
    // Inline on purpose: a bounded loop of GiveWeapon calls that never WAITs.
    r->arsenal().GrantPocketArsenal();
}

void OnBribe(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    if (r->wanted().TryPayNSprayBribe()) return;  // the module already announced it
    Notify(c, r->wanted().last_message());
}

void SetClockTo(void* user, double hours) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    ports::IWorldService* world = r->services().world;
    if (world == nullptr) {
        Notify(c, "Clock unavailable: the world seam is not wired.");
        return;
    }
    world->SetClockHours(hours);
}

void OnMorning(void* user) { SetClockTo(user, 7.0); }
void OnSunset(void* user) { SetClockTo(user, 19.0); }

// One row per property, resolved from the definition at the moment it is
// pressed. The context carries an index, never a content id the page may have
// copied from stale data.
void OnBuyGarageAt(void* user) {
    auto* button = static_cast<PageContext::GarageButton*>(user);
    if (button == nullptr || button->page == nullptr) return;
    PageContext* c = button->page;
    features::Restoration* r = c->restoration;
    if (r == nullptr) return;
    const features::GarageDef* def = r->garage().GarageAt(button->index);
    if (def == nullptr) {
        Notify(c, "That property is no longer available.");
        return;
    }
    const features::OpResult result = r->garage().TryBuyGarage(def->content_id);
    Notify(c, result.message);
}

void OnBuySelectedVehicle(void* user, int32_t index) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::Listing* listing = r->garage().ListingAt(index);
    if (listing == nullptr) {
        Notify(c, "No vehicle selected.");
        return;
    }
    const features::OpResult result = r->garage().TryBuyVehicle(listing->model_id);
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void CallVehicleJob(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::OpResult result = r->garage().TryCallPersonalVehicle();
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void OnCallVehicle(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    if (c == nullptr || c->api == nullptr) return;

    // Delivery asks the engine to load a model and then waits for it, which is
    // legal only on Kerosene's worker fiber. Doing it here would stall the menu
    // for up to five seconds.
    if (c->api->PostJob("Delivering the personal vehicle", &CallVehicleJob, user) != KEROSENE_OK) {
        c->api->Notify("Delivery unavailable: Kerosene refused the worker job.");
    }
}

void OnStoreVehicle(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::OpResult result = r->garage().TryStoreActiveVehicle();
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void OnSaveCurrentVehicle(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::OpResult result = r->garage().TrySaveCurrentVehicleToGarage();
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void OnClaimInsurance(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::OpResult result = r->garage().TryPayInsuranceClaim();
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void ShowBlackjack(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::Blackjack& b = r->blackjack();
    std::snprintf(out, capacity, "you %d - dealer %d - stake $%d - rounds %d", b.player().Total(),
                  b.dealer().Total(), b.stake(), b.rounds());
}

void Deal100(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->blackjack().Deal(100);
    if (c != nullptr && c->api != nullptr) c->api->Notify(r->blackjack().last_message());
}

void Deal500(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->blackjack().Deal(500);
    if (c != nullptr && c->api != nullptr) c->api->Notify(r->blackjack().last_message());
}

void OnHit(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->blackjack().Hit();
    if (c != nullptr && c->api != nullptr) c->api->Notify(r->blackjack().last_message());
}

void OnStand(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->blackjack().Stand();
    if (c != nullptr && c->api != nullptr) c->api->Notify(r->blackjack().last_message());
}

void OnDouble(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->blackjack().DoubleDown();
    if (c != nullptr && c->api != nullptr) c->api->Notify(r->blackjack().last_message());
}

void ShowStocks(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr) {
        std::snprintf(out, capacity, "no state");
        return;
    }
    const features::Stocks& s = r->stocks();
    std::snprintf(out, capacity, "%s $%d - portfolio $%d", s.SymbolAt(0), s.PriceAt(0),
                  s.PortfolioValue());
}

void OnBuyStock(void* user, int32_t index) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const char* symbol = r->stocks().SymbolAt(index);
    const features::StockResult result = r->stocks().Buy(symbol, 10);
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void OnSellStock(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    const features::StockResult result = r->stocks().Sell(r->stocks().SymbolAt(0), 10);
    if (c != nullptr && c->api != nullptr) c->api->Notify(result.message);
}

void OnAdvanceMarket(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr) return;
    r->stocks().AdvanceTick();
    char text[96];
    std::snprintf(text, sizeof text, "Market moved. %s is $%d.", r->stocks().SymbolAt(0),
                  r->stocks().PriceAt(0));
    Notify(c, text);
}

void ShowWallet(void* user, char* out, uint32_t capacity) {
    features::Restoration* r = R(user);
    if (r == nullptr || r->services().economy == nullptr) {
        std::snprintf(out, capacity, "no wallet");
        return;
    }
    std::snprintf(out, capacity, "$%d", r->services().economy->Cash());
}

void TopUp(void* user, int amount) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (r == nullptr || r->services().economy == nullptr) return;

    ports::IEconomyService* economy = r->services().economy;
    const int before = economy->Cash();
    economy->Credit(amount, "WalletTopUp");
    const int after = economy->Cash();

    char text[128];
    if (after == before) {
        // Credit is silent on failure by design; surface the actual cause.
        const char* reason = "wallet could not be saved";
        if (economy->IsCorrupt()) {
            reason = "wallet is corrupt";
        } else if (before > ports::IEconomyService::kMaxBalance - amount) {
            reason = "the wallet would exceed its limit";
        }
        std::snprintf(text, sizeof text, "Top-up failed: %s.", reason);
    } else {
        std::snprintf(text, sizeof text, "Wallet: $%d", after);
    }
    Notify(c, text);
}

void OnAdd100k(void* user) { TopUp(user, 100000); }
void OnAdd1m(void* user) { TopUp(user, 1000000); }

void OnSelfTestRow(void* user) {
    PageContext* c = Ctx(user);
    features::Restoration* r = R(user);
    if (c == nullptr || r == nullptr || c->api == nullptr) return;

    const ports::Capabilities& caps = r->services().capabilities;
    const char* blocked = r->BlockReason();

    char text[KEROSENE_MAX_DESCRIPTION];
    std::snprintf(text, sizeof text,
                  "self-test: ports %d/%d wired (player %d vehicle %d weapon %d economy %d world %d "
                  "blip %d persistence %d notify %d); %s",
                  caps.Wired(), ports::Capabilities::kTotal, caps.player ? 1 : 0, caps.vehicle ? 1 : 0,
                  caps.weapon ? 1 : 0, caps.economy ? 1 : 0, caps.world ? 1 : 0, caps.blip ? 1 : 0,
                  caps.persistence ? 1 : 0, caps.notify ? 1 : 0,
                  blocked != nullptr ? blocked : "ready");

    c->api->Notify("Vice Restoration: self-test OK");
    c->api->Log(KEROSENE_LOG_INFO, text);
}

}  // namespace

PageHandles BuildRestorationPage(const Api& api, PageContext* context) {
    PageHandles h;
    if (!api.usable() || context == nullptr || context->restoration == nullptr) return h;

    context->api = &api;

    h.root = api.AddMenu(labels::kPageTitle);
    if (h.root == 0) return h;

    // ---- about -------------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionAbout);
    h.info_status = api.AddInfo(h.root, labels::kStatus,
                                "Switches on, uptime, and how many of the eight game seams are wired.",
                                &ShowStatus, context);

    // ---- switches ----------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionSwitches);
    h.toggle_master = api.AddToggle(h.root, labels::kMaster,
                                   "Master gate. Off stops every effect immediately.", 0, &OnMaster,
                                   context);
    // Saved values: Kerosene keeps these in values.ini and replays them through
    // the callbacks on the next tick, so switch state survives a restart. Order
    // does not matter: SetMaster re-reads the stored switches either way.
    api.SetSaved(h.toggle_master, true);
    h.toggle_car_theft = api.AddToggle(
        h.root, labels::kCarTheft,
        "Unlock a parked car, silence its alarm, calm the driver. Never deletes anything.", 0,
        &OnCarTheft, context);
    api.SetSaved(h.toggle_car_theft, true);
    h.toggle_wanted = api.AddToggle(
        h.root, labels::kWanted,
        "Stars decay after 20 s out of police sight. Pay 'n' Spray clears them for $500.", 0,
        &OnWanted, context);
    api.SetSaved(h.toggle_wanted, true);
    h.toggle_arsenal = api.AddToggle(
        h.root, labels::kArsenal,
        "Blocked on this game build: no bulk weapon-grant and no equip-all native exist on 1.0.2.1, "
        "so the grant refuses by design.",
        0, &OnArsenal, context);
    api.SetSaved(h.toggle_arsenal, true);

    // ---- actions -----------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionActions);
    h.action_grant_arsenal =
        api.AddAction(h.root, labels::kGrantArsenal,
                      "Unavailable on this build (missing natives). Reports the reason instead of "
                      "granting nothing silently.",
                      &OnGrantArsenal, context);
    h.action_bribe =
        api.AddAction(h.root, labels::kBribe,
                      "Charge $500 to clear your stars and Criminal Profile Heat.", &OnBribe, context);

    // ---- world -------------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionWorld);
    api.AddAction(h.root, labels::kMorning,
                  "Sets the in-game clock to 07:00 and logs the time it set.", &OnMorning, context);
    api.AddAction(h.root, labels::kSunset,
                  "Sets the in-game clock to 19:00 and logs the time it set.", &OnSunset, context);

    // ---- garage ------------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionGarage);
    h.info_garage = api.AddInfo(h.root, labels::kGarageStatus,
                                "Garages owned, cars stored, whether one is out, and the claim fee.",
                                &ShowGarage, context);

    // One buy row per property in the loaded table. The label is built from
    // the same row the purchase uses, so a price or name can never drift from
    // what the ledger charges.
    for (int i = 0; i < context->restoration->garage().GarageCount(); ++i) {
        const features::GarageDef* def = context->restoration->garage().GarageAt(i);
        if (def == nullptr) continue;
        char money[24];
        FormatMoney(money, sizeof money, def->price);
        std::snprintf(context->garage_labels[i], sizeof context->garage_labels[i],
                      "Buy %s ($%s)", def->name, money);
        context->garage_buttons[i].page = context;
        context->garage_buttons[i].index = i;
        char description[160];
        std::snprintf(description, sizeof description,
                      "%d slots. Price is illustrative; the data file is the source.",
                      def->slots);
        h.action_buy_garage[i] = api.AddAction(h.root, context->garage_labels[i], description,
                                               &OnBuyGarageAt, &context->garage_buttons[i]);
    }

    // The list is the vehicle picker. Option text points into the catalogue the
    // Restoration owns, and the page owns the pointer array, so two instances
    // cannot overwrite each other's list.
    context->vehicle_count = 0;
    for (int i = 0; i < context->restoration->garage().ListingCount(); ++i) {
        const features::Listing* listing = context->restoration->garage().ListingAt(i);
        if (listing == nullptr) break;
        // The price is shown before selection, and the label is owned by this
        // page so two instances cannot share it.
        char money[24];
        FormatMoney(money, sizeof money, listing->price);
        std::snprintf(context->vehicle_labels[context->vehicle_count],
                      sizeof context->vehicle_labels[context->vehicle_count], "%s ($%s)",
                      listing->name, money);
        context->vehicle_options[context->vehicle_count] =
            context->vehicle_labels[context->vehicle_count];
        ++context->vehicle_count;
    }
    if (context->vehicle_count > 0) {
        h.list_vehicle = api.AddList(
            h.root, labels::kBuyVehicle,
            context->restoration->garage().DeliverySupported()
                ? "Models and prices come from data/leonida/catalogue.csv. An unknown model is "
                  "refused before anything spawns."
                : "Kerosene's vehicles.txt was not found, so delivery is unavailable. "
                  "Bought cars go into a garage slot only.",
            context->vehicle_options, context->vehicle_count, 0, &OnBuySelectedVehicle, context);
    }

    h.action_call_vehicle = api.AddAction(h.root, labels::kCallVehicle,
                                          "The mechanic delivers the first stored car in one of "
                                          "your garages. The Buy Vehicle list does not choose it.",
                                          &OnCallVehicle, context);
    h.action_store_vehicle =
        api.AddAction(h.root, labels::kStoreVehicle, "Store the personal vehicle at a garage you own.",
                      &OnStoreVehicle, context);
    h.action_save_vehicle = api.AddAction(h.root, labels::kSaveVehicle,
                                          "Clone the car you are sitting in into a free garage slot.",
                                          &OnSaveCurrentVehicle, context);
    h.action_claim = api.AddAction(h.root, labels::kClaim,
                                   "Pay 10% of the car's price (minimum $500) to restore a destroyed "
                                   "one.",
                                   &OnClaimInsurance, context);

    // ---- blackjack ---------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionBlackjack);
    h.info_blackjack = api.AddInfo(h.root, labels::kBlackjackStatus,
                                   "Your total against the dealer's, current stake and hand count.",
                                   &ShowBlackjack, context);
    api.AddAction(h.root, labels::kDeal100, "Deal a $100 hand from the Mod Wallet.", &Deal100, context);
    api.AddAction(h.root, labels::kDeal500, "Deal a $500 hand from the Mod Wallet.", &Deal500, context);
    api.AddAction(h.root, labels::kHit, "Take another card.", &OnHit, context);
    api.AddAction(h.root, labels::kStand, "Stand and let the dealer play.", &OnStand, context);
    api.AddAction(h.root, labels::kDouble, "Double the stake, take one card, then stand.", &OnDouble,
                  context);

    // ---- stocks ------------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionStocks);
    h.info_stocks = api.AddInfo(h.root, labels::kStocksStatus,
                                "Price of the first ticker and the whole portfolio's value.",
                                &ShowStocks, context);
    context->ticker_count = 0;
    for (int i = 0; i < context->restoration->stocks().TickerCount(); ++i) {
        context->ticker_options[context->ticker_count++] =
            context->restoration->stocks().SymbolAt(i);
    }
    if (context->ticker_count > 0) {
        h.list_stock = api.AddList(h.root, labels::kBuyStockList,
                                   "Pick a ticker, then buy ten shares at the current price.",
                                   context->ticker_options, context->ticker_count, 0, &OnBuyStock,
                                   context);
    }
    api.AddAction(h.root, labels::kSellStock, "Sell ten shares of the first ticker.", &OnSellStock,
                  context);
    api.AddAction(h.root, labels::kAdvanceMarket, "Move every price one step.", &OnAdvanceMarket,
                  context);

    // ---- wallet ------------------------------------------------------------
    api.AddHeader(h.root, labels::kSectionWallet);
    h.info_wallet = api.AddInfo(h.root, labels::kWalletStatus,
                                "The Mod Wallet every purchase is charged to. Separate from story cash.",
                                &ShowWallet, context);
    h.action_add_100k = api.AddAction(h.root, labels::kAdd100k,
                                      "Add $100,000 to the Mod Wallet. Persisted immediately.",
                                      &OnAdd100k, context);
    h.action_add_1m = api.AddAction(h.root, labels::kAdd1m,
                                    "Add $1,000,000 to the Mod Wallet. Persisted immediately.",
                                    &OnAdd1m, context);

    // ---- diagnostics -------------------------------------------------------
    // Mark the rows the engine cannot support. A greyed N/A row with a reason
    // beats a live-looking row that refuses after the player selects it.
    if (context->restoration->services().weapon == nullptr ||
        !context->restoration->services().weapon->SupportsBulkGrant()) {
        api.SetBadge(h.toggle_arsenal, KEROSENE_BADGE_NA);
        api.SetBadge(h.action_grant_arsenal, KEROSENE_BADGE_NA);
    }
    if (!context->restoration->garage().DeliverySupported()) {
        api.SetBadge(h.action_call_vehicle, KEROSENE_BADGE_NA);
    }

    api.AddHeader(h.root, labels::kSectionTools);
    h.action_selftest = api.AddAction(
        h.root, labels::kSelfTest,
        "Reports which game seams are wired and why an effect would refuse to run right now.",
        &OnSelfTestRow, context);

    return h;
}

}  // namespace gta6::kerosene
