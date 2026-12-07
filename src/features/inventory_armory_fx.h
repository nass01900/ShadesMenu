#pragma once

#include "state.h"

#include <string>
#include <vector>

namespace shades::features::inventory_armory {

// Live UI dropdown label vectors (updated automatically when catalog loads or filters change)
extern std::vector<std::string> g_wepCatalogLabels;
extern std::vector<std::string> g_wepCompLabels;
extern std::vector<std::string> g_invCatLabels;
extern std::vector<std::string> g_invItemLabels;
extern std::vector<std::string> g_statCatLabels;
extern std::vector<std::string> g_statLabels;

const std::vector<const char*>& cashSlotLabels();
const std::vector<const char*>& statPrefixLabels();
const std::vector<const char*>& weaponCompLabels();

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player);
void shutdown();

} // namespace shades::features::inventory_armory
