#pragma once
// ---------------------------------------------------------------------------
// Casino blackjack on the Mod Wallet — mirrors the C# blackjack module
// (C# tests 55-58, 83-85).
//
// Pure rules: no natives, no UI, no randomness the tests cannot pin. The shoe is
// a deterministic generator whose seed is settable, so a hand is reproducible.
// ---------------------------------------------------------------------------

#include "ports/services.h"

namespace gta6::features {

enum class Suit : int { Clubs = 0, Diamonds = 1, Hearts = 2, Spades = 3 };

struct Card {
    int rank = 0;  // 1 (ace) .. 13 (king)
    Suit suit = Suit::Clubs;

    // Ace counts as 11 here; the hand reduces it when the total would bust.
    int HighValue() const { return rank == 1 ? 11 : (rank > 10 ? 10 : rank); }
};

enum class HandStatus : int { Playing = 0, PlayerBust = 1, PlayerBlackjack = 2, Stood = 3, Settled = 4 };

enum class Outcome : int { None = 0, PlayerWins = 1, DealerWins = 2, Push = 3, PlayerBlackjack = 4 };

struct Hand {
    static constexpr int kMaxCards = 12;
    Card cards[kMaxCards]{};
    int count = 0;

    // Bounded append. Every draw goes through this (or Blackjack::DrawInto) so a
    // full hand can never write past cards[]. Before 2026-12-15 Hit() indexed
    // cards[count++] unchecked.
    bool AddCard(Card card);

    int Total() const;      // best total, aces flexible
    bool IsBlackjack() const;  // two cards totalling 21
    bool IsBust() const { return Total() > 21; }
};

class Blackjack {
public:
    static constexpr int kMinBet = 100;
    static constexpr int kMaxBet = 500;

    explicit Blackjack(ports::Services services) : services_(services) {}

    // Seed the shoe. Deterministic: the same seed deals the same cards.
    void Seed(unsigned int seed);
    // Queue an exact card. Cards are dealt from this queue before the shoe, so a
    // test can script a whole hand. Up to 8 can be queued.
    void ForceNextCard(int rank, Suit suit);

    // Starts a round and takes the stake. Fails when the bet is out of range,
    // there is no wallet, the player cannot afford it, or a round is live.
    bool Deal(int bet);
    bool Hit();
    bool Stand();
    bool DoubleDown();  // doubles the stake, deals one card, then stands

    HandStatus status() const { return status_; }
    Outcome outcome() const { return outcome_; }
    const Hand& player() const { return player_; }
    const Hand& dealer() const { return dealer_; }
    int stake() const { return stake_; }
    int payout() const { return payout_; }  // net, positive or negative, 0 for push
    int rounds() const { return rounds_; }
    const char* last_message() const { return last_message_; }

    // Pure outcome rule, public so the dealer-natural versus 3-card 21 ordering
    // can be tested directly (the normal deal path settles a dealer natural
    // before the player can draw a third card).
    static Outcome ResolveOutcome(const Hand& player, const Hand& dealer);

private:
    void Draw(Card* out);
    bool DrawInto(Hand& hand);
    void DealerPlay();
    void Settle();
    void SetMessage(const char* text);

    ports::Services services_{};
    unsigned int rng_ = 1u;
    Card forced_[8]{};
    int forced_count_ = 0;

    Hand player_{};
    Hand dealer_{};
    int stake_ = 0;
    int payout_ = 0;
    int rounds_ = 0;
    HandStatus status_ = HandStatus::Settled;
    Outcome outcome_ = Outcome::None;
    // A winning/push settlement whose credit failed stays pending: the stake is
    // still held, the hand cannot be hit/doubled, and Stand retries the credit.
    bool settlement_pending_ = false;
    char last_message_[160] = {};
};

}  // namespace gta6::features
