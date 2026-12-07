#pragma once

// Vehicle Chopshop Customizer: per-model compatible recipe scanner, look presets, swatches & extras.

#include "state.h"
#include "natives.h"

namespace shades::features::chopshop {

void tick(shvi::Vehicle veh, bool inVeh, HudSnapshot& snap);
bool handleAction(ActionId act, ShadesState& s, shvi::Vehicle veh, bool inVeh);

} // namespace shades::features::chopshop
