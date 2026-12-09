#include "features/meta_tuning_fx.h"
#include "engine/feature_guard.h"
#include "features/spawner_fx.h"
#include "data/shades_data.h"
#include "engine/math_utils.h"
#include "engine/meta_editor.h"
#include "engine/rage_engine.h"
#include "engine/world_pools.h"
#include "natives.h"
#include "engine/native_firewall.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace shvi;
namespace N  = shvi::natives;
namespace R  = shades::engine::rage;
namespace M  = shades::engine::meta;
namespace SD = shades::sdata;

namespace shades::features::meta_tuning {

std::vector<std::string> g_weatherCatLabels = { "All", "base", "americas", "summer", "autumn", "spring", "mission" };
std::vector<std::string> g_weatherLabels    = { "(Loading 168 weathers...)" };
std::vector<std::string> g_timecycleLabels  = { "(Loading 4,564 timecycles...)" };
std::vector<std::string> g_explosionLabels  = { "(Loading 68 explosions...)" };
std::vector<std::string> g_radioLabels      = { "(Loading 143 stations...)" };
std::vector<std::string> g_interiorLabels   = { "(Loading 1,357 MLO interiors...)" };
std::vector<std::string> g_worldLocLabels   = { "(Loading 879 locations...)" };
std::vector<std::string> g_objGroupLabels   = { "All" };
std::vector<std::string> g_objLabels        = { "(Loading 26,531 objects...)" };
std::vector<std::string> g_scenarioLabels   = { "(Loading 1,536 scenarios...)" };

const std::vector<const char*>& wepProjModeLabels() {
    static const std::vector<const char*> k = {
        "Stock Ballistics",
        "Explosive Rounds (Grenade)",
        "Incendiary Rounds (Molotov)",
        "Railgun Blast (Heavy)",
        "High-Pressure Water Jet",
        "Flare Gun Rounds",
        "Kinetic Shockwave (Non-Lethal)"
    };
    return k;
}

namespace {

static bool g_worldSynced   = false;
static bool g_objectsSynced = false;
static int  g_curWeatherCat = -1;
static int  g_curObjGroup   = -1;

static std::vector<int> g_filtWeathers;
static std::vector<int> g_filtObjects;

static uint32_t g_activeWeatherHash = 0u;
static std::string g_activeWeatherName = "Default";
static uint32_t g_activeTcHash      = 0u;
static std::string g_activeTcName   = "None";
static float    g_activeTcStrength  = 1.0f;
static int      g_pollTick          = 0;
static float    g_extraFireCooldown = 0.0f;

static std::string getPresetsDir() {
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&getPresetsDir), &hm) && hm) {
        char path[MAX_PATH]{};
        if (GetModuleFileNameA(hm, path, MAX_PATH) > 0) {
            std::string dir(path);
            size_t sl = dir.find_last_of("\\/");
            if (sl != std::string::npos) dir.resize(sl + 1);
            dir += "ShadesPresets";
            CreateDirectoryA(dir.c_str(), nullptr);
            return dir;
        }
    }
    CreateDirectoryA("scripts\\ShadesPresets", nullptr);
    return "scripts\\ShadesPresets";
}

static bool parseSimpleJsonFloat(const std::string& body, const char* key, float& outVal) {
    std::string pat = std::string("\"") + key + "\"";
    size_t pos = body.find(pat);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    const char* p = body.c_str() + pos + 1;
    while (*p == ' ' || *p == '\t') ++p;
    char* end = nullptr;
    float v = std::strtof(p, &end);
    if (end == p || !std::isfinite(v)) return false;
    outVal = v;
    return true;
}

static bool parseSimpleJsonInt(const std::string& body, const char* key, int& outVal) {
    float f = 0.0f;
    if (!parseSimpleJsonFloat(body, key, f)) return false;
    outVal = static_cast<int>(std::lround(f));
    return true;
}

