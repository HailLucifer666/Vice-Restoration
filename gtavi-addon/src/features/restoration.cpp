#include "features/restoration.h"

#include <cstdio>
#include <cstring>

#include "data/leonida_data.h"
#include "data/vehicle_catalogue.h"

namespace gta6::features {
namespace {
Category CategoryFor(const char* name) {
    if (std::strcmp(name, "Supercar") == 0) return Category::Supercar;
    if (std::strcmp(name, "Sports") == 0) return Category::Sports;
    if (std::strcmp(name, "Motorcycle") == 0) return Category::Motorcycle;
    if (std::strcmp(name, "Classic") == 0) return Category::Classic;
    return Category::Standard;
}
}  // namespace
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

Restoration::Restoration(ports::Services services)
    : services_(services),
      car_theft_(services),
      wanted_(services),
      arsenal_(services),
      garage_(services),
      blackjack_(services),
      stocks_(services) {
    SeedCatalogue();

    // The tickers seeded above are the known market catalogue. A saved
    // portfolio now overrides each known symbol's price and holdings and
    // restores the RNG and totals. Loading after seeding (never before) is what
    // keeps a restart from resetting saved holdings back to the seed prices.
    stocks_.SetPersistence(services_.persistence);
    stocks_.Load();
}

void Restoration::SeedCatalogue() {
    // Properties come from the bundled CSV. Zero registered means the table is
    // missing or invalid, and the garage then refuses every operation with this
    // reason instead of falling back to the invented placeholders this code
    // used to register.
    const data::LeonidaData* locations = services_.leonida;
    if (locations == nullptr) {
        CopyTruncated(data_error_, sizeof data_error_, "property data not installed");
    } else if (!locations->valid()) {
        CopyTruncated(data_error_, sizeof data_error_, locations->Error());
    } else {
        for (int i = 0; i < locations->Count(); ++i) {
            const data::LocationRow* row = locations->At(i);
            if (row == nullptr) continue;
            if (!garage_.RegisterGarage(row->id, row->name, row->x, row->y, row->z, row->radius,
                                        row->slots, row->price, row->height_known)) {
                CopyTruncated(data_error_, sizeof data_error_, "a property row was rejected");
            }
        }
    }

    // Listings come from data/leonida/catalogue.csv. If it is missing or has no
    // valid rows, nothing is for sale; owned cars stay in the ledger and can
    // still be delivered while the model table resolves their keys.
    const data::VehicleCatalogue* catalogue = services_.catalogue;
    if (catalogue == nullptr) {
        CopyTruncated(catalogue_error_, sizeof catalogue_error_, "vehicle catalogue not installed");
    } else if (!catalogue->valid()) {
        CopyTruncated(catalogue_error_, sizeof catalogue_error_, catalogue->Error());
    } else {
        for (int i = 0; i < catalogue->Count(); ++i) {
            const data::CatalogueRow* row = catalogue->At(i);
            if (row == nullptr) continue;
            if (!garage_.RegisterVehicleModel(row->model, row->name, row->price,
                                              CategoryFor(row->category))) {
                CopyTruncated(catalogue_error_, sizeof catalogue_error_,
                              "a catalogue row was rejected");
            }
        }
    }

    stocks_.Seed(20261211u);
    stocks_.RegisterTicker("LCN1", "Liberty City National", 120);
    stocks_.RegisterTicker("LCN2", "Leonida Holdings", 75);
    stocks_.RegisterTicker("BETA", "Beta Pharmaceuticals", 240);
}

bool Restoration::SetSwitch(Switch which, bool on) {
    const int i = static_cast<int>(which);
    if (i < 0 || i >= static_cast<int>(Switch::_Count)) {
        SetError("Unknown switch id");
        return false;
    }
    state_.switches[i] = on;

    // Each switch drives the one field its C# controller used.
    switch (which) {
        case Switch::CarTheft:
            car_theft_.set_instant_unlock(on && state_.master);
            break;
        case Switch::Wanted:
            wanted_.set_classic_cooldown_enabled(on && state_.master);
            break;
        case Switch::Arsenal:
            arsenal_.set_zone_restore_enabled(on && state_.master);
            break;
        default:
            break;
    }
    return true;
}

void Restoration::SetMaster(bool on) {
    state_.master = on;

    car_theft_.set_enabled(on);
    wanted_.set_enabled(on);
    arsenal_.set_enabled(on);

    if (on) {
        // Mirror the C# modules' Start(): the switches keep the values the
        // player set, and each module re-initialises its own state.
        car_theft_.set_instant_unlock(state_.switches[static_cast<int>(Switch::CarTheft)]);
        wanted_.set_classic_cooldown_enabled(state_.switches[static_cast<int>(Switch::Wanted)]);
        arsenal_.set_zone_restore_enabled(state_.switches[static_cast<int>(Switch::Arsenal)]);

        car_theft_.Start();
        wanted_.Start();
        arsenal_.Start();
    } else {
        for (int i = 0; i < static_cast<int>(Switch::_Count); ++i) state_.switches[i] = false;
        car_theft_.set_instant_unlock(false);
        wanted_.set_classic_cooldown_enabled(false);
        arsenal_.set_zone_restore_enabled(false);

        // Stop() on the arsenal writes equip-allow back to true, which is the
        // one thing teardown must always do.
        car_theft_.Stop();
        wanted_.Stop();
        arsenal_.Stop();
    }
}

int Restoration::GameTimeMs() const {
    if (services_.player != nullptr) return services_.player->GameTimeMs();
    return internal_time_ms_;
}

void Restoration::Tick(double dt_seconds) {
    if (dt_seconds > 0.0) state_.seconds_running += dt_seconds;

    // The fallback clock keeps running even when the game seam is unwired, so
    // the scheduler behaves the same in tests as in game.
    if (services_.player == nullptr) {
        internal_time_ms_ += static_cast<int>(dt_seconds * 1000.0);
    }

    FastTick();

    slow_accum_ms_ += static_cast<int>(dt_seconds * 1000.0);
    if (!has_slow_run_ || slow_accum_ms_ >= kSlowIntervalMs) {
        slow_accum_ms_ = 0;
        has_slow_run_ = true;
        SlowTick(GameTimeMs());
    }
}

void Restoration::FastTick() { arsenal_.FastTick(); }

void Restoration::SlowTick(int game_time_ms) {
    ++state_.slow_ticks;

    // The garage always reconciles, even with the master switch off: a record
    // left Out after a crash or restart should not stay stuck. It only touches
    // the game when it has a live handle.
    garage_.SlowTick(game_time_ms);

    // The scheduler only ticks effect modules whose IsEnabled is true. Master off
    // therefore means no native work at all, not "work that decides to do nothing".
    if (!state_.master) return;

    car_theft_.SlowTick(game_time_ms);
    wanted_.SlowTick(game_time_ms);
    arsenal_.SlowTick(game_time_ms);
}

void Restoration::ApplyEffectsOff() { SetMaster(false); }

void Restoration::OnEntitySpawned(int kind, std::uint64_t model) {
    ++state_.spawns_seen;
    state_.last_spawn_kind = kind;
    state_.last_spawn_model = static_cast<std::int64_t>(model);
}

void Restoration::OnTeleported(float /*x*/, float /*y*/, float /*z*/, bool /*water*/) {
    ++state_.teleports_seen;
}

const char* Restoration::BlockReason() const {
    if (!state_.master) return "master switch is off";
    if (services_.player == nullptr) return "game seam not wired yet";

    ports::IPlayerService* p = services_.player;
    if (p->IsOnlineSession()) return "Online session: disabled by design";
    if (!p->IsPlayerReady()) return "no player yet";
    if (p->IsPaused()) return "game paused";
    if (p->IsInCutscene()) return "cutscene";
    if (p->IsLoading()) return "loading";
    return nullptr;
}

void Restoration::Describe(char* out, std::size_t capacity) const {
    if (out == nullptr || capacity == 0) return;

    if (state_.last_error[0] != '\0') {
        std::snprintf(out, capacity, "ERR: %s", state_.last_error);
        return;
    }

    const int wired = services_.capabilities.Wired();
    std::snprintf(out, capacity, "%d/%d on - %.0fs - ports %d/%d", state_.EffectsOnCount(),
                  static_cast<int>(Switch::_Count), state_.seconds_running, wired,
                  ports::Capabilities::kTotal);
}

void Restoration::SetError(const char* message) {
    CopyTruncated(state_.last_error, sizeof state_.last_error, message);
}

}  // namespace gta6::features
