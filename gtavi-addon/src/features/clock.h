#pragma once
// ---------------------------------------------------------------------------
// Clock input normalisation.
//
// The menu offers a time of day, and the native wants hour/minute integers. A
// double has to be wrapped and floored exactly once, in one place, or 23.99
// silently becomes 24:00 and the clock jumps a day. Kept in features (not the
// game layer) so the test target, which has no ViceHook, can pin it.
// ---------------------------------------------------------------------------

namespace gta6::features {

// Converts hours (any finite value; wraps into [0,24)) to minutes since
// midnight. Returns false for a non-finite value or a null output.
bool ToClockMinutes(double hours, int* out_minutes);

}  // namespace gta6::features
