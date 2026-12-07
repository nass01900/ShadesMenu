#pragma once

#include "state.h"

#include <string>
#include <vector>

namespace shades::features::wardrobe_morphs {

extern std::vector<std::string> g_wardrobeSlotLabels;
extern std::vector<std::string> g_wardrobeItemLabels;
extern std::vector<std::string> g_outfitLabels;
extern std::vector<std::string> g_tattooZoneLabels;
extern std::vector<std::string> g_tattooItemLabels;
extern std::vector<std::string> g_morphLabels;
extern std::vector<std::string> g_animCatLabels;
extern std::vector<std::string> g_animLabels;

const std::vector<const char*>& genderFilterLabels();
const std::vector<const char*>& carryBagLabels();
const std::vector<const char*>& moveStyleLabels();
const std::vector<const char*>& animalVocalLabels();

void tick(ShadesState& s, HudSnapshot& snap, shvi::Ped player);
bool handleAction(ActionId act, ShadesState& s, shvi::Ped player);
void shutdown();

} // namespace shades::features::wardrobe_morphs
