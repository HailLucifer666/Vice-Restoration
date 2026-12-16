#include "data/vehicle_catalogue.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

namespace gta6::data {
namespace {

constexpr const char* kHeader = "model,name,category,price";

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

bool IsCategory(const char* value) {
    return std::strcmp(value, "Standard") == 0 || std::strcmp(value, "Supercar") == 0 ||
           std::strcmp(value, "Sports") == 0 || std::strcmp(value, "Motorcycle") == 0 ||
           std::strcmp(value, "Classic") == 0;
}

bool CopyField(char* out, std::size_t capacity, const char* value, std::size_t length) {
    if (capacity == 0 || length == 0 || length >= capacity) return false;
    std::memcpy(out, value, length);
    out[length] = '\0';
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

bool HasWhitespace(const char* value) {
    for (const char* p = value; *p != '\0'; ++p) {
        if (*p == ' ' || *p == '\t') return true;
    }
    return false;
}

}  // namespace

void VehicleCatalogue::SetError(const char* file, int line, const char* reason) {
    if (line > 0) {
        std::snprintf(error_, sizeof error_, "%s:%d: %s", file != nullptr ? file : "<data>", line,
                      reason);
    } else {
        std::snprintf(error_, sizeof error_, "%s: %s", file != nullptr ? file : "<data>", reason);
    }
    valid_ = false;
}

void VehicleCatalogue::Clear(const char* reason) {
    count_ = 0;
    skipped_ = 0;
    valid_ = false;
    error_[0] = '\0';
    if (reason != nullptr) std::snprintf(error_, sizeof error_, "%s", reason);
}

const CatalogueRow* VehicleCatalogue::At(int index) const {
    return (index >= 0 && index < count_) ? &rows_[index] : nullptr;
}

const CatalogueRow* VehicleCatalogue::Find(const char* model) const {
    for (int i = 0; i < count_; ++i) {
        if (EqualsIgnoreCase(rows_[i].model, model)) return &rows_[i];
    }
    return nullptr;
}

bool VehicleCatalogue::ParseRow(const char* line, std::size_t length, int line_number,
                                const char* file, char* skip_reason,
                                std::size_t skip_capacity) {
    const char* field_start[4];
    std::size_t field_len[4];
    int field = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= length; ++i) {
        if (i == length || line[i] == ',') {
            if (field >= 4) {
                std::snprintf(skip_reason, skip_capacity, "%s:%d: more than four fields", file,
                              line_number);
                return false;
            }
            if (i == start) {
                std::snprintf(skip_reason, skip_capacity, "%s:%d: empty field", file, line_number);
                return false;
            }
            field_start[field] = line + start;
            field_len[field] = i - start;
            ++field;
            start = i + 1;
        }
    }
    if (field != 4) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: expected four fields", file, line_number);
        return false;
    }

    CatalogueRow row;
    if (!CopyField(row.model, sizeof row.model, field_start[0], field_len[0])) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: model missing or too long", file,
                      line_number);
        return false;
    }
    if (HasWhitespace(row.model)) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: model contains whitespace", file,
                      line_number);
        return false;
    }
    if (!CopyField(row.name, sizeof row.name, field_start[1], field_len[1])) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: name missing or too long", file,
                      line_number);
        return false;
    }
    if (!CopyField(row.category, sizeof row.category, field_start[2], field_len[2]) ||
        !IsCategory(row.category)) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: category not one of the five", file,
                      line_number);
        return false;
    }
    if (!ParseInt(field_start[3], field_len[3], &row.price) || row.price < 1 ||
        row.price > 10000000) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: price must be a positive integer", file,
                      line_number);
        return false;
    }
    if (Find(row.model) != nullptr) {
        std::snprintf(skip_reason, skip_capacity, "%s:%d: duplicate model", file, line_number);
        return false;
    }

    rows_[count_++] = row;
    return true;
}

int VehicleCatalogue::LoadText(const char* text) {
    count_ = 0;
    skipped_ = 0;
    valid_ = false;
    error_[0] = '\0';
    if (text == nullptr) {
        SetError("<data>", 0, "no text");
        return 0;
    }

    const char* cursor = text;
    if (static_cast<unsigned char>(cursor[0]) == 0xEF &&
        static_cast<unsigned char>(cursor[1]) == 0xBB &&
        static_cast<unsigned char>(cursor[2]) == 0xBF) {
        cursor += 3;
    }

    bool seen_header = false;
    char first_skip_text[192] = {};
    int line_number = 0;
    while (*cursor != '\0') {
        const char* line = cursor;
        std::size_t length = 0;
        while (line[length] != '\0' && line[length] != '\n') ++length;
        cursor = line + length;
        if (*cursor == '\n') ++cursor;
        ++line_number;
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

        if (count_ >= kMaxRows) {
            SetError("<data>", line_number, "more rows than the catalogue can hold");
            return 0;
        }

        char reason[160] = {};
        if (!ParseRow(line, length, line_number, "<data>", reason, sizeof reason)) {
            ++skipped_;
            if (skipped_ == 1) {
                std::snprintf(first_skip_text, sizeof first_skip_text, "%s", reason);
            }
        }
    }

    if (!seen_header) {
        SetError("<data>", 0, "no header line");
        return 0;
    }
    if (count_ == 0) {
        SetError("<data>", 0, "no valid catalogue rows");
        return 0;
    }

    valid_ = true;
    if (first_skip_text[0] != '\0') std::snprintf(error_, sizeof error_, "%s", first_skip_text);
    return count_;
}

int VehicleCatalogue::LoadFile(const char* path) {
    count_ = 0;
    skipped_ = 0;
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
        char detail[160];
        std::snprintf(detail, sizeof detail, "%s", error_);
        std::snprintf(error_, sizeof error_, "%s (%s)", path, detail);
    }
    return loaded;
}

}  // namespace gta6::data