static bool parseSimpleJsonHex(const std::string& body, const char* key, uint32_t& outVal) {
    std::string pat = std::string("\"") + key + "\"";
    size_t pos = body.find(pat);
    if (pos == std::string::npos) return false;
    pos = body.find(':', pos + pat.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t')) ++pos;
    if (pos >= body.size() || body[pos] != '"') return false;
    size_t endQ = body.find('"', pos + 1);
    if (endQ == std::string::npos) return false;
    std::string hex = body.substr(pos + 1, endQ - pos - 1);
    outVal = static_cast<uint32_t>(std::strtoul(hex.c_str(), nullptr, 16));
    return true;
}

static void syncMetaHandlingToGlobal(const ShadesState& s) {
    std::lock_guard<std::mutex> lk(g_mutex);
    g_state.metaVehLiveEnabled = s.metaVehLiveEnabled;
    g_state.metaVehGripMult    = s.metaVehGripMult;
    g_state.metaVehTopSpeedMod = s.metaVehTopSpeedMod;
    g_state.metaVehTransSpeed  = s.metaVehTransSpeed;
    g_state.metaVehFlatMaxVel  = s.metaVehFlatMaxVel;
    g_state.metaVehGravity     = s.metaVehGravity;
    g_state.metaVehAccelBoost  = s.metaVehAccelBoost;
    g_state.metaVehBrakeBoost  = s.metaVehBrakeBoost;
    g_state.metaVehDownforce   = s.metaVehDownforce;
    g_state.metaVehDriftSlip   = s.metaVehDriftSlip;
    g_state.vehInvincible      = s.vehInvincible;
}

static void syncMetaWeaponToGlobal(const ShadesState& s) {
    std::lock_guard<std::mutex> lk(g_mutex);
    g_state.metaWepLiveEnabled  = s.metaWepLiveEnabled;
    g_state.metaWepDamageMult   = s.metaWepDamageMult;
    g_state.metaWepFireRateMult = s.metaWepFireRateMult;
    g_state.metaWepKnockback    = s.metaWepKnockback;
    g_state.metaWepSpreadFloor  = s.metaWepSpreadFloor;
    g_state.metaWepNoRecoil     = s.metaWepNoRecoil;
    g_state.metaWepProjModeIdx  = s.metaWepProjModeIdx;
}

static void syncMetaAtmoToGlobal(const ShadesState& s) {
    std::lock_guard<std::mutex> lk(g_mutex);
    g_state.metaTimecycleStrength = s.metaTimecycleStrength;
    g_state.v2WaterOffset         = s.v2WaterOffset;
    g_state.v2SeaState            = s.v2SeaState;
}

static void rebuildWeatherFilter(int catIdx, int& idxRef) {
    g_filtWeathers.clear();
    const auto& ws = SD::weathers();
    if (ws.empty()) return;
    int ci = std::clamp(catIdx, 0, static_cast<int>(g_weatherCatLabels.size()) - 1);
    std::string want = g_weatherCatLabels[ci];
    std::vector<std::string> labels;
    labels.reserve(ws.size());
    for (int i = 0; i < static_cast<int>(ws.size()); ++i) {
        if (ci == 0 || ws[i].category == want) {
            g_filtWeathers.push_back(i);
            labels.push_back("[" + ws[i].category + "] " + ws[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No weathers)");
    if (idxRef >= static_cast<int>(labels.size())) idxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_weatherLabels = std::move(labels);
    }
    g_curWeatherCat = ci;
}

static void rebuildObjectFilter(int grpIdx, int& idxRef) {
    g_filtObjects.clear();
    const auto& grps = SD::objectGroups();
    const auto& objs = SD::objects();
    if (objs.empty() || grps.empty()) return;
    int gi = std::clamp(grpIdx, 0, static_cast<int>(grps.size()) - 1);
    const std::string& want = grps[gi];
    std::vector<std::string> labels;
    // Cap unfiltered "All" list to 4000 for snappy dropdown UI; per-group lists are full!
    int cap = (gi == 0) ? 4000 : 12000;
    labels.reserve(std::min<size_t>(objs.size(), static_cast<size_t>(cap)));
    for (int i = 0; i < static_cast<int>(objs.size()); ++i) {
        if (gi == 0 || objs[i].group == want) {
            g_filtObjects.push_back(i);
            char dim[48];
            float sx = objs[i].maxX - objs[i].minX;
            float sy = objs[i].maxY - objs[i].minY;
            float sz = objs[i].maxZ - objs[i].minZ;
            std::snprintf(dim, sizeof(dim), " (%.1fx%.1fx%.1fm)", sx, sy, sz);
            labels.push_back(objs[i].name + dim);
            if (static_cast<int>(labels.size()) >= cap) break;
        }
    }
    if (labels.empty()) labels.push_back("(No objects in group)");
    if (idxRef >= static_cast<int>(labels.size())) idxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_objLabels = std::move(labels);
    }
    g_curObjGroup = gi;
}

static void syncPacksOnce(ShadesState& s) {
    if (!g_worldSynced && SD::isWorldReady()) {
        g_worldSynced = true;
        std::vector<std::string> tcs, exps, rads, intrs, locs, scens;
        tcs.reserve(SD::timecycles().size());
        for (const auto& t : SD::timecycles()) tcs.push_back("[" + t.group + "] " + t.name);
        if (tcs.empty()) tcs.push_back("(No timecycles)");

        exps.reserve(SD::explosions().size());
        for (const auto& e : SD::explosions()) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "#%02d %s (r=%.1fm)", e.index, e.tag.c_str(), e.radius);
            exps.emplace_back(buf);
        }
        if (exps.empty()) exps.push_back("(No explosions)");

        rads.reserve(SD::radioStations().size());
        for (const auto& r : SD::radioStations()) {
            std::string tag = r.hidden ? "[Hidden] " : (r.onWheel ? "[Wheel] " : "[Alt] ");
            rads.push_back(tag + r.displayName + " (" + std::to_string(r.trackCount) + " trk)");
        }
        if (rads.empty()) rads.push_back("(No stations)");

        intrs.reserve(SD::interiors().size());
        for (const auto& it : SD::interiors()) {
            intrs.push_back("[" + it.group + "] " + it.displayName + " (" + std::to_string(it.rooms) + " rm)");
        }
        if (intrs.empty()) intrs.push_back("(No interiors)");

        locs.reserve(SD::worldLocations().size());
        for (const auto& lc : SD::worldLocations()) {
            locs.push_back("[" + lc.kind + "] " + lc.displayName + " — " + lc.region);
        }
        if (locs.empty()) locs.push_back("(No locations)");

        scens.reserve(SD::scenarios().size());
        for (const auto& sc : SD::scenarios()) {
            scens.push_back("[" + sc.group + "] " + sc.name);
        }
        if (scens.empty()) scens.push_back("(No scenarios)");

        {
            std::lock_guard<std::mutex> lk(g_mutex);
            g_timecycleLabels = std::move(tcs);
            g_explosionLabels = std::move(exps);
            g_radioLabels     = std::move(rads);
            g_interiorLabels  = std::move(intrs);
            g_worldLocLabels  = std::move(locs);
            g_scenarioLabels  = std::move(scens);
        }
        rebuildWeatherFilter(s.metaWeatherCatIdx, s.metaWeatherIdx);
    }

    if (!g_objectsSynced && SD::isObjectsReady()) {
        g_objectsSynced = true;
        std::vector<std::string> grps = SD::objectGroups();
        if (grps.empty()) grps.push_back("All");
        {
            std::lock_guard<std::mutex> lk(g_mutex);
            g_objGroupLabels = std::move(grps);
        }
        rebuildObjectFilter(s.metaObjGroupIdx, s.metaObjIdx);
    }
}

