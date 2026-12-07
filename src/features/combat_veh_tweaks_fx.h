#pragma once

#include "state.h"

namespace shades::features::combat_veh_tweaks {

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped playerPed, shvi::Vehicle veh, shvi::Vec3 pPos, float pHeading);
void shutdown();

} // namespace shades::features::combat_veh_tweaks
