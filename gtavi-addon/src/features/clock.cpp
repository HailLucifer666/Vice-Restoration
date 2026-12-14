#include "features/clock.h"

#include <cmath>

namespace gta6::features {

bool ToClockMinutes(double hours, int* out_minutes) {
    if (out_minutes == nullptr || !std::isfinite(hours)) return false;

    double wrapped = std::fmod(hours, 24.0);
    if (wrapped < 0.0) wrapped += 24.0;  // -0.5 h is 23:30, not yesterday

    int minutes = static_cast<int>(std::floor(wrapped * 60.0));
    // fmod on a value just under 24 can round to 1440.0 at float precision;
    // clamp so the caller can always divide safely.
    if (minutes < 0) minutes = 0;
    if (minutes > 1439) minutes = 1439;
    *out_minutes = minutes;
    return true;
}

}  // namespace gta6::features