static bool saveHandlingPresetJson(const ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\handling_%d.json", getPresetsDir().c_str(), std::clamp(s.metaVehPresetSlot, 1, 10));
    std::ofstream f(path);
    if (!f) return false;
    f << "{\n"
      << "  \"type\": \"shades_handling_v1\",\n"
      << "  \"gripMult\": " << s.metaVehGripMult << ",\n"
      << "  \"topSpeedMod\": " << s.metaVehTopSpeedMod << ",\n"
      << "  \"transSpeed\": " << s.metaVehTransSpeed << ",\n"
      << "  \"flatMaxVel\": " << s.metaVehFlatMaxVel << ",\n"
      << "  \"gravity\": " << s.metaVehGravity << ",\n"
      << "  \"accelBoost\": " << s.metaVehAccelBoost << ",\n"
      << "  \"brakeBoost\": " << s.metaVehBrakeBoost << ",\n"
      << "  \"downforce\": " << s.metaVehDownforce << ",\n"
      << "  \"driftSlip\": " << s.metaVehDriftSlip << "\n"
      << "}\n";
    return true;
}

static bool loadHandlingPresetJson(ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\handling_%d.json", getPresetsDir().c_str(), std::clamp(s.metaVehPresetSlot, 1, 10));
    std::ifstream f(path);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf();
    std::string body = ss.str();
    parseSimpleJsonFloat(body, "gripMult", s.metaVehGripMult);
    parseSimpleJsonFloat(body, "topSpeedMod", s.metaVehTopSpeedMod);
    parseSimpleJsonFloat(body, "transSpeed", s.metaVehTransSpeed);
    parseSimpleJsonFloat(body, "flatMaxVel", s.metaVehFlatMaxVel);
    parseSimpleJsonFloat(body, "gravity", s.metaVehGravity);
    parseSimpleJsonFloat(body, "accelBoost", s.metaVehAccelBoost);
    parseSimpleJsonFloat(body, "brakeBoost", s.metaVehBrakeBoost);
    parseSimpleJsonFloat(body, "downforce", s.metaVehDownforce);
    parseSimpleJsonFloat(body, "driftSlip", s.metaVehDriftSlip);
    s.metaVehGripMult    = std::clamp(s.metaVehGripMult, 0.1f, 8.0f);
    s.metaVehTopSpeedMod = std::clamp(s.metaVehTopSpeedMod, 0.2f, 8.0f);
    s.metaVehTransSpeed  = std::clamp(s.metaVehTransSpeed, 0.2f, 8.0f);
    s.metaVehFlatMaxVel  = std::clamp(s.metaVehFlatMaxVel, 0.0f, 300.0f);
    s.metaVehGravity     = std::clamp(s.metaVehGravity, -30.0f, 50.0f);
    s.metaVehAccelBoost  = std::clamp(s.metaVehAccelBoost, 0.0f, 60.0f);
    s.metaVehBrakeBoost  = std::clamp(s.metaVehBrakeBoost, 0.5f, 10.0f);
    s.metaVehDownforce   = std::clamp(s.metaVehDownforce, 0.0f, 60.0f);
    s.metaVehDriftSlip   = std::clamp(s.metaVehDriftSlip, 0.0f, 5.0f);
    s.metaVehLiveEnabled = true;
    syncMetaHandlingToGlobal(s);
    return true;
}

static bool saveWeaponPresetJson(const ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\weapon_%d.json", getPresetsDir().c_str(), std::clamp(s.metaWepPresetSlot, 1, 10));
    std::ofstream f(path);
    if (!f) return false;
    f << "{\n"
      << "  \"type\": \"shades_weapon_v1\",\n"
      << "  \"damageMult\": " << s.metaWepDamageMult << ",\n"
      << "  \"fireRateMult\": " << s.metaWepFireRateMult << ",\n"
      << "  \"knockback\": " << s.metaWepKnockback << ",\n"
      << "  \"spreadFloor\": " << s.metaWepSpreadFloor << ",\n"
      << "  \"noRecoil\": " << (s.metaWepNoRecoil ? 1 : 0) << ",\n"
      << "  \"projModeIdx\": " << s.metaWepProjModeIdx << "\n"
      << "}\n";
    return true;
}

static bool loadWeaponPresetJson(ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\weapon_%d.json", getPresetsDir().c_str(), std::clamp(s.metaWepPresetSlot, 1, 10));
    std::ifstream f(path);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf();
    std::string body = ss.str();
    parseSimpleJsonFloat(body, "damageMult", s.metaWepDamageMult);
    parseSimpleJsonFloat(body, "fireRateMult", s.metaWepFireRateMult);
    parseSimpleJsonFloat(body, "knockback", s.metaWepKnockback);
    parseSimpleJsonFloat(body, "spreadFloor", s.metaWepSpreadFloor);
    int nr = 0;
    if (parseSimpleJsonInt(body, "noRecoil", nr)) s.metaWepNoRecoil = (nr != 0);
    parseSimpleJsonInt(body, "projModeIdx", s.metaWepProjModeIdx);
    s.metaWepDamageMult   = std::clamp(s.metaWepDamageMult, 0.05f, 50.0f);
    s.metaWepFireRateMult = std::clamp(s.metaWepFireRateMult, 0.2f, 20.0f);
    s.metaWepKnockback    = std::clamp(s.metaWepKnockback, 0.0f, 120.0f);
    s.metaWepSpreadFloor  = std::clamp(s.metaWepSpreadFloor, 0.0f, 2.0f);
    s.metaWepProjModeIdx  = std::clamp(s.metaWepProjModeIdx, 0, 6);
    s.metaWepLiveEnabled = true;
    syncMetaWeaponToGlobal(s);
    return true;
}

static bool saveAtmoPresetJson(const ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\atmo_%d.json", getPresetsDir().c_str(), std::clamp(s.metaAtmoPresetSlot, 1, 10));
    std::ofstream f(path);
    if (!f) return false;
    char wh[16], th[16];
    std::snprintf(wh, sizeof(wh), "%08X", g_activeWeatherHash);
    std::snprintf(th, sizeof(th), "%08X", g_activeTcHash);
    f << "{\n"
      << "  \"type\": \"shades_atmo_v1\",\n"
      << "  \"weatherHash\": \"" << wh << "\",\n"
      << "  \"timecycleHash\": \"" << th << "\",\n"
      << "  \"timecycleStrength\": " << s.metaTimecycleStrength << ",\n"
      << "  \"waterOffset\": " << s.v2WaterOffset << ",\n"
      << "  \"seaState\": " << s.v2SeaState << "\n"
      << "}\n";
    return true;
}

