#pragma once

#include "state.h"
#include "native_caller.h"

namespace shades::features::telemetry {

// Logs a user menu action click (event-driven, zero per-frame cost).
void logAction(ActionId act, bool inVeh, shvi::Vec3 pPos, shvi::Hash curWep);

// Logs any user-visible toast message (event-driven, zero per-frame cost).
void logToast(const std::string& msg);

// Throttled 1 Hz mission/script thread watcher, world-trigger diff logger,
// perf-spike monitor, and F10 Bug-Mark hotkey. Returns immediately if disabled.
void tick(const ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, bool inVeh,
          shvi::Vec3 pPos, float pHeadDeg, float tickMs);

// Handles MarkBugSnapshot & DumpActiveScripts actions.
bool handleAction(ActionId act, const ShadesState& s, shvi::Ped playerPed,
                  shvi::Vehicle veh, bool inVeh, shvi::Vec3 pPos, float pHeadDeg, float tickMs);

// Flushes and closes ShadesSession.log cleanly on unload.
void shutdown();

// True while a game script thread with this name hash is alive (safe engine read; ~0.05 ms).
bool isScriptRunning(uint32_t scriptHash);

} // namespace shades::features::telemetry
