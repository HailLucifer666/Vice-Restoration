#pragma once
// ---------------------------------------------------------------------------
// Production service assembly, kept out of the .asi shell so it can be tested.
//
// Kerosene is the only source of the addon's writable folder, and the Mod Wallet
// is the only economy service this build has. Both must be installed together:
// a wallet with nowhere to write would let a purchase vanish on restart, and a
// persistence layer nobody hands to the features is the exact "stub shipped"
// defect this file exists to make impossible to repeat.
//
// This lives in restoration_core (not the ViceHook target) because it speaks to
// Kerosene only; the game adapters arrive in `base`.
// ---------------------------------------------------------------------------

#include "data/leonida_data.h"
#include "data/model_catalog.h"
#include "data/vehicle_catalogue.h"
#include "features/wallet.h"
#include "kerosene/api.h"
#include "kerosene/persistence.h"
#include "ports/services.h"

namespace gta6::addon {

class Wiring {
public:
    Wiring() = default;
    Wiring(const Wiring&) = delete;
    Wiring& operator=(const Wiring&) = delete;

    // Asks Kerosene for the data folder, points a FilePersistence at it, loads
    // the wallet and the vehicle model table, then replaces base.persistence,
    // base.economy and base.catalog with the real ones and sets both capability
    // flags from what actually happened.
    //
    // When Kerosene refuses a folder, all of them stay null and both flags
    // false: the money features then say "No wallet available" and the garage
    // says the vehicle data is missing, instead of silently failing every
    // transaction and every delivery.
    ports::Services Build(const KeroseneApiV1* api, ports::Services base);

    kerosene::FilePersistence& persistence() { return persistence_; }
    const kerosene::FilePersistence& persistence() const { return persistence_; }
    features::Wallet& wallet() { return wallet_; }
    const features::Wallet& wallet() const { return wallet_; }
    data::ModelCatalog& catalog() { return catalog_; }
    const data::ModelCatalog& catalog() const { return catalog_; }
    data::LeonidaData& leonida() { return leonida_; }
    const data::LeonidaData& leonida() const { return leonida_; }
    data::VehicleCatalogue& catalogue() { return catalogue_; }
    const data::VehicleCatalogue& catalogue() const { return catalogue_; }

private:
    kerosene::FilePersistence persistence_;
    features::Wallet wallet_;
    data::ModelCatalog catalog_;
    data::LeonidaData leonida_;
    data::VehicleCatalogue catalogue_;
};

}  // namespace gta6::addon
