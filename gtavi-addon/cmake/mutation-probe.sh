#!/bin/sh
# ---------------------------------------------------------------------------
# Mutation probes.
#
# A green suite proves nothing until you have watched it go red. This script
# breaks one guard at a time, rebuilds, runs the tests, and checks that the test
# which is supposed to catch it actually fails. Then it restores the file.
#
# A mutation must disable the DECISION, not a statement that always ran.
# "if (false) break;" is a no-op — it removes something that never executed —
# and two such probes reported false MISSEDs on 2026-12-12 while the guards
# under test were fine. If a mutation does not change behaviour by inspection,
# it cannot prove anything by execution.
#
# Run from Git Bash:   cd gtavi-addon && sh cmake/mutation-probe.sh
# Exit 0 only when every probe was caught.
# ---------------------------------------------------------------------------
set -u
cd "$(dirname "$0")/.." || exit 1

PASS=0
FAIL=0
# Re-run one probe without the other 60: PROBE_FILTER="line cap" sh cmake/mutation-probe.sh
FILTER="${PROBE_FILTER:-}"

probe() {
    name="$1"; file="$2"; from="$3"; to="$4"; expect="$5"

    if [ -n "$FILTER" ] && ! printf '%s' "$name" | grep -qi -- "$FILTER"; then
        return
    fi

    cp "$file" "$file.probe-backup" || { echo "SKIP $name (cannot back up $file)"; return; }

    python - "$file" "$from" "$to" <<'PY'
import sys
path, old, new = sys.argv[1], sys.argv[2], sys.argv[3]
data = open(path, encoding="utf-8").read()
if old not in data:
    sys.exit(3)
open(path, "w", encoding="utf-8").write(data.replace(old, new, 1))
PY
    if [ $? -ne 0 ]; then
        mv "$file.probe-backup" "$file"
        echo "SKIP    $name (pattern not found - probe is stale)"
        FAIL=$((FAIL + 1))
        return
    fi

    output=$(cmd //c "cmake\\test.bat" 2>&1)
    if printf '%s' "$output" | grep -q "^FAIL $expect"; then
        echo "CAUGHT  $name  ->  $expect"
        PASS=$((PASS + 1))
    else
        echo "MISSED  $name  ->  $expect stayed green"
        # A MISS is either a guard that stopped mattering or a build that never
        # compiled the mutation; print the tail so the next run can tell which.
        printf '%s\n' "$output" | tail -20
        FAIL=$((FAIL + 1))
    fi

    # mv restores the content but keeps the backup's mtime, which is older than
    # the object ninja built from the mutated source. Ninja then treats the
    # object as fresh and skips the rebuild, so the mutation outlives the probe.
    # touch() forces the next build to recompile.
    mv "$file.probe-backup" "$file" && touch "$file"
    # Ninja compares timestamps at coarse resolution: a mutate-build-restore
    # cycle inside one second can leave the mutated object looking fresh. Delete
    # it so the next build is guaranteed to compile the restored source.
    rm -f "build/CMakeFiles/restoration_core.dir/$file.obj"
}

echo "== phase 0 probes =="

probe "master-off does not clear the other switches" \
      src/features/restoration.cpp \
      "        for (int i = 0; i < static_cast<int>(Switch::_Count); ++i) state_.switches[i] = false;" \
      "        ;" \
      "MasterOff_ClearsEverySwitchAndStopsModules"

probe "master gate removed from BlockReason" \
      src/features/restoration.cpp \
      '    if (!state_.master) return "master switch is off";' \
      '    if (false) return "master switch is off";' \
      "BlockReason_MasterOffIsTheFirstReason"

# No probe for "master off performs no native work": the gate is enforced twice,
# by the scheduler (Restoration::SlowTick) and again by each module's own
# enabled_ check. Removing either one alone is not observable, which is the
# point of the redundancy. A mutation would have to remove both to be caught.


probe "event payload size check removed" \
      src/addon_core.cpp \
      "    if (event->data == nullptr || event->data_size < sizeof(KeroEntitySpawnedV1)) return;" \
      "    if (event->data == nullptr) return;" \
      "Event_UndersizedPayloadIsRefused"

echo
echo "== phase 1 probes =="

probe "car theft forgets its per-handle latch" \
      src/features/car_theft.cpp \
      "    if (handle == last_handle_) return;" \
      "    ;" \
      "Theft_117_UnlocksDisablesAlarmPacifies_ThenLatchesPerHandle"

probe "car theft no longer rejects the player's own vehicle" \
      src/features/car_theft.cpp \
      "    if (handle == v->PlayerVehicle()) {" \
      "    if (false) {" \
      "Theft_OwnVehicleIsNeverATheftTarget"

probe "car theft stops checking for an Online session" \
      src/features/car_theft.cpp \
      "    if (p->IsOnlineSession()) return false;" \
      "    if (false) return false;" \
      "Theft_118_OnlineSession_PerformsZeroAdapterCalls"

probe "wanted timer ignores that police can see you" \
      src/features/wanted.cpp \
      "    if (p->ArePoliceSpottingPlayer()) {" \
      "    if (false) {" \
      "Wanted_120_CooldownClearsStarsAndHeat_AndSpottedResetsTimer"

probe "bribe stops charging the wallet" \
      src/features/wanted.cpp \
      "    if (bribe_cost_ > 0) {" \
      "    if (false) {" \
      "Wanted_123_BribeInsufficientFundsRejected"

probe "interior retry window never expires while armed" \
      src/features/arsenal.cpp \
      "        if (in_interior && retries_remaining_ > 0) --retries_remaining_;" \
      "        ;" \
      "Arsenal_97_RetryWindowExpiresWhileArmed"

probe "pocket arsenal stops deduplicating" \
      src/features/arsenal.cpp \
      "        if (duplicate) continue;" \
      "        if (false) continue;" \
      "Arsenal_11_GrantDedupesSkipsUnarmedAndKeepsTheHeldWeapon"

probe "arsenal restores even a weapon the player no longer owns" \
      src/features/arsenal.cpp \
      "        if (w->HasWeapon(last_equipped_)) {" \
      "        if (true) {" \
      "Arsenal_07_ConfiscatedWeaponIsNotRestoredOrReGranted"

probe "slow tick throttle ignores the restore interval" \
      src/features/arsenal.cpp \
      "    return due;" \
      "    return true;" \
      "Arsenal_08_SlowTickRespectsTheThrottle"

echo
echo "== phase 2/3 probes =="

probe "garage buy stops checking for Online"       src/features/garage.cpp       "    if (p != nullptr && p->IsOnlineSession()) return Fail(OpStatus::BlockedInOnline, \"Blocked in an Online session.\");"       "    if (false) return Fail(OpStatus::BlockedInOnline, \"x\");"       "Garage_143_OnlineBlocksEveryGarageOperation"

probe "garage keeps the record when the ledger write fails"       src/features/garage.cpp       "        --record_count_;  // roll back the just-added record"       "        ;"       "Garage_BuyPersistFailureRefundsAndRollsBack"

probe "storing leaves the car in the world instead of deleting it"       src/features/garage.cpp       "    v->DeleteEntity(previous_handle);"       "    v->MarkNoLongerNeeded(previous_handle);"       "Garage_144_StoreRequiresProximityThenReleasesTheEntity"

probe "duplicate garage slot is accepted on load"       src/features/garage.cpp       "            for (int q = 0; q < record_n; ++q) {"       "            for (int q = record_n; q < record_n; ++q) {"       "Garage_DuplicateSlotOnDiskIsRejected"

probe "two Out records are accepted on load"       src/features/garage.cpp       "    if (out_count > 1) return false;"       "    if (false) return false;"       "Garage_MultipleOutRecordsOnDiskAreRejected"

probe "a ledger with an invalid state word is accepted"       src/features/garage.cpp       "            if (!ParseState(parts[3], &r.state)) return false;"       "            if (false) return false;"       "Garage_150_CorruptLedgerRefusesLoadAndBlocksEveryOperation"

probe "insurance fee loses its 500 floor"       src/features/garage.cpp       "    return fee < kMinInsuranceFee ? kMinInsuranceFee : fee;"       "    return fee;"       "Garage_InsuranceFeeIsTenPercentFlooredAtFiveHundred"

probe "blackjack pays a natural at even money"       src/features/blackjack.cpp       "        const int winnings = stake_ + (stake_ * 3) / 2;"       "        const int winnings = stake_ + stake_;"       "Blackjack_BlackjackPaysThreeToTwo"

probe "blackjack does not return a pushed stake" \
      src/features/blackjack.cpp \
      '        if (!credit_or_hold(stake_, "BlackjackPush")) {' \
      '        if (false) {' \
      "Blackjack_PushReturnsTheStake"

probe "stocks allow selling shares you do not hold"       src/features/stocks.cpp       "    if (tickers_[i].holdings < quantity) {"       "    if (false) {"       "Stocks_CannotSellMoreThanHeld"

# No probe for the stock price floor: (price * swing) / 100 truncates toward
# zero, so a delta can be 0 but never negative. The `next < 1` guard cannot fire
# with integer maths; it is kept for a future float rewrite, and the positivity
# test covers the property rather than the guard.

echo
echo "== wiring probes =="
# Six probes, all written and run 2026-12-12, each green before its change.
# (a) and (b) attack the seam itself; (c)-(e) attack the call sites; (f) attacks
# the disk-recovery path. Each names the one test it must turn red.

probe "Build hands back the unwired persistence" \
      src/wiring.cpp \
      "    base.persistence = &persistence_;" \
      "    ;" \
      "Wiring_InstallsRealPersistenceAndWallet"

probe "Build nulls the economy even with a data folder" \
      src/wiring.cpp \
      "    base.economy = &wallet_;" \
      "    base.economy = nullptr;" \
      "Wiring_InstallsRealPersistenceAndWallet"

probe "car theft loses its saved switch value" \
      src/kerosene/pages.cpp \
      "    api.SetSaved(h.toggle_car_theft, true);" \
      "    ;" \
      "Init_SavesAllFourSwitchValues"

probe "arsenal rows are never badged" \
      src/kerosene/pages.cpp \
      "        api.SetBadge(h.toggle_arsenal, KEROSENE_BADGE_NA);" \
      "        ;" \
      "Init_BadgesRowsTheEngineCannotSupport"

probe "the vehicle badge becomes unconditional" \
      src/kerosene/pages.cpp \
      "    if (!context->restoration->garage().DeliverySupported()) {" \
      "    if (true) {" \
      "Init_LeavesSupportedRowsUnbadged"

probe "the ledger stops retrying the parse-failure backup" \
      src/features/garage.cpp \
      "    if (!from_backup) {" \
      "    if (false) {" \
      "Garage_RecoversFromATruncatedPrimary"

echo
echo "== model catalogue probes =="
# Fourteen probes, written and run 2026-12-12, each green before its change.
# The first four attack the hash and the parser, the next three the loading and
# the two delivery doors, and the rest the ledger's use of the table.

probe "the model hash returns the other half" \
      src/data/model_catalog.cpp \
      "    h1 += h2;
    return h1;" \
      "    h1 += h2;
    return h2;" \
      "Catalog_ModelKeyMatchesThePublishedVectors"

probe "the hash stops lower-casing" \
      src/data/model_catalog.cpp \
      "char LowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }" \
      "char LowerAscii(char c) { return c; }" \
      "Catalog_ModelKeyMatchesThePublishedVectors"

probe "the third column stops overriding the key" \
      src/data/model_catalog.cpp \
      "        if (*key_text != '\0') {" \
      "        if (false) {" \
      "Catalog_ParsesPlainOverrideAndVariantRows"

probe "variants are kept as duplicate models" \
      src/data/model_catalog.cpp \
      "        if (duplicate) {" \
      "        if (false) {" \
      "Catalog_ParsesPlainOverrideAndVariantRows"

probe "Wiring stops loading the model table" \
      src/wiring.cpp \
      "    const int models = catalog_.LoadFile(path, &skipped);" \
      "    const int models = 0;" \
      "Wiring_LoadsTheKeroseneModelTable"

probe "a missing table still installs the catalogue" \
      src/wiring.cpp \
      "    base.catalog = models > 0 ? &catalog_ : nullptr;" \
      "    base.catalog = &catalog_;" \
      "Wiring_NoModelTableLeavesTheCatalogueNull"

probe "delivery forgets the model table" \
      src/features/garage.cpp \
      "    if (services_.catalog == nullptr || !services_.catalog->Ready()) {
        return Fail(OpStatus::SpawnFailed,
                    \"Delivery unavailable: the menu host's vehicles.txt was not found \"" \
      "    if (false) {
        return Fail(OpStatus::SpawnFailed,
                    \"Delivery unavailable: the menu host's vehicles.txt was not found \"" \
      "Garage_DeliveryRefusesWithoutTheModelTable"

probe "the badge ignores the missing table" \
      src/features/garage.cpp \
      "    if (services_.catalog == nullptr || !services_.catalog->Ready()) return false;" \
      "    ;" \
      "Init_BadgesDeliveryWithoutData"

probe "a build that cannot spawn still attempts delivery" \
      src/features/garage.cpp \
      "    if (!v->SupportsSpawn()) {" \
      "    if (false) {" \
      "Garage_CallRefusesWithAReasonWhenTheBuildCannotSpawn"

probe "a different model is accepted as the delivery" \
      src/features/garage.cpp \
      "    if (!v->IsVehicleAliveWithModel(handle, chosen->model_id)) {" \
      "    if (false) {" \
      "Garage_DeliveryRejectsASpawnedVehicleOfAnotherModel"

probe "a key is no longer mapped back to the model name" \
      src/features/garage.cpp \
      "            if (const ports::ModelEntry* entry = catalog->FindByKey(key)) {" \
      "            if (const ports::ModelEntry* entry = static_cast<const ports::ModelEntry*>(nullptr)) {" \
      "Garage_SaveMapsAKeyBackToTheCatalogueName"

probe "the bike flag keeps the engine's guess" \
      src/features/garage.cpp \
      "        is_bike = std::strstr(entry->category, \"Motorcycle\") != nullptr;" \
      "        is_bike = false;" \
      "Garage_SaveTakesTheBikeFlagFromTheTableNotTheEngine"

probe "the catalogue is never installed" \
      src/features/restoration.cpp \
      "    const data::VehicleCatalogue* catalogue = services_.catalogue;" \
      "    const data::VehicleCatalogue* catalogue = nullptr;" \
      "Catalogue_ListingsComeFromThePriceFileNotTheModelTable"

# The call-row job probe lives with the red-team slice probes below.

# ---------------------------------------------------------------------------
# Leonida first-launch probes, written and run 2026-12-15. Each kills a guard
# added by that stack; the named test must go red.
# ---------------------------------------------------------------------------

probe "startup never restores the ledger" \
      src/addon_core.cpp \
      "        data_ready ? restoration_->Restore() : features::LoadOutcome::Unavailable;" \
      "        false ? restoration_->Restore() : features::LoadOutcome::Unavailable;" \
      "Init_RestoresPaidGarageAndCar"

probe "proximity always applies the vertical distance" \
      src/features/garage.cpp \
      "        const float vertical = garages_[i].height_known ? dz * dz : 0.0f;" \
      "        const float vertical = dz * dz;" \
      "Proximity_UsesHeightOnlyWhenTheDataMeasuredIt"

probe "delivery skips the model-table gate" \
      src/features/garage.cpp \
      "    if (!ModelKnown(*services_.catalog, chosen->model_id)) {" \
      "    if (false) {" \
      "Delivery_UnknownModelInTheLedgerRefusesBeforeSpawn"

probe "an unknown garage id fails the whole load" \
      src/features/garage.cpp \
      "            if (!found) quarantine(line, len);" \
      "            if (!found) return false;" \
      "Garage_UnknownGarageIdIsQuarantinedNotFatal"

probe "the node heading is discarded" \
      src/features/garage.cpp \
      "    if (!v->SpawnPersonalVehicle(plan.model_id, plan.spawn, &handle) || handle <= 0) {" \
      "    plan.spawn.heading = 0.0f; if (!v->SpawnPersonalVehicle(plan.model_id, plan.spawn, &handle) || handle <= 0) {" \
      "RoadSpawn_CarriesTheNodeHeadingIntoTheSpawnCall"

probe "the road probe has no maximum distance" \
      src/game/road_probe.h \
      "    if (distance > max_distance) return refuse(\"road node is too far from the player\");" \
      "    // probe: no maximum" \
      "RoadProbe_AcceptsOnlyTheTenToFortyMetreBand"

probe "refund ignores its write result" \
      src/features/wallet.cpp \
      "        return ports::RefundResult::WalletWriteFailed;" \
      "        return ports::RefundResult::Refunded;" \
      "Intent_RefundWriteFailureBlocksBuyingAndKeepsTheIntent"

probe "clock does not wrap negative hours" \
      src/features/clock.cpp \
      "    if (wrapped < 0.0) wrapped += 24.0;  // -0.5 h is 23:30, not yesterday" \
      "    // probe: no wrap" \
      "Clock_ToClockMinutesWrapsAndFloors"

probe "a PENDING intent is refunded" \
      src/features/garage.cpp \
      "    if (std::strcmp(state, \"DEBITED\") != 0) {" \
      "    if (false) {" \
      "Intent_PendingWithoutADebitIsDroppedNotRefunded"

probe "wallet recovery keeps the poison primary" \
      src/features/wallet.cpp \
      "            if (from_backup && !store_->Remove(kFileName)) {" \
      "            if (from_backup && false) {" \
      "Wallet_ZeroBytePrimaryRecoversAndDropsThePoisonFile"

probe "the line cap parses a prefix" \
      src/features/garage.cpp \
      "    if (i < bytes) return false;" \
      "    if (false) return false;" \
      "Garage_ParserRefusesALineCapTruncation"

# No probe for the seventh-field guard: removing it writes past parts[6], so
# the mutation is memory corruption rather than a named test failure. The test
# Garage_ParserRefusesASeventhVehicleField pins the reject; the guard sits
# before the write because that test drove the overrun out.
probe "a slot number can overflow" \
      src/features/garage.cpp \
      "        if (slot > 99) return false;  // bounded before it can overflow" \
      "        // probe: no slot bound" \
      "Garage_ParserRefusesASlotNumberThatCouldOverflow"

# ---- the 2026-12-15 gate fixes ---------------------------------------------
probe "the VEH field store is unbounded" \
      src/features/garage.cpp \
      "            // The store is bounded per character. Checking only at the
            // delimiter let a 63+ character field write past its row.
            if (field >= sizeof parts[0] - 1) return false;" \
      "            // probe: store bound removed
            if (false) return false;" \
      "Garage_SplitVehicleFieldsStaysInsideItsRows"

probe "the heading conversion is inverted again" \
      src/game/road_probe.h \
      "if (!std::isfinite(heading) || std::fabs(heading) <= 6.3f) return heading;" \
      "if (!std::isfinite(heading) || std::fabs(heading) >= 6.3f) return heading;" \
      "RoadSpawn_NormalizesDegreesButNotRadians"

probe "the expected key ignores the table" \
      src/data/model_catalog.cpp \
      "        if (entry != nullptr && entry->key != 0) key = entry->key;" \
      "        // probe: ignore the table" \
      "Catalog_ExpectedKeyHonoursTheTablesExplicitKey"

probe "the shell builds before it has services" \
      src/addon.cpp \
      "    gta6::ports::Services services = gta6::game::InstallViceHookServices();
    const gta6::ports::Services built = g_wiring.Build(api, services);" \
      "    const gta6::ports::Services built = g_wiring.Build(api, gta6::ports::Services{});
    gta6::ports::Services services = gta6::game::InstallViceHookServices();
    (void)services;" \
      "Wiring_TheExportedShellCallsBuildThenInit"

probe "the spawned car is tracked as a player target" \
      src/game/vicehook_game.cpp \
      "        const int handle = ToId(vehicle);" \
      "        const int handle = Track(vehicle);" \
      "Adapter_TargetLookupsDoNotLeakHandleSlots"

# ---------------------------------------------------------------------------
# Red-team slices — 2026-12-15. Each kills a guard from the audit.
# ---------------------------------------------------------------------------

probe "blackjack hand bound accepts the thirteenth card" \
      src/features/blackjack.cpp \
      "    if (count < 0 || count >= kMaxCards) return false;" \
      "    if (count < 0 || count >= kMaxCards) return true;" \
      "Blackjack_HandStorageRefusesTheThirteenthCard"

probe "dealer natural loses to a player 3-card 21" \
      src/features/blackjack.cpp \
      "    if (dealer.IsBlackjack()) return Outcome::DealerWins;" \
      "    if (false) return Outcome::DealerWins;" \
      "Blackjack_DealerNaturalResolvesBeforeTotals"

probe "delivery commit ignores its reservation token" \
      src/features/garage.cpp \
      "    if (plan.token == 0 || plan.token != pending_delivery_token_) {" \
      "    if (plan.token == 0) {" \
      "Delivery_LedgerReloadWhileJobPendingReleasesTheSpawnedCar"

probe "delivery teardown leaves a queued worker uncancelled" \
      src/kerosene/delivery.cpp \
      "        pending_->canceled.store(true);" \
      "        ;" \
      "Delivery_ReinitDoesNotLetAnOldWorkerDeliverIntoTheNewSession"

probe "the call row runs on the UI fiber again" \
      src/kerosene/pages.cpp \
      "    c->delivery->PostPersonalVehicle();" \
      "    (void)c->restoration->garage().TryCallPersonalVehicle();" \
      "Row_CallVehicleDeliversThroughAJob"

probe "wallet earned counter is uncapped again" \
      src/features/wallet.cpp \
      "    const int new_earned = SaturatingTotal(total_earned_, amount);" \
      "    const int new_earned = total_earned_ + amount;" \
      "Wallet_LifetimeTotalsNeverOutgrowTheParserCeiling"

probe "wallet spent counter is uncapped again" \
      src/features/wallet.cpp \
      "    const int new_spent = SaturatingTotal(total_spent_, amount);" \
      "    const int new_spent = total_spent_ + amount;" \
      "Wallet_LifetimeTotalsNeverOutgrowTheParserCeiling"

probe "blackjack ignores a failed payout credit" \
      src/features/blackjack.cpp \
      "        return economy->Credit(amount, reason) == ports::CreditResult::Credited;" \
      "        (void)economy->Credit(amount, reason); return true;" \
      "Blackjack_CreditFailureKeepsHandUnsettledAndCanRetry"

probe "stock sale ignores a failed credit" \
      src/features/stocks.cpp \
      "    if (credit != ports::CreditResult::Credited) {" \
      "    if (false) {" \
      "Stocks_SellCreditFailureKeepsSharesAndSaysSo"

probe "refund cleanup no longer writes the terminal state" \
      src/features/garage.cpp \
      "    const bool marked = WritePurchaseIntent(op, item, garage_id, slot, price, \"REFUNDED\");" \
      "    const bool marked = false;" \
      "Intent_RefundCleanupFailureMarksTerminalAndNeverMints"

probe "claim refund failure leaves buying unblocked" \
      src/features/garage.cpp \
      "        purchases_blocked_ = true;
        return Fail(OpStatus::PersistenceFailed,
                    \"Save failed and the claim fee could not be refunded; buying is blocked.\");" \
      "        return Fail(OpStatus::PersistenceFailed,
                    \"Save failed and the claim fee could not be refunded; buying is blocked.\");" \
      "Money_ClaimRefundFailureBlocksFurtherBuying"

probe "the model catalog LoadFile keeps prior entries" \
      src/data/model_catalog.cpp \
      "    if (skipped != nullptr) *skipped = 0;
    Clear();
    if (path == nullptr) return 0;" \
      "    if (skipped != nullptr) *skipped = 0;
    // probe: no clear
    if (path == nullptr) return 0;" \
      "Catalog_MissingFileClearsPriorEntries"

probe "the model catalog LoadText appends instead of replacing" \
      src/data/model_catalog.cpp \
      "    // A reload replaces the table; appending made every entry from vehicles.txt
    // look like a duplicate on the second Wiring::Build and returned 0.
    Clear();" \
      "    // probe: no clear" \
      "Catalog_LoadTextReplacesPriorEntries"

probe "shutdown leaves event subscriptions active" \
      src/addon_core.cpp \
      "        if (sub_spawned_ > 0) api_.Unsubscribe(sub_spawned_);" \
      "        ;" \
      "Shutdown_UnsubscribesEventsAndResetsHandles"

probe "teardown leaves global handle slots allocated" \
      src/addon_core.cpp \
      "        restoration_->services().vehicle->ResetHandles();" \
      "        ;" \
      "Shutdown_UnsubscribesEventsAndResetsHandles"

probe "store reads position of a recycled handle" \
      src/features/garage.cpp \
      "    if (!v->IsVehicleAliveWithModel(active_out_handle_, record->model_id)) {" \
      "    if (false) {" \
      "Garage_StoreRefusesARecycledHandleWithoutTouchingTheEntity"

probe "destruction touches the entity behind a stale handle" \
      src/features/garage.cpp \
      "        v->ReleaseHandleSlot(released);" \
      "        v->MarkNoLongerNeeded(released);" \
      "Garage_147_DestructionOpensAClaimAndPayingItRestoresTheCar"

probe "save current accepts a model absent from the table" \
      src/features/garage.cpp \
      "    if (!ModelKnown(*catalog, model)) {" \
      "    if (false) {" \
      "Garage_SaveCurrentVehicleValidatesTheModelToken"

probe "save current allows duplicate models" \
      src/features/garage.cpp \
      "        if (EqualsIgnoreCase(records_[i].model_id, model)) {" \
      "        if (false) {" \
      "Garage_SaveCurrentVehicleValidatesTheModelToken"

probe "max wanted level stays unwired" \
      src/game/vicehook_game.cpp \
      "        PLAYER::SET_MAX_WANTED_LEVEL(max_level);" \
      "        ;" \
      "Wanted_AdapterWiresSetMaxWantedLevel"

probe "HandleTable ReleaseAll leaves live slots" \
      src/game/handle_table.h \
      "    void ReleaseAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (Slot& slot : slots_) {
            slot.id = 0;
            slot.entity = Entity{};
        }
    }" \
      "    void ReleaseAll() {
        std::lock_guard<std::mutex> lock(mutex_);
        for (Slot& slot : slots_) {
            slot.entity = Entity{};
        }
    }" \
      "HandleTable_ReleaseAllClearsEverySlot"

probe "catalog truncates a long line and accepts its prefix" \
      src/data/model_catalog.cpp \
      "        if (line_len >= sizeof raw) {" \
      "        if (false) {" \
      "Catalog_LongLineIsRejectedNotTruncated"

probe "catalog accepts an oversized category field" \
      src/data/model_catalog.cpp \
      "        if (category_len >= sizeof(ports::ModelEntry::category)) {" \
      "        if (false) {" \
      "Catalog_CategoryLongerThanFieldIsRejected"

probe "catalog reads only the file cap and ignores the rest" \
      src/data/model_catalog.cpp \
      "    const std::size_t n = std::fread(buffer.get(), 1, kMaxFileBytes + 1, f);" \
      "    const std::size_t n = std::fread(buffer.get(), 1, kMaxFileBytes, f);" \
      "Catalog_OversizedFileIsRejected"

probe "garage accepts a token longer than its stored field" \
      src/features/garage.cpp \
      "    if (n == 0 || n > GarageLedger::kMaxModelToken) return false;" \
      "    if (n == 0 || n > 64) return false;" \
      "Garage_ModelTokenLongerThanStoredFieldIsRejected"

probe "pinned build check accepts any build" \
      src/game/vicehook_game.h \
      "inline bool IsSupportedGameBuild(std::uint32_t build) { return build == kPinnedGameBuild; }" \
      "inline bool IsSupportedGameBuild(std::uint32_t build) { return true; }" \
      "Host_ReadHostInfoValidatesPinnedBuild"

probe "host availability ignores the pinned build" \
      src/game/vicehook_game.cpp \
      "        g_host.hook_version != 0 && IsSupportedGameBuild(g_host.game_build);" \
      "        g_host.hook_version != 0;" \
      "Host_ReadHostInfoValidatesPinnedBuild"

probe "native invoke skips nativeExists" \
      third_party/vicehook/inc/nativecaller.h \
      "    if (nativeExists(id) == 0) {" \
      "    if (false) {" \
      "NativeInvokeGuardsMissingNativeAndNullResult"

probe "native invoke dereferences a null result" \
      third_party/vicehook/inc/nativecaller.h \
      "        if (ret == nullptr) return R{};" \
      "        ;" \
      "NativeInvokeGuardsMissingNativeAndNullResult"

# The theme is a data file the host reads, so the branding contract test is the
# only guard. These two prove it notices a pack that would install looking like
# stock Kerosene.
probe "the theme stops pointing at its banner" \
      branding/vice_neon.ini \
      "banner_image             = vice_neon\banner.png" \
      "# probe: banner reference removed" \
      "Branding_ThemeReferencesExist"

probe "the logo points at a file that ships nowhere" \
      branding/vice_neon.ini \
      "logo_image               = vice_neon\logo.png" \
      "logo_image               = vice_neon\missing.png" \
      "Branding_ThemeReferencesExist"

# ---- 2026-12-16 v1.0.0 brand rule ------------------------------------------
probe "a user-facing doc names the host brand" \
      ../README.md \
      "is a native **C++ F4-menu addon** for GTA VI" \
      "is a native **C++ Kerosene addon** for GTA VI" \
      "Docs_HaveNoHostBrand"

probe "the Buy Vehicle fallback description names the host brand" \
      src/kerosene/pages.cpp \
      ': "The menu host'"'"'s vehicles.txt was not found, so delivery is unavailable. "' \
      ': "Kerosene'"'"'s vehicles.txt was not found, so delivery is unavailable. "' \
      "Init_BuyVehicleSaysDeliveryIsUnavailable"

probe "a user-facing doc contains a control character" \
      ../README.md \
      "Vice Restoration" \
      "$(printf 'Vice\tRestoration')" \
      "Docs_HaveNoControlCharacters"

probe "the addon reports the old pre-release version" \
      src/addon_core.cpp \
      'const char* const Instance::kVersion = "1.0.0";' \
      'const char* const Instance::kVersion = "0.1.0";' \
      "Info_FillsRequiredFields"

# ---- 2026-12-16 stocks portfolio persistence ------------------------------
probe "stock buy skips its ledger save" \
      src/features/stocks.cpp \
      '    if (!Save()) {
        *this = before;
        const ports::RefundResult refund = economy->Refund(cost, "StockBuyRollback");' \
      '    if (false) {
        *this = before;
        const ports::RefundResult refund = economy->Refund(cost, "StockBuyRollback");' \
      "Stocks_WriteFailureRollsBackBuySellAndTick"

probe "stock sell skips its ledger save" \
      src/features/stocks.cpp \
      '    if (!Save()) {
        *this = before;
        const ports::RefundResult reversed = economy->ReverseCredit(proceeds, "StockSellRollback");' \
      '    if (false) {
        *this = before;
        const ports::RefundResult reversed = economy->ReverseCredit(proceeds, "StockSellRollback");' \
      "Stocks_WriteFailureRollsBackBuySellAndTick"

probe "market tick skips its ledger save" \
      src/features/stocks.cpp \
      '    if (!Save()) {
        *this = before;
        return false;
    }' \
      '    if (false) {
        *this = before;
        return false;
    }' \
      "Stocks_AdvanceTickPersistsAcrossRestart"

probe "the saved market RNG is not the live one" \
      src/features/stocks.cpp \
      '                                kSchema, rng_, total_spent_, realised_, ticker_count_);' \
      '                                kSchema, 12345u, total_spent_, realised_, ticker_count_);' \
      "Stocks_AdvanceTickPersistsAcrossRestart"

probe "startup never loads the saved portfolio" \
      src/features/restoration.cpp \
      '    stocks_.SetPersistence(services_.persistence);
    stocks_.Load();' \
      '    stocks_.SetPersistence(services_.persistence);' \
      "Stocks_PortfolioRoundTripsAcrossRestart"

probe "a corrupt portfolio does not refuse a trade" \
      src/features/stocks.cpp \
      '    if (corrupt_) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "Stock ledger is corrupt; refusing to trade.");
        return r;
    }
    if (trades_blocked_) {' \
      '    if (false) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "Stock ledger is corrupt; refusing to trade.");
        return r;
    }
    if (trades_blocked_) {' \
      "Stocks_CorruptLedgerRefusesTrading"

probe "stocks stop retrying the backup after a truncated primary" \
      src/features/stocks.cpp \
      '    if (!loaded && status == ports::ReadStatus::Ok && !from_backup) {
        std::size_t backup_read = 0;' \
      '    if (false) {
        std::size_t backup_read = 0;' \
      "Stocks_RecoverFromATruncatedPrimary"

# ---- 2026-12-16 audit fixes ------------------------------------------------
probe "an overflowing order reaches the wallet" \
      src/features/stocks.cpp \
      '    if (cost_ll > kMaxTotal) {
        r.status = StockStatus::InsufficientFunds;' \
      '    if (false) {
        r.status = StockStatus::InsufficientFunds;' \
      "Stocks_OverflowingOrderIsRejectedBeforeWalletUse"

probe "the share cap check can overflow" \
      src/features/stocks.cpp \
      '    if (quantity > kMaxSharesPerTicker - tickers_[i].holdings) {' \
      '    if (tickers_[i].holdings + quantity > kMaxSharesPerTicker) {' \
      "Stocks_HugeQuantityIsRejectedAsBadQuantity"

probe "a stored RNG of zero is accepted" \
      src/features/stocks.cpp \
      '    if (parsed_rng == 0u) return false;' \
      '    if (false) return false;' \
      "Stocks_ZeroRngInFileIsRejectedAsCorrupt"

probe "reversing a credit leaves TotalEarned inflated" \
      src/features/wallet.cpp \
      '    total_earned_ -= applied;' \
      '    total_earned_ -= 0;' \
      "Stocks_SellWriteFailureKeepsWalletLifetimeTotalsExact"

probe "startup never reconciles a pending stock trade" \
      src/features/stocks.cpp \
      '    if (!corrupt_) ReplayIntent();' \
      '    if (false) ReplayIntent();' \
      "Stocks_ReplayRefundsADebitedBuyIntent"

# A probe restores the file and touches it, but Ninja may still hold an object
# built from the mutation if the timestamps are close. The only safe end is a
# forced rebuild from the restored sources, then the suite. This line is what
# would have caught a mutation that outlived its probe.
for f in $(find src -name '*.cpp' -o -name '*.h'); do touch "$f"; done
echo
echo "== final suite from the restored tree =="
cmd //c "cmake\test.bat"
final=$?

echo
echo "probes caught: $PASS, missed: $FAIL"
[ "$FAIL" -eq 0 ] || exit 1
[ "$final" -eq 0 ] || { echo "FAIL final suite is not green"; exit 1; }
