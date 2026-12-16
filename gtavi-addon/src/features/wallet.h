#pragma once
// ---------------------------------------------------------------------------
// Mod Wallet — the money every Restoration feature spends.
//
// The C# overhaul kept a wallet ledger separate from story cash, and that is
// exactly right here: GTA VI gives us no confirmed native to read or move the
// player's money, and we should not be guessing at one. So the wallet is ours:
// a balance in the addon's own data folder, with a persisted transaction path
// that rolls back if the write fails.
//
// This is a ports::IEconomyService, so the garage, blackjack and stocks talk to
// it exactly as they talked to the C# service.
//
// Invariants:
//   * TrySpend never leaves the balance debited without a durable write,
//   * Credit never reports success without one either,
//   * a negative amount is refused, not normalised.
// ---------------------------------------------------------------------------

#include <cstddef>

#include "ports/services.h"

namespace gta6::features {

class Wallet final : public ports::IEconomyService {
public:
    static constexpr const char* kFileName = "wallet.dat";
    static constexpr int kMaxTopUp = 10000000;  // a sanity ceiling, not a game limit
    // The same ceiling the parser and every writer use.
    static constexpr int kMaxBalance = ports::IEconomyService::kMaxBalance;

    Wallet() = default;

    // Not owned. Must outlive the wallet.
    void SetPersistence(ports::IPersistence* persistence) { store_ = persistence; }
    bool persistence_available() const { return store_ != nullptr; }

    int Balance() const { return balance_; }
    int TotalSpent() const { return total_spent_; }
    int TotalEarned() const { return total_earned_; }
    bool corrupt() const { return corrupt_; }

    // ---- ports::IEconomyService -------------------------------------------
    int Cash() override { return balance_; }
    bool IsCorrupt() const override { return corrupt_; }
    bool TrySpend(int amount, const char* reason) override;
    ports::CreditResult Credit(int amount, const char* reason) override;
    ports::RefundResult Refund(int amount, const char* reason) override;
    ports::RefundResult ReverseCredit(int amount, const char* reason) override;

    // ---- wallet management -------------------------------------------------
    // Adds money and persists. Returns false only when the write failed, in
    // which case the balance is unchanged.
    bool AddFunds(int amount);
    // Sets the balance outright (menu "reset"), persisted.
    bool SetBalance(int amount);

    bool Save();
    // Returns false on a missing file (a fresh wallet, balance 0) or an
    // unreadable one, which sets corrupt_ so nothing overwrites it.
    bool Load();

private:
    bool ParseBytes(char* text, std::size_t bytes);

    ports::IPersistence* store_ = nullptr;
    int balance_ = 0;
    int total_spent_ = 0;
    int total_earned_ = 0;
    bool corrupt_ = false;
    // The amount actually applied to the lifetime counters by the most recent
    // spend/credit, so an immediate refund/reversal can undo a saturated
    // counter without drifting below its previous value. Transient only.
    int last_spend_amount_ = -1;
    int last_spend_applied_ = 0;
    int last_credit_amount_ = -1;
    int last_credit_applied_ = 0;
};

}  // namespace gta6::features
