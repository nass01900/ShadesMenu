#pragma once

// ============================================================================
// Animation Library — 478k GTA VI ped animation clips (scripts\ShadesData\anims.spack)
//
// Loaded lazily on a background thread the first time it is used (never at startup).
// Searches run on their own worker thread, so typing never stalls the game.
// Build the pack with: python -I tools\build_anim_pack.py <vi-data checkout>
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace shades::animlib {

enum class State { NotStarted, Loading, Ready, Missing };

// Starts the background load if it hasn't started yet. Cheap to call every frame.
void ensureLoading();
State state();
uint32_t dictCount();
uint32_t clipCount();

// Queues a search ("dance", "sit chair", "phone talk"). All words must match the
// dictionary path or the clip name. Empty query = no results. Newer queries replace older ones.
void requestSearch(const char* query);

// Bumps every time a search finishes (UI compares it to refresh its copy).
uint32_t resultGeneration();
// Thread-safe copy of the current result labels; returns the total match count (may exceed labels).
uint32_t copyResultLabels(std::vector<std::string>& out);
bool searchBusy();

struct Pick {
    std::string dict;
    std::string clip;
    float       seconds = 0.0f;
    char        kind = 'I';     // I = in-game, M = megadictionary, C = cinematic
};
// Resolves result row `idx` of the current results. Returns false if out of range.
bool getResult(int idx, Pick& out);

// Joins worker threads (call before DLL unload).
void shutdown();

} // namespace shades::animlib
