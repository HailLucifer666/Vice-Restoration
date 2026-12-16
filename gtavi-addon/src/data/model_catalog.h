#pragma once
// ---------------------------------------------------------------------------
// Model names to GTA VI's 64-bit model keys.
//
// GTA VI does not take model names: every model is identified by the low 64
// bits of MurmurHash3_x64_128 (seed 0) of its lower-case name. Kerosene's
// vehicles.txt lists the game's 327 vehicle models and computes the same keys,
// so parsing that file gives both the key and the list of names the game
// actually accepts — a typo in a hand-written catalogue cannot slip through.
//
// The hash is a port of Kerosene's util::modelKey, which was checked against
// all 327 keys of the game's model table. The player key below is its published
// test vector and is pinned in the tests.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

#include "ports/services.h"

namespace gta6::data {

// Low 64 bits of MurmurHash3_x64_128(seed 0) of the lower-case name.
std::uint64_t ModelKey(const char* name);

// A ledger token is either a model name ("emerus") or a key ("0x0123..."),
// because TryGetCurrentPlayerVehicleInfo can only read a key off an entity.
// Returns false for an empty token or a malformed key.
bool ParseModelId(const char* token, std::uint64_t* out);

// The key a delivered car must come back as. A stored name resolves through the
// table, whose explicit third-column key need not equal MurmurHash3(name); a
// stored 0x… token parses directly; with no table the name hashes.
bool ResolveExpectedKey(const ports::IModelCatalog* catalog, const char* token, std::uint64_t* out);

class ModelCatalog final : public ports::IModelCatalog {
public:
    static constexpr int kMaxEntries = 512;
    static constexpr std::size_t kMaxFileBytes = 512 * 1024;

    // vehicles.txt: category|name or category|name|0xKEY[|display setup].
    // Returns the number of models added; 0 when the file is absent. A file
    // that exists but yields no model also returns 0 — the caller treats both
    // as "no data", which is the honest answer either way.
    int LoadFile(const char* path, int* skipped = nullptr);
    int LoadText(const char* text, int* skipped = nullptr);
    void Clear();

    bool Ready() const override { return count_ > 0; }
    int Count() const override { return count_; }
    const ports::ModelEntry* At(int index) const override;
    const ports::ModelEntry* Find(const char* name) const override;
    const ports::ModelEntry* FindByKey(std::uint64_t key) const override;
private:
    ports::ModelEntry entries_[kMaxEntries] = {};
    int count_ = 0;
};

}  // namespace gta6::data