static bool loadAtmoPresetJson(ShadesState& s) {
    char path[MAX_PATH];
    std::snprintf(path, sizeof(path), "%s\\atmo_%d.json", getPresetsDir().c_str(), std::clamp(s.metaAtmoPresetSlot, 1, 10));
    std::ifstream f(path);
    if (!f) return false;
    std::stringstream ss; ss << f.rdbuf();
    std::string body = ss.str();
    uint32_t wh = 0, th = 0;
    parseSimpleJsonHex(body, "weatherHash", wh);
    parseSimpleJsonHex(body, "timecycleHash", th);
    parseSimpleJsonFloat(body, "timecycleStrength", s.metaTimecycleStrength);
    parseSimpleJsonFloat(body, "waterOffset", s.v2WaterOffset);
    parseSimpleJsonInt(body, "seaState", s.v2SeaState);
    s.metaTimecycleStrength = std::clamp(s.metaTimecycleStrength, 0.0f, 5.0f);
    s.v2WaterOffset = std::clamp(s.v2WaterOffset, -50.0f, 100.0f);
    s.v2SeaState = std::clamp(s.v2SeaState, 0, 12);
    syncMetaAtmoToGlobal(s);
    applyAtmosphereHashes(wh, th, s.metaTimecycleStrength);
    return true;
}

using shades::math::camForwardVec;

} // namespace

void applyAtmosphereHashes(uint32_t weatherHash, uint32_t tcHash, float tcStrength) {
    if (weatherHash != 0u) {
        N::WEATHER::SET_WEATHER_TYPE(weatherHash, true, true, 0.0f);
        g_activeWeatherHash = weatherHash;
        g_activeWeatherName = "Custom";
        if (SD::isWorldReady()) {
            for (const auto& w : SD::weathers()) {
                if (w.hash == weatherHash) { g_activeWeatherName = w.name; break; }
            }
        }
    }
    if (tcHash != 0u) {
        N::GRAPHICS::SET_TIMECYCLE_MODIFIER(tcHash);
        N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(tcStrength);
        g_activeTcHash = tcHash;
        g_activeTcStrength = tcStrength;
        g_activeTcName = "Custom";
        if (SD::isWorldReady()) {
            for (const auto& t : SD::timecycles()) {
                if (t.hash == tcHash) { g_activeTcName = t.name; break; }
            }
        }
    }
}

uint32_t currentWeatherHash()      { return g_activeWeatherHash; }
uint32_t currentTimecycleHash()    { return g_activeTcHash; }
float    currentTimecycleStrength(){ return g_activeTcStrength; }
void clearAtmosphereTimecycle() {
    N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    g_activeTcHash = 0u;
    g_activeTcStrength = 1.0f;
    g_activeTcName = "None";
}

bool getSelectedInterior(int idx, std::string& outName, Vec3& outPos) {
    if (!SD::isWorldReady() || SD::interiors().empty()) return false;
    int i = std::clamp(idx, 0, static_cast<int>(SD::interiors().size()) - 1);
    const auto& e = SD::interiors()[i];
    outName = e.displayName;
    outPos = Vec3{ e.x, e.y, e.z, 0.0f };
    return true;
}

bool getSelectedObject(int groupIdx, int objIdx, uint32_t& outHash, std::string& outName) {
    if (!SD::isObjectsReady() || g_filtObjects.empty()) return false;
    (void)groupIdx;
    int i = std::clamp(objIdx, 0, static_cast<int>(g_filtObjects.size()) - 1);
    const auto& o = SD::objects()[g_filtObjects[i]];
    outHash = o.hash;
    outName = o.name;
    return true;
}

bool getSelectedScenario(int idx, uint32_t& outHash, std::string& outName) {
    if (!SD::isWorldReady() || SD::scenarios().empty()) return false;
    int i = std::clamp(idx, 0, static_cast<int>(SD::scenarios().size()) - 1);
    const auto& sc = SD::scenarios()[i];
    outHash = sc.hash;
    outName = sc.name;
    return true;
}

