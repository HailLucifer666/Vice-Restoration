#include "wiring.h"

#include <cstdio>

namespace gta6::addon {

ports::Services Wiring::Build(const KeroseneApiV1* api, ports::Services base) {
    const kerosene::Api k(api);

    char dir[260] = {};
    if (k.GetDataDir(dir, sizeof dir) != KEROSENE_OK || dir[0] == '\0') {
        // Detach anything a previous Build may have installed: on a re-init
        // Kerosene can refuse where it previously granted, and a stale pointer
        // would be a capability that lies.
        persistence_.SetDataDir(nullptr);
        wallet_.SetPersistence(nullptr);
        base.persistence = nullptr;
        base.economy = nullptr;
        base.capabilities.persistence = false;
        base.capabilities.economy = false;
        k.Log(KEROSENE_LOG_WARNING,
              "restoration: no data folder from Kerosene; wallet and saves are disabled");
        return base;
    }

    persistence_.SetDataDir(dir);
    wallet_.SetPersistence(&persistence_);
    const bool loaded = wallet_.Load();

    base.persistence = &persistence_;
    base.economy = &wallet_;
    base.capabilities.persistence = true;
    base.capabilities.economy = true;

    // First live run has never happened: say where the wallet is and what it
    // found, so a failed save is diagnosable from the log rather than inferred.
    char line[420];
    std::snprintf(line, sizeof line, "restoration: data folder %s; wallet %s", dir,
                  wallet_.corrupt() ? "CORRUPT (money features refuse)"
                                    : (loaded ? "loaded" : "fresh (no wallet.dat yet)"));
    k.Log(KEROSENE_LOG_INFO, line);
    return base;
}

}  // namespace gta6::addon
