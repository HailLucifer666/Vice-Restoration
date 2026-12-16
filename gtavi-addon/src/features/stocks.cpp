#include "features/stocks.h"

#include <cstdio>
#include <cstring>

namespace gta6::features {
namespace {
constexpr const char* kSchema = "STOCKS_SCHEMA=1";
constexpr const char* kIntentSchema = "STOCK_INTENT_SCHEMA=1";
// Lifetime totals share the wallet parser's ceiling so the writer never
// produces a file its own reader would reject.
constexpr int kMaxTotal = ports::IEconomyService::kMaxBalance;

int SaturatingTotal(int total, int amount) {
    const long long sum = static_cast<long long>(total) + static_cast<long long>(amount);
    if (sum > kMaxTotal) return kMaxTotal;
    if (sum < 0) return 0;
    return static_cast<int>(sum);
}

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

bool ParseIntField(const char* text, int max_value, int* out) {
    if (text == nullptr || out == nullptr || *text == '\0') return false;
    long long value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10 + (*p - '0');
        if (value > max_value) return false;
    }
    *out = static_cast<int>(value);
    return true;
}

bool ParseUnsignedField(const char* text, unsigned int* out) {
    if (text == nullptr || out == nullptr || *text == '\0') return false;
    unsigned long long value = 0;
    for (const char* p = text; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10 + static_cast<unsigned long long>(*p - '0');
        if (value > 0xFFFFFFFFULL) return false;
    }
    *out = static_cast<unsigned int>(value);
    return true;
}
}  // namespace

bool Stocks::RegisterTicker(const char* symbol, const char* name, int start_price) {
    if (symbol == nullptr || symbol[0] == '\0' || start_price <= 0 || start_price > kMaxTotal) {
        return false;
    }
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
    if (corrupt_) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "Stock ledger is corrupt; refusing to trade.");
        return r;
    }
    if (trades_blocked_) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "An earlier stock trade could not be reconciled; trading is blocked.");
        return r;
    }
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
    if (quantity > kMaxSharesPerTicker - tickers_[i].holdings) {
        r.status = StockStatus::BadQuantity;
        CopyTruncated(r.message, sizeof r.message, "You cannot hold that many shares.");
        return r;
    }

    const long long cost_ll = static_cast<long long>(tickers_[i].price) * quantity;
    if (cost_ll > kMaxTotal) {
        r.status = StockStatus::InsufficientFunds;
        CopyTruncated(r.message, sizeof r.message, "Not enough cash for that order.");
        return r;
    }
    const int cost = static_cast<int>(cost_ll);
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

    const char* ticker_symbol = tickers_[i].symbol;
    const int new_holdings = tickers_[i].holdings + quantity;
    const int new_spent = SaturatingTotal(total_spent_, cost);
    if (!WriteIntent("PENDING", "BUY", ticker_symbol, quantity, cost, new_holdings, new_spent,
                     realised_)) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "Could not record the trade; nothing was charged.");
        return r;
    }
    if (!economy->TrySpend(cost, "StockBuy")) {
        store_->Remove(kIntentFileName);
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "Wallet could not be saved; the order was not placed.");
        return r;
    }
    if (!WriteIntent("DEBITED", "BUY", ticker_symbol, quantity, cost, new_holdings, new_spent,
                     realised_)) {
        const ports::RefundResult undo = economy->Refund(cost, "StockBuyRollback");
        if (undo == ports::RefundResult::Refunded) {
            FinishReversedIntent("BUY", ticker_symbol, quantity, cost, new_holdings, new_spent,
                                 realised_);
            r.status = StockStatus::PersistenceFailed;
            CopyTruncated(r.message, sizeof r.message,
                          "Could not record the trade; charge refunded.");
        } else {
            trades_blocked_ = true;
            r.status = StockStatus::PersistenceFailed;
            CopyTruncated(r.message, sizeof r.message,
                          "Could not record the trade and the wallet refund failed; trading is "
                          "blocked.");
        }
        return r;
    }

    const Stocks before = *this;
    tickers_[i].holdings = new_holdings;
    total_spent_ = new_spent;
    if (!Save()) {
        *this = before;
        const ports::RefundResult refund = economy->Refund(cost, "StockBuyRollback");
        r.status = StockStatus::PersistenceFailed;
        if (refund == ports::RefundResult::Refunded) {
            FinishReversedIntent("BUY", ticker_symbol, quantity, cost, new_holdings, new_spent,
                                 before.realised_);
            CopyTruncated(r.message, sizeof r.message,
                          "Stock ledger could not be saved; order cancelled and wallet refunded.");
        } else {
            trades_blocked_ = true;
            CopyTruncated(r.message, sizeof r.message,
                          "Stock ledger could not be saved and the wallet refund failed; trading "
                          "is blocked.");
        }
        return r;
    }
    if (!store_->Remove(kIntentFileName)) trades_blocked_ = true;

    r.amount = cost;
    std::snprintf(r.message, sizeof r.message, "Bought %d %s for $%d.", quantity, tickers_[i].symbol,
                  cost);
    return r;
}