void tick(ShadesState& s, HudSnapshot& snap, Ped player, Vehicle veh, bool inVeh, Vec3 pPos, float ft) {
    (void)pPos;
    syncPacksOnce(s);

    if (g_worldSynced && s.metaWeatherCatIdx != g_curWeatherCat) {
        rebuildWeatherFilter(s.metaWeatherCatIdx, s.metaWeatherIdx);
    }
    if (g_objectsSynced && s.metaObjGroupIdx != g_curObjGroup) {
        rebuildObjectFilter(s.metaObjGroupIdx, s.metaObjIdx);
    }

    // 1. Live Vehicle Handling Studio tick
    void* curVehPtr = inVeh ? R::getCurrentVehicle() : nullptr;
    if (inVeh && curVehPtr && s.metaVehLiveEnabled) {
        M::writeVehLiveHandling(curVehPtr,
                                s.metaVehGripMult,
                                s.metaVehTopSpeedMod,
                                s.metaVehTransSpeed,
                                s.metaVehFlatMaxVel,
                                s.metaVehGravity);

        // Physics augmentation: longitudinal accel boost, brake boost, speed-scaled downforce, rear drift slip
        Vec3 fwd = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(veh);
        float spd = N::ENTITY::GET_ENTITY_SPEED(veh);
        bool gasPressed   = (GetAsyncKeyState('W') & 0x8000) != 0;
        bool brakePressed = (GetAsyncKeyState('S') & 0x8000) != 0 || (GetAsyncKeyState(VK_SPACE) & 0x8000) != 0;
        bool leftKey      = (GetAsyncKeyState('A') & 0x8000) != 0;
        bool rightKey     = (GetAsyncKeyState('D') & 0x8000) != 0;

        if (s.metaVehAccelBoost > 0.1f && gasPressed) {
            float push = s.metaVehAccelBoost * std::min(ft, 0.05f);
            Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, Vec3{ vel.x + fwd.x * push, vel.y + fwd.y * push, vel.z + fwd.z * push * 0.25f, 0.0f });
        }
        if (s.metaVehBrakeBoost > 1.05f && brakePressed && spd > 2.0f) {
            float damp = std::max(0.75f, 1.0f - (s.metaVehBrakeBoost - 1.0f) * 1.4f * std::min(ft, 0.05f));
            Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, Vec3{ vel.x * damp, vel.y * damp, vel.z, 0.0f });
        }
        if (s.metaVehDownforce > 0.1f && spd > 8.0f) {
            float df = s.metaVehDownforce * (spd / 40.0f) * std::min(ft, 0.05f);
            Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, Vec3{ vel.x, vel.y, vel.z - df, 0.0f });
        }
        if (s.metaVehDriftSlip > 0.05f && spd > 6.0f && (leftKey || rightKey)) {
            float side = rightKey ? 1.0f : -1.0f;
            Vec3 rightV{ fwd.y, -fwd.x, 0.0f, 0.0f };
            float slip = s.metaVehDriftSlip * 6.0f * std::min(ft, 0.05f);
            Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, Vec3{ vel.x + rightV.x * slip * side, vel.y + rightV.y * slip * side, vel.z, 0.0f });
        }
    }

    // 2. Live Weapon Ballistics Studio tick
    Hash curWepHash = 0u;
    N::WEAPON::GET_CURRENT_PED_WEAPON(player, &curWepHash);
    if (FG_SCOPE(s.metaWepLiveEnabled); s.metaWepLiveEnabled) {
        if (curWepHash != 0u && std::fabs(s.metaWepDamageMult - 1.0f) > 0.02f) {
            N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(player, curWepHash, s.metaWepDamageMult);
        }
        if (std::fabs(s.metaWepSpreadFloor - 1.0f) > 0.02f) {
            N::PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(0, s.metaWepSpreadFloor);
        }
        if (FG_SCOPE(s.metaWepNoRecoil); s.metaWepNoRecoil) {
            N::CAMERA::STOP_GAMEPLAY_CAM_SHAKING(true);
        }

        if (g_extraFireCooldown > 0.0f) g_extraFireCooldown -= ft;
        bool shooting = N::PED::IS_PED_SHOOTING(player);
        if (shooting && (s.metaWepProjModeIdx > 0 || s.metaWepKnockback > 0.5f || s.metaWepFireRateMult > 1.05f)) {
            Entity aimed{};
            bool hasAimed = N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) &&
                            aimed.valid() &&
                            N::ENTITY::DOES_ENTITY_EXIST(aimed);
            Vec3 hitPos{};
            if (hasAimed) {
                hitPos = N::ENTITY::GET_ENTITY_COORDS(aimed, true);
            } else {
                Vec3 camP = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                Vec3 camF = camForwardVec();
                hitPos = Vec3{ camP.x + camF.x * 38.0f, camP.y + camF.y * 38.0f, camP.z + camF.z * 38.0f, 0.0f };
            }
            if (s.metaWepProjModeIdx > 0 && g_extraFireCooldown <= 0.0f) {
                int expTag = 0;
                float scale = 1.0f;
                float shake = 0.25f;
                switch (s.metaWepProjModeIdx) {
                    case 1: expTag = 0;  scale = 1.0f; break; // Grenade
                    case 2: expTag = 3;  scale = 1.0f; break; // Molotov/Fire
                    case 3: expTag = 36; scale = 1.6f; break; // Railgun/Heavy
                    case 4: expTag = 13; scale = 1.2f; break; // Water Hydrant
                    case 5: expTag = 22; scale = 0.8f; break; // Flare
                    case 6: expTag = 12; scale = 0.6f; break; // Air/Shockwave
                    default: break;
                }
                N::WORLD::ADD_EXPLOSION(hitPos, expTag, scale, true, false, shake);
                g_extraFireCooldown = std::max(0.04f, 0.22f / std::max(1.0f, s.metaWepFireRateMult));
            }
            if (s.metaWepKnockback > 0.5f && hasAimed) {
                Vec3 f = camForwardVec();
                float imp = s.metaWepKnockback;
                N::ENTITY::SET_ENTITY_VELOCITY(aimed, Vec3{ f.x * imp, f.y * imp, f.z * imp + imp * 0.25f, 0.0f });
            }
        }
    }

    // 3. Periodic live telemetry update (every 20 ticks -> ~0.3s)
    if (++g_pollTick >= 20) {
        g_pollTick = 0;
        std::snprintf(snap.sdataStatus, sizeof(snap.sdataStatus), "%s", SD::statusText());

        if (curVehPtr) {
            M::VehLiveHandling h{};
            if (M::readVehLiveHandling(curVehPtr, h)) {
                std::snprintf(snap.metaVehReadout, sizeof(snap.metaVehReadout),
                    "Grip:%.2f | TopMod:%.2f | Trans:%.2f | FlatVel:%.1fm/s",
                    h.gripMult, h.topSpeedMod, h.transSpeedMult, h.flatMaxVel);
            } else {
                std::snprintf(snap.metaVehReadout, sizeof(snap.metaVehReadout), "Vehicle detected (direct probe unavailable)");
            }
        } else {
            std::snprintf(snap.metaVehReadout, sizeof(snap.metaVehReadout), "Enter a vehicle to inspect live handling");
        }

        void* pedPtr = R::getLocalPlayerPed();
        Hash heldWep = curWepHash;
        M::WepLiveInfo wi{};
        if (pedPtr && M::readActiveWeaponInfo(pedPtr, wi)) {
            std::snprintf(snap.metaWepReadout, sizeof(snap.metaWepReadout),
                "Held: 0x%08X | CWeapon: OK | Dmg:%.1fx | Rate:%.1fx",
                heldWep, s.metaWepDamageMult, s.metaWepFireRateMult);
        } else {
            std::snprintf(snap.metaWepReadout, sizeof(snap.metaWepReadout),
                "Held: 0x%08X | Dmg:%.1fx | Rate:%.1fx",
                heldWep, s.metaWepDamageMult, s.metaWepFireRateMult);
        }

        std::snprintf(snap.metaAtmoReadout, sizeof(snap.metaAtmoReadout),
            "W: %s | TC: %s (%.2f)",
            g_activeWeatherName.c_str(), g_activeTcName.c_str(), g_activeTcStrength);
    }
}

