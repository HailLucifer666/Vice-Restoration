#include "kerosene/persistence.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <io.h>
#include <windows.h>

namespace gta6::kerosene {
namespace {
// Hard cap so a corrupt or hostile file cannot be slurped whole. A file larger
// than this - or larger than the caller's buffer - is reported, never truncated
// and handed back as if it parsed.
constexpr std::size_t kMaxFile = 256 * 1024;

// Reads exactly one path. Zero bytes is success with *bytes_read == 0; the
// caller decides whether that is a fresh state or a truncated write.
ports::ReadStatus ReadOneFile(const char* path, void* out, std::size_t bytes,
                              std::size_t* bytes_read) {
    if (bytes_read != nullptr) *bytes_read = 0;
    if (path == nullptr || out == nullptr || bytes == 0) return ports::ReadStatus::Unreadable;

    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        return errno == ENOENT ? ports::ReadStatus::Absent : ports::ReadStatus::Unreadable;
    }

    const std::size_t want = bytes < kMaxFile ? bytes : kMaxFile;
    const std::size_t n = std::fread(out, 1, want, f);
    const bool failed = std::ferror(f) != 0;

    // One byte past the buffer means the file does not fit. Reporting that is
    // the whole point: the old code capped at 256 KB and returned success, so
    // the ledger parsed a prefix and called the rest corrupt.
    bool too_large = false;
    if (!failed) too_large = std::fgetc(f) != EOF;

    std::fclose(f);
    if (failed) return ports::ReadStatus::Unreadable;
    if (too_large) return ports::ReadStatus::TooLarge;
    if (bytes_read != nullptr) *bytes_read = n;
    return ports::ReadStatus::Ok;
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
    char temp[400];
    if (!BuildPath(path, sizeof path, name, nullptr)) return false;
    if (!BuildPath(backup, sizeof backup, name, ".bak")) return false;
    if (!BuildPath(temp, sizeof temp, name, ".tmp")) return false;

    // The primary is only ever replaced by a complete file (rename below), so
    // copying it aside here cannot capture a half-written ledger.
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

    // Write to a temp file, fail it closed, then rename over the primary. A
    // crash mid-write leaves the previous file intact instead of a truncated
    // one, which is the case the single .bak fallback could not see.
    FILE* f = std::fopen(temp, "wb");
    if (f == nullptr) return false;

    bool ok = true;
    if (bytes != 0 && std::fwrite(data, 1, bytes, f) != bytes) ok = false;
    if (std::fflush(f) != 0) ok = false;
    if (ok && _commit(_fileno(f)) != 0) ok = false;
    if (std::fclose(f) != 0) ok = false;
    if (!ok) {
        std::remove(temp);
        return false;
    }

    if (!MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
        std::remove(temp);
        return false;
    }
    return true;
}

ports::ReadStatus FilePersistence::Read(const char* name, void* out, std::size_t bytes,
                                        std::size_t* read, bool* from_backup) {
    if (read != nullptr) *read = 0;
    if (from_backup != nullptr) *from_backup = false;
    if (!configured() || name == nullptr || out == nullptr) return ports::ReadStatus::Unreadable;

    char path[400];
    char backup[400];
    if (!BuildPath(path, sizeof path, name, nullptr)) return ports::ReadStatus::Unreadable;
    if (!BuildPath(backup, sizeof backup, name, ".bak")) return ports::ReadStatus::Unreadable;

    std::size_t primary_bytes = 0;
    const ports::ReadStatus primary = ReadOneFile(path, out, bytes, &primary_bytes);
    if (primary == ports::ReadStatus::Ok && primary_bytes > 0) {
        if (read != nullptr) *read = primary_bytes;
        return ports::ReadStatus::Ok;
    }

    std::size_t backup_bytes = 0;
    const ports::ReadStatus secondary = ReadOneFile(backup, out, bytes, &backup_bytes);
    if (secondary == ports::ReadStatus::Ok && backup_bytes > 0) {
        if (read != nullptr) *read = backup_bytes;
        if (from_backup != nullptr) *from_backup = true;
        return ports::ReadStatus::Ok;
    }

    // Neither file holds a usable state. Report the most specific reason so the
    // log can say "too large" or "unreadable" instead of "missing".
    if (primary == ports::ReadStatus::TooLarge || secondary == ports::ReadStatus::TooLarge) {
        return ports::ReadStatus::TooLarge;
    }
    if (primary == ports::ReadStatus::Unreadable || secondary == ports::ReadStatus::Unreadable) {
        return ports::ReadStatus::Unreadable;
    }
    return ports::ReadStatus::Absent;
}

ports::ReadStatus FilePersistence::ReadBackup(const char* name, void* out, std::size_t bytes,
                                              std::size_t* read) {
    if (read != nullptr) *read = 0;
    if (!configured() || name == nullptr || out == nullptr) return ports::ReadStatus::Unreadable;

    char backup[400];
    if (!BuildPath(backup, sizeof backup, name, ".bak")) return ports::ReadStatus::Unreadable;
    return ReadOneFile(backup, out, bytes, read);
}

bool FilePersistence::Remove(const char* name) {
    if (!configured() || name == nullptr) return false;
    char path[400];
    if (!BuildPath(path, sizeof path, name, nullptr)) return false;
    if (std::remove(path) == 0) return true;
    return errno == ENOENT;  // already gone is the state the caller wanted
}

}  // namespace gta6::kerosene
