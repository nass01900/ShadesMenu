#pragma once

#include "state.h"

#include <string>
#include <vector>

namespace shades::features::world_missions {

extern std::vector<std::string> g_missionChapLabels;
extern std::vector<std::string> g_missionLabels;
extern std::vector<std::string> g_locCatLabels;
extern std::vector<std::string> g_locLabels;
extern std::vector<std::string> g_macroLabels;
extern std::vector<std::string> g_wsCatLabels;   // Encounters & Side Content: categories
extern std::vector<std::string> g_wsLabels;      // ... entries of the chosen category

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player, shvi::Vehicle veh, bool inVeh, float ft);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player, shvi::Vehicle veh, bool inVeh);
void resetAll(ShadesState& s);
void shutdown();

} // namespace shades::features::world_missions
