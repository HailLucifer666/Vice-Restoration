#include "features/blackjack.h"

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
}  // namespace

bool Hand::AddCard(Card card) {
    if (count < 0 || count >= kMaxCards) return false;
    cards[count++] = card;
    return true;
}

int Hand::Total() const {
    int total = 0;
    int aces = 0;
    for (int i = 0; i < count; ++i) {
        total += cards[i].HighValue();
        if (cards[i].rank == 1) ++aces;
    }
    // Reduce aces from 11 to 1 only as far as needed.
    while (total > 21 && aces > 0) {
        total -= 10;
        --aces;
    }
    return total;
}

bool Hand::IsBlackjack() const { return count == 2 && Total() == 21; }

void Blackjack::Seed(unsigned int seed) {
    rng_ = seed == 0u ? 1u : seed;
}

void Blackjack::ForceNextCard(int rank, Suit suit) {
    if (rank < 1) rank = 1;
    if (rank > 13) rank = 13;
    if (forced_count_ >= 8) return;
    forced_[forced_count_].rank = rank;
    forced_[forced_count_].suit = suit;
    ++forced_count_;
}

void Blackjack::Draw(Card* out) {
    if (forced_count_ > 0) {
        *out = forced_[0];
        for (int i = 1; i < forced_count_; ++i) forced_[i - 1] = forced_[i];
        --forced_count_;
        return;
    }
    // xorshift32: deterministic, seeded, and good enough for a casino toy.
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    out->rank = static_cast<int>(rng_ % 13u) + 1;
    out->suit = static_cast<Suit>(rng_ % 4u);
}

bool Blackjack::DrawInto(Hand& hand) {
    if (hand.count < 0 || hand.count >= Hand::kMaxCards) return false;
    Card card;
    Draw(&card);
    return hand.AddCard(card);
}

void Blackjack::SetMessage(const char* text) {
    CopyTruncated(last_message_, sizeof last_message_, text);
}

bool Blackjack::Deal(int bet) {
    if (status_ == HandStatus::Playing || settlement_pending_) {
        SetMessage(settlement_pending_ ? "Settle the previous hand first." : "A hand is already live.");
        return false;
    }
    if (bet < kMinBet || bet > kMaxBet) {
        SetMessage("Bet must be between $100 and $500.");
        return false;
    }
    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        SetMessage("No wallet available.");
        return false;
    }
    if (economy->Cash() < bet) {
        SetMessage("Not enough cash for that bet.");
        return false;
    }
    if (!economy->TrySpend(bet, "BlackjackBet")) {
        SetMessage("Wallet could not be saved; no hand was dealt.");
        return false;
    }

    player_ = Hand{};
    dealer_ = Hand{};
    stake_ = bet;
    payout_ = 0;
    outcome_ = Outcome::None;
    settlement_pending_ = false;
    status_ = HandStatus::Playing;
    ++rounds_;

    DrawInto(player_);
    DrawInto(dealer_);
    DrawInto(player_);
    DrawInto(dealer_);

    SetMessage("Cards dealt.");

    // Natural blackjack resolves immediately: 3:2, unless the dealer also has one.
    if (player_.IsBlackjack() || dealer_.IsBlackjack()) {
        // A natural needs no dealer draw: it either beats the dealer or pushes
        // against another natural.
        Settle();
    }
    return true;
}

bool Blackjack::Hit() {
    if (status_ != HandStatus::Playing) {
        SetMessage("No live hand.");
        return false;
    }
    if (!DrawInto(player_)) {
        // Full hand: stand instead of writing past the card array.
        SetMessage("Hand limit reached; standing.");
        status_ = HandStatus::Stood;
        DealerPlay();
        Settle();
        return true;
    }
    if (player_.IsBust()) {
        status_ = HandStatus::PlayerBust;
        Settle();
    } else if (player_.Total() == 21) {
        status_ = HandStatus::Stood;
        DealerPlay();
        Settle();
    } else {
        SetMessage("Hit.");
    }
    return true;
}

bool Blackjack::Stand() {
    if (settlement_pending_) {
        // Retry only the payout; the dealer and hand are already final.
        Settle();
        return true;
    }
    if (status_ != HandStatus::Playing) {
        SetMessage("No live hand.");
        return false;
    }
    status_ = HandStatus::Stood;
    DealerPlay();
    Settle();
    return true;
}

