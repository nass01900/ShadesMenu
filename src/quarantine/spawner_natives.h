#pragma once
// ============================================================================
// LEGACY QUARANTINE STUB (SUPERSEDED BY extra_natives.h & spawner_fx.cpp)
// ============================================================================
// Historical note: REQUEST_MODEL (0x9DB903CF05D701C5) and CHANGE_PLAYER_PED
// (0x0AB768C90340657C) plus the verified live GTA6.exe ModelInfo pool scanners
// and byte-preflighted creation routes have been promoted into:
//   - src/data/extra_natives.h
//   - src/features/spawner_fx.cpp
//   - src/features/charswap_economy_fx.cpp
// This header is no longer included by any translation unit.
// ============================================================================

#include "native_caller.h"
#include <cstdint>

#ifndef SHADES_ENABLE_UNMAPPED_SPAWNER
#define SHADES_ENABLE_UNMAPPED_SPAWNER 0
#endif

namespace shades::quarantine {

struct UnmappedSpawnerHashes {
    static constexpr uint64_t REQUEST_MODEL                  = 0ull; // Pending verified 64-bit hash
    static constexpr uint64_t HAS_MODEL_LOADED               = 0ull; // Pending verified 64-bit hash
    static constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED  = 0ull; // Pending verified 64-bit hash
    static constexpr uint64_t CREATE_PED                     = 0ull; // Pending verified 64-bit hash + ABI
    static constexpr uint64_t CREATE_VEHICLE                 = 0ull; // Pending verified 64-bit hash + ABI
    static constexpr uint64_t SET_PLAYER_MODEL               = 0ull; // Pending verified 64-bit hash + ABI
};

inline bool isNativeMappedAndAvailable(uint64_t hash) noexcept {
    return hash != 0ull && shviIsNativeAvailable(hash) != 0;
}

inline bool isVehicleSpawnerReady() noexcept {
#if SHADES_ENABLE_UNMAPPED_SPAWNER
    return isNativeMappedAndAvailable(UnmappedSpawnerHashes::REQUEST_MODEL) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::HAS_MODEL_LOADED) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::CREATE_VEHICLE);
#else
    return false;
#endif
}

inline bool isPedSpawnerReady() noexcept {
#if SHADES_ENABLE_UNMAPPED_SPAWNER
    return isNativeMappedAndAvailable(UnmappedSpawnerHashes::REQUEST_MODEL) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::HAS_MODEL_LOADED) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::CREATE_PED);
#else
    return false;
#endif
}

inline bool isPlayerMorphReady() noexcept {
#if SHADES_ENABLE_UNMAPPED_SPAWNER
    return isNativeMappedAndAvailable(UnmappedSpawnerHashes::REQUEST_MODEL) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::HAS_MODEL_LOADED) &&
           isNativeMappedAndAvailable(UnmappedSpawnerHashes::SET_PLAYER_MODEL);
#else
    return false;
#endif
}

} // namespace shades::quarantine