bool handleAction(ActionId act, ShadesState& s, Ped player, Vehicle veh, bool inVeh, Vec3 pPos) {
    switch (act) {
        case ActionId::MetaHandlingApply: {
            void* vp = inVeh ? R::getCurrentVehicle() : nullptr;
            if (!vp) { pushToast("Enter a vehicle first"); return true; }
            s.metaVehLiveEnabled = true;
            syncMetaHandlingToGlobal(s);
            bool ok = M::writeVehLiveHandling(vp, s.metaVehGripMult, s.metaVehTopSpeedMod,
                                              s.metaVehTransSpeed, s.metaVehFlatMaxVel, s.metaVehGravity);
            pushToast(ok ? "Applied live CHandlingData tuning" : "Handling write failed");
            return true;
        }
        case ActionId::MetaHandlingResetStock: {
            s.metaVehLiveEnabled = false;
            s.metaVehGripMult    = 1.0f;
            s.metaVehTopSpeedMod = 1.0f;
            s.metaVehTransSpeed  = 1.0f;
            s.metaVehFlatMaxVel  = 0.0f;
            s.metaVehGravity     = 9.8f;
            s.metaVehAccelBoost  = 0.0f;
            s.metaVehBrakeBoost  = 1.0f;
            s.metaVehDownforce   = 0.0f;
            s.metaVehDriftSlip   = 0.0f;
            syncMetaHandlingToGlobal(s);
            void* vp = inVeh ? R::getCurrentVehicle() : nullptr;
            if (vp) M::resetVehHandlingToStock(vp);
            pushToast("Vehicle handling restored to exact stock");
            return true;
        }
        case ActionId::MetaHandlingPresetDrift: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 0.42f; s.metaVehTopSpeedMod = 1.35f; s.metaVehTransSpeed = 1.25f;
            s.metaVehFlatMaxVel = 0.0f; s.metaVehGravity = 9.8f; s.metaVehAccelBoost = 8.0f;
            s.metaVehBrakeBoost = 1.4f; s.metaVehDownforce = 2.0f; s.metaVehDriftSlip = 1.65f;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: Street Drift active");
            return true;
        }
        case ActionId::MetaHandlingPresetF1: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 3.2f; s.metaVehTopSpeedMod = 2.2f; s.metaVehTransSpeed = 1.8f;
            s.metaVehFlatMaxVel = 115.0f; s.metaVehGravity = 16.5f; s.metaVehAccelBoost = 16.0f;
            s.metaVehBrakeBoost = 3.0f; s.metaVehDownforce = 22.0f; s.metaVehDriftSlip = 0.0f;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: F1 Aero Downforce active");
            return true;
        }
        case ActionId::MetaHandlingPresetHyper: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 2.4f; s.metaVehTopSpeedMod = 3.8f; s.metaVehTransSpeed = 2.8f;
            s.metaVehFlatMaxVel = 180.0f; s.metaVehGravity = 13.0f; s.metaVehAccelBoost = 28.0f;
            s.metaVehBrakeBoost = 3.5f; s.metaVehDownforce = 18.0f; s.metaVehDriftSlip = 0.0f;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: Hypercar 400 MPH active");
            return true;
        }
        case ActionId::MetaHandlingPresetMoon: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 0.85f; s.metaVehTopSpeedMod = 1.2f; s.metaVehTransSpeed = 1.1f;
            s.metaVehFlatMaxVel = 0.0f; s.metaVehGravity = 1.62f; s.metaVehAccelBoost = 6.0f;
            s.metaVehBrakeBoost = 1.0f; s.metaVehDownforce = 0.0f; s.metaVehDriftSlip = 0.0f;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: Moon Buggy (1.62 m/s^2) active");
            return true;
        }
        case ActionId::MetaHandlingPresetZeroG: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 1.0f; s.metaVehTopSpeedMod = 1.5f; s.metaVehTransSpeed = 1.2f;
            s.metaVehFlatMaxVel = 0.0f; s.metaVehGravity = 0.0f; s.metaVehAccelBoost = 10.0f;
            s.metaVehBrakeBoost = 1.5f; s.metaVehDownforce = 0.0f; s.metaVehDriftSlip = 0.0f;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: Zero-G Hover active");
            return true;
        }
        case ActionId::MetaHandlingPresetTank: {
            s.metaVehLiveEnabled = true;
            s.metaVehGripMult = 3.5f; s.metaVehTopSpeedMod = 1.5f; s.metaVehTransSpeed = 1.4f;
            s.metaVehFlatMaxVel = 0.0f; s.metaVehGravity = 22.0f; s.metaVehAccelBoost = 14.0f;
            s.metaVehBrakeBoost = 3.0f; s.metaVehDownforce = 25.0f; s.metaVehDriftSlip = 0.0f;
            s.vehInvincible = true;
            syncMetaHandlingToGlobal(s);
            pushToast("Handling Preset: Heavy Tank active");
            return true;
        }
        case ActionId::MetaHandlingSaveJson: {
            bool ok = saveHandlingPresetJson(s);
            pushToast(ok ? ("Saved handling_" + std::to_string(s.metaVehPresetSlot) + ".json") : "Failed to save handling JSON");
            return true;
        }
        case ActionId::MetaHandlingLoadJson: {
            bool ok = loadHandlingPresetJson(s);
            pushToast(ok ? ("Loaded handling_" + std::to_string(s.metaVehPresetSlot) + ".json") : "Handling JSON slot not found");
            return true;
        }

        case ActionId::MetaWeaponApply: {
            s.metaWepLiveEnabled = true;
            syncMetaWeaponToGlobal(s);
            Hash hw = 0u;
            N::WEAPON::GET_CURRENT_PED_WEAPON(player, &hw);
            if (hw != 0u) N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(player, hw, s.metaWepDamageMult);
            N::PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(0, s.metaWepSpreadFloor);
            pushToast("Applied live Weapon Ballistics tuning");
            return true;
        }
        case ActionId::MetaWeaponResetStock: {
            s.metaWepLiveEnabled  = false;
            s.metaWepDamageMult   = 1.0f;
            s.metaWepFireRateMult = 1.0f;
            s.metaWepKnockback    = 0.0f;
            s.metaWepSpreadFloor  = 1.0f;
            s.metaWepNoRecoil     = false;
            s.metaWepProjModeIdx  = 0;
            syncMetaWeaponToGlobal(s);
            Hash hw = 0u;
            N::WEAPON::GET_CURRENT_PED_WEAPON(player, &hw);
            if (hw != 0u) N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(player, hw, 1.0f);
            N::PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(0, 1.0f);
            pushToast("Weapon ballistics restored to stock");
            return true;
        }
        case ActionId::MetaWeaponPresetLaser: {
            s.metaWepLiveEnabled = true; s.metaWepDamageMult = 2.5f; s.metaWepFireRateMult = 2.0f;
            s.metaWepSpreadFloor = 0.0f; s.metaWepNoRecoil = true; s.metaWepKnockback = 0.0f; s.metaWepProjModeIdx = 0;
            syncMetaWeaponToGlobal(s);
            pushToast("Weapon Preset: Laser Beam (Zero Spread/Recoil)");
            return true;
        }
        case ActionId::MetaWeaponPresetMinigun: {
            s.metaWepLiveEnabled = true; s.metaWepDamageMult = 1.5f; s.metaWepFireRateMult = 6.0f;
            s.metaWepSpreadFloor = 0.2f; s.metaWepNoRecoil = true; s.metaWepKnockback = 8.0f; s.metaWepProjModeIdx = 1;
            syncMetaWeaponToGlobal(s);
            pushToast("Weapon Preset: Explosive Minigun active");
            return true;
        }
        case ActionId::MetaWeaponPresetRailgun: {
            s.metaWepLiveEnabled = true; s.metaWepDamageMult = 15.0f; s.metaWepFireRateMult = 1.5f;
            s.metaWepSpreadFloor = 0.0f; s.metaWepNoRecoil = true; s.metaWepKnockback = 40.0f; s.metaWepProjModeIdx = 3;
            syncMetaWeaponToGlobal(s);
            pushToast("Weapon Preset: Railgun Sniper active");
            return true;
        }
        case ActionId::MetaWeaponPresetKnockback: {
            s.metaWepLiveEnabled = true; s.metaWepDamageMult = 0.2f; s.metaWepFireRateMult = 2.0f;
            s.metaWepSpreadFloor = 0.1f; s.metaWepNoRecoil = true; s.metaWepKnockback = 55.0f; s.metaWepProjModeIdx = 6;
            syncMetaWeaponToGlobal(s);
            pushToast("Weapon Preset: Kinetic Knockback Cannon active");
            return true;
        }
        case ActionId::MetaWeaponSaveJson: {
            bool ok = saveWeaponPresetJson(s);
            pushToast(ok ? ("Saved weapon_" + std::to_string(s.metaWepPresetSlot) + ".json") : "Failed to save weapon JSON");
            return true;
        }
        case ActionId::MetaWeaponLoadJson: {
            bool ok = loadWeaponPresetJson(s);
            pushToast(ok ? ("Loaded weapon_" + std::to_string(s.metaWepPresetSlot) + ".json") : "Weapon JSON slot not found");
            return true;
        }

        case ActionId::MetaAtmoApplyWeather: {
            if (!SD::isWorldReady() || g_filtWeathers.empty()) { pushToast("ShadesData weather pack loading..."); return true; }
            int idx = std::clamp(s.metaWeatherIdx, 0, static_cast<int>(g_filtWeathers.size()) - 1);
            const auto& w = SD::weathers()[g_filtWeathers[idx]];
            N::WEATHER::SET_WEATHER_TYPE(w.hash, s.metaTimecycleTransSec <= 0.1f, true, s.metaTimecycleTransSec);
            g_activeWeatherHash = w.hash;
            g_activeWeatherName = w.name;
            pushToast("Weather: " + w.name + " [" + w.category + "]");
            return true;
        }
        case ActionId::MetaAtmoApplyTimecycle: {
            if (!SD::isWorldReady() || SD::timecycles().empty()) { pushToast("ShadesData timecycles loading..."); return true; }
            int idx = std::clamp(s.metaTimecycleIdx, 0, static_cast<int>(SD::timecycles().size()) - 1);
            const auto& tc = SD::timecycles()[idx];
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER(tc.hash);
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(s.metaTimecycleStrength);
            g_activeTcHash = tc.hash;
            g_activeTcName = tc.name;
            g_activeTcStrength = s.metaTimecycleStrength;
            pushToast("Timecycle: " + tc.name);
            return true;
        }
        case ActionId::MetaAtmoClearTimecycle: {
            N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
            g_activeTcHash = 0u;
            g_activeTcName = "None";
            pushToast("Cleared timecycle modifier");
            return true;
        }
        case ActionId::MetaAtmoSaveJson: {
            bool ok = saveAtmoPresetJson(s);
            pushToast(ok ? ("Saved atmo_" + std::to_string(s.metaAtmoPresetSlot) + ".json") : "Failed to save atmosphere JSON");
            return true;
        }
        case ActionId::MetaAtmoLoadJson: {
            bool ok = loadAtmoPresetJson(s);
            pushToast(ok ? ("Loaded atmo_" + std::to_string(s.metaAtmoPresetSlot) + ".json") : "Atmosphere JSON slot not found");
            return true;
        }

        case ActionId::MetaExplodeAheadTag: {
            if (!SD::isWorldReady() || SD::explosions().empty()) { pushToast("Explosions pack loading..."); return true; }
            int idx = std::clamp(s.metaExpTagIdx, 0, static_cast<int>(SD::explosions().size()) - 1);
            const auto& e = SD::explosions()[idx];
            Vec3 camP = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            Vec3 camF = camForwardVec();
            Vec3 pos{ camP.x + camF.x * 22.0f, camP.y + camF.y * 22.0f, camP.z + camF.z * 22.0f, 0.0f };
            N::WORLD::ADD_EXPLOSION(pos, e.index, s.metaExpRadiusScale, true, false, s.metaExpCamShake);
            pushToast("Triggered " + e.tag);
            return true;
        }
        case ActionId::MetaTuneRadioStation: {
            if (!SD::isWorldReady() || SD::radioStations().empty()) { pushToast("Radio pack loading..."); return true; }
            int idx = std::clamp(s.metaRadioIdx, 0, static_cast<int>(SD::radioStations().size()) - 1);
            const auto& r = SD::radioStations()[idx];
            N::AUDIO::UNLOCK_RADIO_STATION(r.hash);
            if (inVeh && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
                N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh);
                N::AUDIO::TURN_ENTITY_RADIO_ON(veh, true);
                N::AUDIO::TUNE_ENTITY_RADIO(veh, r.hash, 1u);
                N::AUDIO::SET_ENTITY_RADIO_GAIN(veh, 1.0f, true);
            } else {
                N::AUDIO::TURN_ENTITY_RADIO_ON(player, true);
                N::AUDIO::TUNE_ENTITY_RADIO(player, r.hash, 1u);
            }
            pushToast("Tuned Radio: " + r.displayName + (r.hidden ? " [Hidden]" : ""));
            return true;
        }
        case ActionId::MetaTpInteriorMlo: {
            std::string name;
            Vec3 pos{};
            if (!getSelectedInterior(s.metaInteriorIdx, name, pos)) { pushToast("Interiors pack loading..."); return true; }
            Entity mover = inVeh ? Entity(veh) : Entity(player);
            N::WORLD::REQUEST_COLLISION_AT_COORD(pos);
            N::ENTITY::SET_ENTITY_COORDS(mover, Vec3{ pos.x, pos.y, pos.z + 1.0f, 0.0f }, false, false, false, false);
            pushToast("Warped to MLO: " + name);
            return true;
        }
        case ActionId::MetaTpWorldLocation: {
            if (!SD::isWorldReady() || SD::worldLocations().empty()) { pushToast("Locations pack loading..."); return true; }
            int idx = std::clamp(s.metaWorldLocIdx, 0, static_cast<int>(SD::worldLocations().size()) - 1);
            const auto& lc = SD::worldLocations()[idx];
            float tz = (lc.z > -500.0f) ? lc.z : 25.0f;
            Entity mover = inVeh ? Entity(veh) : Entity(player);
            N::WORLD::REQUEST_COLLISION_AT_COORD(Vec3{ lc.x, lc.y, tz, 0.0f });
            float gz = tz;
            if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ lc.x, lc.y, 400.0f, 0.0f }, 0, &gz) != 0) {
                tz = gz + 1.2f;
            }
            N::ENTITY::SET_ENTITY_COORDS(mover, Vec3{ lc.x, lc.y, tz, 0.0f }, false, false, false, false);
            pushToast("Warped to " + lc.displayName);
            return true;
        }
        case ActionId::MetaSpawnShadesObject: {
            uint32_t h = 0;
            std::string nm;
            if (!getSelectedObject(s.metaObjGroupIdx, s.metaObjIdx, h, nm)) { pushToast("Objects pack loading..."); return true; }
            Vec3 fwd = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(player);
            Vec3 pos{ pPos.x + fwd.x * 4.5f, pPos.y + fwd.y * 4.5f, pPos.z, 0.0f };
            float gz = pos.z;
            if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, pos.z + 5.0f, 0.0f }, 0, &gz) != 0) {
                float zOff = 0.0f;
                if (const auto* info = SD::findObjectByHash(h)) zOff = -info->minZ;
                pos.z = gz + zOff;
            }
            float headingDeg = N::ENTITY::GET_ENTITY_HEADING(player) * 57.2957795f;
            bool queued = spawner::enqueueSceneSpawn(3, h, pos, headingDeg, 0, nullptr);
            pushToast(queued ? ("Spawning BBox Prop: " + nm) : ("Prop not in live pool: " + nm));
            return true;
        }
        case ActionId::MetaPlayWorldScenario: {
            uint32_t h = 0;
            std::string nm;
            if (!getSelectedScenario(s.metaScenarioIdx, h, nm)) { pushToast("Scenarios pack loading..."); return true; }
            FW::CLEAR_PED_TASKS_IMMEDIATELY(player);
            FW::TASK_START_SCENARIO_IN_PLACE(player, h, -1, true);
            pushToast("Scenario: " + nm);
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    M::resetAllToStock();
    Ped p = N::PLAYER::PLAYER_PED_ID();
    if (p.valid()) {
        Hash hw = 0u;
        N::WEAPON::GET_CURRENT_PED_WEAPON(p, &hw);
        if (hw != 0u) N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(p, hw, 1.0f);
    }
    N::PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(0, 1.0f);
    if (g_activeTcHash != 0u) {
        N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        g_activeTcHash = 0u;
    }
}

} // namespace shades::features::meta_tuning
