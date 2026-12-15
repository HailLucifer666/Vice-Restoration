#include "data/leonida_data.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

namespace gta6::data {
namespace {

constexpr const char* kHeader =
    "id,source_id,name,x,y,z_source,radius_m,slots,price";

bool EqualsIgnoreCase(const char* a, const char* b) {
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

bool CopyField(char* out, std::size_t capacity, const char* value, std::size_t length) {
    if (capacity == 0 || length == 0 || length >= capacity) return false;
    std::memcpy(out, value, length);
    out[length] = '\0';
    return true;
}

bool ParseFloat(const char* value, std::size_t length, float* out) {
    char buffer[64];
    if (!CopyField(buffer, sizeof buffer, value, length)) return false;
    char* end = nullptr;
    const float parsed = std::strtof(buffer, &end);
    if (end == buffer || *end != '\0' || !std::isfinite(parsed)) return false;
    *out = parsed;
    return true;
}

bool ParseInt(const char* value, std::size_t length, int* out) {
    if (length == 0 || length > 9) return false;
    int parsed = 0;
    for (std::size_t i = 0; i < length; ++i) {
        if (value[i] < '0' || value[i] > '9') return false;
        parsed = parsed * 10 + (value[i] - '0');
    }
    *out = parsed;
    return true;
}

}  // namespace

void LeonidaData::SetError(const char* file, int line, const char* reason) {
    if (line > 0) {
        std::snprintf(error_, sizeof error_, "%s:%d: %s", file != nullptr ? file : "<data>", line,
                      reason);
    } else {
        std::snprintf(error_, sizeof error_, "%s: %s", file != nullptr ? file : "<data>", reason);
    }
    valid_ = false;
}

void LeonidaData::Clear(const char* reason) {
    count_ = 0;
    valid_ = false;
    error_[0] = '\0';
    if (reason != nullptr) CopyField(error_, sizeof error_, reason, std::strlen(reason));
}

const LocationRow* LeonidaData::At(int index) const {
    return (index >= 0 && index < count_) ? &rows_[index] : nullptr;
}

const LocationRow* LeonidaData::Find(const char* id) const {
    for (int i = 0; i < count_; ++i) {
        if (EqualsIgnoreCase(rows_[i].id, id)) return &rows_[i];
    }
    return nullptr;
}

const LocationRow* LeonidaData::FindBySource(const char* source_id) const {
    for (int i = 0; i < count_; ++i) {
        if (EqualsIgnoreCase(rows_[i].source_id, source_id)) return &rows_[i];
    }
    return nullptr;
}

bool LeonidaData::ParseRow(const char* line, std::size_t length, int line_number,
                           const char* file) {
    if (count_ >= kMaxLocations) {
        SetError(file, line_number, "more rows than the ledger can hold");
        return false;
    }

    // Strict: no quoting, no trimming, exactly nine non-empty fields.
    const char* field_start[9];
    std::size_t field_len[9];
    int field = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= length; ++i) {
        if (i == length || line[i] == ',') {
            if (field >= 9) {
                SetError(file, line_number, "more than nine fields");
                return false;
            }
            if (i == start) {
                SetError(file, line_number, "empty field");
                return false;
            }
            field_start[field] = line + start;
            field_len[field] = i - start;
            ++field;
            start = i + 1;
        }
    }
    if (field != 9) {
        SetError(file, line_number, "expected nine fields");
        return false;
    }

    LocationRow row;
    if (!CopyField(row.id, sizeof row.id, field_start[0], field_len[0])) {
        SetError(file, line_number, "id missing or too long");
        return false;
    }
    if (!CopyField(row.source_id, sizeof row.source_id, field_start[1], field_len[1])) {
        SetError(file, line_number, "source_id missing or too long");
        return false;
    }
    // Ids are ledger keys and source ids are lookup keys: a stray space makes a
    // row that looks right and never matches again.
    for (const char* p = row.id; *p != '\0'; ++p) {
        if (*p == ' ' || *p == '\t') {
            SetError(file, line_number, "id contains whitespace");
            return false;
        }
    }
    for (const char* p = row.source_id; *p != '\0'; ++p) {
        if (*p == ' ' || *p == '\t') {
            SetError(file, line_number, "source_id contains whitespace");
            return false;
        }
    }
    if (!CopyField(row.name, sizeof row.name, field_start[2], field_len[2])) {
        SetError(file, line_number, "name missing or too long");
        return false;
    }
    if (row.name[0] == ' ' || row.name[std::strlen(row.name) - 1] == ' ') {
        SetError(file, line_number, "name has leading or trailing whitespace");
        return false;
    }

