#pragma once

// rage.tools extras: buffs, stealth, grooming, vehicle hardening, crowd tuning, snow and Map Pins.
// Every native here comes from the rage.tools database (corroborated / verified / consensus readings)
// and is invoked by hash behind a cached shviIsNativeAvailable() check, so a missing native is a no-op.
// Script thread only.

#include "state.h"

#include <string>
#include <vector>

namespace shades::features::rage_extras {

inline constexpr int kMaxMapPins = 8;

// Labels for the "Pin Slot" picker (read by the UI under g_mutex, rebuilt here when a pin changes).
extern std::vector<std::string> g_pinSlotLabels;

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player, shvi::Vehicle veh, bool inVeh, shvi::Vec3 pPos);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player, shvi::Vehicle veh, bool inVeh, shvi::Vec3 pPos);

// Helpers that existing one-shot actions reuse.
void cleanOutfitNow(shvi::Ped player);        // outfit dirt + outfit/hair/skin wetness to zero
void markVehicleLegit(shvi::Vehicle veh);     // owned-by-player + not wanted
// Teleport target of the selected pin; probeGround is true when the height is unknown (pinned from the map).
bool selectedPinTarget(const ShadesState& s, shvi::Vec3& out, bool& probeGround);

// Puts every setting this module changed back to the game default (unload / shutdown).
void shutdownRestore(shvi::Ped player);

} // namespace shades::features::rage_extras
