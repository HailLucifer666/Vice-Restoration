#include "data/model_catalog.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace gta6::data {
namespace {

constexpr std::uint64_t kC1 = 0x87c37b91114253d5ULL;
constexpr std::uint64_t kC2 = 0x4cf5ad432745937fULL;

std::uint64_t Rotl64(std::uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }

std::uint64_t Fmix64(std::uint64_t k) {
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

char LowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool EqualsIgnoreCase(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) return false;
    while (*a != '\0' && *b != '\0') {
        if (LowerAscii(*a) != LowerAscii(*b)) return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

void CopyTruncated(char* out, std::size_t capacity, const char* text, std::size_t length) {
    if (out == nullptr || capacity == 0) return;
    if (text == nullptr) {
        out[0] = '\0';
        return;
    }
    const std::size_t take = length < capacity - 1 ? length : capacity - 1;
    std::memcpy(out, text, take);
    out[take] = '\0';
}

char* Trim(char* s) {
    while (*s == ' ' || *s == '\t') ++s;
    char* end = s + std::strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) --end;
    *end = '\0';
    return s;
}

int HexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "0x" followed by 1..16 hex digits.
bool ParseHexKey(const char* text, std::uint64_t* out) {
    if (text == nullptr || out == nullptr) return false;
    if (text[0] != '0' || (text[1] != 'x' && text[1] != 'X')) return false;
    std::uint64_t value = 0;
    int digits = 0;
    for (const char* p = text + 2; *p != '\0'; ++p, ++digits) {
        const int d = HexDigit(*p);
        if (d < 0 || digits >= 16) return false;
        value = (value << 4) | static_cast<std::uint64_t>(d);
    }
    if (digits == 0) return false;
    *out = value;
    return true;
}

}  // namespace

std::uint64_t ModelKey(const char* name) {
    if (name == nullptr) return 0;

    // The name is lower-cased first; that is what the game hashes.
    std::size_t len = std::strlen(name);
    std::uint64_t h1 = 0, h2 = 0;
    const std::size_t nblocks = len / 16;

    auto block_word = [name](std::size_t offset) {
        std::uint64_t word = 0;
        for (int i = 7; i >= 0; --i) {
            word = (word << 8) | static_cast<unsigned char>(LowerAscii(name[offset + static_cast<std::size_t>(i)]));
        }
        return word;
    };

    for (std::size_t i = 0; i < nblocks; ++i) {
        std::uint64_t k1 = block_word(i * 16);
        std::uint64_t k2 = block_word(i * 16 + 8);
        k1 *= kC1;
        k1 = Rotl64(k1, 31);
        k1 *= kC2;
        h1 ^= k1;
        h1 = Rotl64(h1, 27);
        h1 += h2;
        h1 = h1 * 5 + 0x52dce729;
        k2 *= kC2;
        k2 = Rotl64(k2, 33);
        k2 *= kC1;
        h2 ^= k2;
        h2 = Rotl64(h2, 31);
        h2 += h1;
        h2 = h2 * 5 + 0x38495ab5;
    }

    // Tail: the last (len % 16) bytes, little-endian, exactly as Kerosene's
    // switch-based implementation assembles them.
    const std::size_t tail_len = len & 15;
    std::uint64_t k1 = 0, k2 = 0;
    for (std::size_t i = 0; i < tail_len; ++i) {
        const std::uint64_t byte = static_cast<unsigned char>(LowerAscii(name[nblocks * 16 + i]));
        if (i < 8) {
            k1 |= byte << (8 * i);
        } else {
            k2 |= byte << (8 * (i - 8));
        }
    }
    if (tail_len > 8) {
        k2 *= kC2;
        k2 = Rotl64(k2, 33);
        k2 *= kC1;
        h2 ^= k2;
    }
    if (tail_len > 0) {
        k1 *= kC1;
        k1 = Rotl64(k1, 31);
        k1 *= kC2;
        h1 ^= k1;
    }

    h1 ^= len;
    h2 ^= len;
    h1 += h2;
    h2 += h1;
    h1 = Fmix64(h1);
    h2 = Fmix64(h2);
    h1 += h2;
    return h1;
}

bool ParseModelId(const char* token, std::uint64_t* out) {
    if (token == nullptr || out == nullptr) return false;
    while (*token == ' ' || *token == '\t') ++token;
    if (*token == '\0') return false;
    if (token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) return ParseHexKey(token, out);
    *out = ModelKey(token);
    return true;
}

bool ResolveExpectedKey(const ports::IModelCatalog* catalog, const char* token, std::uint64_t* out) {
    if (token == nullptr || out == nullptr) return false;
    std::uint64_t key = 0;
    if (!ParseModelId(token, &key) || key == 0) return false;
    const char* trimmed = token;
    while (*trimmed == ' ' || *trimmed == '\t') ++trimmed;
    const bool by_key = trimmed[0] == '0' && (trimmed[1] == 'x' || trimmed[1] == 'X');
    // A name must resolve through the table when there is one: an explicit
    // third-column key need not equal MurmurHash3(name), and the old hash-only
    // answer made such a car deliverable once and then "a different vehicle".
    if (!by_key && catalog != nullptr && catalog->Ready()) {
        const ports::ModelEntry* entry = catalog->Find(trimmed);
        if (entry != nullptr && entry->key != 0) key = entry->key;
    }
    *out = key;
    return true;
}

int ModelCatalog::LoadFile(const char* path, int* skipped) {
    if (skipped != nullptr) *skipped = 0;
    Clear();
    if (path == nullptr) return 0;

    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return 0;

    // Heap, not the init fiber stack: this is up to 512 KiB and the fiber stack
    // is shared with Kerosene's own work. Read one byte past the cap to tell an
    // oversized file from a complete one instead of parsing a prefix.
    std::unique_ptr<char[]> buffer(new (std::nothrow) char[kMaxFileBytes + 1]);
    if (!buffer) {
        std::fclose(f);
        return 0;
    }
    const std::size_t n = std::fread(buffer.get(), 1, kMaxFileBytes + 1, f);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    if (failed || n > kMaxFileBytes) return 0;
    buffer[n] = '\0';

    // UTF-8 BOM: Kerosene's files do not carry one today, an editor could add it.
    const char* text = buffer.get();
    if (n >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text += 3;
    }
    return LoadText(text, skipped);
}

int ModelCatalog::LoadText(const char* text, int* skipped) {
    if (skipped != nullptr) *skipped = 0;
    // A reload replaces the table; appending made every entry from vehicles.txt
    // look like a duplicate on the second Wiring::Build and returned 0.
    Clear();
    if (text == nullptr) return 0;

    int added = 0;
    int ignored = 0;

    const char* line = text;
    while (*line != '\0') {
        const char* end = line;
        while (*end != '\0' && *end != '\n') ++end;

        char raw[256];
        const std::size_t line_len = static_cast<std::size_t>(end - line);
        // A line that does not fit is rejected whole. The bounded copy keeps a
        // future guard mistake from corrupting the stack; the rejection above is
        // what prevents a damaged line becoming a valid model from its prefix.
        if (line_len >= sizeof raw) {
            ++ignored;
            line = *end == '\n' ? end + 1 : end;
            continue;
        }
        const std::size_t copy_len = line_len < sizeof raw - 1 ? line_len : sizeof raw - 1;
        std::memcpy(raw, line, copy_len);
        raw[copy_len] = '\0';

        char* trimmed = Trim(raw);
        if (*trimmed == '\0' || *trimmed == '#') {
            line = *end == '\n' ? end + 1 : end;
            continue;
        }

        // category|name[|key[|display setup]] — the fourth field describes a
        // preset variant and is deliberately ignored: the ledger has no place
        // to keep a preset, so a variant would spawn as the plain model.
        char* fields[4] = {};
        int field_count = 0;
        fields[field_count++] = trimmed;
        for (char* p = trimmed; *p != '\0' && field_count < 4; ++p) {
            if (*p == '|') {
                *p = '\0';
                fields[field_count++] = p + 1;
            }
        }
        for (int i = 0; i < field_count; ++i) fields[i] = Trim(fields[i]);

        const char* category = field_count > 0 ? fields[0] : "";
        const char* name = field_count > 1 ? fields[1] : "";
        const char* key_text = field_count > 2 ? fields[2] : "";

        const std::size_t name_len = std::strlen(name);
        if (name_len == 0 || name_len > sizeof(ports::ModelEntry::name) - 1) {
            ++ignored;
            line = *end == '\n' ? end + 1 : end;
            continue;
        }
        const std::size_t category_len = std::strlen(category);
        if (category_len >= sizeof(ports::ModelEntry::category)) {
            ++ignored;
            line = *end == '\n' ? end + 1 : end;
            continue;
        }

        std::uint64_t key = 0;
        if (*key_text != '\0') {
            if (!ParseHexKey(key_text, &key)) {
                ++ignored;
                line = *end == '\n' ? end + 1 : end;
                continue;
            }
        } else {
            key = ModelKey(name);
        }

        // Variants repeat a model name with a preset key. Keep the first
        // mention (the plain model) and drop the rest.
        bool duplicate = false;
        for (int i = 0; i < count_; ++i) {
            if (EqualsIgnoreCase(entries_[i].name, name)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            ++ignored;
            line = *end == '\n' ? end + 1 : end;
            continue;
        }
        if (count_ >= kMaxEntries) {
            ++ignored;
            line = *end == '\n' ? end + 1 : end;
            continue;
        }

        ports::ModelEntry& entry = entries_[count_++];
        CopyTruncated(entry.category, sizeof entry.category, category, category_len);
        if (entry.category[0] == '\0') {
            CopyTruncated(entry.category, sizeof entry.category, "Other", 5);
        }
        CopyTruncated(entry.name, sizeof entry.name, name, name_len);
        entry.key = key;
        ++added;

        line = *end == '\n' ? end + 1 : end;
    }

    if (skipped != nullptr) *skipped = ignored;
    return added;
}

void ModelCatalog::Clear() {
    count_ = 0;
    std::memset(entries_, 0, sizeof entries_);
}

const ports::ModelEntry* ModelCatalog::At(int index) const {
    if (index < 0 || index >= count_) return nullptr;
    return &entries_[index];
}

const ports::ModelEntry* ModelCatalog::Find(const char* name) const {
    if (name == nullptr) return nullptr;
    for (int i = 0; i < count_; ++i) {
        if (EqualsIgnoreCase(entries_[i].name, name)) return &entries_[i];
    }
    return nullptr;
}

const ports::ModelEntry* ModelCatalog::FindByKey(std::uint64_t key) const {
    if (key == 0) return nullptr;
    for (int i = 0; i < count_; ++i) {
        if (entries_[i].key == key) return &entries_[i];
    }
    return nullptr;
}

}  // namespace gta6::data
