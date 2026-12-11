#include "kerosene/persistence.h"

#include <cstdio>
#include <cstring>

namespace gta6::kerosene {
namespace {
// Small enough to hold any ledger this addon writes, and a hard cap so a corrupt
// or hostile file cannot be slurped whole.
constexpr std::size_t kMaxFile = 256 * 1024;

// Reads exactly one path; the .bak fallback lives in Read(), not here.
// `bytes_read` is 0 when the file is empty, which the caller treats as a
// truncated write rather than a valid empty state.
bool ReadOneFile(const char* path, void* out, std::size_t bytes, std::size_t* bytes_read) {
    if (bytes_read != nullptr) *bytes_read = 0;

    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return false;

    if (bytes > kMaxFile) bytes = kMaxFile;
    const std::size_t n = std::fread(out, 1, bytes, f);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);

    if (failed) return false;
    if (bytes_read != nullptr) *bytes_read = n;
    return true;
}
}  // namespace

void FilePersistence::SetDataDir(const char* dir) {
    if (dir == nullptr) {
        dir_[0] = '\0';
        return;
    }
    std::snprintf(dir_, sizeof dir_, "%s", dir);
}

bool FilePersistence::BuildPath(char* out, std::size_t capacity, const char* name,
                                const char* suffix) const {
    if (out == nullptr || capacity == 0 || name == nullptr) return false;
    const int written = std::snprintf(out, capacity, "%s%s%s", dir_, name, suffix != nullptr ? suffix : "");
    return written > 0 && static_cast<std::size_t>(written) < capacity;
}

bool FilePersistence::Write(const char* name, const void* data, std::size_t bytes) {
    if (!configured() || name == nullptr || (data == nullptr && bytes != 0)) return false;

    char path[400];
    char backup[400];
    if (!BuildPath(path, sizeof path, name, nullptr)) return false;
    if (!BuildPath(backup, sizeof backup, name, ".bak")) return false;

    // Copy the current contents aside first, so a failed write leaves a
    // recoverable previous state rather than nothing.
    if (FILE* existing = std::fopen(path, "rb")) {
        if (FILE* side = std::fopen(backup, "wb")) {
            char buffer[4096];
            std::size_t n = 0;
            while ((n = std::fread(buffer, 1, sizeof buffer, existing)) > 0) {
                if (std::fwrite(buffer, 1, n, side) != n) break;
            }
            std::fclose(side);
        }
        std::fclose(existing);
    }

    FILE* f = std::fopen(path, "wb");
    if (f == nullptr) return false;

    bool ok = true;
    if (bytes != 0) ok = std::fwrite(data, 1, bytes, f) == bytes;
    if (std::fflush(f) != 0) ok = false;
    if (std::fclose(f) != 0) ok = false;
    return ok;
}

bool FilePersistence::Read(const char* name, void* out, std::size_t bytes, std::size_t* read) {
    if (read != nullptr) *read = 0;
    if (!configured() || name == nullptr || out == nullptr) return false;

    char path[400];
    char backup[400];
    if (!BuildPath(path, sizeof path, name, nullptr)) return false;
    if (!BuildPath(backup, sizeof backup, name, ".bak")) return false;

    std::size_t primary_bytes = 0;
    if (ReadOneFile(path, out, bytes, &primary_bytes) && primary_bytes > 0) {
        if (read != nullptr) *read = primary_bytes;
        return true;
    }

    // A missing, unreadable or zero-byte primary is the shape a crash-truncated
    // write leaves. Write() put the previous contents in <name>.bak, so recover
    // from there before reporting the file gone.
    return ReadOneFile(backup, out, bytes, read);
}

}  // namespace gta6::kerosene