StockResult Stocks::Sell(const char* symbol, int quantity) {
    StockResult r;
    if (corrupt_) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "Stock ledger is corrupt; refusing to trade.");
        return r;
    }
    if (trades_blocked_) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "An earlier stock trade could not be reconciled; trading is blocked.");
        return r;
    }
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

    const long long proceeds_ll = static_cast<long long>(tickers_[i].price) * quantity;
    if (proceeds_ll > kMaxTotal) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "Wallet cannot accept that payout.");
        return r;
    }
    const int proceeds = static_cast<int>(proceeds_ll);
    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message, "No wallet available; the sale was not completed.");
        return r;
    }

    const char* ticker_symbol = tickers_[i].symbol;
    const int new_holdings = tickers_[i].holdings - quantity;
    const int new_realised = SaturatingTotal(realised_, proceeds);
    if (!WriteIntent("PENDING", "SELL", ticker_symbol, quantity, proceeds, new_holdings,
                     total_spent_, new_realised)) {
        r.status = StockStatus::PersistenceFailed;
        CopyTruncated(r.message, sizeof r.message,
                      "Could not record the trade; the sale was not completed.");
        return r;
    }
    const ports::CreditResult credit = economy->Credit(proceeds, "StockSell");
    if (credit != ports::CreditResult::Credited) {
        store_->Remove(kIntentFileName);
        r.status = StockStatus::PersistenceFailed;
        if (credit == ports::CreditResult::Refused) {
            CopyTruncated(r.message, sizeof r.message, "Wallet refused the sale payout.");
        } else {
            CopyTruncated(r.message, sizeof r.message,
                          "Wallet could not be saved; the sale was not completed.");
        }
        return r;
    }
    if (!WriteIntent("CREDITED", "SELL", ticker_symbol, quantity, proceeds, new_holdings,
                     total_spent_, new_realised)) {
        const ports::RefundResult undo = economy->ReverseCredit(proceeds, "StockSellRollback");
        if (undo == ports::RefundResult::Refunded) {
            FinishReversedIntent("SELL", ticker_symbol, quantity, proceeds, new_holdings,
                                 total_spent_, new_realised);
            r.status = StockStatus::PersistenceFailed;
            CopyTruncated(r.message, sizeof r.message,
                          "Could not record the trade; payout reversed.");
        } else {
            trades_blocked_ = true;
            r.status = StockStatus::PersistenceFailed;
            CopyTruncated(r.message, sizeof r.message,
                          "Could not record the trade and the wallet reversal failed; trading is "
                          "blocked.");
        }
        return r;
    }

    const Stocks before = *this;
    tickers_[i].holdings = new_holdings;
    realised_ = new_realised;
    if (!Save()) {
        *this = before;
        const ports::RefundResult reversed = economy->ReverseCredit(proceeds, "StockSellRollback");
        r.status = StockStatus::PersistenceFailed;
        if (reversed == ports::RefundResult::Refunded) {
            FinishReversedIntent("SELL", ticker_symbol, quantity, proceeds, new_holdings,
                                 before.total_spent_, new_realised);
            CopyTruncated(r.message, sizeof r.message,
                          "Stock ledger could not be saved; sale cancelled and wallet reversed.");
        } else {
            trades_blocked_ = true;
            CopyTruncated(r.message, sizeof r.message,
                          "Stock ledger could not be saved and the wallet reversal failed; trading "
                          "is blocked.");
        }
        return r;
    }
    if (!store_->Remove(kIntentFileName)) trades_blocked_ = true;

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

bool Stocks::AdvanceTick() {
    if (corrupt_) return false;
    const Stocks before = *this;
    for (int i = 0; i < ticker_count_; ++i) {
        // Move -8%..+8%, with a floor of $1 so a price can never go non-positive.
        const int swing = static_cast<int>(NextRandom() % 17u) - 8;
        int next = tickers_[i].price + (tickers_[i].price * swing) / 100;
        if (next < 1) next = 1;
        if (next > kMaxTotal) next = kMaxTotal;
        tickers_[i].price = next;
    }
    if (!Save()) {
        *this = before;
        return false;
    }
    return true;
}

