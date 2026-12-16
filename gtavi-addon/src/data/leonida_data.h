#pragma once
// ---------------------------------------------------------------------------
// data/leonida/locations.csv — the only source of purchasable properties.
//
// Why a file instead of RegisterGarage calls: the first three properties were
// placeholders at invented coordinates, and a missing data file silently kept
// them. A player could buy a garage on a hillside that does not exist. Here a
// missing or invalid file yields zero definitions and a stated reason, and the
// garage refuses instead of selling fiction.
//
// The parser is deliberately strict and bounded: no quoting, no trimming, an
// exact header, an exact field count, finite numbers, positive prices. A bad
// row names the file, line and reason.
// ---------------------------------------------------------------------------

#include <cstddef>

namespace gta6::data {

struct LocationRow {
    char id[48] = {};         // permanent ledger key
    char source_id[16] = {};  // Kerosene locations.txt id
    char name[64] = {};
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    // false when the source says z=0 = "find the ground". Proximity then uses
    // horizontal distance only; a made-up height would reject valid parking.
    bool height_known = false;
    float radius = 40.0f;
    int slots = 4;
    int price = 0;
};

class LeonidaData {
public:
    static constexpr int kMaxLocations = 8;
    // Must equal GarageLedger::kMaxGarageSlots; both read the same rows.
    static constexpr int kMaxSlots = 20;
    static constexpr std::size_t kMaxFileBytes = 64 * 1024;

    // Returns the number of rows loaded; 0 on any error, with reason() set.
    int LoadFile(const char* path);
    int LoadText(const char* text);
    void Clear(const char* reason);

    bool valid() const { return valid_; }
    int Count() const { return count_; }
    const LocationRow* At(int index) const;
    const LocationRow* Find(const char* id) const;
    const LocationRow* FindBySource(const char* source_id) const;
    const char* Error() const { return error_; }

private:
    void SetError(const char* file, int line, const char* reason);
    bool ParseRow(const char* line, std::size_t length, int line_number, const char* file);

    LocationRow rows_[kMaxLocations]{};
    int count_ = 0;
    bool valid_ = false;
    char error_[192] = {};
};

}  // namespace gta6::data