bool Blackjack::DoubleDown() {
    if (status_ != HandStatus::Playing) {
        SetMessage("No live hand.");
        return false;
    }
    if (player_.count != 2) {
        SetMessage("Double down is only allowed on the first two cards.");
        return false;
    }
    ports::IEconomyService* economy = services_.economy;
    if (economy == nullptr) {
        SetMessage("No wallet available.");
        return false;
    }
    if (economy->Cash() < stake_) {
        SetMessage("Not enough cash to double down.");
        return false;
    }
    if (!economy->TrySpend(stake_, "BlackjackDouble")) {
        SetMessage("Wallet could not be saved; the double-down was not charged.");
        return false;
    }
    stake_ *= 2;
    if (!DrawInto(player_)) {
        status_ = HandStatus::Stood;
        DealerPlay();
        Settle();
        return true;
    }
    if (player_.IsBust()) {
        status_ = HandStatus::PlayerBust;
        Settle();
        return true;
    }
    status_ = HandStatus::Stood;
    DealerPlay();
    Settle();
    return true;
}

void Blackjack::DealerPlay() {
    // Dealer draws to 17, standing on soft 17.
    while (dealer_.Total() < 17 && dealer_.count < Hand::kMaxCards) {
        if (!DrawInto(dealer_)) break;
    }
}

Outcome Blackjack::ResolveOutcome(const Hand& player, const Hand& dealer) {
    if (player.IsBust()) return Outcome::DealerWins;
    // Naturals resolve before comparing totals: a dealer natural beats a
    // player's 3-card 21, and two naturals push.
    if (player.IsBlackjack() && dealer.IsBlackjack()) return Outcome::Push;
    if (player.IsBlackjack()) return Outcome::PlayerBlackjack;
    if (dealer.IsBlackjack()) return Outcome::DealerWins;
    if (dealer.IsBust()) return Outcome::PlayerWins;
    const int player_total = player.Total();
    const int dealer_total = dealer.Total();
    if (player_total > dealer_total) return Outcome::PlayerWins;
    if (player_total < dealer_total) return Outcome::DealerWins;
    return Outcome::Push;
}

void Blackjack::Settle() {
    ports::IEconomyService* economy = services_.economy;
    const Outcome resolved = ResolveOutcome(player_, dealer_);

    auto credit_or_hold = [&](int amount, const char* reason) -> bool {
        if (economy == nullptr) return false;
        return economy->Credit(amount, reason) == ports::CreditResult::Credited;
    };
    auto hold_for_retry = [&]() {
        status_ = HandStatus::Stood;
        outcome_ = Outcome::None;
        payout_ = 0;
        settlement_pending_ = true;
        SetMessage("Wallet could not record the payout; stand to retry.");
    };

    if (resolved == Outcome::PlayerBlackjack) {
        const int winnings = stake_ + (stake_ * 3) / 2;
        if (!credit_or_hold(winnings, "BlackjackWin")) {
            hold_for_retry();
            return;
        }
        status_ = HandStatus::Settled;
        settlement_pending_ = false;
        outcome_ = Outcome::PlayerBlackjack;
        payout_ = winnings - stake_;
        SetMessage("Blackjack! Paid 3:2.");
        return;
    }
    if (resolved == Outcome::PlayerWins) {
        if (!credit_or_hold(stake_ * 2, "BlackjackWin")) {
            hold_for_retry();
            return;
        }
        status_ = HandStatus::Settled;
        settlement_pending_ = false;
        outcome_ = Outcome::PlayerWins;
        payout_ = stake_;
        SetMessage(dealer_.IsBust() ? "Dealer busts. You win." : "You win.");
        return;
    }
    if (resolved == Outcome::Push) {
        if (!credit_or_hold(stake_, "BlackjackPush")) {
            hold_for_retry();
            return;
        }
        status_ = HandStatus::Settled;
        settlement_pending_ = false;
        outcome_ = Outcome::Push;
        payout_ = 0;
        SetMessage(player_.IsBlackjack() ? "Push. Both have blackjack."
                                         : "Push. Your stake is returned.");
        return;
    }

    status_ = HandStatus::Settled;
    settlement_pending_ = false;
    outcome_ = Outcome::DealerWins;
    payout_ = -stake_;
    if (player_.IsBust()) {
        SetMessage("Bust. You lose.");
    } else if (dealer_.IsBlackjack()) {
        SetMessage("Dealer has blackjack.");
    } else {
        SetMessage("Dealer wins.");
    }
}

}  // namespace gta6::features
