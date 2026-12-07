#pragma once

#include "state.h"
#include <cstdint>

namespace shades::features::ptfx_spooner {

// Runs every script tick (called from shades::features::tick)
void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Handles Phase 2 actions; returns true if the action was handled.
bool handleAction(ActionId act, ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);

// Public helpers for Scene Creator anchored pyro / particle cues (100% verified GTA VI PTFX natives)
bool triggerBurstAtCoord(uint32_t assetHash, uint32_t effectHash, shvi::Vec3 pos, float scale, int amount = 1, float spread = 0.0f);
int  attachSceneLoopedFx(shvi::Entity ent, int loopPresetIdx, float scale);
void stopSceneLoopedFx(int handle);

// Detaches & stops all ped-bone-attached loops (Body Aura + Ghost Rider) cleanly before CHANGE_PLAYER_PED.
void clearPedAttachedLoops();

// Cleanly stops all active PTFX loops and detaches spooner entities on unload.
void shutdown();

} // namespace shades::features::ptfx_spooner