int Stocks::PortfolioValue() const {
    long long total = 0;
    for (int i = 0; i < ticker_count_; ++i) {
        total += static_cast<long long>(tickers_[i].price) * tickers_[i].holdings;
        if (total > kMaxTotal) return kMaxTotal;
    }
    return static_cast<int>(total);
}

bool Stocks::Save() {
    if (store_ == nullptr || corrupt_) return false;
    if (ticker_count_ < 0 || ticker_count_ > kMaxTickers) return false;
    for (int i = 0; i < ticker_count_; ++i) {
        if (tickers_[i].symbol[0] == '\0') return false;
        if (tickers_[i].price < 1 || tickers_[i].price > kMaxTotal) return false;
        if (tickers_[i].holdings < 0 || tickers_[i].holdings > kMaxSharesPerTicker) return false;
    }
    if (total_spent_ < 0 || total_spent_ > kMaxTotal || realised_ < 0 ||
        realised_ > kMaxTotal) {
        return false;
    }

    char text[1024];
    const int n = std::snprintf(text, sizeof text, "%s\nRNG=%u\nSPENT=%d\nREALISED=%d\nTICKERS=%d\n",
                                kSchema, rng_, total_spent_, realised_, ticker_count_);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return false;
    std::size_t used = static_cast<std::size_t>(n);
    for (int i = 0; i < ticker_count_; ++i) {
        const int m = std::snprintf(text + used, sizeof text - used, "TICKER=%s|%d|%d\n",
                                    tickers_[i].symbol, tickers_[i].price, tickers_[i].holdings);
        if (m <= 0 || used + static_cast<std::size_t>(m) >= sizeof text) return false;
        used += static_cast<std::size_t>(m);
    }
    return store_->Write(kFileName, text, used);
}

bool Stocks::WriteIntent(const char* state, const char* op, const char* symbol, int quantity,
                         int amount, int after_holdings, int after_spent, int after_realised) {
    if (store_ == nullptr || state == nullptr || op == nullptr || symbol == nullptr) return false;
    char text[256];
    const int n = std::snprintf(text, sizeof text,
                                "%s\nSTATE=%s\nOP=%s\nSYMBOL=%s\nQTY=%d\nAMOUNT=%d\n"
                                "AFTER_HOLDINGS=%d\nAFTER_SPENT=%d\nAFTER_REALISED=%d\n",
                                kIntentSchema, state, op, symbol, quantity, amount, after_holdings,
                                after_spent, after_realised);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return false;
    return store_->Write(kIntentFileName, text, static_cast<std::size_t>(n));
}

bool Stocks::FinishReversedIntent(const char* op, const char* symbol, int quantity, int amount,
                                  int after_holdings, int after_spent, int after_realised) {
    if (store_ == nullptr) {
        trades_blocked_ = true;
        return false;
    }
    // Terminal marker first: if the delete fails, the next launch reads REVERSED
    // and must not reverse the same trade a second time.
    const bool marked = WriteIntent("REVERSED", op, symbol, quantity, amount, after_holdings,
                                    after_spent, after_realised);
    const bool removed = store_->Remove(kIntentFileName);
    if (marked || removed) return true;
    trades_blocked_ = true;
    return false;
}

bool Stocks::StateMatches(int ticker_index, int after_holdings, int after_spent,
                          int after_realised) const {
    return ticker_index >= 0 && ticker_index < ticker_count_ &&
           tickers_[ticker_index].holdings == after_holdings && total_spent_ == after_spent &&
           realised_ == after_realised;
}