    if (!ParseFloat(field_start[3], field_len[3], &row.x) ||
        !ParseFloat(field_start[4], field_len[4], &row.y)) {
        SetError(file, line_number, "x/y are not finite numbers");
        return false;
    }

    // "ground" means the source stores z=0 for "find the ground"; anything
    // else is a measured height and must be finite.
    static const char kGround[] = "ground";
    if (field_len[5] == sizeof kGround - 1 &&
        std::memcmp(field_start[5], kGround, sizeof kGround - 1) == 0) {
        row.height_known = false;
        row.z = 0.0f;
    } else {
        if (!ParseFloat(field_start[5], field_len[5], &row.z)) {
            SetError(file, line_number, "z_source is neither 'ground' nor a number");
            return false;
        }
        row.height_known = true;
    }

    if (!ParseFloat(field_start[6], field_len[6], &row.radius) || row.radius <= 0.0f ||
        row.radius > 200.0f) {
        SetError(file, line_number, "radius must be in (0, 200]");
        return false;
    }
    if (!ParseInt(field_start[7], field_len[7], &row.slots) || row.slots < 1 ||
        row.slots > kMaxSlots) {
        SetError(file, line_number, "slots must be 1..20");
        return false;
    }
    if (!ParseInt(field_start[8], field_len[8], &row.price) || row.price < 1 ||
        row.price > 100000000) {
        SetError(file, line_number, "price must be a positive integer");
        return false;
    }

    for (int i = 0; i < count_; ++i) {
        if (EqualsIgnoreCase(rows_[i].id, row.id)) {
            SetError(file, line_number, "duplicate id");
            return false;
        }
        if (EqualsIgnoreCase(rows_[i].source_id, row.source_id)) {
            SetError(file, line_number, "duplicate source_id");
            return false;
        }
    }

    rows_[count_++] = row;
    return true;
}

int LeonidaData::LoadText(const char* text) {
    count_ = 0;
    valid_ = false;
    error_[0] = '\0';
    if (text == nullptr) {
        SetError("<data>", 0, "no text");
        return 0;
    }

    const char* cursor = text;
    // A UTF-8 BOM is what a spreadsheet exports; accept and drop it.
    if (static_cast<unsigned char>(cursor[0]) == 0xEF &&
        static_cast<unsigned char>(cursor[1]) == 0xBB &&
        static_cast<unsigned char>(cursor[2]) == 0xBF) {
        cursor += 3;
    }

    bool seen_header = false;
    int line_number = 0;
    while (*cursor != '\0') {
        const char* line = cursor;
        std::size_t length = 0;
        while (line[length] != '\0' && line[length] != '\n') ++length;
        cursor = line + length;
        if (*cursor == '\n') ++cursor;
        ++line_number;
        // CRLF: drop the carriage return, it is a line ending, not data.
        if (length > 0 && line[length - 1] == '\r') --length;

        if (length == 0) continue;
        if (line[0] == '#') continue;

        if (!seen_header) {
            const std::size_t header_len = std::strlen(kHeader);
            if (length != header_len || std::memcmp(line, kHeader, header_len) != 0) {
                SetError("<data>", line_number, "header line does not match");
                return 0;
            }
            seen_header = true;
            continue;
        }

        if (!ParseRow(line, length, line_number, "<data>")) return 0;
    }

    if (!seen_header) {
        SetError("<data>", 0, "no header line");
        return 0;
    }
    if (count_ == 0) {
        SetError("<data>", 0, "no location rows");
        return 0;
    }

    valid_ = true;
    return count_;
}

int LeonidaData::LoadFile(const char* path) {
    count_ = 0;
    valid_ = false;
    error_[0] = '\0';
    if (path == nullptr) {
        SetError("<data>", 0, "no path");
        return 0;
    }

    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        SetError(path, 0, "cannot open");
        return 0;
    }

    // Heap rather than the init fiber stack: the CSV can be up to 64 KiB and the
    // fiber stack is shared with Kerosene.
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[kMaxFileBytes + 1]);
    if (!buffer) {
        std::fclose(f);
        SetError(path, 0, "out of memory reading file");
        return 0;
    }
    const std::size_t n = std::fread(buffer.get(), 1, kMaxFileBytes + 1, f);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    if (failed) {
        SetError(path, 0, "read failed");
        return 0;
    }
    if (n > kMaxFileBytes) {
        SetError(path, 0, "file larger than 64 KB");
        return 0;
    }
    buffer[n] = '\0';

    const int loaded = LoadText(buffer.get());
    if (!valid_) {
        // LoadText reports against "<data>"; put the real path back in.
        char detail[160];
        std::snprintf(detail, sizeof detail, "%s", error_);
        std::snprintf(error_, sizeof error_, "%s (%s)", path, detail);
    }
    return loaded;
}

}  // namespace gta6::data
