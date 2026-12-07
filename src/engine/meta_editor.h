#pragma once

// ============================================================================
// Shades Studio v2.1 — Live Engine Meta & Tuning RAM Layer
//
// 100% disassembly-verified pointers in darner-image-b99f876b74d4a77f.dll:
//   - get_veh_phys_comp(entId)  @ 0x04DB7A10
//       +0x444 (float) = fGripMultiplier
//       +0x460 (float) = fTopSpeedModifier
//   - set_veh_gravity(phys, g)  @ 0x011D9480
//   - get_veh_trans_comp(entId) @ 0x05056860
//       +0x08C (float) = fTransmissionSpeedMult
//       +0x018 (ptr)   = CHandlingDrivetrain* -> +0x09C (float) = fInitialDriveMaxFlatVel
//   - get_ped_wep_mgr(entId)    @ 0x051CADA0
//   - get_active_weapon(mgr+0x1410, 0) @ 0x052CE3C0 -> CWeapon* (+0x28 = CWeaponInfo*)
//
// Automatically snapshots original stock bytes before any write and restores
// them cleanly on Reset to Stock or DLL unload.
// ============================================================================

#include <cstdint>

namespace shades::engine::meta {

struct VehLiveHandling {
    bool      valid = false;
    uintptr_t physComp = 0;
    uintptr_t transComp = 0;
    uintptr_t handlingData = 0;
    float     gripMult = 1.0f;
    float     topSpeedMod = 1.0f;
    float     transSpeedMult = 1.0f;
    float     flatMaxVel = 0.0f;
};

struct WepLiveInfo {
    bool      valid = false;
    uintptr_t weaponPtr = 0;
    uintptr_t weaponInfoPtr = 0;
};

bool isReady();

// Vehicle live RAM read/write with automatic stock snapshot
bool readVehLiveHandling(void* vehPtr, VehLiveHandling& out);
bool writeVehLiveHandling(void* vehPtr, float gripMult, float topSpeedMod, float transSpeedMult, float flatMaxVelOverride, float gravity);
bool resetVehHandlingToStock(void* vehPtr);

// Active weapon live RAM probe
bool readActiveWeaponInfo(void* pedPtr, WepLiveInfo& out);

// Restore every snapshotted vehicle/handling pointer back to exact stock bytes (called on unload)
void resetAllToStock();

} // namespace shades::engine::meta
