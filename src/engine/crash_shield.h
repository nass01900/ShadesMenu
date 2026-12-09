#pragma once

// Dual-Layer Crash Shield for ShadesMenu + GTA VI (darner-image):
//   Layer 1 (SEH Isolation): Wraps every ShadesMenu subsystem tick, action handler, and DX12 UI render
//                            in pure C-ABI __try/__except trampolines with automatic per-module
//                            quarantine so a fault in any feature NEVER crashes the game!
//   Layer 2 (Surgical VEH):  Pattern-verified Vectored Exception Handler that intercepts known,
//                            verified GTA VI engine NULL/bad-pointer crash sites (including the
//                            0x2FF645A worker-thread NULL-deref triggered by Horse/Animal morphs!)
//                            and redirects cleanly to the function's own native epilogue/bailout.

#include <cstdint>

namespace shades {
struct HudSnapshot;
}

namespace shades::engine::crash_shield {

enum class Slot : int {
    CoreTick = 0,
    Actions,
    PtfxSpooner,
    Spawner,
    CharSwap,
    CombatVeh,
    SceneCreator,
    Telemetry,
    InventoryArmory,
    WardrobeMorphs,
    WorldMissions,
    MetaTuning,
    VehCustomsV2,
    UiRender,
    Sequencer,
    Count
};

// Install surgical VEH guards (verified against darner-image bytes) and initialize SEH circuit breakers.
void install();

// Remove VEH cleanly on plugin shutdown / unload.
void uninstall();

// Called once per tick on the main script thread: flushes lock-free VEH intercept logs, toasts, and HUD stats.
void pumpLogsAndHud(HudSnapshot& snap);

// Re-enable all quarantined SEH slots (1-click reset in Settings).
void resetQuarantine();
// Clears one slot's fault streak / pause (used after Feature Guard switched off the culprit option).
void forgiveSlot(Slot slot);
const char* slotName(int idx);

// Returns true if a slot has been auto-quarantined after repeated faults.
bool isQuarantined(Slot slot);

// Pure C-ABI SEH trampoline (no C++ unwinding inside __try).
using RawVoidFn = void(*)(void*);
bool runSlotRaw(Slot slot, RawVoidFn fn, void* ctx);

// Convenience template wrapper for lambdas on any subsystem slot.
template <typename Fn>
inline bool runSlot(Slot slot, Fn&& fn) {
    struct Box { Fn* f; };
    Box box{ &fn };
    return runSlotRaw(slot, [](void* p) {
        (*static_cast<Box*>(p)->f)();
    }, &box);
}

// Pure SEH lock-safe helper: acquires lockFn(lockObj), runs fn(ctx), and GUARANTEES unlockFn(lockObj)
// even if an access violation occurs inside the locked critical section (prevents global lock deadlock!).
using LockFn = void(*)(void*);
bool runLockedRaw(uintptr_t lockObj, uintptr_t lockFn, uintptr_t unlockFn, RawVoidFn fn, void* ctx);

template <typename Fn>
inline bool runLocked(uintptr_t lockObj, uintptr_t lockFn, uintptr_t unlockFn, Fn&& fn) {
    struct Box { Fn* f; };
    Box box{ &fn };
    return runLockedRaw(lockObj, lockFn, unlockFn, [](void* p) {
        (*static_cast<Box*>(p)->f)();
    }, &box);
}

} // namespace shades::engine::crash_shield
