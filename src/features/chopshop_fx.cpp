#include "features/chopshop_fx.h"
#include "features/shades_features.h"
#include "data/nod_presets_extra.h"
#include "data/leonida_extracted.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;

namespace shades::features {

std::vector<std::string> g_chopshopCompatLabels = { "(Scan current vehicle first)" };
std::vector<std::string> g_chopshopPresetLabels = { "(Scan current vehicle first)" };

namespace chopshop {

namespace {

static char     g_statusCache[80] = "Enter a vehicle & click Scan Parts";
static uint64_t g_lastVehModel = 0;
static std::vector<uint32_t> g_compatHashes;
static std::vector<int>      g_presetIndices;
static std::unordered_map<uint64_t, std::vector<int>> g_compatIdxCache;

static void scanVehicle(Vehicle veh) {
    if (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh)) {
        std::lock_guard<std::mutex> lk(g_mutex);
        features::g_chopshopCompatLabels = { "(Not in a vehicle)" };
        features::g_chopshopPresetLabels = { "(Not in a vehicle)" };
        g_compatHashes.clear();
        g_presetIndices.clear();
        std::snprintf(g_statusCache, sizeof(g_statusCache), "Enter a vehicle to customize");
        return;
    }
    uint64_t vModel = N::ENTITY::GET_ENTITY_MODEL(veh);
    g_lastVehModel = vModel;

    std::vector<std::string> cLabels;
    std::vector<uint32_t>    cHashes;
    constexpr int rn = (int)(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
    auto cachedIt = g_compatIdxCache.find(vModel);
    if (cachedIt == g_compatIdxCache.end()) {
        std::vector<int> compatIndices;
        for (int i = 0; i < rn; ++i) {
            if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, data::kVehicleRecipes[i].hash)) {
                compatIndices.push_back(i);
            }
        }
        cachedIt = g_compatIdxCache.emplace(vModel, std::move(compatIndices)).first;
    }
    for (int idx : cachedIt->second) {
        bool fitted = N::VEHICLE::IS_VEHICLE_RECIPE_SET(veh, data::kVehicleRecipes[idx].hash);
        cLabels.push_back(fitted ? (std::string("[ON] ") + data::kVehicleRecipes[idx].label)
                                 : std::string(data::kVehicleRecipes[idx].label));
        cHashes.push_back(data::kVehicleRecipes[idx].hash);
    }
    for (int i = 0; i < rn; ++i) {
        if (std::find(cHashes.begin(), cHashes.end(), data::kVehicleRecipes[i].hash) == cHashes.end()) {
            cLabels.push_back(std::string("[TRY] ") + data::kVehicleRecipes[i].label);
            cHashes.push_back(data::kVehicleRecipes[i].hash);
        }
    }

    std::vector<std::string> pLabels;
    std::vector<int>         pIdx;
    constexpr int pn = (int)(sizeof(data::kVehicleLookPresets) / sizeof(data::kVehicleLookPresets[0]));
    int exactMatches = 0;
    for (int i = 0; i < pn; ++i) {
        if (data::kVehicleLookPresets[i].modelHash == vModel) {
            pLabels.push_back(std::string("[MATCH] ") + data::kVehicleLookPresets[i].label);
            pIdx.push_back(i);
            ++exactMatches;
        }
    }
    for (int i = 0; i < pn; ++i) {
        if (data::kVehicleLookPresets[i].modelHash != vModel) {
            pLabels.push_back(data::kVehicleLookPresets[i].label);
            pIdx.push_back(i);
        }
    }

    {
        std::lock_guard<std::mutex> lk(g_mutex);
        features::g_chopshopCompatLabels = std::move(cLabels);
        features::g_chopshopPresetLabels = std::move(pLabels);
        g_compatHashes = std::move(cHashes);
        g_presetIndices = std::move(pIdx);
    }
    std::snprintf(g_statusCache, sizeof(g_statusCache),
        "%d recipes | %d model-matched builds", rn, exactMatches);
}

} // namespace

void tick(Vehicle veh, bool inVeh, HudSnapshot& snap) {
    if (inVeh) {
        uint64_t vm = N::ENTITY::GET_ENTITY_MODEL(veh);
        if (vm != 0 && vm != g_lastVehModel) {
            g_lastVehModel = vm;
            if (g_compatIdxCache.find(vm) != g_compatIdxCache.end()) {
                scanVehicle(veh);
            } else {
                std::snprintf(g_statusCache, sizeof(g_statusCache), "Press Scan Current Vehicle to probe mods");
            }
        }
    }
    std::snprintf(snap.chopshopStatus, sizeof(snap.chopshopStatus), "%s", g_statusCache);
}

