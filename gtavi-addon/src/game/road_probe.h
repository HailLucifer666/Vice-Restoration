#pragma once
// ---------------------------------------------------------------------------
// Validating a road node before it becomes a car.
//
// The native returning true is not the question. The question is whether the
// answer is a place near the player where a car can sit, with a usable heading.
// Kept header-only and native-free so the test target can pin every boundary
// (9.99 / 10 / 40 / 40.01 m, non-finite outputs) without ViceHook.
// ---------------------------------------------------------------------------

#include <cmath>

#include "ports/services.h"

namespace gta6::game {

// GTA's heading arguments are radians, but a few builds have been seen returning
// degrees. Normalise towards radians, the unit spawnVehicle takes: a magnitude
// above 6.3 is treated as degrees (the same magnitude test Kerosene uses),
// anything smaller is already radians. The headless tests pin both branches;
// the delivered nose direction in game is the acceptance check that proves the
// unit end to end.
inline float NormalizeHeadingToRadians(float heading) {
    if (!std::isfinite(heading) || std::fabs(heading) <= 6.3f) return heading;
    return heading * 0.0174533f;
}

inline bool AcceptRoadSpawn(float player_x, float player_y, const ports::RoadSpawn& spawn,
                            float min_distance, float max_distance, const char** reason) {
    auto refuse = [reason](const char* why) {
        if (reason != nullptr) *reason = why;
        return false;
    };

    if (!std::isfinite(spawn.x) || !std::isfinite(spawn.y) || !std::isfinite(spawn.z)) {
        return refuse("road node returned a non-finite position");
    }
    if (!std::isfinite(spawn.heading)) {
        return refuse("road node returned a non-finite heading");
    }

    const float distance = std::hypot(spawn.x - player_x, spawn.y - player_y);
    if (distance < min_distance) return refuse("road node is too close to the player");
    if (distance > max_distance) return refuse("road node is too far from the player");
    return true;
}

}  // namespace gta6::game
