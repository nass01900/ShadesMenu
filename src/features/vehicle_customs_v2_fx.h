#pragma once

#include "state.h"

#include <vector>

namespace shades::features::vehicle_customs_v2 {

const std::vector<const char*>& modCategoryLabels();

void tick(ShadesState& s, shvi::Vehicle veh, bool inVeh, float ft);
bool handleAction(ActionId act, ShadesState& s, shvi::Vehicle veh, bool inVeh);
void shutdown();

} // namespace shades::features::vehicle_customs_v2