void Stocks::ReplayIntent() {
    if (store_ == nullptr) return;
    char text[256];
    std::size_t read = 0;
    bool from_backup = false;
    if (store_->Read(kIntentFileName, text, sizeof text - 1, &read, &from_backup) !=
            ports::ReadStatus::Ok ||
        read == 0) {
        return;
    }
    // A .bak is a previous version of the intent, never the current one. Only
    // the primary may authorise a wallet movement.
    if (from_backup) return;
    text[read] = '\0';

    char state[16] = {};
    char op[16] = {};
    char symbol[16] = {};
    int quantity = 0;
    int amount = 0;
    int after_holdings = 0;
    int after_spent = 0;
    int after_realised = 0;
    bool schema_ok = false;
    bool state_ok = false;
    bool op_ok = false;
    bool symbol_ok = false;
    bool qty_ok = false;
    bool amount_ok = false;
    bool after_holdings_ok = false;
    bool after_spent_ok = false;
    bool after_realised_ok = false;

    const char* cursor = text;
    while (cursor != nullptr && *cursor != '\0') {
        const char* line_end = std::strchr(cursor, '\n');
        const std::size_t len = line_end != nullptr ? static_cast<std::size_t>(line_end - cursor)
                                                    : std::strlen(cursor);
        char line[96];
        if (len >= sizeof line) {
            trades_blocked_ = true;
            return;
        }
        std::memcpy(line, cursor, len);
        line[len] = '\0';
        if (std::strcmp(line, kIntentSchema) == 0) {
            schema_ok = true;
        } else if (std::strncmp(line, "STATE=", 6) == 0) {
            CopyTruncated(state, sizeof state, line + 6);
            state_ok = state[0] != '\0';
        } else if (std::strncmp(line, "OP=", 3) == 0) {
            CopyTruncated(op, sizeof op, line + 3);
            op_ok = op[0] != '\0';
        } else if (std::strncmp(line, "SYMBOL=", 7) == 0) {
            CopyTruncated(symbol, sizeof symbol, line + 7);
            symbol_ok = symbol[0] != '\0';
        } else if (std::strncmp(line, "QTY=", 4) == 0) {
            qty_ok = ParseIntField(line + 4, kMaxSharesPerTicker, &quantity) && quantity > 0;
        } else if (std::strncmp(line, "AMOUNT=", 7) == 0) {
            amount_ok = ParseIntField(line + 7, kMaxTotal, &amount) && amount > 0;
        } else if (std::strncmp(line, "AFTER_HOLDINGS=", 15) == 0) {
            after_holdings_ok =
                ParseIntField(line + 15, kMaxSharesPerTicker, &after_holdings);
        } else if (std::strncmp(line, "AFTER_SPENT=", 12) == 0) {
            after_spent_ok = ParseIntField(line + 12, kMaxTotal, &after_spent);
        } else if (std::strncmp(line, "AFTER_REALISED=", 15) == 0) {
            after_realised_ok = ParseIntField(line + 15, kMaxTotal, &after_realised);
        }
        cursor = line_end != nullptr ? line_end + 1 : nullptr;
    }

    if (!schema_ok || !state_ok) {
        trades_blocked_ = true;
        return;
    }
    if (std::strcmp(state, "PENDING") == 0 || std::strcmp(state, "REVERSED") == 0) {
        store_->Remove(kIntentFileName);
        return;
    }
    const bool is_buy = std::strcmp(state, "DEBITED") == 0;
    const bool is_sell = std::strcmp(state, "CREDITED") == 0;
    if ((!is_buy && !is_sell) || !op_ok || !symbol_ok || !qty_ok || !amount_ok ||
        !after_holdings_ok || !after_spent_ok || !after_realised_ok ||
        (is_buy && std::strcmp(op, "BUY") != 0) || (is_sell && std::strcmp(op, "SELL") != 0)) {
        // An intent this build cannot read must not move money blindly.
        trades_blocked_ = true;
        return;
    }

    const int index = IndexOf(symbol);
    if (index >= 0 && StateMatches(index, after_holdings, after_spent, after_realised)) {
        // The trade landed in the portfolio; only the cleanup write was lost.
        store_->Remove(kIntentFileName);
        return;
    }

    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        trades_blocked_ = true;
        return;
    }
    const ports::RefundResult undo =
        is_buy ? economy->Refund(amount, "StockIntentRollback")
               : economy->ReverseCredit(amount, "StockIntentRollback");
    if (undo == ports::RefundResult::Refunded) {
        FinishReversedIntent(op, symbol, quantity, amount, after_holdings, after_spent,
                             after_realised);
        return;
    }
    trades_blocked_ = true;
}

