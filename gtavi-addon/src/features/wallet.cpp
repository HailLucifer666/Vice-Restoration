#include "features/wallet.h"

#include <cstdio>
#include <cstring>

namespace gta6::features {
namespace {
constexpr const char* kSchema = "WALLET_SCHEMA=1";
}

bool Wallet::TrySpend(int amount, const char* /*reason*/) {
    if (corrupt_) return false;
    if (amount < 0) return false;
    if (amount == 0) return true;
    if (balance_ < amount) return false;

    const int previous_balance = balance_;
    const int previous_spent = total_spent_;

    balance_ -= amount;
    total_spent_ += amount;

    if (!Save()) {
        // Never leave the player debited for a purchase that did not stick.
        balance_ = previous_balance;
        total_spent_ = previous_spent;
        return false;
    }
    return true;
}

void Wallet::Credit(int amount, const char* /*reason*/) {
    if (corrupt_ || amount <= 0) return;

    const int previous_balance = balance_;
    const int previous_earned = total_earned_;

    balance_ += amount;
    total_earned_ += amount;

    if (!Save()) {
        balance_ = previous_balance;
        total_earned_ = previous_earned;
    }
}

bool Wallet::AddFunds(int amount) {
    if (corrupt_ || amount <= 0 || amount > kMaxTopUp) return false;
    const int previous = balance_;
    balance_ += amount;
    if (!Save()) {
        balance_ = previous;
        return false;
    }
    return true;
}

bool Wallet::SetBalance(int amount) {
    if (corrupt_ || amount < 0) return false;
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

    char text[256];
    const int n = std::snprintf(text, sizeof text, "%s\nBALANCE=%d\nSPENT=%d\nEARNED=%d\n",
                                kSchema, balance_, total_spent_, total_earned_);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof text) return false;
    return store_->Write(kFileName, text, static_cast<std::size_t>(n));
}

bool Wallet::Load() {
    corrupt_ = false;
    if (store_ == nullptr) return false;

    char text[512];
    std::size_t read = 0;
    if (!store_->Read(kFileName, text, sizeof text - 1, &read)) {
        return false;  // no file: a fresh wallet, not an error
    }
    text[read] = '\0';

    // Strict: the schema line must be there and all three numbers must parse.
    char* cursor = text;
    char* line_end = std::strchr(cursor, '\n');
    if (line_end == nullptr) {
        corrupt_ = true;
        return false;
    }
    *line_end = '\0';
    if (std::strcmp(cursor, kSchema) != 0) {
        corrupt_ = true;
        return false;
    }

    int parsed[3] = {0, 0, 0};
    const char* keys[3] = {"BALANCE=", "SPENT=", "EARNED="};
    cursor = line_end + 1;
    for (int i = 0; i < 3; ++i) {
        line_end = std::strchr(cursor, '\n');
        if (line_end == nullptr) {
            corrupt_ = true;
            return false;
        }
        *line_end = '\0';
        const std::size_t key_len = std::strlen(keys[i]);
        if (std::strncmp(cursor, keys[i], key_len) != 0) {
            corrupt_ = true;
            return false;
        }
        int value = 0;
        const char* p = cursor + key_len;
        if (*p == '\0') {
            corrupt_ = true;
            return false;
        }
        for (; *p != '\0'; ++p) {
            if (*p < '0' || *p > '9') {
                corrupt_ = true;
                return false;
            }
            value = value * 10 + (*p - '0');
            if (value > 100000000) {
                corrupt_ = true;
                return false;
            }
        }
        parsed[i] = value;
        cursor = line_end + 1;
    }

    balance_ = parsed[0];
    total_spent_ = parsed[1];
    total_earned_ = parsed[2];
    return true;
}

}  // namespace gta6::features
