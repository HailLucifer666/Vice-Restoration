#include "wiring.h"

#include <cstdio>

namespace gta6::addon {
namespace {

bool SameText(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

}  // namespace

ports::Services Wiring::Build(const KeroseneApiV1* api, ports::Services base) {
    const kerosene::Api k(api);

    char dir[260] = {};
    if (k.GetDataDir(dir, sizeof dir) != KEROSENE_OK || dir[0] == '\0') {
        // Detach anything a previous Build may have installed: on a re-init
        // Kerosene can refuse where it previously granted, and a stale pointer
        // would be a capability that lies.
        persistence_.SetDataDir(nullptr);
        wallet_.SetPersistence(nullptr);
        catalog_.Clear();
        leonida_.Clear("no data folder from the menu host");
        catalogue_.Clear("no data folder from the menu host");
        base.persistence = nullptr;
        base.economy = nullptr;
        base.catalog = nullptr;
        // Still installed, so the garage refuses with the reason above instead
        // of falling back to invented properties.
        base.leonida = &leonida_;
        base.catalogue = &catalogue_;
        base.capabilities.persistence = false;
        base.capabilities.economy = false;
        k.Log(KEROSENE_LOG_WARNING,
              "restoration: no data folder from the menu host; wallet, saves and vehicle delivery are "
              "disabled");
        return base;
    }

    persistence_.SetDataDir(dir);
    wallet_.SetPersistence(&persistence_);
    const bool loaded = wallet_.Load();

    // The stock portfolio (stocks.dat) is attached and loaded by Restoration
    // after it seeds its tickers, using the base.persistence installed below.

    base.persistence = &persistence_;
    base.economy = &wallet_;
    base.capabilities.persistence = true;
    base.capabilities.economy = true;

    // Kerosene's model table lives beside its addons folder, two levels up from
    // ours (mods\Kerosene\addons\<id>\ -> mods\Kerosene\). Its own header is the
    // format spec: category|name[|0xKEY].
    char path[400];
    int skipped = 0;
    std::snprintf(path, sizeof path, "%s..\\..\\vehicles.txt", dir);
    const int models = catalog_.LoadFile(path, &skipped);
    base.catalog = models > 0 ? &catalog_ : nullptr;

    // Properties come from the addon's own data folder, deployed beside it.
    char data_path[400];
    std::snprintf(data_path, sizeof data_path, "%slocations.csv", dir);
    const int locations = leonida_.LoadFile(data_path);
    // The page promises three permanent keys. A table missing one would sell a
    // partial set and quarantine the missing row out of an existing save, so it
    // is refused as a whole rather than silently reduced.
    if (leonida_.valid()) {
        struct Permanent {
            const char* id;
            const char* source_id;
            int slots;
        };
        const Permanent permanent[] = {
            {"garage.port_gellhorn", "L2423", 6},
            {"safehouse.leonida_keys", "L2731", 4},
            {"garage.grassrivers", "L1495", 4},
        };
        for (const Permanent& expected : permanent) {
            const data::LocationRow* row = leonida_.Find(expected.id);
            if (row == nullptr || !SameText(row->source_id, expected.source_id) ||
                row->slots != expected.slots) {
                leonida_.Clear("property data does not match the three permanent rows");
                break;
            }
        }
    }
    const int valid_locations = leonida_.valid() ? locations : 0;
    base.leonida = &leonida_;

    char catalogue_path[400];
    std::snprintf(catalogue_path, sizeof catalogue_path, "%scatalogue.csv", dir);
    const int listings = catalogue_.LoadFile(catalogue_path);
    base.catalogue = &catalogue_;

    // First live run has never happened: say where the wallet is and what it
    // found, so a failed save is diagnosable from the log rather than inferred.
    char line[512];
    std::snprintf(line, sizeof line, "restoration: data folder %s; wallet %s", dir,
                  wallet_.corrupt() ? "CORRUPT (money features refuse)"
                                    : (loaded ? "loaded" : "fresh (no wallet.dat yet)"));
    k.Log(KEROSENE_LOG_INFO, line);

    if (valid_locations > 0) {
        std::snprintf(line, sizeof line,
                      "restoration: property data %s: %d locations; garages enabled", data_path,
                      valid_locations);
    } else {
        std::snprintf(line, sizeof line,
                      "restoration: property data %s: %s; garages disabled", data_path,
                      leonida_.Error());
    }
    k.Log(valid_locations > 0 ? KEROSENE_LOG_INFO : KEROSENE_LOG_ERROR, line);

    if (listings > 0) {
        std::snprintf(line, sizeof line, "restoration: catalogue %s: %d models for sale (%d skipped%s%s)",
                      catalogue_path, listings, catalogue_.Skipped(),
                      catalogue_.Skipped() > 0 ? ", first: " : "",
                      catalogue_.Skipped() > 0 ? catalogue_.Error() : "");
    } else {
        std::snprintf(line, sizeof line, "restoration: catalogue %s: %s; vehicle sales disabled",
                      catalogue_path, catalogue_.Error());
    }
    k.Log(listings > 0 ? KEROSENE_LOG_INFO : KEROSENE_LOG_ERROR, line);

    if (models > 0) {
        std::snprintf(line, sizeof line,
                      "restoration: vehicle data %s: %d models (%d variants skipped); delivery "
                      "enabled",
                      path, models, skipped);
    } else {
        std::snprintf(line, sizeof line,
                      "restoration: no vehicle data at %s; delivery is disabled until it exists",
                      path);
    }
    k.Log(models > 0 ? KEROSENE_LOG_INFO : KEROSENE_LOG_WARNING, line);
    return base;
}

}  // namespace gta6::addon
