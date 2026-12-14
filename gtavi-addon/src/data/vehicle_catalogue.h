#pragma once
// ---------------------------------------------------------------------------
// data/leonida/catalogue.csv — what the shop sells, and for how much.
//
// Model identity still comes from Kerosene's vehicles.txt (the 64-bit keys the
// game hashes). This file only decides which models are offered and at what
// price, so a name with no key can never be sold: purchase checks both.
//
// A bad row is skipped and named, not fatal. One typo should cost one car, not
// the whole shop. A file with no valid rows is invalid, and sales are disabled.
// ---------------------------------------------------------------------------

#include <cstddef>

namespace gta6::data {

struct CatalogueRow {
    char model[48] = {};
    char name[64] = {};
    char category[24] = {};  // validated: Standard|Supercar|Sports|Motorcycle|Classic
    int price = 0;
};

class VehicleCatalogue {
public:
    static constexpr int kMaxRows = 64;
    static constexpr std::size_t kMaxFileBytes = 64 * 1024;

    int LoadFile(const char* path);
    int LoadText(const char* text);
    void Clear(const char* reason);

    bool valid() const { return valid_; }
    int Count() const { return count_; }
    int Skipped() const { return skipped_; }
    const CatalogueRow* At(int index) const;
    const CatalogueRow* Find(const char* model) const;
    // Fatal reason when invalid; when valid, the first skipped-row reason (or "").
    const char* Error() const { return error_; }

private:
    void SetError(const char* file, int line, const char* reason);
    bool ParseRow(const char* line, std::size_t length, int line_number, const char* file,
                  char* skip_reason, std::size_t skip_capacity);

    CatalogueRow rows_[kMaxRows]{};
    int count_ = 0;
    int skipped_ = 0;
    bool valid_ = false;
    char error_[192] = {};
};

}  // namespace gta6::data
