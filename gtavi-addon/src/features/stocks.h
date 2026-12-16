#pragma once
// ---------------------------------------------------------------------------
// Stock market on the Mod Wallet — mirrors the C# stocks module
// (C# tests 42-46, 114).
//
// Pure arithmetic over a deterministic price walk, so a test can pin an exact
// balance. No natives: the "market tick" is a button, not the game clock.
//
// The portfolio persists to stocks.dat in the addon data folder using the same
// durability model as the Mod Wallet: atomic write, one .bak fallback, and a
// rollback of the in-memory trade when the write fails. A trade also records a
// short-lived intent in stock_trade.dat so a crash or a failed reversal across
// the wallet and portfolio files is reconciled on the next launch.
// ---------------------------------------------------------------------------

#include <cstddef>

#include "ports/services.h"

namespace gta6::features {

enum class StockStatus : int {
    Succeeded = 0,
    UnknownTicker = 1,
    InsufficientFunds = 2,
    NotEnoughShares = 3,
    BadQuantity = 4,
    // The balance was sufficient but the wallet or the market ledger could not
    // record the change.
    PersistenceFailed = 5,
};

struct StockResult {
    StockStatus status = StockStatus::Succeeded;
    int amount = 0;
    char message[160] = {};
    bool ok() const { return status == StockStatus::Succeeded; }
};

class Stocks {
public:
    static constexpr const char* kFileName = "stocks.dat";
    static constexpr const char* kIntentFileName = "stock_trade.dat";
    static constexpr int kMaxTickers = 8;
    static constexpr int kMaxSharesPerTicker = 9999;

    explicit Stocks(ports::Services services) : services_(services) {}

    // Not owned. Must outlive the market.
    void SetPersistence(ports::IPersistence* persistence) { store_ = persistence; }
    bool persistence_available() const { return store_ != nullptr; }
    bool corrupt() const { return corrupt_; }
    bool trades_blocked() const { return trades_blocked_; }

    // Symbol is uppercased and must be 1..15 chars.
    bool RegisterTicker(const char* symbol, const char* name, int start_price);

    int TickerCount() const { return ticker_count_; }
    const char* SymbolAt(int index) const;
    const char* NameAt(int index) const;
    int PriceAt(int index) const;
    int HoldingsAt(int index) const;
    int FindTicker(const char* symbol) const;

    StockResult Buy(const char* symbol, int quantity);
    StockResult Sell(const char* symbol, int quantity);

    // Moves every price. Deterministic from the seed, so tests are reproducible.
    // Returns false (and leaves prices and the RNG untouched) when the ledger
    // could not be saved or is corrupt.
    bool AdvanceTick();
    void Seed(unsigned int seed);

    int PortfolioValue() const;
    int TotalSpent() const { return total_spent_; }
    int Realised() const { return realised_; }

    bool Save();
    // Returns false on a missing file (a fresh market whose seeded tickers stay
    // in place) or an unreadable one, which sets corrupt_ so nothing overwrites it.
    bool Load();

private:
    struct Ticker {
        char symbol[16] = {};
        char name[32] = {};
        int price = 0;
        int holdings = 0;
    };

    int IndexOf(const char* symbol) const;
    unsigned int NextRandom();
    bool ParseBytes(char* text, std::size_t bytes);
    bool WriteIntent(const char* state, const char* op, const char* symbol, int quantity,
                     int amount, int after_holdings, int after_spent, int after_realised);
    bool FinishReversedIntent(const char* op, const char* symbol, int quantity, int amount,
                              int after_holdings, int after_spent, int after_realised);
    void ReplayIntent();
    bool StateMatches(int ticker_index, int after_holdings, int after_spent,
                      int after_realised) const;

    ports::Services services_{};
    Ticker tickers_[kMaxTickers]{};
    int ticker_count_ = 0;
    unsigned int rng_ = 12345u;
    int total_spent_ = 0;
    int realised_ = 0;
    ports::IPersistence* store_ = nullptr;
    bool corrupt_ = false;
    bool trades_blocked_ = false;
};

}  // namespace gta6::features
