#pragma once
// ---------------------------------------------------------------------------
// File persistence inside the addon's own data folder.
//
// Kerosene gives each addon mods\Kerosene\addons\<id>\ and nothing else, and the
// addon docs require writing only there. This implements ports::IPersistence on
// top of that folder.
//
// It lives in src/kerosene rather than src/game because the folder is a Kerosene
// concept, not a ViceHook one.
//
// Durability model: before a file is replaced its previous contents are copied to
// <name>.bak, and reads fall back to that copy. The C# suite kept three rotating
// backups; one is enough here because the data is small and the garage engine
// refuses to overwrite a ledger it cannot parse.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>

#include "ports/services.h"

namespace gta6::kerosene {

class FilePersistence final : public ports::IPersistence {
public:
    // `dir` must end with a separator or be empty. Empty disables persistence and
    // makes every call fail, which the engines treat as a hard error rather than
    // silently losing data.
    void SetDataDir(const char* dir);
    const char* DataDir() const { return dir_; }
    bool configured() const { return dir_[0] != '\0'; }

    bool Write(const char* name, const void* data, std::size_t bytes) override;
    ports::ReadStatus Read(const char* name, void* out, std::size_t bytes, std::size_t* read,
                           bool* from_backup) override;
    ports::ReadStatus ReadBackup(const char* name, void* out, std::size_t bytes,
                                 std::size_t* read) override;
    bool Remove(const char* name) override;

private:
    bool BuildPath(char* out, std::size_t capacity, const char* name, const char* suffix) const;

    char dir_[260] = {};
};

}  // namespace gta6::kerosene