bool handleAction(ActionId act, ShadesState& s, Vehicle veh, bool inVeh) {
    switch (act) {
        case ActionId::ChopshopScanVehicle:
            if (inVeh) {
                scanVehicle(veh);
                pushToast(std::string("Chopshop scanned: ") + g_statusCache);
            } else {
                scanVehicle(Vehicle{});
                pushToast("Enter a vehicle first to customize");
            }
            return true;
        case ActionId::ChopshopInstallCompat:
            if (inVeh) {
                if (g_compatHashes.empty()) scanVehicle(veh);
                if (!g_compatHashes.empty()) {
                    int idx = std::clamp(s.chopshopCompatIdx, 0, (int)g_compatHashes.size() - 1);
                    N::VEHICLE::ADD_VEHICLE_RECIPE(veh, g_compatHashes[idx]);
                    scanVehicle(veh);
                    pushToast("Installed Chopshop part!");
                }
            } else pushToast("Enter a vehicle first");
            return true;
        case ActionId::ChopshopRemoveCompat:
            if (inVeh) {
                if (g_compatHashes.empty()) scanVehicle(veh);
                if (!g_compatHashes.empty()) {
                    int idx = std::clamp(s.chopshopCompatIdx, 0, (int)g_compatHashes.size() - 1);
                    N::VEHICLE::REMOVE_VEHICLE_RECIPE(veh, g_compatHashes[idx]);
                    scanVehicle(veh);
                    pushToast("Removed Chopshop part");
                }
            } else pushToast("Enter a vehicle first");
            return true;
        case ActionId::ChopshopInstallAllCompat:
            if (inVeh) {
                int applied = 0;
                for (const auto& r : data::kVehicleRecipes) {
                    if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, r.hash)) {
                        N::VEHICLE::ADD_VEHICLE_RECIPE(veh, r.hash);
                        ++applied;
                    }
                }
                N::VEHICLE::SET_VEHICLE_FIXED(veh);
                N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f);
                N::VEHICLE::SET_VEHICLE_MUD_LEVEL(veh, 0.0f);
                scanVehicle(veh);
                pushToast("Installed " + std::to_string(applied) + " compatible Chopshop mod(s) + repaired!");
            } else pushToast("Enter a vehicle first");
            return true;
        case ActionId::ChopshopApplyPaintSwatch:
            if (inVeh) {
                constexpr int n = (int)(sizeof(data::kChopshopPaintSwatches) / sizeof(data::kChopshopPaintSwatches[0]));
                const auto& sw = data::kChopshopPaintSwatches[std::clamp(s.chopshopPaintSwatchIdx, 0, n - 1)];
                N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(veh, sw.r, sw.g, sw.b);
                pushToast(std::string("Chopshop Paint: ") + sw.label);
            } else pushToast("Enter a vehicle first");
            return true;
        case ActionId::ChopshopApplyLookPreset:
            if (inVeh) {
                if (g_presetIndices.empty()) scanVehicle(veh);
                if (!g_presetIndices.empty()) {
                    int idx = std::clamp(s.chopshopPresetIdx, 0, (int)g_presetIndices.size() - 1);
                    const auto& vp = data::kVehicleLookPresets[g_presetIndices[idx]];
                    N::VEHICLE::SET_VEHICLE_PRESET(veh, vp.presetHash);
                    pushToast(std::string("Applied Chopshop Build: ") + vp.label);
                }
            } else pushToast("Enter a vehicle first");
            return true;
        case ActionId::ChopshopToggleExtra:
            if (inVeh) {
                static bool s_extraOff[16]{};
                int slot = std::clamp(s.chopshopExtraSlot, 1, 12);
                s_extraOff[slot] = !s_extraOff[slot];
                N::VEHICLE::SET_VEHICLE_EXTRA(veh, slot, s_extraOff[slot]);
                pushToast("Vehicle Extra #" + std::to_string(slot) + (s_extraOff[slot] ? ": OFF" : ": ON"));
            } else pushToast("Enter a vehicle first");
            return true;
        default:
            return false;
    }
}

} // namespace chopshop
} // namespace shades::features
