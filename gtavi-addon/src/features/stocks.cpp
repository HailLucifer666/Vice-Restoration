#include "features/stocks.h"

#include <cstdio>
#include <cstring>

namespace gta6::features {
namespace {
void CopyTruncated(char* out, std::size_t capacity, const char* text) {
    if (out == nullptr || capacity == 0) return;
    if (text == nullptr) {
        out[0] = '\0';
        return;
    }
    const std::size_t n = std::strlen(text);
    const std::size_t take = (n < capacity - 1) ? n : capacity - 1;
    std::memcpy(out, text, take);
    out[take] = '\0';
}

void Upper(char* text, std::size_t capacity) {
    for (std::size_t i = 0; i + 1 < capacity && text[i] != '\0'; ++i) {
        if (text[i] >= 'a' && text[i] <= 'z') text[i] = static_cast<char>(text[i] - 'a' + 'A');
    }
}
}  // namespace

bool Stocks::RegisterTicker(const char* symbol, const char* name, int start_price) {
    if (symbol == nullptr || symbol[0] == '\0' || start_price <= 0) return false;
    if (ticker_count_ >= kMaxTickers) return false;

    Ticker t;
    CopyTruncated(t.symbol, sizeof t.symbol, symbol);
    Upper(t.symbol, sizeof t.symbol);
    CopyTruncated(t.name, sizeof t.name, name != nullptr ? name : symbol);
    t.price = start_price;

    for (int i = 0; i < ticker_count_; ++i) {
        if (std::strcmp(tickers_[i].symbol, t.symbol) == 0) return false;
    }
    tickers_[ticker_count_++] = t;
    return true;
}

const char* Stocks::SymbolAt(int index) const {
    return (index >= 0 && index < ticker_count_) ? tickers_[index].symbol : "";
}
const char* Stocks::NameAt(int index) const {
    return (index >= 0 && index < ticker_count_) ? tickers_[index].name : "";
}
int Stocks::PriceAt(int index) const {
    return (index >= 0 && index < ticker_count_) ? tickers_[index].price : 0;
}
int Stocks::HoldingsAt(int index) const {
    return (index >= 0 && index < ticker_count_) ? tickers_[index].holdings : 0;
}

int Stocks::IndexOf(const char* symbol) const {
    if (symbol == nullptr) return -1;
    char upper[16];
    CopyTruncated(upper, sizeof upper, symbol);
    Upper(upper, sizeof upper);
    for (int i = 0; i < ticker_count_; ++i) {
        if (std::strcmp(tickers_[i].symbol, upper) == 0) return i;
    }
    return -1;
}

int Stocks::FindTicker(const char* symbol) const { return IndexOf(symbol); }

StockResult Stocks::Buy(const char* symbol, int quantity) {
    StockResult r;
    if (quantity <= 0) {
        r.status = StockStatus::BadQuantity;
        CopyTruncated(r.message, sizeof r.message, "Quantity must be at least 1.");
        return r;
    }
    const int i = IndexOf(symbol);
    if (i < 0) {
        r.status = StockStatus::UnknownTicker;
        CopyTruncated(r.message, sizeof r.message, "Unknown ticker.");
        return r;
    }
    if (tickers_[i].holdings + quantity > kMaxSharesPerTicker) {
        r.status = StockStatus::BadQuantity;
        CopyTruncated(r.message, sizeof r.message, "You cannot hold that many shares.");
        return r;
    }

    const int cost = tickers_[i].price * quantity;
    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        r.status = StockStatus::InsufficientFunds;
        CopyTruncated(r.message, sizeof r.message, "No wallet available.");
        return r;
    }
    if (economy->Cash() < cost) {
        r.status = StockStatus::InsufficientFunds;
        CopyTruncated(r.message, sizeof r.message, "Not enough cash for that order.");
        return r;
    }
    if (!economy->TrySpend(cost, "StockBuy")) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "Wallet could not be saved; the order was not placed.");
        return r;
    }

    tickers_[i].holdings += quantity;
    total_spent_ += cost;
    r.amount = cost;
    std::snprintf(r.message, sizeof r.message, "Bought %d %s for $%d.", quantity, tickers_[i].symbol,
                  cost);
    return r;
}

StockResult Stocks::Sell(const char* symbol, int quantity) {
    StockResult r;
    if (quantity <= 0) {
        r.status = StockStatus::BadQuantity;
        CopyTruncated(r.message, sizeof r.message, "Quantity must be at least 1.");
        return r;
    }
    const int i = IndexOf(symbol);
    if (i < 0) {
        r.status = StockStatus::UnknownTicker;
        CopyTruncated(r.message, sizeof r.message, "Unknown ticker.");
        return r;
    }
    if (tickers_[i].holdings < quantity) {
        r.status = StockStatus::NotEnoughShares;
        CopyTruncated(r.message, sizeof r.message, "You do not hold that many shares.");
        return r;
    }

    const int proceeds = tickers_[i].price * quantity;
    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "No wallet available; the sale was not completed.");
        return r;
    }
    if (economy->Credit(proceeds, "StockSell") != ports::CreditResult::Credited) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "Wallet could not be saved; the sale was not completed.");
        return r;
    }

    tickers_[i].holdings -= quantity;
    realised_ += proceeds;
    r.amount = proceeds;
    std::snprintf(r.message, sizeof r.message, "Sold %d %s for $%d.", quantity, tickers_[i].symbol,
                  proceeds);
    return r;
}

unsigned int Stocks::NextRandom() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

void Stocks::Seed(unsigned int seed) { rng_ = seed == 0u ? 1u : seed; }

void Stocks::AdvanceTick() {
    for (int i = 0; i < ticker_count_; ++i) {
        // Move -8%..+8%, with a floor of $1 so a price can never go non-positive.
        const int swing = static_cast<int>(NextRandom() % 17u) - 8;
        int next = tickers_[i].price + (tickers_[i].price * swing) / 100;
        if (next < 1) next = 1;
        tickers_[i].price = next;
    }
}

int Stocks::PortfolioValue() const {
    int total = 0;
    for (int i = 0; i < ticker_count_; ++i) total += tickers_[i].price * tickers_[i].holdings;
    return total;
}

}  // namespace gta6::features
