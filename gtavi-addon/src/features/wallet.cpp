#include "features/wallet.h"

#include <cstdio>
#include <cstring>

namespace gta6::features {
namespace {
constexpr const char* kSchema = "WALLET_SCHEMA=1";

// Lifetime counters share the parser's ceiling. They are informational, not a
// spending limit, so they saturate instead of refusing a play session or
// writing a file that Load() would reject on the next launch.
int SaturatingTotal(int total, int amount) {
    const long long sum = static_cast<long long>(total) + static_cast<long long>(amount);
    if (sum > ports::IEconomyService::kMaxBalance) return ports::IEconomyService::kMaxBalance;
    if (sum < 0) return 0;
    return static_cast<int>(sum);
}
}  // namespace

bool Wallet::TrySpend(int amount, const char* /*reason*/) {
    if (corrupt_) return false;
    if (amount < 0) return false;
    if (amount == 0) return true;
    if (balance_ < amount) return false;

    const int previous_balance = balance_;
    const int previous_spent = total_spent_;

    balance_ -= amount;
    const int new_spent = SaturatingTotal(total_spent_, amount);
    total_spent_ = new_spent;

    if (!Save()) {
        // Never leave the player debited for a purchase that did not stick.
        balance_ = previous_balance;
        total_spent_ = previous_spent;
        return false;
    }
    last_spend_amount_ = amount;
    last_spend_applied_ = new_spent - previous_spent;
    return true;
}

ports::CreditResult Wallet::Credit(int amount, const char* /*reason*/) {
    if (corrupt_ || amount <= 0) return ports::CreditResult::Refused;
    // The writer must never accept a balance the reader rejects: above this
    // ceiling the file saves and the next launch latches the wallet corrupt.
    if (balance_ > kMaxBalance - amount) return ports::CreditResult::Refused;

    const int previous_balance = balance_;
    const int previous_earned = total_earned_;

    balance_ += amount;
    const int new_earned = SaturatingTotal(total_earned_, amount);
    total_earned_ = new_earned;

    if (!Save()) {
        balance_ = previous_balance;
        total_earned_ = previous_earned;
        return ports::CreditResult::WalletWriteFailed;
    }
    last_credit_amount_ = amount;
    last_credit_applied_ = new_earned - previous_earned;
    return ports::CreditResult::Credited;
}

ports::RefundResult Wallet::Refund(int amount, const char* /*reason*/) {
    if (corrupt_ || amount < 0) return ports::RefundResult::Refused;
    if (amount == 0) return ports::RefundResult::Refunded;
    // A refund is the one money addition whose caller cannot choose the amount:
    // refuse rather than write a balance the reader would reject.
    if (balance_ > kMaxBalance - amount) return ports::RefundResult::Refused;

    const int previous_balance = balance_;
    const int previous_spent = total_spent_;
    const bool matched = (amount == last_spend_amount_);
    const int applied = matched ? last_spend_applied_ : amount;

    balance_ += amount;
    // A refund reverses a debit. It is not income: TotalEarned must not move,
    // or every failed purchase inflates lifetime earnings. Subtract only what
    // the spend actually added, so a saturated counter cannot undercount.
    total_spent_ -= applied;
    if (total_spent_ < 0) total_spent_ = 0;

    if (!Save()) {
        balance_ = previous_balance;
        total_spent_ = previous_spent;
        return ports::RefundResult::WalletWriteFailed;
    }
    if (matched) {
        last_spend_amount_ = -1;
        last_spend_applied_ = 0;
    }
    return ports::RefundResult::Refunded;
}

ports::RefundResult Wallet::ReverseCredit(int amount, const char* /*reason*/) {
    if (corrupt_ || amount <= 0) return ports::RefundResult::Refused;
    // Cannot reverse more income than the wallet still holds.
    if (balance_ < amount) return ports::RefundResult::Refused;

    const int previous_balance = balance_;
    const int previous_earned = total_earned_;
    const bool matched = (amount == last_credit_amount_);
    const int applied = matched ? last_credit_applied_ : amount;

    balance_ -= amount;
    total_earned_ -= applied;
    if (total_earned_ < 0) total_earned_ = 0;

    if (!Save()) {
        balance_ = previous_balance;
        total_earned_ = previous_earned;
        return ports::RefundResult::WalletWriteFailed;
    }
    if (matched) {
        last_credit_amount_ = -1;
        last_credit_applied_ = 0;
    }
    return ports::RefundResult::Refunded;
}

bool Wallet::AddFunds(int amount) {
    if (corrupt_ || amount <= 0 || amount > kMaxTopUp) return false;
    if (balance_ > kMaxBalance - amount) return false;
    const int previous = balance_;
    balance_ += amount;
    if (!Save()) {
        balance_ = previous;
        return false;
    }
    return true;
}

bool Wallet::SetBalance(int amount) {
    if (corrupt_ || amount < 0 || amount > kMaxBalance) return false;
    const int previous = balance_;
    balance_ = amount;
    if (!Save()) {
        balance_ = previous;
        return false;
    }
    return true;
}

bool Wallet::Save() {
    if (store_ == nullptr) return false;
    // Belt and braces for the reader invariant: no path may write a field the
    // parser rejects even if a future caller bypasses the setters.
    if (balance_ < 0 || balance_ > kMaxBalance || total_spent_ < 0 ||
        total_spent_ > kMaxBalance || total_earned_ < 0 || total_earned_ > kMaxBalance) {
        return false;
    }

    char text[256];
    const int n = std::snprintf(text, sizeof text, "%s\nBALANCE=%d\nSPENT=%d\nEARNED=%d\n",
                                kSchema, balance_, total_spent_, total_earned_);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return false;
    return store_->Write(kFileName, text, static_cast<std::size_t>(n));
}

bool Wallet::ParseBytes(char* text, std::size_t /*bytes*/) {
    // Strict: the schema line must be there and all three numbers must parse.
    char* cursor = text;
    char* line_end = std::strchr(cursor, '\n');
    if (line_end == nullptr) return false;
    *line_end = '\0';
    if (std::strcmp(cursor, kSchema) != 0) return false;

    int parsed[3] = {0, 0, 0};
    const char* keys[3] = {"BALANCE=", "SPENT=", "EARNED="};
    cursor = line_end + 1;
    for (int i = 0; i < 3; ++i) {
        line_end = std::strchr(cursor, '\n');
        if (line_end == nullptr) return false;
        *line_end = '\0';
        const std::size_t key_len = std::strlen(keys[i]);
        if (std::strncmp(cursor, keys[i], key_len) != 0) return false;
        int value = 0;
        const char* p = cursor + key_len;
        if (*p == '\0') return false;
        for (; *p != '\0'; ++p) {
            if (*p < '0' || *p > '9') return false;
            value = value * 10 + (*p - '0');
            if (value > kMaxBalance) return false;
        }
        parsed[i] = value;
        cursor = line_end + 1;
    }

    balance_ = parsed[0];
    total_spent_ = parsed[1];
    total_earned_ = parsed[2];
    return true;
}

bool Wallet::Load() {
    corrupt_ = false;
    last_spend_amount_ = -1;
    last_spend_applied_ = 0;
    last_credit_amount_ = -1;
    last_credit_applied_ = 0;
    if (store_ == nullptr) return false;

    char text[512];
    std::size_t read = 0;
    bool from_backup = false;
    const ports::ReadStatus status =
        store_->Read(kFileName, text, sizeof text - 1, &read, &from_backup);

    if (status == ports::ReadStatus::Absent) {
        return false;  // no file: a fresh wallet, not an error
    }
    if (status == ports::ReadStatus::Ok && read > 0) {
        text[read] = '\0';
        if (ParseBytes(text, read)) {
            // Recovered from .bak because the primary was missing, zero-byte or
            // too large. Remove the poison primary, or the next write rotates it
            // over the backup that just saved the balance.
            if (from_backup && !store_->Remove(kFileName)) {
                corrupt_ = true;
                return false;
            }
            return true;
        }
    }

    // A truncated write can leave a valid-looking prefix whose tail is gone, so
    // a readable file that does not parse is not corruption yet. The previous
    // write left <name>.bak; try that before refusing the wallet.
    if (status == ports::ReadStatus::Ok && !from_backup) {
        std::size_t backup_read = 0;
        if (store_->ReadBackup(kFileName, text, sizeof text - 1, &backup_read) ==
                ports::ReadStatus::Ok &&
            backup_read > 0) {
            text[backup_read] = '\0';
            if (ParseBytes(text, backup_read)) {
                // Drop the bad primary, or the next write copies it over the
                // backup that just saved the wallet. A failed delete is not
                // safe to ignore: the poison file is still there.
                if (!store_->Remove(kFileName)) {
                    corrupt_ = true;
                    return false;
                }
                return true;
            }
        }
    }

    // Unreadable, too large, or unparseable both ways. Refuse to overwrite.
    corrupt_ = true;
    return false;
}

}  // namespace gta6::features
