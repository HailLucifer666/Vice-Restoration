#pragma once
// ---------------------------------------------------------------------------
// ViceHook-backed implementation of the game seam.
//
// This header must stay free of <windows.h> and the ViceHook SDK so that
// translation units which are not game-facing can include it. Only
// vicehook_game.cpp pulls in the SDK.
//
// Honest by construction: every primitive this game build does not provide is
// named in NativeGaps and reported in the menu, so "not supported" can never
// read as "worked".
// ---------------------------------------------------------------------------

#include <cstdint>

#include "game/native_gaps.h"
#include "ports/services.h"

namespace gta6::game {

// The SDK headers and raw native ids are pinned to this PE timestamp
// (Xbox Series build 1.0.2.1). A different build may move native ids, so the
// adapter refuses to wire game services when the host reports another build.
inline constexpr std::uint32_t kPinnedGameBuild = 1794606036u;
inline bool IsSupportedGameBuild(std::uint32_t build) { return build == kPinnedGameBuild; }

struct HostInfo {
    std::uint32_t hook_version = 0;  // 0xMMmmpp, from ViceHook
    std::uint32_t game_build = 0;    // the game's PE timestamp ViceHook reports
    bool available = false;
};

HostInfo ReadHostInfo();
const char* HookVersionText();

// Notifications belong to Kerosene, not ViceHook. The addon shell installs a
// Kerosene-backed sink here before the services are handed out.
void SetNotifyBridge(ports::INotify* notify);

// The model table is installed by addon::Wiring after it reads Kerosene's
// vehicles.txt. The spawn path uses it to refuse a ledger token the game cannot
// turn into a key, before any entity is created.
void SetModelCatalog(const ports::IModelCatalog* catalog);

ports::Services InstallViceHookServices();

}  // namespace gta6::game