bool Stocks::ParseBytes(char* text, std::size_t /*bytes*/) {
    // Parse into locals first: a corrupt tail must never leave the live market
    // half-updated.
    struct ParsedTicker {
        char symbol[16] = {};
        int price = 0;
        int holdings = 0;
    };
    ParsedTicker parsed[kMaxTickers] = {};
    int parsed_count = 0;
    unsigned int parsed_rng = 0;
    int parsed_spent = 0;
    int parsed_realised = 0;

    auto next_line = [](char*& cursor) -> char* {
        if (cursor == nullptr) return nullptr;
        char* end = std::strchr(cursor, '\n');
        if (end == nullptr) return nullptr;
        *end = '\0';
        char* line = cursor;
        cursor = end + 1;
        return line;
    };

    char* cursor = text;
    char* line = next_line(cursor);
    if (line == nullptr || std::strcmp(line, kSchema) != 0) return false;

    line = next_line(cursor);
    if (line == nullptr || std::strncmp(line, "RNG=", 4) != 0 ||
        !ParseUnsignedField(line + 4, &parsed_rng)) {
        return false;
    }
    // xorshift with state 0 stays 0 forever, which would decay every price to
    // the $1 floor; Seed() normalises 0 to 1, and a stored 0 is corrupt.
    if (parsed_rng == 0u) return false;

    line = next_line(cursor);
    if (line == nullptr || std::strncmp(line, "SPENT=", 6) != 0 ||
        !ParseIntField(line + 6, kMaxTotal, &parsed_spent)) {
        return false;
    }

    line = next_line(cursor);
    if (line == nullptr || std::strncmp(line, "REALISED=", 9) != 0 ||
        !ParseIntField(line + 9, kMaxTotal, &parsed_realised)) {
        return false;
    }

    line = next_line(cursor);
    int declared = 0;
    if (line == nullptr || std::strncmp(line, "TICKERS=", 8) != 0 ||
        !ParseIntField(line + 8, kMaxTickers, &declared)) {
        return false;
    }

    for (int i = 0; i < declared; ++i) {
        line = next_line(cursor);
        if (line == nullptr || std::strncmp(line, "TICKER=", 7) != 0) return false;
        char* symbol = line + 7;
        char* bar1 = std::strchr(symbol, '|');
        if (bar1 == nullptr) return false;
        *bar1 = '\0';
        char* price_text = bar1 + 1;
        char* bar2 = std::strchr(price_text, '|');
        if (bar2 == nullptr) return false;
        *bar2 = '\0';
        char* holdings_text = bar2 + 1;
        if (std::strchr(holdings_text, '|') != nullptr) return false;

        const std::size_t symbol_len = std::strlen(symbol);
        if (symbol_len == 0 || symbol_len >= sizeof parsed[0].symbol) return false;
        for (const char* p = symbol; *p != '\0'; ++p) {
            const bool ok = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                            (*p >= '0' && *p <= '9');
            if (!ok) return false;
        }

        int price = 0;
        int holdings = 0;
        if (!ParseIntField(price_text, kMaxTotal, &price) || price < 1) return false;
        if (!ParseIntField(holdings_text, kMaxSharesPerTicker, &holdings)) return false;

        ParsedTicker& row = parsed[parsed_count++];
        CopyTruncated(row.symbol, sizeof row.symbol, symbol);
        Upper(row.symbol, sizeof row.symbol);
        row.price = price;
        row.holdings = holdings;
    }

    // Anything left over after the declared rows is trailing junk, not a valid
    // portfolio with a few extra lines.
    if (*cursor != '\0') return false;

    // Apply only after the whole file validated. Rows for symbols this market
    // does not seed are ignored; seeded symbols absent from the file keep their
    // default price and zero holdings.
    rng_ = parsed_rng;
    total_spent_ = parsed_spent;
    realised_ = parsed_realised;
    for (int i = 0; i < parsed_count; ++i) {
        const int index = IndexOf(parsed[i].symbol);
        if (index < 0) continue;
        tickers_[index].price = parsed[i].price;
        tickers_[index].holdings = parsed[i].holdings;
    }
    return true;
}

bool Stocks::Load() {
    corrupt_ = false;
    trades_blocked_ = false;
    if (store_ == nullptr) return false;

    bool loaded = false;
    char text[1024];
    std::size_t read = 0;
    bool from_backup = false;
    const ports::ReadStatus status =
        store_->Read(kFileName, text, sizeof text - 1, &read, &from_backup);

    if (status == ports::ReadStatus::Ok && read > 0) {
        text[read] = '\0';
        if (ParseBytes(text, read)) {
            loaded = true;
            // Recovered from .bak because the primary was missing, zero-byte or
            // too large. Remove the poison primary, or the next write rotates it
            // over the backup that just saved the portfolio.
            if (from_backup && !store_->Remove(kFileName)) {
                corrupt_ = true;
                loaded = false;
            }
        }
    }

    // A readable primary that does not parse is not corruption yet: a truncated
    // write leaves a valid-looking prefix, so try the previous .bak first.
    if (!loaded && status == ports::ReadStatus::Ok && !from_backup) {
        std::size_t backup_read = 0;
        if (store_->ReadBackup(kFileName, text, sizeof text - 1, &backup_read) ==
                ports::ReadStatus::Ok &&
            backup_read > 0) {
            text[backup_read] = '\0';
            if (ParseBytes(text, backup_read)) {
                loaded = true;
                if (!store_->Remove(kFileName)) {
                    corrupt_ = true;
                    loaded = false;
                }
            }
        }
    }

    if (!loaded && status != ports::ReadStatus::Absent) corrupt_ = true;
    if (!corrupt_) ReplayIntent();
    return loaded;
}

}  // namespace gta6::features
