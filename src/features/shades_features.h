#pragma once

#include "state.h"
#include <string>
#include <vector>

namespace shades::features {

extern std::vector<std::string> g_chopshopCompatLabels;
extern std::vector<std::string> g_chopshopPresetLabels;

// Gives any of the 106 individual GTA VI weapons (from kIndividualWeapons) to player or NPC!
bool giveIndividualWeaponToPed(shvi::Ped ped, int weaponIdx, bool isPlayer);

void tickFeatures();
void shutdownRestore();

} // namespace shades::features
