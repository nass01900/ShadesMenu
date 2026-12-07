#include "features/shades_features.h"
#include "features/ptfx_spooner_fx.h"
#include "features/spawner_fx.h"
#include "features/charswap_economy_fx.h"
#include "features/combat_veh_tweaks_fx.h"
#include "features/scene_creator_fx.h"
#include "features/arthur_morgan_fx.h"
#include "features/session_telemetry.h"
#include "features/inventory_armory_fx.h"
#include "features/wardrobe_morphs_fx.h"
#include "features/world_missions_fx.h"
#include "features/vehicle_customs_v2_fx.h"
#include "features/meta_tuning_fx.h"
#include "state.h"
#include "natives.h"
#include "data/catalog_loader.h"
#include "data/shades_data.h"
#include "data/entity_tables.h"
#include "data/world_presets.h"
#include "data/nod_presets_extra.h"
#include "data/extra_natives.h"
#include "data/leonida_extracted.h"
#include "data/leonida_places.h"
#include "engine/crash_shield.h"
#include "engine/rage_engine.h"
#include "engine/script_ctx.h"
#include "engine/world_pools.h"
#include "engine/gamepad.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;

namespace shades {

std::mutex                g_mutex;
ShadesState               g_state;
HudSnapshot               g_hud;
std::vector<ActionId>     g_pendingActions;
std::vector<ToastEntry>   g_toasts;
std::vector<std::string>  g_bookmarks;
std::vector<KeybindEntry> g_keybinds;
std::atomic<bool>         g_menuOpen{ false };
const NodHostBridge*      g_bridge = nullptr;

static std::atomic<bool> g_configSavePending{ false };

void requestConfigSave() {
    g_configSavePending.store(true, std::memory_order_release);
}

void resetStateDefaults() {
    std::lock_guard<std::mutex> lk(g_mutex);
    g_state = ShadesState{};
}

static std::string getIniPath() {
    HMODULE hm = nullptr;
    char modPath[MAX_PATH]{};
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&getIniPath), &hm) &&
        GetModuleFileNameA(hm, modPath, MAX_PATH) > 0)
    {
        std::string dir(modPath);
        size_t sl = dir.find_last_of("\\/");
        if (sl != std::string::npos) dir.resize(sl);
        return dir + "\\ShadesMenu.ini";
    }
    if (g_bridge && g_bridge->getConfigDir) {
        const char* dir = g_bridge->getConfigDir();
        if (dir && dir[0]) return std::string(dir) + "\\ShadesMenu.ini";
    }
    return "ShadesMenu.ini";
}

void saveConfigIni(bool showToast) {
    ShadesState s;
    std::vector<std::string> bms;
    std::vector<KeybindEntry> kbs;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        s = g_state;
        bms = g_bookmarks;
        kbs = g_keybinds;
    }
    std::ofstream f(getIniPath());
    if (!f) { if (showToast) pushToast("Failed to open ShadesMenu.ini"); return; }
    f << "[ShadesMenu]\n"
      << "themeIdx=" << s.themeIdx << "\n"
      << "layoutIdx=" << s.layoutIdx << "\n"
      << "bannerStyleIdx=" << s.bannerStyleIdx << "\n"
      << "cornerRadius=" << s.cornerRadius << "\n"
      << "panelAlpha=" << s.panelAlpha << "\n"
      << "uiScale=" << s.uiScale << "\n"
      << "menuPosX=" << s.menuPosX << "\n"
      << "menuPosY=" << s.menuPosY << "\n"
      << "expShimmer=" << (s.expShimmer ? 1 : 0) << "\n"
      << "expActiveHud=" << (s.expActiveHud ? 1 : 0) << "\n"
      << "expSpring=" << (s.expSpring ? 1 : 0) << "\n"
      << "expCompact=" << (s.expCompact ? 1 : 0) << "\n"
      << "lockControlsOpen=" << (s.lockControlsOpen ? 1 : 0) << "\n"
      << "controllerMenuNav=" << (s.controllerMenuNav ? 1 : 0) << "\n"
      << "controllerOpenCombo=" << (s.controllerOpenCombo ? 1 : 0) << "\n"
      << "autoMatchUnits=" << (s.autoMatchUnits ? 1 : 0) << "\n"
      << "extraToggleKeyIdx=" << s.extraToggleKeyIdx << "\n"
      << "showMiniHud=" << (s.showMiniHud ? 1 : 0) << "\n"
      << "showTacticalRadar=" << (s.showTacticalRadar ? 1 : 0) << "\n"
      << "showTopCompass=" << (s.showTopCompass ? 1 : 0) << "\n"
      << "showAimInspector=" << (s.showAimInspector ? 1 : 0) << "\n"
      << "sessionTelemetryLog=" << (s.sessionTelemetryLog ? 1 : 0) << "\n"
      << "godMode=" << (s.godMode ? 1 : 0) << "\n"
      << "neverWanted=" << (s.neverWanted ? 1 : 0) << "\n"
      << "infStamina=" << (s.infStamina ? 1 : 0) << "\n"
      << "noReload=" << (s.noReload ? 1 : 0) << "\n"
      << "vehInvincible=" << (s.vehInvincible ? 1 : 0) << "\n"
      << "bodyMuscleSave=" << s.bodyMuscleSave << "\n"
      << "bodyWeightSave=" << s.bodyWeightSave << "\n"
      << "strengthStatSave=" << s.strengthStatSave << "\n"
      << "bodyHealthStatSave=" << s.bodyHealthStatSave << "\n"
      << "bodyStaminaStatSave=" << s.bodyStaminaStatSave << "\n"
      << "relLevelSave=" << s.relLevelSave << "\n"
      << "relScoreSave=" << s.relScoreSave << "\n"
      << "bodyAutoLockSave=" << (s.bodyAutoLockSave ? 1 : 0) << "\n";
    for (int i = 0; i < (int)s.savedSlots.size(); ++i) {
        f << "slot" << i << "Valid=" << (s.savedSlots[i].valid ? 1 : 0) << "\n"
          << "slot" << i << "X=" << s.savedSlots[i].x << "\n"
          << "slot" << i << "Y=" << s.savedSlots[i].y << "\n"
          << "slot" << i << "Z=" << s.savedSlots[i].z << "\n";
    }
    for (const auto& bm : bms) {
        if (!bm.empty()) f << "bookmark=" << bm << "\n";
    }
    for (const auto& kb : kbs) {
        if (kb.vk != 0 && !kb.itemLabel.empty()) {
            f << "bind=" << kb.vk << "|" << kb.itemLabel << "\n";
        }
    }
    if (showToast) pushToast("Saved ShadesMenu.ini (Settings, Body, Bookmarks & Keybinds)");
}

void loadConfigIni() {
    std::ifstream f(getIniPath());
    if (!f) return;
    std::string line;
    ShadesState s;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        s = g_state;
    }
    std::vector<std::string> bms;
    std::vector<KeybindEntry> kbs;
    while (std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        auto asInt = [&]() { return std::atoi(v.c_str()); };
        auto asFlt = [&]() { return (float)std::atof(v.c_str()); };
        auto asBool = [&]() { return asInt() != 0; };
        if (k == "themeIdx") s.themeIdx = std::clamp(asInt(), 0, 5);
        else if (k == "layoutIdx") s.layoutIdx = std::clamp(asInt(), 0, 2);
        else if (k == "bannerStyleIdx") s.bannerStyleIdx = std::clamp(asInt(), 0, 3);
        else if (k == "cornerRadius") s.cornerRadius = std::clamp(asFlt(), 0.0f, 14.0f);
        else if (k == "panelAlpha") s.panelAlpha = std::clamp(asFlt(), 0.70f, 0.98f);
        else if (k == "uiScale") s.uiScale = std::clamp(asFlt(), 0.80f, 1.35f);
        else if (k == "menuPosX") s.menuPosX = std::clamp(asFlt(), 0.0f, 100.0f);
        else if (k == "menuPosY") s.menuPosY = std::clamp(asFlt(), 0.0f, 100.0f);
        else if (k == "expShimmer") s.expShimmer = asBool();
        else if (k == "expActiveHud") s.expActiveHud = asBool();
        else if (k == "expSpring") s.expSpring = asBool();
        else if (k == "expCompact") s.expCompact = asBool();
        else if (k == "lockControlsOpen") s.lockControlsOpen = asBool();
        else if (k == "controllerMenuNav") s.controllerMenuNav = asBool();
        else if (k == "controllerOpenCombo") s.controllerOpenCombo = asBool();
        else if (k == "autoMatchUnits") s.autoMatchUnits = asBool();
        else if (k == "extraToggleKeyIdx") s.extraToggleKeyIdx = std::clamp(asInt(), 0, 6);
        else if (k == "showMiniHud") s.showMiniHud = asBool();
        else if (k == "showTacticalRadar") s.showTacticalRadar = asBool();
        else if (k == "showTopCompass") s.showTopCompass = asBool();
        else if (k == "showAimInspector") s.showAimInspector = asBool();
        else if (k == "sessionTelemetryLog") s.sessionTelemetryLog = asBool();
        else if (k == "godMode") s.godMode = asBool();
        else if (k == "neverWanted") s.neverWanted = asBool();
        else if (k == "infStamina") s.infStamina = asBool();
        else if (k == "noReload") s.noReload = asBool();
        else if (k == "vehInvincible") s.vehInvincible = asBool();
        else if (k == "bodyMuscleSave") { s.bodyMuscleSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "bodyWeightSave") { s.bodyWeightSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "strengthStatSave") { s.strengthStatSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "bodyHealthStatSave") { s.bodyHealthStatSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "bodyStaminaStatSave") { s.bodyStaminaStatSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "relLevelSave") { s.relLevelSave = std::clamp(asInt(), 1, 4); s.bodyStatsLoadedFromIni = true; }
        else if (k == "relScoreSave") { s.relScoreSave = std::clamp(asInt(), 0, 100); s.bodyStatsLoadedFromIni = true; }
        else if (k == "bodyAutoLockSave") s.bodyAutoLockSave = asBool();
        else if (k.size() >= 6 && k.rfind("slot", 0) == 0 && k[4] >= '0' && k[4] <= '4') {
            int si = k[4] - '0';
            std::string suf = k.substr(5);
            if (suf == "Valid") s.savedSlots[si].valid = asBool();
            else if (suf == "X") s.savedSlots[si].x = asFlt();
            else if (suf == "Y") s.savedSlots[si].y = asFlt();
            else if (suf == "Z") s.savedSlots[si].z = asFlt();
        }
        else if (k == "bookmark" && !v.empty()) {
            if (std::find(bms.begin(), bms.end(), v) == bms.end()) {
                bms.push_back(v);
            }
        } else if (k == "bind") {
            auto bar = v.find('|');
            if (bar != std::string::npos) {
                uint32_t vk = static_cast<uint32_t>(std::strtoul(v.substr(0, bar).c_str(), nullptr, 10));
                std::string lbl = v.substr(bar + 1);
                if (vk != 0 && !lbl.empty()) kbs.push_back(KeybindEntry{ vk, std::move(lbl) });
            }
        }
    }
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_state = s;
        g_bookmarks = std::move(bms);
        g_keybinds = std::move(kbs);
    }
}

namespace features {

namespace {

static constexpr float kPi = 3.14159265359f;
static constexpr float kDeg2Rad = kPi / 180.0f;

inline Vec3 vAdd(Vec3 a, Vec3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z, 0.0f }; }
inline Vec3 vSub(Vec3 a, Vec3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z, 0.0f }; }
inline Vec3 vScale(Vec3 a, float s) { return { a.x * s, a.y * s, a.z * s, 0.0f }; }
inline float vLen(Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline float vDist(Vec3 a, Vec3 b) { float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z; return std::sqrt(dx * dx + dy * dy + dz * dz); }
template <typename... A> static void shviLogf(const char* fmt, A... a) { char b[256]{}; std::snprintf(b, sizeof(b), fmt, a...); shviLog(b); }
inline Vec3 vNorm(Vec3 a) { float l = vLen(a); return (l > 0.0001f) ? vScale(a, 1.0f / l) : Vec3{ 0, 1, 0, 0 }; }

static Vec3 camForwardVec() {
    // GET_GAMEPLAY_CAM_ROT(2) returns RADIANS in GTA VI (verified from NodMenu.asi)!
    Vec3 rot = N::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    float rx = rot.x;
    float rz = rot.z;
    float cx = std::cos(rx);
    return Vec3{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx), 0.0f };
}

static bool raycastFromCam(Entity ignore, float maxDist, Vec3& outHitPos, Entity& outHitEnt) {
    Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
    Vec3 fwd = camForwardVec();
    Vec3 endPos = vAdd(camPos, vScale(fwd, maxDist));
    int h = N::SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(camPos, endPos, -1, ignore, 7);
    int hit = 0; float end4[4]{}; float norm4[4]{}; Entity ent{};
    N::SHAPETEST::GET_SHAPE_TEST_RESULT(h, &hit, end4, norm4, &ent, true);
    if (hit) {
        outHitPos = Vec3{ end4[0], end4[1], end4[2], 0.0f };
        outHitEnt = ent;
        return true;
    }
    outHitPos = endPos;
    outHitEnt = Entity{};
    return false;
}

static void safeTeleportEntity(Entity ent, Vec3 pos, bool probeGround) {
    N::WORLD::REQUEST_COLLISION_AT_COORD(pos);
    float gz = pos.z;
    if (probeGround) {
        float testZ = pos.z;
        if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, pos.z + 100.0f, 0.0f }, 0, &testZ) != 0) {
            gz = testZ + 1.0f;
        } else {
            float approx = N::WORLD::GET_APPROX_HEIGHT_FOR_POINT(pos.x, pos.y);
            if (approx > -200.0f && approx < 2000.0f) gz = approx + 1.5f;
        }
    }
    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(ent, Vec3{ pos.x, pos.y, gz, 0.0f }, true, false, false, 0.0f);
}

static void hsvToRgb(float h, int& r, int& g, int& b) {
    h = std::fmod(std::fabs(h), 1.0f) * 6.0f;
    float f = h - std::floor(h);
    float q = 1.0f - f;
    float rf = 0, gf = 0, bf = 0;
    switch ((int)h % 6) {
        case 0: rf = 1; gf = f; bf = 0; break;
        case 1: rf = q; gf = 1; bf = 0; break;
        case 2: rf = 0; gf = 1; bf = f; break;
        case 3: rf = 0; gf = q; bf = 1; break;
        case 4: rf = f; gf = 0; bf = 1; break;
        default: rf = 1; gf = 0; bf = q; break;
    }
    r = (int)(rf * 255.0f); g = (int)(gf * 255.0f); b = (int)(bf * 255.0f);
}

static void colorFromPreset(int idx, float timeSec, int& r, int& g, int& b) {
    // 1=Rainbow, 2=Cyan, 3=Magenta, 4=Gold, 5=Crimson, 6=Lime, 7=White
    switch (idx) {
        case 1: hsvToRgb(timeSec * 0.25f, r, g, b); break;
        case 2: r = 34;  g = 211; b = 238; break;
        case 3: r = 244; g = 63;  b = 158; break;
        case 4: r = 245; g = 158; b = 11;  break;
        case 5: r = 239; g = 68;  b = 68;  break;
        case 6: r = 132; g = 250; b = 50;  break;
        default: r = 255; g = 255; b = 255; break;
    }
}

static const char* resolveEntityDisplayName(Entity ent, int entType, uint64_t modelHash, data::AnimalRarity* outRarity = nullptr) {
    if (outRarity) *outRarity = data::AnimalRarity::Normal;
    if (entType == 2) { // Vehicle
        if (const char* n = data::lookupVehicleByModel(modelHash)) return n;
        Hash disp = N::VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(modelHash);
        if (const char* n = data::lookupVehicleByDisplay(disp)) return n;
        return "Vehicle";
    }
    if (entType == 1) { // Ped / Animal
        if (const auto* an = data::lookupAnimal(modelHash)) {
            if (outRarity) *outRarity = an->rarity;
            return an->name;
        }
        if (const char* n = data::lookupNpcByModel(modelHash)) return n;
        return N::PED::GET_IS_ANIMAL(ent) ? "Animal" : "NPC";
    }
    if (const char* n = data::lookupLootByModel(modelHash)) return n;
    return nullptr;
}

static bool worldToScreenNorm(const float vp[16], Vec3 p, float& outNx, float& outNy) {
    float cx = vp[0] * p.x + vp[4] * p.y + vp[8]  * p.z + vp[12];
    float cy = vp[1] * p.x + vp[5] * p.y + vp[9]  * p.z + vp[13];
    float cw = vp[3] * p.x + vp[7] * p.y + vp[11] * p.z + vp[15];
    if (cw < 0.05f) return false;
    float nx = cx / cw;
    float ny = cy / cw;
    if (nx < -1.15f || nx > 1.15f || ny < -1.15f || ny > 1.15f) return false;
    outNx = nx * 0.5f + 0.5f;
    outNy = 0.5f - ny * 0.5f;
    return true;
}

// Persistent runtime tracking
struct HiddenModelRec { Vec3 pos; uint64_t hash; };
struct OrbitalTarget  { Entity ent; float timer = 0.0f; bool slammed = false; };

static std::vector<Ped>            g_bodyguards;
static std::vector<Entity>         g_attachedEnts;
static std::vector<HiddenModelRec> g_hiddenModels;
static std::vector<OrbitalTarget>  g_orbitalTargets;
static Entity   g_gravHeldEnt{};
static Entity   g_frozenNearestNpc{};
static int      g_vegSphereHandle = 0;
static int      g_navBlockId = 0;
static int      g_dispatchVol = 0;
static int      g_dispatchBlockId = 0;
static bool     g_cargobobRopeOut = false;
static bool     g_prevNoclip = false;
static bool     g_prevFreeze = false;
static bool     g_prevZeroG = false;
static bool     g_prevGhostHw = false;
static bool     g_prevChams = false;
static int      g_prevExtraKeyIdx = -1;
static float    g_meteorAccum = 0.0f;
static float    g_zeusAccum = 0.0f;
static float    g_hydraulicsAccum = 0.0f;
static float    g_simTime = 0.0f;

// Streaming & edge-triggered state for newly ported NodMenu features
static uint32_t g_pendingEmoteDict = 0;
static uint32_t g_pendingEmoteClip = 0;
static bool     g_pendingEmoteLoop = true;
static int      g_pendingEmoteTries = 0;
static uint32_t g_activeEmoteDict = 0;
static uint32_t g_activeEmoteClip = 0;

static uint32_t g_pendingFacialDict = 0;
static uint32_t g_pendingFacialClip = 0;
static int      g_pendingFacialTries = 0;
static uint32_t g_activeFacialDict = 0;

static bool     g_prevFocusFx = false;
static int      g_prevTimecycleIdx = 0;
static float    g_prevFilterStrength = 1.0f;
static int      g_prevOfficialFilterIdx = 0;
static int      g_prevFpsPresetIdx = 0;
static int      g_prevFactionIdx = 0;
static bool     g_prevUnlockIntSprint = false;
static bool     g_prevAutoSprint = false;
static bool     g_prevFriendlyGangs = false;
static bool     g_prevOffDutyCops = false;
static bool     g_prevGangWars = false;
static uint32_t g_activeMusicCueHash = 0;
static int      g_vehLookPresetCursor = 0;
static float    g_dancePartyAccum = 0.0f;
static Vehicle  g_lastDrivenKeepEngine{};

// Edge-tracking state so OFF toggles never overwrite game state or fight FreeCam/Noclip/VehFly/HUD
static bool     g_prevGodMode = false;
static bool     g_prevNoRagdoll = false;
static bool     g_prevBulletproofInVeh = false;
static bool     g_prevIronJaw = false;
static bool     g_prevNoHeadshotCrit = false;
static bool     g_prevPreventSeatShuffle = false;
static bool     g_prevSilentFootsteps = false;
static bool     g_prevSkydiveAutoBail = false;
static bool     g_prevMutePainAudio = false;
static bool     g_prevInvisiblePlayer = false;
static bool     g_prevGhostPlayer = false;
static bool     g_prevNoCollisionPlayer = false;
static bool     g_prevEveryoneIgnores = false;
static bool     g_prevDrunkWalk = false;
static bool     g_prevInjuredLimp = false;
static bool     g_prevCombatAction = false;
static bool     g_prevUpperBodyOnly = false;
static bool     g_prevStiffNoIk = false;
static bool     g_prevSpotlessClean = false;
static bool     g_prevIgnoreAutoDoors = false;
static bool     g_prevDisablePolice = false;
static bool     g_prevDisableLawEsc = false;
static bool     g_prevPauseMapZoom = false;
static bool     g_prevNoReload = false;
static bool     g_prevInfAllAmmo = false;
static bool     g_prevHideHeldWeapon = false;
static int      g_prevTargetingMode = -1;
static float    g_prevWorldTimeScale = 1.0f;
static int      g_prevWorldGravity = 0;
static bool     g_prevCityBlackout = false;
static bool     g_prevPublicEnemy = false;
static bool     g_prevVehZeroG = false;
static bool     g_prevVehInvinc = false;

// Instant-apply Body & Relationship trackers + Panic / Conflict sync flags
static bool     g_bodySynced = false;
static uint64_t g_bodyLastPedLo = 0;
static int      g_prevBodyMuscle = -1, g_prevBodyWeight = -1, g_prevBodyStrength = -1;
static int      g_prevBodyHealth = -1, g_prevBodyStamina = -1;
static int      g_prevRelLevel = -1, g_prevRelScore = -1;
static float    g_bodySaveDebounce = -1.0f;
static int      g_bodyReadoutTick = 0;
static char     g_bodyReadoutCache[96] = "Syncing live stats...";
static bool     g_syncBodyToState = false;
static bool     g_syncPanicReset = false;
static bool     g_syncConflictResolve = false;
static bool     g_prevPanicHotkey = false;
static int      g_bodyRelLockTick = 0;
static int      g_mobileRadioWatchdog = 0;
static bool     g_vehDriveAirActive = false;
static float    g_vehDriveAirZ = 0.0f;
static float    g_chaosTimer = 0.0f;
static int      g_zombieTick = 0;
static int      g_shootVehCooldown = 0;
static char     g_chaosEventCache[64] = "Idle";
static char     g_chopshopStatusCache[80] = "Enter a vehicle & click Scan Parts";
static uint64_t g_chopshopLastVehModel = 0;
static std::vector<uint32_t> g_chopshopCompatHashes;
static std::vector<int>      g_chopshopPresetIndices;

// ---- Real GTA VI Zombie Minigame Dissection (TV Arena Hashes & Coords) ----
static constexpr uint64_t kZombieWalkerKey64 = 0xCF33E8150110E5C8ULL;
static constexpr uint64_t kZombieBruteKey64  = 0xFBC06C02C6060292ULL;
static constexpr uint64_t kZombieHeroKey64   = 0x682F75490EDA43FBULL;
static constexpr uint64_t kZombieArenaImap64 = 0xC2E80F6D4F63D7D0ULL; // Captured live via IMAP_START at (2069.8,-6574.5,152.5)!
static constexpr uint32_t kZombieHunterGun   = 0x5875B5DCu; // [Pistol] Klose K17
static int  g_arenaStreamFreezeTicks = 0;
static Vec3 g_arenaStreamPos{ 2068.80f, -6589.80f, 151.60f, 0.0f };

struct TrackedZombie {
    Ped   ped{};
    bool  isBrute = false;
    bool  countedDead = false;
    float deadTimer = 0.0f;
    bool  setupDone = false;
    int   setupDelayTicks = 8;
};
static std::vector<TrackedZombie> g_spawnedZombies;
static int   g_zombiesKilled = 0;
static int   g_zombiePending = 0;
static int   g_tvZombieModelFails = 0;
static bool  g_zombieUseFallbackPeds = false;
static float g_zombieHordeTimer = 0.0f;
static int   g_zombieManageTick = 0;
static bool  g_prevZombieAtmo = false;
static bool  g_prevZombieHordeAuto = false;
static char  g_zombieStatusCache[64] = "0 alive | 0 killed";

static void applyZombieBehavior(Ped p, Ped player, const ShadesState& s, bool isBrute, bool initialSetup) {
    if (!p.valid() || !N::ENTITY::DOES_ENTITY_EXIST(p) || !N::ENTITY::IS_ENTITY_A_PED(p) || N::ENTITY::IS_ENTITY_DEAD(p)) return;
    // Verified real GTA VI zombie relationship group (0x00F2BFE2) + hostility toward player group (0x6F0783F5)
    static bool s_zombieRelConfigured = false;
    if (!s_zombieRelConfigured) {
        s_zombieRelConfigured = true;
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, shades::engine::rage::hashes::kRelGroupZombie, shades::engine::rage::hashes::kRelGroupPlayer);
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, shades::engine::rage::hashes::kRelGroupPlayer, shades::engine::rage::hashes::kRelGroupZombie);
    }
    N::PED::SET_PED_RELATIONSHIP_GROUP_HASH(p, shades::engine::rage::hashes::kRelGroupZombie);
    N::PED::SET_PED_COMBAT_ATTRIBUTES(p, 46, true); // Always fight
    N::PED::SET_PED_COMBAT_ATTRIBUTES(p, 5, true);  // Can fight unarmed
    N::PED::SET_PED_COMBAT_MOVEMENT(p, 3);          // Suicidal melee rush
    N::WEAPON::REMOVE_ALL_PED_AMMO(p);
    N::WEAPON::SET_CURRENT_PED_WEAPON(p, 0x5595784Fu, true, 0, false, true, 0); // Unarmed fists/claws
    N::PED::FAKE_SET_PED_LOCO_INJURED(p, s.zombieShamblers, 1.0f);
    float spd = isBrute ? std::max(0.75f, s.zombieSpeedMult * 0.88f) : s.zombieSpeedMult;
    N::PED::SET_PED_MOVE_RATE_OVERRIDE(p, std::clamp(spd, 0.55f, 1.80f));
    if (initialSetup) {
        int curMaxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(p);
        if (curMaxHp > 0 && !N::ENTITY::IS_ENTITY_DEAD(p)) {
            int hp = isBrute ? (int)(s.zombieHealth * 1.6f) : s.zombieHealth;
            hp = std::clamp(hp, 100, 1200);
            N::PED::SET_PED_MAX_HEALTH(p, hp);
            N::ENTITY::SET_ENTITY_HEALTH(p, hp);
        }
    }
    if (initialSetup || !N::PED::IS_PED_IN_COMBAT(p, player)) {
        N::PED::CLEAR_PED_TASKS(p, false);
        N::PED::TASK_COMBAT_PED(p, player);
    }
}

static void onRealZombieSpawned(int tag, Entity ent, bool ok, uint32_t, const std::string&) {
    if (g_zombiePending > 0) --g_zombiePending;
    const bool isFallbackTag = (tag >= 10);
    const bool isBrute = (tag == 2 || tag == 12);
    if (!ok || !ent.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ent) || !N::ENTITY::IS_ENTITY_A_PED(ent)) {
        g_zombieHordeTimer = -3.5f; // Auto-backoff 3.5s on spawn failure so Zombie Horde NEVER hammers CPedPopulation!
        if (!isFallbackTag) {
            ++g_tvZombieModelFails;
            if (g_tvZombieModelFails >= 2 && !g_zombieUseFallbackPeds) {
                g_zombieUseFallbackPeds = true;
                shviLog("[ShadesMenu] Zombies: TV zombie ped stream unavailable here -> switching to live open-world Infected Horde peds!");
                pushToast("TV zombie model locked by engine -> using Infected Horde peds!");
            }
        }
        return;
    }
    if (!isFallbackTag) g_tvZombieModelFails = 0;
    Ped p(ent);
    // Defer initial health/AI setup by 8 ticks so GTA VI's ped factory finishes initializing CPedHealth & intelligence!
    g_spawnedZombies.push_back(TrackedZombie{ p, isBrute, false, 0.0f, false, 8 });
}

static bool queueRealZombieAt(bool isBrute, Vec3 pos, float headingDeg) {
    float gz = pos.z + 0.15f;
    float testZ = pos.z;
    // Probe from +4m (never +25m which hits arena ceilings!) and reject ocean/void snaps >6m away from player Z!
    if (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ pos.x, pos.y, pos.z + 4.0f, 0.0f }, 0, &testZ) != 0) {
        if (std::fabs(testZ - pos.z) <= 6.0f) {
            gz = testZ + 0.15f;
        }
    }
    Vec3 spawnPos{ pos.x, pos.y, gz, 0.0f };

    if (!g_zombieUseFallbackPeds) {
        static int s_tvZombieRot = 0;
        static constexpr uint64_t kTvWalkers[2] = {
            shades::engine::rage::hashes::kZombiePedMale1,   // ag_beuz_m_00
            shades::engine::rage::hashes::kZombiePedFemale1  // ag_beuz_f_00
        };
        uint64_t key64 = isBrute
            ? shades::engine::rage::hashes::kZombiePedMale2  // ag_beuz_m_01 (Brute / #2)
            : kTvWalkers[(s_tvZombieRot++) & 1];
        const char* lbl = isBrute ? "Arcade Zombie #2 (ag_beuz_m_01)" : "Arcade Zombie (ag_beuz)";
        if (spawner::enqueuePedSpawnByKey64(key64, lbl, spawnPos, headingDeg, isBrute ? 2 : 1, &onRealZombieSpawned)) {
            ++g_zombiePending;
            return true;
        }
        g_zombieUseFallbackPeds = true;
    }

    // Guaranteed-spawnable open-world infected NPC fallback (homeless/dirty/biker/swamp/tough NPCs from live CPedModelInfo pool!)
    static int s_fbVariant = 0;
    static const char* const kWalkerKws[] = { "homeless", "tramp", "dirty", "junkie", "meth", "swamp", "redneck", "crack", "drunk" };
    static const char* const kBruteKws[]  = { "biker", "muscle", "bodybuild", "prison", "gang", "dirtycops", "bouncer", "heavy" };
    uint32_t h32 = 0;
    std::string lbl;
    bool got = isBrute
        ? spawner::findModelByKeywords(1, kBruteKws, 8, 1, s_fbVariant++, h32, lbl)
        : spawner::findModelByKeywords(1, kWalkerKws, 9, 1, s_fbVariant++, h32, lbl);
    if (got && spawner::enqueueSceneSpawn(1, h32, spawnPos, headingDeg, isBrute ? 12 : 11, &onRealZombieSpawned)) {
        ++g_zombiePending;
        return true;
    }
    return false;
}

static void clearAllSpawnedZombies() {
    spawner::cancelQueuedByCallback(&onRealZombieSpawned);
    for (auto& z : g_spawnedZombies) {
        if (z.ped.valid() && N::ENTITY::DOES_ENTITY_EXIST(z.ped)) {
            N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
            N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(z.ped, false, false);
            N::ENTITY::FREEZE_ENTITY_POSITION(z.ped, true);
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
        }
    }
    g_spawnedZombies.clear();
    g_zombiesKilled = 0;
    g_zombiePending = 0;
    g_tvZombieModelFails = 0;
    g_zombieUseFallbackPeds = false;
    std::snprintf(g_zombieStatusCache, sizeof(g_zombieStatusCache), "0 alive | 0 killed");
}

} // anonymous namespace (temporarily closed for exported Phase 8 symbols)
std::vector<std::string> g_chopshopCompatLabels = { "(Scan current vehicle first)" };
std::vector<std::string> g_chopshopPresetLabels = { "(Scan current vehicle first)" };

bool giveIndividualWeaponToPed(Ped ped, int weaponIdx, bool isPlayer) {
    if (!ped.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ped)) return false;
    constexpr int kCnt = (int)(sizeof(data::kIndividualWeapons) / sizeof(data::kIndividualWeapons[0]));
    const auto& w = data::kIndividualWeapons[std::clamp(weaponIdx, 0, kCnt - 1)];

    // Shades v2.0 Primary Path: Direct Inventory Batch TX API for BOTH Player AND Scene NPCs!
    void* pedPtr = isPlayer
        ? shades::engine::rage::getLocalPlayerPed()
        : shades::engine::rage::resolveEntityPtr(ped);
    if (pedPtr) {
        if (!isPlayer) {
            // Interrupt active emote/scenario so the NPC's hands are free to draw & switch weapons cleanly!
            N::PED::CLEAR_PED_TASKS(ped, false);
        }
        bool addedDirect = shades::engine::rage::invGiveWeapon(pedPtr, w.weaponHash, 500, true);
        // Also force-equip via direct equip_ped_weapon (0x04AA2E50) so switching between already-owned weapons always works!
        shades::engine::rage::invEquipWeapon(pedPtr, w.weaponHash, true);
        {
            shades::engine::ScriptCtxGuard ctx;
            if (w.ammoHash != 0u) N::WEAPON::SET_PED_AMMO_BY_TYPE(ped, w.ammoHash, 500, 0x694CF143u);
            xnat::setPedCurrentWeaponVisible(ped, true, false, true);
            N::WEAPON::SET_CURRENT_PED_WEAPON(ped, w.weaponHash, true, 0, false, true, 0);
            if (!isPlayer) N::WEAPON::SET_PED_INFINITE_AMMO_ALL(ped, true);
            else           N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(ped);
        }
        bool hasNow = N::WEAPON::HAS_PED_GOT_WEAPON(ped, w.weaponHash);
        // CRITICAL: On NPCs, DirectTX's general-slot fallback can return addedDirect=true even when CPedWeaponManager
        // did NOT receive the weapon (hasNow=false)! Only return early when HAS_PED_GOT_WEAPON is actually true (or player).
        if (hasNow || (isPlayer && addedDirect)) {
            shviLogf("[ShadesMenu] IndividualWeapon (DirectTX %s): '%s' (0x%08X) -> SUCCESS (added=%d has=%d)",
                isPlayer ? "PLAYER" : "NPC", w.label, w.weaponHash, addedDirect ? 1 : 0, hasNow ? 1 : 0);
            return true;
        }
    }

    // Fallback Path: weapon collection + inventory GUID + direct equip + live pickup
    static constexpr int kClassToKit[14] = { 7, 7, 12, 2, 8, 6, 13, 5, 14, 1, 9, 3, 0, 20 };
    const int kitIdx = kClassToKit[std::min<int>(w.classIdx, 13)];
    const uint32_t kitHash = data::kLoadoutKits[kitIdx].hash;
    {
        shades::engine::ScriptCtxGuard ctx;
        N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(ped, kitHash);
        if (w.ammoHash != 0u) {
            N::WEAPON::SET_PED_AMMO_BY_TYPE(ped, w.ammoHash, 500, 0x694CF143u);
        }
        int invId = N::INVENTORY::GET_INVENTORY_ID_FROM_PED(ped);
        if (N::INVENTORY::IS_INVENTORY_ID_VALID(invId) && w.slotHash != 0u) {
            uint32_t cGuid[4]{ 0, 0, 0, 0 }, outGuid[4]{ 0, 0, 0, 0 };
            if (N::INVENTORY::GET_GUID_FROM_ITEMID(invId, cGuid, w.weaponHash, w.slotHash, outGuid)) {
                N::INVENTORY::EQUIP_ITEM_WITH_GUID(invId, outGuid, true);
            }
        }
        if (pedPtr) shades::engine::rage::invEquipWeapon(pedPtr, w.weaponHash, true);
        xnat::setPedCurrentWeaponVisible(ped, true, false, true);
        uint32_t equipHash = N::WEAPON::HAS_PED_GOT_WEAPON(ped, w.weaponHash) ? w.weaponHash : xnat::getBestPedWeapon(ped);
        if (equipHash == 0u) equipHash = w.weaponHash;
        N::WEAPON::SET_CURRENT_PED_WEAPON(ped, equipHash, true, 0, false, true, 0);
        if (!isPlayer) {
            N::WEAPON::SET_PED_INFINITE_AMMO_ALL(ped, true);
        } else {
            N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(ped);
        }
    }
    bool hasAfter = N::WEAPON::HAS_PED_GOT_WEAPON(ped, w.weaponHash);
    if (isPlayer && !hasAfter) {
        Vec3 pos = N::ENTITY::GET_ENTITY_COORDS(ped, true);
        float hdgDeg = N::ENTITY::GET_ENTITY_HEADING(ped) * (180.0f / kPi);
        spawner::dropWeaponByHashAtPlayer(w.weaponHash, w.classIdx, pos, hdgDeg);
    }
    shviLogf("[ShadesMenu] IndividualWeapon: '%s' (0x%08X kit=%d) to %s -> has=%d",
        w.label, w.weaponHash, kitIdx, isPlayer ? "PLAYER" : "NPC", hasAfter ? 1 : 0);
    return true;
}
namespace { // reopen anonymous namespace

static std::unordered_map<uint64_t, std::vector<int>> g_chopshopCompatIdxCache;

static void scanVehicleForChopshop(Vehicle veh) {
    if (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh)) {
        std::lock_guard<std::mutex> lk(g_mutex);
        features::g_chopshopCompatLabels = { "(Not in a vehicle)" };
        features::g_chopshopPresetLabels = { "(Not in a vehicle)" };
        g_chopshopCompatHashes.clear();
        g_chopshopPresetIndices.clear();
        std::snprintf(g_chopshopStatusCache, sizeof(g_chopshopStatusCache), "Enter a vehicle to customize");
        return;
    }
    uint64_t vModel = N::ENTITY::GET_ENTITY_MODEL(veh);
    g_chopshopLastVehModel = vModel;

    std::vector<std::string> cLabels;
    std::vector<uint32_t>    cHashes;
    constexpr int rn = (int)(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
    auto cachedIt = g_chopshopCompatIdxCache.find(vModel);
    if (cachedIt == g_chopshopCompatIdxCache.end()) {
        std::vector<int> compatIndices;
        for (int i = 0; i < rn; ++i) {
            if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, data::kVehicleRecipes[i].hash)) {
                compatIndices.push_back(i);
            }
        }
        cachedIt = g_chopshopCompatIdxCache.emplace(vModel, std::move(compatIndices)).first;
    }
    for (int idx : cachedIt->second) {
        bool fitted = N::VEHICLE::IS_VEHICLE_RECIPE_SET(veh, data::kVehicleRecipes[idx].hash);
        cLabels.push_back(fitted ? (std::string("[ON] ") + data::kVehicleRecipes[idx].label)
                                 : std::string(data::kVehicleRecipes[idx].label));
        cHashes.push_back(data::kVehicleRecipes[idx].hash);
    }
    // Always append all remaining recipes under [TRY] so user can force-try any accessory/tint/neon/boost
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
        g_chopshopCompatHashes = std::move(cHashes);
        g_chopshopPresetIndices = std::move(pIdx);
    }
    std::snprintf(g_chopshopStatusCache, sizeof(g_chopshopStatusCache),
        "%d recipes | %d model-matched builds", rn, exactMatches);
}

static bool isProtagonistPed(Ped ped) {
    if (!ped.valid() || !N::ENTITY::DOES_ENTITY_EXIST(ped)) return false;
    uint64_t m = N::ENTITY::GET_ENTITY_MODEL(ped);
    return (m == 0xFBF1DAE41545B75DULL || m == 0x6B13B6B43F959856ULL);
}

static void applyBodyAndRelationshipNow(Ped player, const ShadesState& s, bool applyBody, bool applyRel, bool logOnce = false) {
    if (!player.valid() || !N::ENTITY::DOES_ENTITY_EXIST(player)) return;
    if (arthur::isMorphedAsHorse()) return;
    const bool isProtag = isProtagonistPed(player);
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    // Run natives inside CrashShield SEH slot nested INSIDE ScriptCtxGuard so ~ScriptCtxGuard() ALWAYS pops TLS cleanly!
    shades::engine::crash_shield::runSlot(shades::engine::crash_shield::Slot::Actions, [&]() {
    if (applyBody) {
        int mBefore  = N::PED::GET_ATTRIBUTE_RANK(player, 29);
        int wBefore  = N::PED::GET_ATTRIBUTE_RANK(player, 14);
        int stBefore = N::PED::GET_ATTRIBUTE_RANK(player, 19);
        int hpBefore = N::PED::GET_ATTRIBUTE_RANK(player, 0);
        int smBefore = N::PED::GET_ATTRIBUTE_RANK(player, 1);

        int mVal  = std::clamp(s.bodyMuscleSave, 0, 100);
        int wVal  = std::clamp(s.bodyWeightSave, 0, 100);
        int stVal = std::clamp(s.strengthStatSave, 0, 100);
        int hpVal = std::clamp(s.bodyHealthStatSave, 0, 100);
        int smVal = std::clamp(s.bodyStaminaStatSave, 0, 100);

        N::PED::SET_ATTRIBUTE_BASE_RANK(player, 29, mVal);
        N::PED::SET_ATTRIBUTE_BASE_RANK(player, 14, wVal);
        N::PED::SET_ATTRIBUTE_BASE_RANK(player, 19, stVal);
        N::PED::SET_ATTRIBUTE_BASE_RANK(player, 0,  hpVal);
        N::PED::SET_ATTRIBUTE_BASE_RANK(player, 1,  smVal);

        // Immediate tangible stat effects so Health, Stamina & Strength changes are felt right away!
        int targetMaxHp = 100 + (hpVal * 3); // 100..400 HP scaling with Health Stat
        if (s.maxHealthBoost == 0) {
            N::PED::SET_PED_MAX_HEALTH(player, targetMaxHp);
            if (N::ENTITY::GET_ENTITY_HEALTH(player) < targetMaxHp) {
                N::ENTITY::SET_ENTITY_HEALTH(player, targetMaxHp);
            }
        }
        N::PED::SET_STAMINA_RECHARGE_MULTIPLIER(player, std::max(s.staminaRechargeMult, 1.0f + (smVal / 25.0f)));
        N::PED::SET_PED_STAMINA_FULL_FRACTION(player, 1.0f);

        if (logOnce) {
            int mAfter = N::PED::GET_ATTRIBUTE_RANK(player, 29);
            int wAfter = N::PED::GET_ATTRIBUTE_RANK(player, 14);
            int stAfter = N::PED::GET_ATTRIBUTE_RANK(player, 19);
            shviLogf("[ShadesMenu] BodyStats apply (protag=%d): Mus %d->%d(req %d) Wt %d->%d(req %d) Str %d->%d(req %d) HP %d->%d Stm %d->%d",
                isProtag ? 1 : 0, mBefore, mAfter, mVal, wBefore, wAfter, wVal, stBefore, stAfter, stVal, hpBefore, hpVal, smBefore, smVal);
        }
    }
    if (applyRel) {
        int lvl = std::clamp(s.relLevelSave, 1, 4);
        int sc  = std::clamp(s.relScoreSave, 0, 100);
        // CRITICAL FIX: set floor to lvl (not 1!) so GTA VI does not decay the level back down!
        N::PLAYER::SET_RELATIONSHIP_FLOOR(lvl);
        N::PLAYER::SET_RELATIONSHIP_LEVEL(lvl);
        N::PLAYER::SET_RELATIONSHIP_SCORE(sc, 0);
        N::PLAYER::SET_RELATIONSHIP_CONTRIBUTION(0xAE2449EFu, sc); // Jason
        N::PLAYER::SET_RELATIONSHIP_CONTRIBUTION(0xE472B687u, sc); // Lucia
    }
    });
}

static void refreshBodyStatsReadout(Ped player) {
    if (!player.valid() || !N::ENTITY::DOES_ENTITY_EXIST(player)) return;
    if (!isProtagonistPed(player)) {
        std::snprintf(g_bodyReadoutCache, sizeof(g_bodyReadoutCache),
            "NPC Swap Active! Restore Jason/Lucia for body morph");
        return;
    }
    int m  = N::PED::GET_ATTRIBUTE_RANK(player, 29);
    int w  = N::PED::GET_ATTRIBUTE_RANK(player, 14);
    int st = N::PED::GET_ATTRIBUTE_RANK(player, 19);
    int hp = N::PED::GET_ATTRIBUTE_RANK(player, 0);
    int sm = N::PED::GET_ATTRIBUTE_RANK(player, 1);
    std::snprintf(g_bodyReadoutCache, sizeof(g_bodyReadoutCache),
        "Mus:%d  Wt:%d  Str:%d  HP:%d  Stm:%d", m, w, st, hp, sm);
}
static bool     g_prevVehInvisible = false;
static bool     g_prevVehGhost = false;
static bool     g_prevVehDrift = false;
static bool     g_prevVehBurnout = false;
static bool     g_prevVehHandbrake = false;
static bool     g_prevVehBrakeLock = false;
static bool     g_prevVehLowered = false;
static bool     g_prevVehWheelie = false;
static bool     g_prevVehSlipstream = false;
static bool     g_prevVehHoodView = false;
static bool     g_prevCabinLight = false;
static bool     g_prevHazardLights = false;
static bool     g_prevNightVision = false;
static bool     g_prevForceFirstPerson = false;
static bool     g_prevFreezeClock = false;
static int      g_frozenClockH = 12;
static int      g_frozenClockM = 0;
static int      g_freezeClockTick = 0;
static int      g_prevClockSpeedIdx = 2;
static bool     g_prevLockWeather = false;
static bool     g_prevMobileRadio = false;
static bool     g_prevInVehForRadio = false;
static int      g_prevRadioStationIdx = -1;
static int      g_specialGunCooldown = 0;
static bool     g_superJumpApplied = false;
static int      g_superJumpGroundTicks = 0;
static int      g_superJumpGlideTicks = 0;
static int      g_superJumpArmedTicks = 0;
static int      g_superJumpHoldTicks = 0;
static float    g_superJumpTargetVz = 0.0f;
static float    g_prevPlayerVelZ = 0.0f;
static bool     g_prevJumpKey = false;
static int      g_superRunAirGrace = 0;
static float    g_superRunRate = 1.0f;
static bool     g_prevSuperRunMoveRate = false;
static int      g_meleeBlastCooldown = 0;
static int      g_meleeWindowTicks = 0;
static int      g_fireRateTick = 0;
static bool     g_prevFireRateMoveRate = false;
// Deferred audio spam & loadout verification queues
static int      g_pendingSpeechTicks = -1;
static int      g_pendingSpeechIdx = 0;
static int      g_pendingPainTicks = -1;
static int      g_pendingPainIdx = 0;
static int      g_pendingScannerTicks = -1;
static int      g_pendingScannerMode = 0; // 1=PlayerApb, 2=VehApb, 3=Coord, 4=Chirp
static Vec3     g_pendingScannerPos{};
static int      g_pendingLoadoutTicks = -1;
static int      g_pendingLoadoutKitIdx = -1;
static uint32_t g_pendingLoadoutSpecHash = 0;
static uint32_t g_pendingLoadoutBeforeWep = 0;
static bool     g_syncChaosReset = false;
static bool     g_prevMutePoliceScanner = false;
static bool     g_prevPersistentCarConv = false;
static bool     g_prevMinimapZoom = false;
static bool     g_prevHideAltimeter = false;
static bool     g_prevHideInfoCards = false;
static bool     g_prevMovieSubtitles = true;
static int      g_prevMaxWantedCap = -1;
static int      g_prevWantedLevel = 0;
static int      g_slowHudTick = 100;
static HudSnapshot g_slowHudCache{};

static inline Hash selectedRadioHash(const ShadesState& s) {
    constexpr int n = (int)(sizeof(data::kRadioPresets) / sizeof(data::kRadioPresets[0]));
    return data::kRadioPresets[std::clamp(s.radioStationIdx, 0, n - 1)].hash;
}

static inline Hash resolveActiveStationHash(const ShadesState& s) {
    Hash st = N::AUDIO::GET_PLAYER_RADIO_STATION();
    if (st == 0u || st == 0x077E9145u || st == 0x2BA428DEu) {
        st = selectedRadioHash(s);
    }
    return st;
}

static void tuneRadioFully(ShadesState& s, Ped player, Vehicle veh, bool inVeh, Hash stationHash) {
    if (stationHash == 0u || stationHash == 0x077E9145u || stationHash == 0x2BA428DEu) {
        stationHash = selectedRadioHash(s);
    }
    if (stationHash == 0u) return;
    shades::engine::ScriptCtxGuard ctx;
    N::AUDIO::UNLOCK_RADIO_STATION(stationHash);
    if (inVeh && veh.valid() && N::ENTITY::DOES_ENTITY_EXIST(veh)) {
        N::AUDIO::SET_RADIO_ON(true);
        N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh);
        N::AUDIO::TURN_ENTITY_RADIO_ON(veh, true);
        N::AUDIO::TUNE_ENTITY_RADIO(veh, stationHash, 1u);
        N::AUDIO::SET_ENTITY_RADIO_GAIN(veh, std::max(0.25f, s.stereoGain), true);
        N::AUDIO::TUNE_PLAYER_RADIO(stationHash, 1u);
    } else {
        // On-foot Mobile Radio: enable MobileRadioInGame audio flag + attach entity radio to player ped!
        N::AUDIO::SET_AUDIO_FLAG(0, true);
        N::AUDIO::SET_PED_MOBILE_RADIO(player, true);
        N::AUDIO::SET_RADIO_ON(true);
        N::AUDIO::TURN_ENTITY_RADIO_ON(player, true);
        N::AUDIO::TUNE_ENTITY_RADIO(player, stationHash, 1u);
        N::AUDIO::SET_ENTITY_RADIO_GAIN(player, std::max(0.35f, s.stereoGain), true);
        N::AUDIO::TUNE_PLAYER_RADIO(stationHash, 1u);
        s.mobileRadio = true;
        g_prevMobileRadio = true;
        std::lock_guard<std::mutex> lk(g_mutex);
        g_state.mobileRadio = true;
    }
}

static inline int currentExplosionTypeId(const ShadesState& s) {
    constexpr int n = (int)(sizeof(data::kExplosionTypes) / sizeof(data::kExplosionTypes[0]));
    return data::kExplosionTypes[std::clamp(s.explosionTypeIdx, 0, n - 1)].value;
}

static constexpr int kMaxPool = 512;
static ShviGuid g_pedBuf[kMaxPool];
static ShviGuid g_vehBuf[kMaxPool];
static ShviGuid g_objBuf[kMaxPool];

// ============================================================================
// Execute Queued One-Shot Actions (100% Real Natives)
// ============================================================================
static void handleAction(ActionId act, ShadesState& s, Ped player, Vehicle veh, bool inVeh, int pedN, int vehN, int objN) {
    Vec3 pPos = N::ENTITY::GET_ENTITY_COORDS(player, true);
    Vec3 fwd = camForwardVec();
    Entity moveEnt = inVeh ? Entity(veh) : Entity(player);

    switch (act) {
        case ActionId::HealAndRefill: {
            if (void* lp = shades::engine::rage::getLocalPlayerPed()) {
                shades::engine::rage::pedReplenishSilent(lp);
                shades::engine::rage::pedReplenishArmor(lp);
                shades::engine::rage::pedReplenishStamina(lp);
                shades::engine::rage::pedCleanDamage(lp);
            }
            int maxH = N::ENTITY::GET_ENTITY_MAX_HEALTH(player);
            if (maxH <= 0) maxH = 200;
            N::ENTITY::SET_ENTITY_HEALTH(player, maxH);
            N::PED::RESET_PED_STAMINA(player);
            N::PLAYER::SET_PLAYER_UNDERWATER_BREATH_PERCENT(0, 100.0f);
            N::PED::CLEAR_PED_BLOOD_DAMAGE(player);
            N::PED::CLEAR_PED_ENV_DIRT(player);
            N::PED::CLEAR_PED_WETNESS(player);
            pushToast("Health, armor, stamina & breath restored");
        } break;
        case ActionId::ResetStamina: N::PED::RESET_PED_STAMINA(player); pushToast("Stamina reset to full"); break;
        case ActionId::TriggerSpecialAbility: N::PLAYER::SPECIAL_ABILITY_ACTIVATE(player, 0); pushToast("Special ability triggered"); break;
        case ActionId::FillSpecialAllBars:
            for (int b = 0; b < 3; ++b) N::PLAYER::VI_FILL_PLAYER_SPECIAL_ABILITY_PART(player, 0, b);
            pushToast("Special Ability filled (all 3 bars)");
            break;
        case ActionId::ResetSpecialAbility: N::PLAYER::VI_RESET_PLAYER_SPECIAL_ABILITY(player, 0); pushToast("Special Ability reset"); break;
        case ActionId::CleanPlayer:
            N::PED::CLEAR_PED_BLOOD_DAMAGE(player); N::PED::CLEAR_PED_ENV_DIRT(player);
            N::PED::CLEAR_PED_WETNESS(player); N::PED::CLEAR_PED_SWEAT(player);
            pushToast("Player cleaned");
            break;
        case ActionId::DropHeadgear: N::PED::KNOCK_OFF_PED_PROP(player, true, true, true, true); pushToast("Hat, glasses & helmet removed"); break;
        case ActionId::InstantBailOut:
            if (inVeh) { N::PED::_WARP_PED_OUT_OF_VEHICLE(player); pushToast("Ejected cleanly from vehicle"); }
            else pushToast("Not currently in a vehicle");
            break;
        case ActionId::SuperHop:
            if (!inVeh) { Vec3 v = N::ENTITY::GET_ENTITY_VELOCITY(player); N::ENTITY::SET_ENTITY_VELOCITY(player, { v.x, v.y, 14.0f, 0 }); pushToast("Super hop!"); }
            else pushToast("Exit vehicle for Super Hop");
            break;
        case ActionId::SuperDash:
            if (!inVeh) { N::ENTITY::SET_ENTITY_VELOCITY(player, vScale(fwd, 32.0f)); pushToast("Super dash!"); }
            else pushToast("Exit vehicle for Super Dash");
            break;
        case ActionId::RocketSkyLaunch:
            N::ENTITY::SET_ENTITY_VELOCITY(moveEnt, { 0, 0, 45.0f, 0 }); pushToast("Rocket sky launch!");
            break;
        case ActionId::SkyDrop300m:
            if (!inVeh) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(player, { pPos.x, pPos.y, pPos.z + 300.0f, 0 }, false, false, false, 0);
                N::PED::TASK_SKY_DIVE(player);
                pushToast("Sky-drop initiated (+300 m)");
            } else pushToast("Exit vehicle to sky-drop");
            break;
        case ActionId::DeployParachute:
            N::PED::TASK_PARACHUTE(player); N::PED::FORCE_PED_TO_OPEN_PARACHUTE(player); pushToast("Parachute deployed");
            break;
        case ActionId::RappelFromHeli: N::PED::TASK_RAPPEL_FROM_HELI(player, 10.0f); pushToast("Rappel triggered"); break;
        case ActionId::ReviveNearbyNpcs: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, false);
                if (vLen(vSub(ep, pPos)) >= 60.0f) continue;
                bool isDead = N::ENTITY::IS_ENTITY_DEAD(p);
                int hp = N::ENTITY::GET_ENTITY_HEALTH(p);
                int maxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(p);
                if (maxHp <= 0) maxHp = 200;
                bool isDowned = isDead || hp <= 0 || hp < maxHp || N::PED::IS_PED_RAGDOLL(p);
                if (isDowned) {
                    N::PED::RESURRECT_PED(p);
                    N::PED::REVIVE_INJURED_PED(p);
                    N::ENTITY::SET_ENTITY_HEALTH(p, maxHp);
                    N::PED::CLEAR_PED_BLOOD_DAMAGE(p);
                    N::PED::CLEAR_PED_TASKS_IMMEDIATELY(p);
                    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, { ep.x, ep.y, ep.z + 0.15f, 0.0f }, false, false, false, 0);
                    ++cnt;
                }
            }
            pushToast("Revived " + std::to_string(cnt) + " downed NPC(s)");
        } break;
        case ActionId::ClearWanted:
            shades::engine::rage::setWantedLevel(shades::engine::rage::getLocalPlayerPed(), 0);
            N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
            s.wantedLevel = 0;
            g_prevWantedLevel = 0;
            pushToast("Wanted level cleared");
            break;
        case ActionId::InstantEvadeLaw: {
            int inc = N::PLAYER::_GET_PLAYER_LAW_INCIDENT_ID(player, 0, true);
            if (inc != 0) N::PLAYER::DELETE_INCIDENT(inc);
            N::PLAYER::_CLEAR_WANTED_WITNESS_TRACKERS(player);
            N::PLAYER::_CLEAR_WANTED_REGION_COOLDOWN(player, 0);
            N::PLAYER::CLEAR_APPEARANCE_AND_WEAPON_HEAT(player, 0);
            N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
            pushToast("Law incident, witnesses & heat cleared");
        } break;
        case ActionId::ClearHeat: N::PLAYER::CLEAR_APPEARANCE_AND_WEAPON_HEAT(player, 0); pushToast("Face, outfit & weapon heat cleared"); break;
        case ActionId::CancelPoliceScanner: N::AUDIO::CANCEL_ALL_POLICE_REPORTS(); pushToast("Police scanner reports cancelled"); break;
        case ActionId::RagdollFlop: N::PED::SET_PED_TO_RAGDOLL(player, 2500, 3500); pushToast("Ragdoll flop"); break;
        case ActionId::ClearTasks: N::PED::CLEAR_PED_TASKS_IMMEDIATELY(player); pushToast("Tasks cleared"); break;
        case ActionId::PlayPainVoice: {
            constexpr int n = (int)(sizeof(data::kPainVoices) / sizeof(data::kPainVoices[0]));
            int idx = std::clamp(s.painVoiceIdx, 0, n - 1);
            // Stop immediately on tick 0, play on tick 2 so spam-clicking always cuts & restarts audio cleanly!
            N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(player, 1);
            N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(player, 1);
            g_pendingPainIdx = idx;
            g_pendingPainTicks = 2;
            pushToast(std::string("Pain voice: ") + data::kPainVoices[idx].label);
        } break;
        case ActionId::RefillBodyArmour:
            for (int sl = 0; sl < 6; ++sl) {
                float mx = N::PED::GET_PED_MAX_ARMOUR_IN_SLOT(player, sl);
                if (mx > 0.0f) N::PED::SET_PED_ARMOUR_IN_SLOT(player, mx, sl);
            }
            pushToast("Body armour slots refilled");
            break;
        case ActionId::ShatterEnemyArmour: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 50.0f) {
                    for (int sl = 0; sl < 6; ++sl) N::PED::SET_PED_ARMOUR_IN_SLOT_EX(p, 0.0f, sl, true);
                    ++cnt;
                }
            }
            pushToast("Shattered armour on " + std::to_string(cnt) + " NPCs");
        } break;
        case ActionId::RetrieveDroppedHat: {
            Entity hat = N::PED::_GET_PED_LAST_DROPPED_HAT(player);
            if (hat.valid() && N::ENTITY::DOES_ENTITY_EXIST(hat)) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(hat, vAdd(pPos, vScale(fwd, 1.2f)), false, false, false, 0);
                pushToast("Retrieved last dropped hat");
            } else pushToast("No dropped hat found");
        } break;
        case ActionId::DropAmbientProp: N::PED::DROP_AMBIENT_PROP(player); pushToast("Dropped held ambient prop"); break;
        case ActionId::ApplyRelationshipLevel:
        case ActionId::ApplyRelationshipScore:
            applyBodyAndRelationshipNow(player, s, false, true);
            g_bodySaveDebounce = 0.05f;
            pushToast("Relationship updated & saved (Lv " + std::to_string(s.relLevelSave) + " / " + std::to_string(s.relScoreSave) + "%)");
            break;
        case ActionId::ApplyBodyMuscle:
        case ActionId::ApplyBodyWeight:
        case ActionId::ApplyStrengthStat:
        case ActionId::BodyForceApplySave:
            applyBodyAndRelationshipNow(player, s, true, true);
            refreshBodyStatsReadout(player);
            g_bodySaveDebounce = 0.05f;
            pushToast("Body & Relationship applied & saved!");
            break;
        case ActionId::BodyPresetShredded:
            s.bodyMuscleSave = 100; s.bodyWeightSave = 15; s.strengthStatSave = 100;
            s.bodyHealthStatSave = 100; s.bodyStaminaStatSave = 100;
            g_syncBodyToState = true;
            applyBodyAndRelationshipNow(player, s, true, false);
            refreshBodyStatsReadout(player);
            g_bodySaveDebounce = 0.05f;
            pushToast("Preset applied: Shredded Max Muscle (100/15/100) & saved!");
            break;
        case ActionId::BodyPresetHeavy:
            s.bodyMuscleSave = 45; s.bodyWeightSave = 100; s.strengthStatSave = 80;
            g_syncBodyToState = true;
            applyBodyAndRelationshipNow(player, s, true, false);
            refreshBodyStatsReadout(player);
            g_bodySaveDebounce = 0.05f;
            pushToast("Preset applied: Heavy Max Weight (W:100) & saved!");
            break;
        case ActionId::BodyPresetAthletic:
            s.bodyMuscleSave = 65; s.bodyWeightSave = 35; s.strengthStatSave = 85;
            s.bodyHealthStatSave = 90; s.bodyStaminaStatSave = 95;
            g_syncBodyToState = true;
            applyBodyAndRelationshipNow(player, s, true, false);
            refreshBodyStatsReadout(player);
            g_bodySaveDebounce = 0.05f;
            pushToast("Preset applied: Balanced Athletic & saved!");
            break;
        case ActionId::BodyPresetMaxBond:
            s.relLevelSave = 4; s.relScoreSave = 100;
            s.v2RelTier = 3; s.v2RelScore = 100;
            shades::engine::rage::setRelationshipFrosty(false);
            shades::engine::rage::setRelationshipFrozen(false);
            shades::engine::rage::setRelationshipTier(3);
            shades::engine::rage::setRelationshipScore(100);
            g_syncBodyToState = true;
            applyBodyAndRelationshipNow(player, s, false, true);
            g_bodySaveDebounce = 0.05f;
            { std::lock_guard<std::mutex> lk(g_mutex); g_state.v2RelTier = 3; g_state.v2RelScore = 100; }
            pushToast("Maxed Jason & Lucia Bond (Tier 3 / +100) & saved!");
            break;
        case ActionId::PlaySelectedEmote: {
            if (inVeh) { pushToast("Exit vehicle to play emote"); break; }
            constexpr int n = (int)(sizeof(data::kEmotePresets) / sizeof(data::kEmotePresets[0]));
            const auto& em = data::kEmotePresets[std::clamp(s.emoteIdx, 0, n - 1)];
            shades::engine::ScriptCtxGuard ctx;
            if (!N::STREAMING::DOES_ANIM_DICT_EXIST(em.dictHash)) { pushToast("Emote anim dict unavailable"); break; }
            if (g_activeEmoteDict && g_activeEmoteDict != em.dictHash) N::STREAMING::REMOVE_ANIM_DICT(g_activeEmoteDict);
            if (N::STREAMING::HAS_ANIM_DICT_LOADED(em.dictHash)) {
                N::PED::CLEAR_PED_TASKS(player, false);
                uint64_t aFlags = s.loopEmote ? 1ull : 0ull;
                N::PED::TASK_PLAY_ANIM(player, em.dictHash, em.clipHash, 0.25f, 0.25f, -1, aFlags, 0.0f, 1.0f);
                g_activeEmoteDict = em.dictHash;
                g_activeEmoteClip = em.clipHash;
                g_pendingEmoteDict = 0;
                pushToast(std::string("Playing emote: ") + em.label);
            } else {
                N::STREAMING::REQUEST_ANIM_DICT(em.dictHash);
                g_pendingEmoteDict = em.dictHash;
                g_pendingEmoteClip = em.clipHash;
                g_pendingEmoteLoop = s.loopEmote;
                g_pendingEmoteTries = 0;
                pushToast(std::string("Streaming emote: ") + em.label);
            }
        } break;
        case ActionId::StopCurrentEmote: {
            shades::engine::ScriptCtxGuard ctx;
            if (g_activeEmoteDict && g_activeEmoteClip) N::PED::STOP_ANIM_TASK(player, g_activeEmoteDict, g_activeEmoteClip, 0.25f);
            else N::PED::CLEAR_PED_TASKS(player, false);
            if (g_activeEmoteDict) { N::STREAMING::REMOVE_ANIM_DICT(g_activeEmoteDict); g_activeEmoteDict = 0; g_activeEmoteClip = 0; }
            g_pendingEmoteDict = 0;
            pushToast("Stopped emote");
        } break;
        case ActionId::ApplyFacialExpression: {
            constexpr int n = (int)(sizeof(data::kFacialPresets) / sizeof(data::kFacialPresets[0]));
            const auto& fp = data::kFacialPresets[std::clamp(s.facialExprIdx, 0, n - 1)];
            shades::engine::ScriptCtxGuard ctx;
            bool isMale = N::PED::IS_PED_MALE(player);
            uint32_t prefDict = fp.isReaction ? (isMale ? 0xBA93031Au : 0x95B11155u) : (isMale ? 0x72A81D99u : 0xE9C742BDu);
            uint32_t altDict  = fp.isReaction ? (isMale ? 0x95B11155u : 0xBA93031Au) : (isMale ? 0xE9C742BDu : 0x72A81D99u);
            uint32_t dict = N::STREAMING::DOES_ANIM_DICT_EXIST(prefDict) ? prefDict : (N::STREAMING::DOES_ANIM_DICT_EXIST(altDict) ? altDict : 0u);
            if (dict) {
                if (g_activeFacialDict && g_activeFacialDict != dict) N::STREAMING::REMOVE_ANIM_DICT(g_activeFacialDict);
                if (N::STREAMING::HAS_ANIM_DICT_LOADED(dict)) {
                    N::PED::PLAY_FACIAL_ANIM(player, fp.clipHash, dict);
                    g_activeFacialDict = dict;
                    g_pendingFacialDict = 0;
                    pushToast(std::string("Facial applied: ") + fp.label);
                } else {
                    N::STREAMING::REQUEST_ANIM_DICT(dict);
                    g_pendingFacialDict = dict;
                    g_pendingFacialClip = fp.clipHash;
                    g_pendingFacialTries = 0;
                    pushToast(std::string("Streaming facial: ") + fp.label);
                }
            } else {
                N::PED::PLAY_FACIAL_ANIM(player, fp.clipHash, 0);
                pushToast(std::string("Facial applied: ") + fp.label);
            }
        } break;
        case ActionId::ClearFacialExpression: {
            shades::engine::ScriptCtxGuard ctx;
            N::PED::CLEAR_FACIAL_IDLE_ANIM_OVERRIDE(player);
            if (g_activeFacialDict) { N::STREAMING::REMOVE_ANIM_DICT(g_activeFacialDict); g_activeFacialDict = 0; }
            g_pendingFacialDict = 0;
            pushToast("Facial expression cleared");
        } break;
        case ActionId::StartSelectedScenario: {
            constexpr int n = (int)(sizeof(data::kAmbientScenarios) / sizeof(data::kAmbientScenarios[0]));
            const auto& sc = data::kAmbientScenarios[std::clamp(s.scenarioIdx, 0, n - 1)];
            N::PED::TASK_START_SCENARIO_IN_PLACE(player, sc.hash, -1, true);
            pushToast(std::string("Scenario: ") + sc.label);
        } break;

        // ---- Partner & Bodyguards ----
        case ActionId::BringPartner: {
            Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
                if (inVeh) N::PED::TASK_WARP_PED_INTO_VEHICLE(part, veh, -2);
                else N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(part, vAdd(pPos, vScale(fwd, 2.0f)), true, false, false, 0);
                pushToast("Brought partner here");
            } else pushToast("Secondary partner not currently spawned");
        } break;
        case ActionId::TeleportToPartner: {
            Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
                safeTeleportEntity(moveEnt, N::ENTITY::GET_ENTITY_COORDS(part, true), false);
                pushToast("Teleported to partner");
            } else pushToast("Secondary partner not currently spawned");
        } break;
        case ActionId::HealPartner: {
            Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
                if (N::ENTITY::IS_ENTITY_DEAD(part)) N::PED::RESURRECT_PED(part);
                N::PED::REVIVE_INJURED_PED(part);
                int mh = N::ENTITY::GET_ENTITY_MAX_HEALTH(part);
                N::ENTITY::SET_ENTITY_HEALTH(part, mh > 0 ? mh : 200);
                N::PED::CLEAR_PED_BLOOD_DAMAGE(part); N::PED::CLEAR_PED_ENV_DIRT(part);
                pushToast("Partner healed & cleaned");
            } else pushToast("Secondary partner not spawned");
        } break;
        case ActionId::ArmPartnerLoadout: {
            Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
                constexpr int n = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
                const auto& kit = data::kLoadoutKits[std::clamp(s.loadoutKitIdx, 0, n - 1)];
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(part, kit.hash);
                pushToast(std::string("Armed partner: ") + kit.label);
            } else pushToast("Secondary partner not spawned");
        } break;
        case ActionId::IssuePartnerOrder: {
            Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
            if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
                if (s.partnerOrderIdx == 0) N::PED::TASK_FOLLOW_TO_OFFSET_OF_ENTITY(part, player, { 0, -2.5f, 0, 0 }, 2.5f, -1, 1.5f, true, 0);
                else if (s.partnerOrderIdx == 1) N::PED::TASK_COMBAT_HATED_TARGETS(part, pPos, 60.0f);
                else if (s.partnerOrderIdx == 2) N::PED::TASK_GUARD_CURRENT_POSITION(part, 15.0f, 15.0f, true);
                else if (s.partnerOrderIdx == 3) N::PED::CLEAR_PED_TASKS(part, false);
                else if (s.partnerOrderIdx == 4 && inVeh) N::PED::TASK_ENTER_VEHICLE(part, veh, -1, -2, 2.5f, 1);
                else if (s.partnerOrderIdx == 5) N::PED::TASK_LEAVE_ANY_VEHICLE(part, 0, 0);
                pushToast("Partner tactical order issued");
            } else pushToast("Secondary partner not spawned");
        } break;
        case ActionId::RecruitNearestNpc:
        case ActionId::RecruitAimedNpc: {
            Ped target{};
            if (act == ActionId::RecruitAimedNpc) {
                Entity aimed{};
                if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::IS_ENTITY_A_PED(aimed)) target = aimed;
            } else {
                float bestD = 45.0f;
                for (int i = 0; i < pedN; ++i) {
                    Ped p(g_pedBuf[i]);
                    if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p) || N::PED::GET_IS_ANIMAL(p)) continue;
                    if (std::find(g_bodyguards.begin(), g_bodyguards.end(), p) != g_bodyguards.end()) continue;
                    float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos));
                    if (d < bestD) { bestD = d; target = p; }
                }
            }
            if (target.valid()) {
                shades::engine::ScriptCtxGuard ctx;
                Guid grp = N::PED::GET_PED_GROUP_INDEX(player);
                if (grp.valid()) N::PED::SET_PED_AS_GROUP_MEMBER(target, grp);
                if (ctx.active()) {
                    N::PED::SET_PED_COMBAT_ABILITY(target, 2);
                    N::PED::SET_PED_ACCURACY(target, 85);
                    constexpr int kn = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
                    N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(target, data::kLoadoutKits[std::clamp(s.bodyguardWeaponKitIdx, 0, kn - 1)].hash);
                }
                g_bodyguards.push_back(target);
                pushToast("Recruited & armed bodyguard (" + std::to_string(g_bodyguards.size()) + " active)");
            } else pushToast("No valid NPC found to recruit");
        } break;
        case ActionId::EquipSquadLoadout: {
            constexpr int kn = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
            const auto& kit = data::kLoadoutKits[std::clamp(s.bodyguardWeaponKitIdx, 0, kn - 1)];
            int cnt = 0;
            for (Ped bg : g_bodyguards) {
                if (N::ENTITY::DOES_ENTITY_EXIST(bg)) { N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(bg, kit.hash); ++cnt; }
            }
            pushToast("Equipped " + std::string(kit.label) + " on " + std::to_string(cnt) + " bodyguards");
        } break;
        case ActionId::SummonBodyguards: {
            int cnt = 0;
            for (size_t i = 0; i < g_bodyguards.size(); ++i) {
                Ped bg = g_bodyguards[i];
                if (!N::ENTITY::DOES_ENTITY_EXIST(bg)) continue;
                float a = (float)i * (6.2831853f / std::max<size_t>(1, g_bodyguards.size()));
                Vec3 dst{ pPos.x + std::cos(a) * 3.0f, pPos.y + std::sin(a) * 3.0f, pPos.z, 0.0f };
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(bg, dst, true, false, false, 0);
                ++cnt;
            }
            pushToast("Summoned " + std::to_string(cnt) + " bodyguards");
        } break;
        case ActionId::SquadAttackAimed: {
            Entity aimed{};
            if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::IS_ENTITY_A_PED(aimed)) {
                int cnt = 0;
                for (Ped bg : g_bodyguards) if (N::ENTITY::DOES_ENTITY_EXIST(bg)) { N::PED::TASK_COMBAT_PED(bg, aimed); ++cnt; }
                pushToast(std::to_string(cnt) + " bodyguards engaging target");
            } else pushToast("Aim at a target NPC first");
        } break;
        case ActionId::SquadHoldPos:
            for (Ped bg : g_bodyguards) if (N::ENTITY::DOES_ENTITY_EXIST(bg)) N::PED::TASK_GUARD_CURRENT_POSITION(bg, 15.0f, 15.0f, true);
            pushToast("Bodyguards holding position");
            break;
        case ActionId::SquadStandDown:
            for (Ped bg : g_bodyguards) if (N::ENTITY::DOES_ENTITY_EXIST(bg)) N::PED::CLEAR_PED_TASKS(bg, false);
            pushToast("Bodyguards standing down");
            break;
        case ActionId::WarpSquadIntoVeh:
            if (inVeh) {
                int cnt = 0;
                for (Ped bg : g_bodyguards) if (N::ENTITY::DOES_ENTITY_EXIST(bg)) { N::PED::TASK_WARP_PED_INTO_VEHICLE(bg, veh, -2); ++cnt; }
                pushToast("Seated " + std::to_string(cnt) + " bodyguards in vehicle");
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::DismissBodyguards:
            for (Ped bg : g_bodyguards) if (N::ENTITY::DOES_ENTITY_EXIST(bg)) { N::PED::REMOVE_PED_FROM_GROUP(bg); N::ENTITY::SET_ENTITY_INVINCIBLE(bg, false); }
            g_bodyguards.clear();
            pushToast("All bodyguards dismissed");
            break;

        // ---- Teleport ----
        case ActionId::TpWaypoint:
            if (N::MAP::IS_WAYPOINT_ACTIVE()) {
                Vec3 wp = N::MAP::GET_WAYPOINT_COORDS();
                safeTeleportEntity(moveEnt, wp, true);
                pushToast("Teleported to waypoint");
            } else pushToast("No map waypoint set");
            break;
        case ActionId::TpForward:
            safeTeleportEntity(moveEnt, vAdd(pPos, vScale(fwd, s.tpForwardDist)), false);
            pushToast("Teleported forward");
            break;
        case ActionId::TpUp50m:
            safeTeleportEntity(moveEnt, { pPos.x, pPos.y, pPos.z + 50.0f, 0 }, false);
            pushToast("Teleported up +50 m");
            break;
        case ActionId::TpNudgeUp3m: safeTeleportEntity(moveEnt, { pPos.x, pPos.y, pPos.z + 3.0f, 0 }, false); break;
        case ActionId::TpNudgeDown3m: safeTeleportEntity(moveEnt, { pPos.x, pPos.y, pPos.z - 3.0f, 0 }, false); break;
        case ActionId::TpNearestVeh: {
            Vehicle best{}; float bestD = 200.0f;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos));
                if (d < bestD) { bestD = d; best = v; }
            }
            if (best.valid()) { N::PED::SET_PED_INTO_VEHICLE(player, best, -1); pushToast("Warped into nearest vehicle"); }
            else pushToast("No nearby vehicle found");
        } break;
        case ActionId::TpNearestNpc: {
            Ped best{}; float bestD = 200.0f;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos));
                if (d < bestD) { bestD = d; best = p; }
            }
            if (best.valid()) { safeTeleportEntity(moveEnt, vAdd(N::ENTITY::GET_ENTITY_COORDS(best, true), { 1.5f, 0, 0, 0 }), false); pushToast("Teleported to nearest NPC"); }
            else pushToast("No nearby NPC found");
        } break;
        case ActionId::TpNextToLastVeh: {
            Vehicle lv = N::VEHICLE::GET_LAST_DRIVEN_VEHICLE();
            if (lv.valid() && N::ENTITY::DOES_ENTITY_EXIST(lv)) {
                safeTeleportEntity(player, vAdd(N::ENTITY::GET_ENTITY_COORDS(lv, true), { 2.0f, 0, 0.5f, 0 }), false);
                pushToast("Teleported next to last vehicle");
            } else pushToast("No last vehicle found");
        } break;
        case ActionId::SummonLastVehAhead: {
            Vehicle lv = N::VEHICLE::GET_LAST_DRIVEN_VEHICLE();
            if (lv.valid() && N::ENTITY::DOES_ENTITY_EXIST(lv)) {
                Vec3 dst = vAdd(pPos, vScale(fwd, 5.0f));
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(lv, dst, false, false, false, 0);
                N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(lv);
                pushToast("Summoned last vehicle ahead");
            } else pushToast("No last vehicle found");
        } break;
        case ActionId::SavePosSlot: {
            int idx = std::clamp(s.savedSlotIdx, 0, 4);
            s.savedSlots[idx] = SavedPos{ true, pPos.x, pPos.y, pPos.z };
            pushToast("Saved position to Slot " + std::to_string(idx + 1));
        } break;
        case ActionId::LoadPosSlot: {
            int idx = std::clamp(s.savedSlotIdx, 0, 4);
            if (s.savedSlots[idx].valid) {
                safeTeleportEntity(moveEnt, { s.savedSlots[idx].x, s.savedSlots[idx].y, s.savedSlots[idx].z, 0 }, false);
                pushToast("Returned to Slot " + std::to_string(idx + 1));
            } else pushToast("Save a position in this slot first");
        } break;
        case ActionId::TpSafehouse: {
            constexpr int n = (int)(sizeof(data::kSafehouses) / sizeof(data::kSafehouses[0]));
            const auto& sp = data::kSafehouses[std::clamp(s.safehouseIdx, 0, n - 1)];
            safeTeleportEntity(moveEnt, { sp.x, sp.y, sp.z, 0 }, false);
            pushToast(std::string("Warped: ") + sp.label);
        } break;
        case ActionId::TpLeonidaLoc: {
            constexpr int n = (int)(sizeof(data::kLeonidaLocations) / sizeof(data::kLeonidaLocations[0]));
            const auto& sp = data::kLeonidaLocations[std::clamp(s.leonidaLocIdx, 0, n - 1)];
            safeTeleportEntity(moveEnt, { sp.x, sp.y, sp.z, 0 }, false);
            pushToast(std::string("Warped: ") + sp.label);
        } break;
        case ActionId::TpVenue: {
            constexpr int n = (int)(sizeof(data::kVenues) / sizeof(data::kVenues[0]));
            const auto& sp = data::kVenues[std::clamp(s.venueIdx, 0, n - 1)];
            safeTeleportEntity(moveEnt, { sp.x, sp.y, sp.z, 0 }, false);
            pushToast(std::string("Warped: ") + sp.label);
        } break;
        case ActionId::TpKeypad: {
            constexpr int n = (int)(sizeof(data::kKeypads) / sizeof(data::kKeypads[0]));
            const auto& sp = data::kKeypads[std::clamp(s.keypadIdx, 0, n - 1)];
            safeTeleportEntity(moveEnt, { sp.x, sp.y, sp.z, 0 }, false);
            pushToast(std::string("Warped: ") + sp.label);
        } break;
        case ActionId::RevealMapFow:
            if (!shades::engine::rage::setMinimapFowEnabled(false)) {
                for (float x = -8000.0f; x <= 8000.0f; x += 1200.0f)
                    for (float y = -8000.0f; y <= 8000.0f; y += 1200.0f)
                        N::MAP::SET_MINIMAP_FOW_REVEAL_COORDINATE({ x, y, 0.0f, 0.0f });
            }
            pushToast("Entire Leonida map revealed (Fog of War disabled)!");
            break;
        case ActionId::ResetMapFow:
            shades::engine::rage::setMinimapFowEnabled(true);
            shades::engine::rage::resetMinimapFow();
            N::MAP::RESET_MINIMAP_FOW();
            pushToast("Map fog-of-war restored");
            break;
        case ActionId::SetGpsToLoc: {
            constexpr int n = (int)(sizeof(data::kLeonidaLocations) / sizeof(data::kLeonidaLocations[0]));
            const auto& sp = data::kLeonidaLocations[std::clamp(s.leonidaLocIdx, 0, n - 1)];
            N::MAP::_SET_NEW_WAYPOINT(sp.x, sp.y, sp.z, 0);
            pushToast(std::string("GPS route set: ") + sp.label);
        } break;
        case ActionId::ClearGpsWaypoint: N::MAP::SET_WAYPOINT_OFF(); pushToast("GPS waypoint cleared"); break;
        case ActionId::SnapNearestCurb: {
            float out4[4]{};
            if (N::WORLD::GET_POSITION_BY_SIDE_OF_ROAD(pPos, -1, out4)) {
                safeTeleportEntity(moveEnt, { out4[0], out4[1], out4[2] + 0.5f, 0 }, false);
                pushToast("Snapped to nearest roadside curb");
            } else pushToast("No nearby road curb found");
        } break;
        case ActionId::FocusPauseMap: {
            constexpr int n = (int)(sizeof(data::kLeonidaLocations) / sizeof(data::kLeonidaLocations[0]));
            const auto& sp = data::kLeonidaLocations[std::clamp(s.leonidaLocIdx, 0, n - 1)];
            N::MAP::_SET_PAUSEMAP_COORDS_WITH_RADIUS({ sp.x, sp.y, sp.z, 0 }, 300.0f, false);
            pushToast(std::string("Map focused: ") + sp.label);
        } break;
        case ActionId::ResetPauseMapFocus: N::MAP::_CLEAR_PAUSEMAP_COORDS(); pushToast("Pause map focus reset"); break;

        // ---- Weapons ----
        case ActionId::EquipSelectedLoadout: {
            constexpr int n = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
            int kitIdx = std::clamp(s.loadoutKitIdx, 0, n - 1);
            const auto& kit = data::kLoadoutKits[kitIdx];
            Hash beforeWep = 0;
            N::WEAPON::GET_CURRENT_PED_WEAPON(player, &beforeWep);

            // Real GTA VI WEAPONSPEC / verified kit weapon fallback hashes (for protagonist Jason inventory!)
            uint32_t specHash = 0;
            switch (kitIdx) {
                case 1:  specHash = joaat("WEAPONSPEC_LAUNCHED_COMPACTGL_DEFAULT"); break;
                case 7:  specHash = joaat("WEAPONSPEC_PISTOL_SERVICE_DEFAULT"); break;
                case 9:  specHash = joaat("WEAPONSPEC_SPECIAL_STUNGUN_DEFAULT"); break;
                case 13: specHash = 0x2F824957u; break; // Verified NOOSE Sniper hash from live GTA VI session
                case 14:
                case 15: specHash = joaat("WEAPONSPEC_LAUNCHED_RPG_DEFAULT"); break;
                case 17: specHash = joaat("WEAPONSPEC_LAUNCHED_SPEARGUN_DEFAULT"); break;
                case 19: specHash = 0x298D4E30u; break; // Verified SWAT Tactical primary hash from live session
                default: specHash = joaat("WEAPONSPEC_PISTOL_SERVICE_DEFAULT"); break;
            }
            {
                shades::engine::ScriptCtxGuard ctx;
                // Try BOTH NPC default loadout reason (works on Lucia/morphed peds) AND player inventory grant reason
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, kit.hash, 0x066532DDu);
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, kit.hash, 0x694CF143u);
                if (specHash != 0) {
                    N::WEAPON::SET_PED_AMMO_BY_TYPE(player, specHash, 1, 0x694CF143u);
                }
            }
            for (uint32_t ah : data::kAllAmmoTypeHashes) N::WEAPON::SET_PED_AMMO_BY_TYPE(player, ah, 999);
            N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(player);

            // Schedule a 5-tick check: pull weapon into hand, and if Jason's protagonist inventory still stayed unarmed,
            // drop the real engine WEAPONKIT pickup directly at his feet so he gets real weapons immediately!
            g_pendingLoadoutKitIdx = kitIdx;
            g_pendingLoadoutSpecHash = specHash;
            g_pendingLoadoutBeforeWep = beforeWep;
            g_pendingLoadoutTicks = 5;
            pushToast(std::string("Equipped kit + full ammo: ") + kit.label);
        } break;
        case ActionId::RefillClip:
        case ActionId::RefillActiveAmmo: {
            void* lp = shades::engine::rage::getLocalPlayerPed();
            if (lp) shades::engine::rage::wepRefillClipInstant(lp);
            N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(player);
            pushToast("Active weapon clip & reserve ammo refilled!");
            break;
        }
        case ActionId::RefillAll33Ammo:
            for (uint32_t ah : data::kAllAmmoTypeHashes) N::WEAPON::SET_PED_AMMO_BY_TYPE(player, ah, 999);
            N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(player);
            pushToast("Refilled all 33 ammo & throwable types");
            break;
        case ActionId::EquipOwnedAttachment:
        case ActionId::DetachOwnedAttachment: {
            constexpr int n = (int)(sizeof(data::kWeaponAttachments) / sizeof(data::kWeaponAttachments[0]));
            const auto& att = data::kWeaponAttachments[std::clamp(s.attachmentIdx, 0, n - 1)];
            bool equip = (act == ActionId::EquipOwnedAttachment);
            if (!equip && !att.optional) { pushToast("Selected attachment is a required slot"); break; }
            int invId = N::INVENTORY::GET_INVENTORY_ID_FROM_PED(player);
            if (!N::INVENTORY::IS_INVENTORY_ID_VALID(invId)) { pushToast("Player inventory unavailable"); break; }
            uint32_t containerGuid[4]{ 0, 0, 0, 0 };
            uint32_t outGuid[4]{ 0, 0, 0, 0 };
            if (N::INVENTORY::GET_GUID_FROM_ITEMID(invId, containerGuid, att.itemHash, att.slotHash, outGuid)) {
                N::INVENTORY::EQUIP_ITEM_WITH_GUID(invId, outGuid, equip);
                pushToast(std::string(equip ? "Equipped: " : "Detached: ") + att.label);
            } else {
                pushToast(std::string("Attachment not owned in save: ") + att.label);
            }
        } break;
        case ActionId::DropHeldWeapon:
            N::WEAPON::MAKE_PED_DROP_WEAPON(player); pushToast("Dropped held weapon");
            break;
        case ActionId::EmptyNearbyEnemyAmmo: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 50.0f) { N::WEAPON::REMOVE_ALL_PED_AMMO(p); ++cnt; }
            }
            pushToast("Emptied ammo from " + std::to_string(cnt) + " NPCs");
        } break;
        case ActionId::MassDisarmHostiles: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 50.0f) { N::WEAPON::MAKE_PED_DROP_WEAPON(p); ++cnt; }
            }
            pushToast("Disarmed " + std::to_string(cnt) + " nearby NPCs");
        } break;
        case ActionId::TriggerExplosionAhead: {
            Vec3 hitP{}; Entity hitE{};
            raycastFromCam(moveEnt, 120.0f, hitP, hitE);
            N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, currentExplosionTypeId(s), 1.0f, true, false, 0.5f);
            pushToast("Triggered explosion ahead");
        } break;

        // ---- Vehicles ----
        case ActionId::RepairAndCleanVeh:
            if (inVeh) {
                if (void* cv = shades::engine::rage::getCurrentVehicle()) {
                    shades::engine::rage::vehicleRepairSilent(cv);
                    shades::engine::rage::vehRefillAllFuel(cv);
                }
                N::VEHICLE::SET_VEHICLE_FIXED(veh); N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(veh, 1.0f);
                N::VEHICLE::SET_VEHICLE_BODY_HEALTH(veh, 1.0f); N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f);
                pushToast("Vehicle repaired, refueled & cleaned");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::DeepRepairVeh:
            if (inVeh) {
                N::VEHICLE::_SET_VEHICLE_FIXED_2(veh, true); N::VEHICLE::REMOVE_DECALS_FROM_VEHICLE(veh);
                N::VEHICLE::_SET_VEHICLE_SHADER_DIRT_LEVEL(veh, 0.0f); N::VEHICLE::SET_VEHICLE_WHEELS_FIXED(veh);
                pushToast("Deep-repaired vehicle & trailers");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::FactoryCleanBodywork:
            if (inVeh) {
                int applied = 0;
                for (uint32_t rh : data::kFactoryCleanRecipes) {
                    if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, rh)) { N::VEHICLE::ADD_VEHICLE_RECIPE(veh, rh); ++applied; }
                }
                N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f); N::VEHICLE::SET_VEHICLE_MUD_LEVEL(veh, 0.0f);
                N::VEHICLE::_SET_VEHICLE_WET_LEVEL(veh, 0.0f); N::VEHICLE::_SET_VEHICLE_ENVEFF_WEAR_LEVEL(veh, 0.0f);
                N::GRAPHICS::WASH_DECALS_FROM_VEHICLE(veh, 1.0f);
                pushToast("Factory Clean applied (" + std::to_string(applied) + " wear recipes)");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::InstallNitroKit:
            if (inVeh) {
                bool ok = false;
                if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, 0x1B6F6504u)) { N::VEHICLE::ADD_VEHICLE_RECIPE(veh, 0x1B6F6504u); ok = true; }
                if (N::VEHICLE::IS_RECIPE_AVAILABLE_FOR_VEHICLE(veh, 0x587B20F4u)) { N::VEHICLE::ADD_VEHICLE_RECIPE(veh, 0x587B20F4u); ok = true; }
                if (!ok) N::VEHICLE::ADD_VEHICLE_RECIPE(veh, 0x1B6F6504u);
                pushToast("Nitro / Boost kit installed");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::InstallBulletproofWindows:
            if (inVeh) { N::VEHICLE::ADD_VEHICLE_RECIPE(veh, 0xB8F23806u); pushToast("Bulletproof windows installed"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::ApplyBlackoutTint:
            if (inVeh) {
                constexpr int n = (int)(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
                N::VEHICLE::ADD_VEHICLE_RECIPE(veh, data::kVehicleRecipes[n - 1].hash);
                pushToast("Blackout window tint applied");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::ApplySelectedVehMod:
            if (inVeh) {
                constexpr int n = (int)(sizeof(data::kVehicleRecipes) / sizeof(data::kVehicleRecipes[0]));
                const auto& rec = data::kVehicleRecipes[std::clamp(s.vehRecipeModIdx, 0, n - 1)];
                N::VEHICLE::ADD_VEHICLE_RECIPE(veh, rec.hash);
                pushToast(std::string("Applied mod: ") + rec.label);
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::CycleOfficialLookPreset:
            if (inVeh) {
                uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(veh);
                std::vector<int> matches;
                constexpr int n = (int)(sizeof(data::kVehicleLookPresets) / sizeof(data::kVehicleLookPresets[0]));
                for (int i = 0; i < n; ++i) if (data::kVehicleLookPresets[i].modelHash == mh) matches.push_back(i);
                int pick = matches.empty() ? (g_vehLookPresetCursor++ % n) : matches[(g_vehLookPresetCursor++) % (int)matches.size()];
                const auto& vp = data::kVehicleLookPresets[pick];
                N::VEHICLE::SET_VEHICLE_PRESET(veh, vp.presetHash);
                pushToast(std::string("Look preset: ") + vp.label);
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::RandomizeNearbyTrafficPresets: {
            constexpr int n = (int)(sizeof(data::kVehicleLookPresets) / sizeof(data::kVehicleLookPresets[0]));
            int styled = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) > 75.0f) continue;
                uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(v);
                std::vector<int> m;
                for (int k = 0; k < n; ++k) if (data::kVehicleLookPresets[k].modelHash == mh) m.push_back(k);
                if (!m.empty()) {
                    int idx = m[(i + (int)(g_simTime * 10.f)) % (int)m.size()];
                    N::VEHICLE::SET_VEHICLE_PRESET(v, data::kVehicleLookPresets[idx].presetHash);
                    ++styled;
                }
            }
            pushToast("Styled " + std::to_string(styled) + " nearby vehicles");
        } break;
        case ActionId::FixTyresAndWheels:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_WHEELS_FIXED(veh); for (int t = 0; t < 8; ++t) N::VEHICLE::SET_VEHICLE_TYRE_FIXED(veh, t); pushToast("Tyres & wheels fixed"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::ResetWheelsAndSusp:
            if (inVeh) { N::VEHICLE::RESET_VEHICLE_WHEELS(veh, true); pushToast("Wheels & suspension reset"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::WashVehDecals:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0); N::VEHICLE::SET_VEHICLE_MUD_LEVEL(veh, 0); N::GRAPHICS::WASH_DECALS_FROM_VEHICLE(veh, 1.0f); pushToast("Vehicle washed"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::StealthVehicle:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_IS_STOLEN(veh, false); N::VEHICLE::SET_VEHICLE_INFLUENCES_WANTED_LEVEL(veh, false); pushToast("Stolen flag & law record cleared"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::BoostForwardNow:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, s.vehBoostForwardSpeed); pushToast("Vehicle boosted forward!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehSuperDash:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, 85.0f); pushToast("Vehicle super dash!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehSkyLaunch:
            if (inVeh) { Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh); N::ENTITY::SET_ENTITY_VELOCITY(veh, { vel.x, vel.y, 38.0f, 0 }); pushToast("Vehicle sky launch!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehStunt360Spin:
            if (inVeh) { N::ENTITY::SET_ENTITY_ANGULAR_VELOCITY(veh, { 0, 0, 12.0f, 0 }); pushToast("360 spin!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehStuntBarrelRoll:
            if (inVeh) { Vec3 f = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(veh); N::ENTITY::SET_ENTITY_ANGULAR_VELOCITY(veh, vScale(f, 10.0f)); pushToast("Barrel roll!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehInstant180:
            if (inVeh) {
                float h = N::ENTITY::GET_ENTITY_HEADING(veh);
                N::ENTITY::SET_ENTITY_HEADING(veh, h + kPi);
                pushToast("Instant 180 U-Turn!");
            } else pushToast("Not in a vehicle");
            break;
        case ActionId::VehFlipUpright:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(veh); pushToast("Vehicle flipped upright"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehHop:
            if (inVeh) { Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(veh); N::ENTITY::SET_ENTITY_VELOCITY(veh, { vel.x, vel.y, vel.z + 12.0f, 0 }); pushToast("Vehicle hop!"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::VehInstantStop:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, 0.0f); N::ENTITY::SET_ENTITY_VELOCITY(veh, { 0, 0, 0, 0 }); pushToast("Vehicle stopped"); }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::UnlockClearHotwire:
            if (inVeh) {
                void* cv = shades::engine::rage::getCurrentVehicle();
                if (cv) {
                    shades::engine::rage::vehClearExclusiveDrivers(cv);
                    shades::engine::rage::vehSetDoorsLockedDirect(cv, 1u);
                }
                N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(veh, 1);
                N::VEHICLE::SET_VEHICLE_NEEDS_HOTWIRE(veh, false);
                pushToast("Unlocked (incl. mission locks) & hotwire cleared");
            }
            else pushToast("Not in a vehicle");
            break;
        case ActionId::StartVehEngine: if (inVeh) { N::VEHICLE::SET_VEHICLE_ENGINE_ON(veh, true, true, false); pushToast("Engine started"); } break;
        case ActionId::StopVehEngine:  if (inVeh) { N::VEHICLE::SET_VEHICLE_ENGINE_ON(veh, false, true, true); pushToast("Engine stopped"); } break;
        case ActionId::CycleVehSeat:
            if (inVeh) {
                for (int st = -1; st <= 4; ++st) {
                    if (N::VEHICLE::IS_VEHICLE_SEAT_FREE(veh, st)) { N::PED::SET_PED_INTO_VEHICLE(player, veh, st); pushToast("Swapped seat"); break; }
                }
            } break;
        case ActionId::MoveIntoSelectedSeat:
            if (inVeh) { N::PED::SET_PED_INTO_VEHICLE(player, veh, s.targetSeatIdx - 1); pushToast("Moved to selected seat"); }
            break;
        case ActionId::ApplyVehExtra:
            if (inVeh) { N::VEHICLE::SET_VEHICLE_EXTRA(veh, s.vehExtraId, s.vehExtraDisable); pushToast("Vehicle Extra toggled"); }
            break;
        case ActionId::OpenAllDoors: if (inVeh) { for (int i = 0; i < 8; ++i) N::VEHICLE::SET_VEHICLE_DOOR_OPEN(veh, i, false, false); pushToast("Opened all doors"); } break;
        case ActionId::CloseAllDoors: if (inVeh) { N::VEHICLE::SET_VEHICLE_DOORS_SHUT(veh, false); pushToast("Closed all doors"); } break;
        case ActionId::PopAllDoorsOff: if (inVeh) { for (int i = 0; i < 8; ++i) N::VEHICLE::SET_VEHICLE_DOOR_BROKEN(veh, i, false); pushToast("Popped all doors off"); } break;
        case ActionId::LowerConvertibleRoof: if (inVeh) { N::VEHICLE::LOWER_CONVERTIBLE_ROOF(veh, false); pushToast("Lowering roof"); } break;
        case ActionId::RaiseConvertibleRoof: if (inVeh) { N::VEHICLE::RAISE_CONVERTIBLE_ROOF(veh, false); pushToast("Raising roof"); } break;
        case ActionId::DetachTrailer: if (inVeh) { N::VEHICLE::DETACH_VEHICLE_FROM_TRAILER(veh); pushToast("Trailer detached"); } break;
        case ActionId::TriggerCarAlarm: if (inVeh) { N::VEHICLE::SET_VEHICLE_ALARM(veh, true); N::VEHICLE::START_VEHICLE_ALARM(veh); pushToast("Car alarm triggered"); } break;
        case ActionId::BurstAllTyres: if (inVeh) { for (int t = 0; t < 6; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(veh, t, true, 1000.0f); pushToast("All tyres burst"); } break;
        case ActionId::RollDownWindows: if (inVeh) { N::VEHICLE::ROLL_DOWN_WINDOWS(veh); pushToast("Windows rolled down"); } break;
        case ActionId::RollUpWindows: if (inVeh) { for (int w = 0; w < 4; ++w) N::VEHICLE::ROLL_UP_WINDOW(veh, w); pushToast("Windows rolled up"); } break;
        case ActionId::SmashAllWindows: if (inVeh) { for (int w = 0; w < 8; ++w) N::VEHICLE::SMASH_VEHICLE_WINDOW(veh, w); pushToast("All windows smashed"); } break;
        case ActionId::StripAllGlass: if (inVeh) { for (int w = 0; w < 8; ++w) N::VEHICLE::REMOVE_VEHICLE_WINDOW(veh, w); pushToast("Stripped all glass panels"); } break;
        case ActionId::WarpIntoLastVeh: {
            Vehicle lv = N::VEHICLE::GET_LAST_DRIVEN_VEHICLE();
            if (lv.valid() && N::ENTITY::DOES_ENTITY_EXIST(lv)) { N::PED::SET_PED_INTO_VEHICLE(player, lv, -1); pushToast("Warped into last vehicle"); }
            else pushToast("No last driven vehicle");
        } break;
        case ActionId::SpinUpHeliBlades: if (inVeh) { N::VEHICLE::SET_HELI_BLADES_FULL_SPEED(veh); pushToast("Blades at full RPM"); } break;
        case ActionId::ToggleLandingGear:
            if (inVeh) {
                int st = N::VEHICLE::GET_LANDING_GEAR_STATE(veh);
                N::VEHICLE::CONTROL_LANDING_GEAR(veh, (st == 0 || st == 2) ? 1 : 2);
                pushToast("Toggled landing gear");
            } break;
        case ActionId::ResetWatercraftBuoyancy: if (inVeh) { N::VEHICLE::_RESET_WATERCRAFT_BUOYANCY(veh); pushToast("Buoyancy reset"); } break;
        case ActionId::TrainLeaveStation: if (inVeh) { N::VEHICLE::TRAIN_LEAVE_STATION(veh); pushToast("Train departing station"); } break;
        case ActionId::BlowTrainWhistle: if (inVeh) { N::VEHICLE::_TRIGGER_TRAIN_WHISTLE(veh); pushToast("Train whistle blown"); } break;
        case ActionId::RescueVehToRoad:
            if (inVeh) {
                float pos4[4]{}, hd = 0.0f;
                N::VEHICLE::SET_VEHICLE_FIXED(veh);
                if (N::WORLD::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(pPos, pos4, &hd)) {
                    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(veh, { pos4[0], pos4[1], pos4[2] + 0.8f, 0 }, true, false, false, 0);
                    N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(veh);
                }
                pushToast("Vehicle rescued onto road & repaired");
            } break;
        case ActionId::UnlockCopFmRadio: if (inVeh) { N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh); pushToast("FM radio unlocked on vehicle"); } break;
        case ActionId::CargobobToggleRope:
            if (inVeh) {
                if (!g_cargobobRopeOut) { N::VEHICLE::CREATE_PICK_UP_ROPE_FOR_CARGOBOB(veh); g_cargobobRopeOut = true; pushToast("Cargobob rope deployed"); }
                else { N::VEHICLE::REMOVE_PICK_UP_ROPE_FOR_CARGOBOB(veh); g_cargobobRopeOut = false; pushToast("Cargobob rope retracted"); }
            } break;
        case ActionId::CargobobDropCargo:
            if (inVeh) {
                Entity cargo = N::VEHICLE::GET_ENTITY_ATTACHED_TO_CARGOBOB(veh);
                if (cargo.valid()) { N::VEHICLE::DETACH_ENTITY_FROM_CARGOBOB(veh, cargo); pushToast("Dropped Cargobob cargo"); }
                else pushToast("No slung cargo detected");
            } break;
        case ActionId::TowHookNearest:
            if (inVeh) {
                Vehicle best{}; float bestD = 20.0f;
                for (int i = 0; i < vehN; ++i) {
                    Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                    float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos));
                    if (d < bestD) { bestD = d; best = v; }
                }
                if (best.valid()) { N::VEHICLE::_ATTACH_VEHICLE_TO_TOW_WINCH(veh, best); N::VEHICLE::ATTACH_VEHICLE_TO_TRAILER(veh, best, 12.0f); pushToast("Hooked nearest vehicle/trailer"); }
                else pushToast("No vehicle within 20m");
            } break;
        case ActionId::TowRelease:
            if (inVeh) { N::VEHICLE::DETACH_VEHICLE_FROM_ANY_TOW_TRUCK(veh); N::VEHICLE::DETACH_VEHICLE_FROM_TRAILER(veh); pushToast("Released towed vehicle"); }
            break;
        case ActionId::TriggerScriptedStunt:
            if (inVeh) {
                static constexpr int kStuntIds[6] = { 30, 27, 7, 8, 9, 10 };
                N::PED::TASK_VEHICLE_TEMP_ACTION(player, veh, kStuntIds[std::clamp(s.scriptedStuntIdx, 0, 5)], 1800);
                pushToast("Triggered scripted stunt");
            } break;
        case ActionId::DetonateAimedVeh: {
            Entity aimed{};
            if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::IS_ENTITY_A_VEHICLE(aimed)) {
                N::VEHICLE::EXPLODE_VEHICLE(aimed, true, false, player);
                pushToast("Detonated aimed vehicle");
            } else pushToast("Aim at a vehicle first");
        } break;

        // ---- World & Chaos Subfolder Actions ----
        case ActionId::CalmWorldPanic:
            s.tornadoVortex = s.repelForceField = s.vehicleMagnet = s.pedGravityOrbit = false;
            s.meteorShower = s.npcRiotMode = s.worldZeroGFloat = s.freezeNearbyWorld = s.v2FreezeWorld = false;
            s.drunkCityAura = s.allPedsFlee = s.zeusStormAura = s.expTimeFreezeBubble = s.expDominoTraffic = false;
            s.zombieApocalypse = s.zombieHordeAuto = s.zombieAtmosphere = s.chaosModeEnabled = false;
            s.npcDanceParty = s.pacifyHandsUpAura = s.piedPiperCrowd = s.stareDownAura = s.gangWars = false;
            s.trafficChaosIdx = 0; s.worldTimeScale = 1.0f; s.worldGravityIdx = 0;
            clearAllSpawnedZombies();
            g_syncChaosReset = true;
            N::WORLD::SET_TIME_SCALE(1.0f); N::WORLD::SET_GRAVITY_LEVEL(0);
            N::WORLD::STOP_FIRE_IN_RANGE(pPos, 120.0f);
            N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
            pushToast("World calmed: all chaos stopped");
            break;
        case ActionId::ShockwaveHulkSlam: {
            int pC = 0, vC = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                Vec3 dir = vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos);
                if (vLen(dir) < 40.0f) { N::PED::SET_PED_TO_RAGDOLL(p, 2000, 3000); Vec3 n = vNorm(dir); N::ENTITY::SET_ENTITY_VELOCITY(p, { n.x * 26.f, n.y * 26.f, 16.f, 0 }); ++pC; }
            }
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Vec3 dir = vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos);
                if (vLen(dir) < 45.0f) { Vec3 n = vNorm(dir); N::ENTITY::SET_ENTITY_VELOCITY(v, { n.x * 32.f, n.y * 32.f, 14.f, 0 }); ++vC; }
            }
            pushToast("Hulk Slam launched " + std::to_string(pC) + " NPCs & " + std::to_string(vC) + " cars");
        } break;
        case ActionId::ExplosionRing360:
            for (int k = 0; k < 12; ++k) {
                float a = k * (6.2831853f / 12.0f);
                N::WORLD::ADD_OWNED_EXPLOSION(player, { pPos.x + std::cos(a) * 14.f, pPos.y + std::sin(a) * 14.f, pPos.z, 0 }, currentExplosionTypeId(s), 1.0f, true, false, 0.35f);
            }
            pushToast("360 explosion ring triggered");
            break;
        case ActionId::ExplosionBarrageAhead:
            for (int k = 1; k <= 8; ++k) {
                N::WORLD::ADD_OWNED_EXPLOSION(player, vAdd(pPos, vScale(fwd, k * 8.0f)), currentExplosionTypeId(s), 1.0f, true, false, 0.3f);
            }
            pushToast("Forward explosion barrage fired");
            break;
        case ActionId::ExplodeNearbyVehs: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 65.0f) { N::VEHICLE::EXPLODE_VEHICLE(v, true, false, player); ++cnt; }
            }
            pushToast("Detonated " + std::to_string(cnt) + " nearby vehicles");
        } break;
        case ActionId::EmpBlackoutPulse: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 70.0f) {
                    N::VEHICLE::SET_VEHICLE_ENGINE_ON(v, false, true, true);
                    N::VEHICLE::SET_VEHICLE_LIGHTS(v, 1);
                    N::VEHICLE::SET_VEHICLE_SIREN(v, false);
                    N::AUDIO::TURN_ENTITY_RADIO_OFF(v, true);
                    ++cnt;
                }
            }
            pushToast("EMP disabled " + std::to_string(cnt) + " vehicles");
        } break;
        case ActionId::SonicGlassWave: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, true);
                if (vLen(vSub(vp, pPos)) < 50.0f) {
                    N::ENTITY::BREAK_ENTITY_GLASS(v, vp, 5.0f, { 0, 0, 5.0f, 0 }, 0, true);
                    for (int w = 0; w < 6; ++w) N::VEHICLE::SMASH_VEHICLE_WINDOW(v, w);
                    ++cnt;
                }
            }
            pushToast("Sonic glass wave hit " + std::to_string(cnt) + " vehicles");
        } break;
        case ActionId::ShatterBreakableProps: {
            int cnt = 0;
            for (int i = 0; i < objN; ++i) {
                Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(o, false), pPos)) < 40.0f) { N::ENTITY::BREAK_ALL_OBJECT_FRAGMENT_BONES(o); ++cnt; }
            }
            pushToast("Shattered " + std::to_string(cnt) + " props");
        } break;
        case ActionId::RepairBrokenProps: {
            int cnt = 0;
            for (int i = 0; i < objN; ++i) {
                Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(o, false), pPos)) < 50.0f) { N::ENTITY::FIX_OBJECT_FRAGMENT(o); ++cnt; }
            }
            pushToast("Repaired " + std::to_string(cnt) + " props");
        } break;
        case ActionId::UnanchorStreetProps: {
            int cnt = 0;
            for (int i = 0; i < objN; ++i) {
                Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(o, false), pPos)) < 40.0f) { N::ENTITY::SET_ENTITY_DYNAMIC(o, true); N::WORLD::ACTIVATE_PHYSICS(o); ++cnt; }
            }
            pushToast("Unanchored " + std::to_string(cnt) + " street props");
        } break;
        case ActionId::TriggerAllCarAlarms: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 75.0f) { N::VEHICLE::SET_VEHICLE_ALARM(v, true); N::VEHICLE::START_VEHICLE_ALARM(v); ++cnt; }
            }
            pushToast("Triggered alarms on " + std::to_string(cnt) + " cars");
        } break;
        case ActionId::ExtinguishNearbyFires: N::WORLD::STOP_FIRE_IN_RANGE(pPos, 80.0f); pushToast("Extinguished nearby fires"); break;
        case ActionId::ClearNearbyDecals: N::WORLD::REMOVE_DECALS_IN_RANGE(pPos, 80.0f); pushToast("Cleared nearby decals"); break;

        case ActionId::CrowdCowerWave:
        case ActionId::SleepKnockoutWave:
        case ActionId::CrowdHopWave:
        case ActionId::RagdollWaveNpcs:
        case ActionId::IntimidationWave:
        case ActionId::SkyDropCrowd:
        case ActionId::MassHandcuffNpcs:
        case ActionId::UncuffAllNpcs:
        case ActionId::TriggerSyncedCrowdWave:
        case ActionId::LaunchNearbyNpcsSky:
        case ActionId::EliminateNearbyNpcs: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                if (vLen(vSub(ep, pPos)) > 60.0f) continue;
                ++cnt;
                if (act == ActionId::CrowdCowerWave) N::PED::TASK_COWER(p, 8000, player);
                else if (act == ActionId::SleepKnockoutWave) N::PED::TASK_KNOCKED_OUT(p, 15000, false);
                else if (act == ActionId::CrowdHopWave) N::PED::TASK_JUMP(p);
                else if (act == ActionId::RagdollWaveNpcs) N::PED::SET_PED_TO_RAGDOLL(p, 2500, 4000);
                else if (act == ActionId::IntimidationWave) N::PED::_TASK_INTIMIDATED_2(p, player, 6000);
                else if (act == ActionId::SkyDropCrowd) { N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, { ep.x, ep.y, ep.z + 120.f, 0 }, false, false, false, 0); N::PED::TASK_PARACHUTE(p); }
                else if (act == ActionId::MassHandcuffNpcs) N::PED::_CUFF_PED(p);
                else if (act == ActionId::UncuffAllNpcs) N::PED::UNCUFF_PED(p);
                else if (act == ActionId::LaunchNearbyNpcsSky) { N::PED::SET_PED_TO_RAGDOLL(p, 2000, 3500); N::ENTITY::SET_ENTITY_VELOCITY(p, { 0, 0, 30.f, 0 }); }
                else if (act == ActionId::EliminateNearbyNpcs) N::PED::_FORCE_PED_DEATH(p, player, 0);
                else if (act == ActionId::TriggerSyncedCrowdWave) {
                    if (s.syncedCrowdWaveIdx == 0) N::PED::TASK_CLIMB(p);
                    else if (s.syncedCrowdWaveIdx == 1) N::PED::TASK_DUCK(p, 4000);
                    else if (s.syncedCrowdWaveIdx == 2) N::PED::TASK_EVASIVE_ANIM(p, player, 0);
                    else if (s.syncedCrowdWaveIdx == 3) N::PED::TASK_BARK(p, player, true);
                    else N::PED::TASK_WANDER_STANDARD(p);
                }
            }
            pushToast("Crowd action hit " + std::to_string(cnt) + " NPCs");
        } break;
        case ActionId::CitizensArrestChaos: {
            std::vector<Ped> nearPeds;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p) || N::PED::GET_IS_ANIMAL(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 55.0f) nearPeds.push_back(p);
            }
            int pairs = 0;
            for (size_t i = 0; i + 1 < nearPeds.size(); i += 2) { N::PED::TASK_ARREST_PED(nearPeds[i], nearPeds[i + 1]); ++pairs; }
            pushToast("Triggered " + std::to_string(pairs) + " citizen's arrest pairs");
        } break;
        case ActionId::EjectNearbyDrivers: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || !N::PED::IS_PED_IN_ANY_VEHICLE(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 65.0f) { N::PED::KNOCK_PED_OFF_VEHICLE(p); ++cnt; }
            }
            pushToast("Ejected " + std::to_string(cnt) + " drivers");
        } break;
        case ActionId::TrafficFireDrill: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 65.0f) { N::PED::TASK_EVERYONE_LEAVE_VEHICLE(v, false); ++cnt; }
            }
            pushToast("Fire-drill hit " + std::to_string(cnt) + " vehicles");
        } break;
        case ActionId::RoadRageChaseSquad: {
            Entity tgt = player;
            Entity aimed{}; if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid()) tgt = aimed;
            int cnt = 0;
            for (int i = 0; i < vehN && cnt < 8; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Ped drv = N::VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1);
                if (drv.valid() && drv != player && vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 80.0f) {
                    N::PED::TASK_VEHICLE_CHASE(drv, tgt, 0); ++cnt;
                }
            }
            pushToast(std::to_string(cnt) + " drivers locked into chase");
        } break;
        case ActionId::LaunchNearbyVehsSky: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 65.0f) { N::ENTITY::SET_ENTITY_VELOCITY(v, { 0, 0, 35.f, 0 }); ++cnt; }
            }
            pushToast("Launched " + std::to_string(cnt) + " vehicles skyward");
        } break;
        case ActionId::WildlifeChargeSic: {
            Ped tgt{};
            Entity aimed{}; if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::IS_ENTITY_A_PED(aimed)) tgt = aimed;
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || !N::PED::GET_IS_ANIMAL(p)) continue;
                if (tgt.valid() && vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 85.0f) {
                    N::PED::TASK_COMBAT_ANIMAL_CHARGE_PED(p, tgt); ++cnt;
                }
            }
            pushToast(tgt.valid() ? ("Ordered " + std::to_string(cnt) + " animals to charge") : "Aim at a target NPC first");
        } break;
        case ActionId::PullNearestNpc:
        case ActionId::LaunchNearestNpc:
        case ActionId::ExplodeNearestNpc:
        case ActionId::ToggleFreezeNearestNpc: {
            if (act == ActionId::ToggleFreezeNearestNpc && g_frozenNearestNpc.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_frozenNearestNpc)) {
                N::ENTITY::FREEZE_ENTITY_POSITION(g_frozenNearestNpc, false); g_frozenNearestNpc = Entity{};
                pushToast("Unfroze held NPC"); break;
            }
            Ped best{}; float bestD = 60.0f;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos));
                if (d < bestD) { bestD = d; best = p; }
            }
            if (!best.valid()) { pushToast("No nearby NPC within 60m"); break; }
            if (act == ActionId::PullNearestNpc) { N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(best, vAdd(pPos, vScale(fwd, 2.5f)), false, false, false, 0); pushToast("Pulled nearest NPC ahead"); }
            else if (act == ActionId::LaunchNearestNpc) { N::PED::SET_PED_TO_RAGDOLL(best, 2000, 3500); N::ENTITY::SET_ENTITY_VELOCITY(best, { 0, 0, 34.f, 0 }); pushToast("Launched nearest NPC"); }
            else if (act == ActionId::ExplodeNearestNpc) { N::WORLD::ADD_OWNED_EXPLOSION(player, N::ENTITY::GET_ENTITY_COORDS(best, true), currentExplosionTypeId(s)); pushToast("Detonated nearest NPC"); }
            else { N::ENTITY::FREEZE_ENTITY_POSITION(best, true); g_frozenNearestNpc = best; pushToast("Froze nearest NPC"); }
        } break;
        case ActionId::AttachAimedEntity: {
            Vec3 hp{}; Entity hitE{};
            if (raycastFromCam(moveEnt, 80.0f, hp, hitE) && hitE.valid() && hitE != player && hitE != veh) {
                N::ENTITY::ATTACH_ENTITY_TO_ENTITY(hitE, moveEnt, 0, { 0, 0, inVeh ? 2.2f : 1.8f, 0 }, { 0, 0, 0, 0 }, false, false, false, true, 2);
                g_attachedEnts.push_back(hitE);
                pushToast("Attached aimed entity");
            } else pushToast("Look directly at a nearby entity");
        } break;
        case ActionId::DetachAllAttached:
            for (Entity e : g_attachedEnts) if (N::ENTITY::DOES_ENTITY_EXIST(e)) N::ENTITY::DETACH_ENTITY(e, true, true);
            g_attachedEnts.clear(); pushToast("Detached all attached entities");
            break;
        case ActionId::EraseAimedObstacle: {
            Vec3 hp{}; Entity hitE{};
            if (raycastFromCam(moveEnt, 60.0f, hp, hitE) && hitE.valid() && N::ENTITY::IS_ENTITY_AN_OBJECT(hitE)) {
                uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(hitE);
                Vec3 op = N::ENTITY::GET_ENTITY_COORDS(hitE, false);
                N::WORLD::CREATE_MODEL_HIDE(op, 5.0f, mh, true, 0);
                g_hiddenModels.push_back({ op, mh });
                pushToast("Erased aimed obstacle / door");
            } else pushToast("Aim at a door or world object");
        } break;
        case ActionId::RestoreErasedObstacles:
            for (const auto& m : g_hiddenModels) N::WORLD::REMOVE_MODEL_HIDE(m.pos, 5.0f, m.hash, false);
            g_hiddenModels.clear(); pushToast("Restored all erased obstacles");
            break;
        case ActionId::ResetLootContainers: {
            int cnt = 0;
            for (int i = 0; i < objN; ++i) {
                Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                if (N::ENTITY::IS_ENTITY_FULLY_LOOTED(o) && vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(o, false), pPos)) < 50.0f) {
                    N::ENTITY::_SET_ENTITY_FULLY_LOOTED(o, false); ++cnt;
                }
            }
            pushToast("Reset " + std::to_string(cnt) + " loot containers");
        } break;
        case ActionId::ClearNearbyArea:
            N::WORLD::CLEAR_AREA(pPos, 80.0f); N::WORLD::STOP_FIRE_IN_RANGE(pPos, 80.0f); N::WORLD::REMOVE_DECALS_IN_RANGE(pPos, 80.0f);
            pushToast("Cleared nearby area");
            break;
        case ActionId::StopAllScreenFx: N::GRAPHICS::ANIMPOSTFX_STOP_ALL(); N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); pushToast("Stopped all screen FX"); break;
        case ActionId::TakeHqPhoto: N::CAMERA::BEGIN_TAKE_HIGH_QUALITY_PHOTO(); pushToast("Capturing HQ photo..."); break;
        case ActionId::SlowMoKillCam: {
            Entity aimed{};
            if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::IS_ENTITY_A_PED(aimed)) {
                N::CAMERA::_REACTIVATE_PED_HEADSHOT_EXECUTE_SLOWCAM(aimed, true, false);
                pushToast("Triggered slow-mo kill cam");
            } else pushToast("Aim at an NPC first");
        } break;
        case ActionId::ClearLoadingSpinner: N::GRAPHICS::BUSYSPINNER_OFF(); pushToast("Cleared loading spinner"); break;
        case ActionId::UnlockMinimapRot: N::MAP::UNLOCK_MINIMAP_ANGLE(); pushToast("Minimap angle unlocked"); break;
        case ActionId::RefillPedPop: N::WORLD::INSTANTLY_FILL_PED_POPULATION(); pushToast("Pedestrian population refilled"); break;
        case ActionId::RefillTrafficPop: N::WORLD::INSTANTLY_FILL_VEHICLE_POPULATION(); pushToast("Vehicle traffic refilled"); break;
        case ActionId::DeleteAllTrains: N::WORLD::DELETE_ALL_TRAINS(); pushToast("Deleted active trains"); break;

        // ---- Weather & Clock ----
        case ActionId::ApplyTimePreset: {
            static constexpr int kH[6] = { 6, 9, 12, 17, 19, 0 };
            static constexpr int kM[6] = { 0, 0,  0, 30, 30, 0 };
            int i = std::clamp(s.timePresetIdx, 0, 5);
            s.clockHour = kH[i]; s.clockMinute = kM[i];
            N::CLOCK::SET_CLOCK_TIME(kH[i], kM[i], 0);
            pushToast("Time preset applied");
        } break;
        case ActionId::ApplyClockTime: N::CLOCK::SET_CLOCK_TIME(s.clockHour, s.clockMinute, 0); pushToast("Clock updated"); break;
        case ActionId::ClockHourFwd: N::CLOCK::ADD_TO_CLOCK_TIME(1, 0, 0); pushToast("Clock +1h"); break;
        case ActionId::ClockHourBack: N::CLOCK::ADD_TO_CLOCK_TIME(-1, 0, 0); pushToast("Clock -1h"); break;
        case ActionId::ApplyDatePreset: {
            static constexpr int kD[4] = { 10, 15, 20, 24 };
            static constexpr int kMo[4] = { 4, 7, 10, 12 };
            int i = std::clamp(s.datePresetIdx, 0, 3);
            N::CLOCK::SET_CLOCK_DATE(kD[i], kMo[i], 2026);
            pushToast("Calendar season applied");
        } break;
        case ActionId::ApplyWeatherInstant:
        case ActionId::ApplyWeatherBlend10s:
        case ActionId::CycleNextWeather: {
            constexpr int n = (int)(sizeof(data::kWeatherPresets) / sizeof(data::kWeatherPresets[0]));
            if (act == ActionId::CycleNextWeather) s.weatherPresetIdx = (s.weatherPresetIdx + 1) % n;
            const auto& wp = data::kWeatherPresets[std::clamp(s.weatherPresetIdx, 0, n - 1)];
            Hash h = joaat(wp.internalName);
            bool instant = (act != ActionId::ApplyWeatherBlend10s);
            N::WEATHER::SET_WEATHER_TYPE(h, instant, true, instant ? 0.0f : 10.0f);
            pushToast(std::string("Weather: ") + wp.label);
        } break;
        case ActionId::RollRandomWeather: N::WEATHER::SET_RANDOM_WEATHER_TYPE(true); pushToast("Rolled random Leonida weather"); break;
        case ActionId::ClearWeatherOverride: N::WEATHER::CLEAR_OVERRIDE_WEATHER(); N::WEATHER::CLEAR_WEATHER_TYPE_PERSIST(); pushToast("Weather override cleared"); break;
        case ActionId::DryRoadsNow: N::WEATHER::DRY_ROADS_AND_PUDDLES_NOW(); pushToast("Roads & puddles dried"); break;
        case ActionId::ForceLightningFlash: N::WEATHER::FORCE_LIGHTNING_FLASH(); pushToast("Lightning flash!"); break;

        // ---- Radio & Audio ----
        case ActionId::TuneSelectedStation: {
            constexpr int n = (int)(sizeof(data::kRadioPresets) / sizeof(data::kRadioPresets[0]));
            const auto& rp = data::kRadioPresets[std::clamp(s.radioStationIdx, 0, n - 1)];
            tuneRadioFully(s, player, veh, inVeh, rp.hash);
            pushToast(std::string("Tuned: ") + rp.label + (inVeh ? " (Vehicle)" : " (Mobile Radio ON)"));
        } break;
        case ActionId::SkipNextTrack: {
            N::AUDIO::SET_RADIO_ON(true);
            N::AUDIO::SKIP_RADIO_FORWARD();
            pushToast("Skipped track");
        } break;
        case ActionId::SeekTrackFwd30: {
            Hash st = resolveActiveStationHash(s);
            N::AUDIO::ADVANCE_STATION(st, 30.0f);
            pushToast("Fast-forwarded +30s");
        } break;
        case ActionId::SeekTrackBack30: {
            Hash st = resolveActiveStationHash(s);
            float cur = N::AUDIO::GET_TRACK_ELAPSED(st);
            N::AUDIO::SEEK_RADIO_STATION_TRACK(st, std::max(0.0f, cur - 30.0f));
            pushToast("Rewound -30s");
        } break;
        case ActionId::RestartTrack0: {
            Hash st = resolveActiveStationHash(s);
            N::AUDIO::SEEK_RADIO_STATION_TRACK(st, 0.0f);
            pushToast("Track restarted");
        } break;
        case ActionId::BroadcastStationNearby: {
            Hash st = selectedRadioHash(s);
            N::AUDIO::UNLOCK_RADIO_STATION(st);
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 70.0f) {
                    N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(v);
                    N::AUDIO::TURN_ENTITY_RADIO_ON(v, true);
                    N::AUDIO::TUNE_ENTITY_RADIO(v, st, 1u);
                    N::AUDIO::SET_ENTITY_RADIO_GAIN(v, 1.0f, true);
                    ++cnt;
                }
            }
            pushToast("Broadcast station to " + std::to_string(cnt) + " cars");
        } break;
        case ActionId::MuteNearbyTrafficRadios: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 70.0f) { N::AUDIO::TURN_ENTITY_RADIO_OFF(v, true); ++cnt; }
            }
            pushToast("Muted " + std::to_string(cnt) + " traffic radios");
        } break;
        case ActionId::UnlockAllRadios: {
            int liveCount = 0;
            Hash sentinel = N::AUDIO::GET_STATION_NAME(0xFF);
            for (int idx = 0; idx < 64; ++idx) {
                Hash h = N::AUDIO::GET_STATION_NAME(idx);
                if (h != 0u && h != sentinel && h != 0x077E9145u && h != 0x2BA428DEu) {
                    N::AUDIO::UNLOCK_RADIO_STATION(h);
                    ++liveCount;
                }
            }
            for (const auto& rp : data::kRadioPresets) N::AUDIO::UNLOCK_RADIO_STATION(rp.hash);
            pushToast("Unlocked all Leonida radio stations (" + std::to_string(std::max(liveCount, 26)) + ")");
        } break;
        case ActionId::SilenceNearbyNpcs: {
            int cnt = 0;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
                if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos)) < 50.0f) { N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(p, 0); ++cnt; }
            }
            pushToast("Silenced " + std::to_string(cnt) + " NPCs");
        } break;
        case ActionId::SkipScriptedDialogue: N::AUDIO::_STOP_ALL_SCRIPTED_CONVERSATIONS(false, true, false); pushToast("Skipped scripted dialogue"); break;
        case ActionId::FreezeStation: N::AUDIO::FREEZE_RADIO_STATION(resolveActiveStationHash(s)); pushToast("Station frozen"); break;
        case ActionId::UnfreezeStation: N::AUDIO::UNFREEZE_STATION(resolveActiveStationHash(s)); pushToast("Station unfrozen"); break;
        case ActionId::ForceRadioOn: {
            tuneRadioFully(s, player, veh, inVeh, resolveActiveStationHash(s));
            pushToast("Radio ON");
        } break;
        case ActionId::ForceRadioOff: {
            N::AUDIO::SET_RADIO_OFF(true);
            if (inVeh) N::AUDIO::TURN_ENTITY_RADIO_OFF(veh, true);
            else {
                N::AUDIO::SET_PED_MOBILE_RADIO(player, false);
                N::AUDIO::TURN_ENTITY_RADIO_OFF(player, true);
                s.mobileRadio = false;
                g_prevMobileRadio = false;
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.mobileRadio = false;
            }
            pushToast("Radio OFF");
        } break;
        case ActionId::VehRadioOn:
            if (inVeh) {
                N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh);
                N::AUDIO::TURN_ENTITY_RADIO_ON(veh, true);
                N::AUDIO::TUNE_ENTITY_RADIO(veh, resolveActiveStationHash(s), 1u);
                pushToast("Vehicle radio ON");
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::VehRadioOff:
            if (inVeh) { N::AUDIO::TURN_ENTITY_RADIO_OFF(veh, true); pushToast("Vehicle radio OFF"); }
            else pushToast("Enter a vehicle first");
            break;
        case ActionId::ScannerPlayerApb:
            N::AUDIO::CANCEL_ALL_POLICE_REPORTS();
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            g_pendingScannerMode = 1;
            g_pendingScannerPos = pPos;
            g_pendingScannerTicks = 3;
            pushToast("Scanner player APB sent");
            break;
        case ActionId::ScannerVehicleApb:
            N::AUDIO::CANCEL_ALL_POLICE_REPORTS();
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            g_pendingScannerMode = 2;
            g_pendingScannerPos = pPos;
            g_pendingScannerTicks = 3;
            pushToast("Scanner vehicle APB sent");
            break;
        case ActionId::ScannerCoordDispatch:
            N::AUDIO::CANCEL_ALL_POLICE_REPORTS();
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            g_pendingScannerMode = 3;
            g_pendingScannerPos = pPos;
            g_pendingScannerTicks = 3;
            pushToast("Coord dispatch sent");
            break;
        case ActionId::ScannerDispatchChirp:
            N::AUDIO::CANCEL_ALL_POLICE_REPORTS();
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            g_pendingScannerMode = 4;
            g_pendingScannerPos = pPos;
            g_pendingScannerTicks = 2;
            pushToast("Dispatch chirp played");
            break;
        case ActionId::TriggerMusicCue: {
            constexpr int n = (int)(sizeof(data::kDynamicMusicCues) / sizeof(data::kDynamicMusicCues[0]));
            const auto& mc = data::kDynamicMusicCues[std::clamp(s.musicCueIdx, 0, n - 1)];
            N::AUDIO::PREPARE_MUSIC_EVENT(mc.hash);
            N::AUDIO::TRIGGER_MUSIC_EVENT_WITH_HASH(mc.hash);
            g_activeMusicCueHash = mc.hash;
            pushToast(std::string("Music cue: ") + mc.label);
        } break;
        case ActionId::StopDynamicMusic:
            if (g_activeMusicCueHash) { N::AUDIO::CANCEL_MUSIC_EVENT(g_activeMusicCueHash); g_activeMusicCueHash = 0; }
            for (const auto& mc : data::kDynamicMusicCues) N::AUDIO::CANCEL_MUSIC_EVENT(mc.hash);
            pushToast("Stopped dynamic music");
            break;
        case ActionId::SpeakAmbientLine: {
            constexpr int n = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
            int idx = std::clamp(s.ambientSpeechIdx, 0, n - 1);
            // 2-tick stop -> re-enable -> speak sequence so RAGE audio flushes cleanly on every spam-click!
            N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(player, 1);
            N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(player, 1);
            N::AUDIO::STOP_PED_SPEAKING(player, true);
            g_pendingSpeechIdx = idx;
            g_pendingSpeechTicks = 2;
            pushToast(std::string("Spoke: ") + data::kAmbientSpeechLines[idx].label);
        } break;
        case ActionId::StopActiveSpeech:
            g_pendingSpeechTicks = -1;
            g_pendingPainTicks = -1;
            N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(player, 1);
            N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(player, 1);
            N::AUDIO::STOP_PED_SPEAKING(player, false);
            pushToast("Stopped active speech");
            break;

        // ---- Experimental Real Actions ----
        case ActionId::ExpOrbitalSlamStrike: {
            Entity aimed{}; Vec3 hp{};
            bool ok = N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed);
            if (!ok) {
                Entity hitE{};
                if (raycastFromCam(moveEnt, 100.0f, hp, hitE) && hitE.valid() && N::ENTITY::DOES_ENTITY_EXIST(hitE) &&
                    (N::ENTITY::IS_ENTITY_A_VEHICLE(hitE) || N::ENTITY::IS_ENTITY_A_PED(hitE))) {
                    aimed = hitE; ok = true;
                }
            }
            if (!ok) {
                // Menu-open fallback: pick closest vehicle or NPC in camera's forward cone (or nearest within 45m)
                Vec3 camP = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                float bestScore = 1e9f;
                auto tryCand = [&](Entity e) {
                    if (!e.valid() || e == player || e == veh || !N::ENTITY::DOES_ENTITY_EXIST(e)) return;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(e, true);
                    Vec3 to = vSub(ep, camP);
                    float d = vLen(to);
                    if (d < 1.5f || d > 100.0f) return;
                    Vec3 tn = vScale(to, 1.0f / d);
                    float dot = tn.x * fwd.x + tn.y * fwd.y + tn.z * fwd.z;
                    if (dot < 0.72f && d > 35.0f) return;
                    float sc = d * (1.25f - std::max(0.0f, dot));
                    if (sc < bestScore) { bestScore = sc; aimed = e; ok = true; }
                };
                for (int i = 0; i < vehN; ++i) tryCand(Vehicle(g_vehBuf[i]));
                for (int i = 0; i < pedN; ++i) tryCand(Ped(g_pedBuf[i]));
            }
            if (ok && aimed != player && aimed != veh) {
                N::ENTITY::SET_ENTITY_VELOCITY(aimed, { 0, 0, 38.0f, 0 });
                g_orbitalTargets.push_back(OrbitalTarget{ aimed, 1.15f, false });
                pushToast("Orbital Slam Strike locked!");
            } else pushToast("Aim at a vehicle or NPC first");
        } break;
        case ActionId::ExpSummonNearestRareAnimal:
        case ActionId::ExpWarpToNearestRareAnimal: {
            Ped best{}; int bestScore = -1; float bestD = 9999.0f; const char* bestName = "Animal";
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(p);
                const auto* an = data::lookupAnimal(mh);
                if (!an && !N::PED::GET_IS_ANIMAL(p)) continue;
                int score = an ? (int)an->rarity : 0;
                float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(p, true), pPos));
                if (score > bestScore || (score == bestScore && d < bestD)) {
                    bestScore = score; bestD = d; best = p; bestName = an ? an->name : "Animal";
                }
            }
            if (!best.valid()) { pushToast("No streamed wildlife in world pool"); break; }
            if (act == ActionId::ExpSummonNearestRareAnimal) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(best, vAdd(pPos, vScale(fwd, 4.5f)), false, false, false, 0);
                pushToast(std::string("Summoned: ") + bestName);
            } else {
                safeTeleportEntity(moveEnt, vAdd(N::ENTITY::GET_ENTITY_COORDS(best, true), { 2.0f, 0, 0.5f, 0 }), false);
                pushToast(std::string("Warped to: ") + bestName);
            }
        } break;
        case ActionId::ExpSummonNearestStreamedVeh: {
            Vehicle best{}; float bestD = 9999.0f;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                float d = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos));
                if (d > 6.0f && d < bestD) { bestD = d; best = v; }
            }
            if (best.valid()) {
                Vec3 dst = vAdd(pPos, vScale(fwd, 5.5f));
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(best, dst, false, false, false, 0);
                N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(best);
                const char* nm = resolveEntityDisplayName(best, 2, N::ENTITY::GET_ENTITY_MODEL(best));
                pushToast(std::string("Summoned: ") + (nm ? nm : "Vehicle"));
            } else pushToast("No streamed vehicle found");
        } break;

        // ---- Settings & Runtime ----
        case ActionId::CloseStuckUiApps: N::HUD::_CLOSE_ALL_UIAPPS(); pushToast("Closed stuck UI/phone apps"); break;
        case ActionId::ClearObjectiveBanner: N::HUD::_UILOG_CLEAR_CACHED_OBJECTIVE(); pushToast("Cleared objective banner"); break;
        case ActionId::ReplayObjectiveBanner: N::HUD::_UILOG_PRINT_CACHED_OBJECTIVE(0); pushToast("Replayed objective banner"); break;
        case ActionId::ForceDismissLoadingScreen: N::HUD::SHUTDOWN_LOADING_SCREEN(); pushToast("Dismissed loading screen"); break;
        case ActionId::ResetMenuPosTopRight: s.menuPosX = 96.0f; s.menuPosY = 8.0f; pushToast("Menu snapped to top-right"); break;
        case ActionId::SaveSettingsIni: saveConfigIni(); break;
        case ActionId::ResetAllDefaults: resetStateDefaults(); pushToast("Settings reset to defaults"); break;
        case ActionId::ReloadAsiPlugins: shviReloadPlugins(); break;
        // ---- Phase 8: Minigame Teleports, Individual Weapons, Chopshop Customizer & Traffic Chaos ----
        case ActionId::TeleportMinigame: {
            constexpr int n = (int)(sizeof(data::kMinigameLocations) / sizeof(data::kMinigameLocations[0]));
            const auto& sp = data::kMinigameLocations[std::clamp(s.minigameLocIdx, 0, n - 1)];
            if (sp.z > 120.0f) {
                // Hidden 3D Zombie Arena sky stage: stream its 64-bit IMAP + hold frozen briefly until floor collision loads!
                xnat::requestImap(kZombieArenaImap64);
                g_arenaStreamPos = Vec3{ sp.x, sp.y, sp.z + 0.4f, 0.0f };
                N::WORLD::REQUEST_COLLISION_AT_COORD(g_arenaStreamPos);
                N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, true);
                safeTeleportEntity(moveEnt, g_arenaStreamPos, false);
                g_arenaStreamFreezeTicks = 65;
                pushToast(std::string("Streaming 3D Arena IMAP & warping: ") + sp.label);
            } else {
                safeTeleportEntity(moveEnt, Vec3{ sp.x, sp.y, sp.z, 0.0f }, true);
                pushToast(std::string("Warped: ") + sp.label);
            }
        } break;
        case ActionId::ZombieTeleportArena: {
            // Captured live 64-bit IMAP 0xC2E80F6D4F63D7D0 + verified arena combat floor center (2068.8, -6589.8, 151.0)!
            xnat::requestImap(kZombieArenaImap64);
            g_arenaStreamPos = Vec3{ 2068.80f, -6589.80f, 151.60f, 0.0f };
            N::WORLD::REQUEST_COLLISION_AT_COORD(g_arenaStreamPos);
            N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, true);
            safeTeleportEntity(moveEnt, g_arenaStreamPos, false);
            g_arenaStreamFreezeTicks = 65;
            pushToast("Streaming Hidden 3D Zombie Arena (IMAP 0xC2E80F6D4F63D7D0)...");
        } break;
        case ActionId::ZombieSpawnWalker: {
            float dAhead = (pPos.z > 120.0f) ? 5.5f : 8.0f;
            Vec3 dst = vAdd(pPos, vScale(fwd, dAhead));
            float hdgDeg = N::ENTITY::GET_ENTITY_HEADING(player) * (180.0f / kPi);
            if (queueRealZombieAt(false, dst, std::fmod(hdgDeg + 180.0f, 360.0f))) {
                pushToast("Spawning Zombie (Walker)...");
            } else {
                pushToast("Zombie Walker stream unavailable right now");
            }
        } break;
        case ActionId::ZombieSpawnBrute: {
            float dAhead = (pPos.z > 120.0f) ? 6.0f : 9.0f;
            Vec3 dst = vAdd(pPos, vScale(fwd, dAhead));
            float hdgDeg = N::ENTITY::GET_ENTITY_HEADING(player) * (180.0f / kPi);
            if (queueRealZombieAt(true, dst, std::fmod(hdgDeg + 180.0f, 360.0f))) {
                pushToast("Spawning Zombie (Brute)...");
            } else {
                pushToast("Zombie Brute stream unavailable right now");
            }
        } break;
        case ActionId::ZombieSpawnWave: {
            int want = std::clamp(s.zombieWaveSize, 2, 16);
            int queued = 0;
            const bool onSkyArena = (pPos.z > 120.0f);
            for (int k = 0; k < want; ++k) {
                float ang = (k / (float)want) * 6.2831853f + g_simTime * 0.37f;
                float rad = onSkyArena ? (6.0f + (k % 3) * 2.0f) : (12.0f + (k % 3) * 3.0f);
                Vec3 dst{ pPos.x + std::cos(ang) * rad, pPos.y + std::sin(ang) * rad, pPos.z, 0.0f };
                bool isBrute = ((k % 4) == 3);
                float faceDeg = std::fmod(std::atan2(pPos.x - dst.x, pPos.y - dst.y) * (180.0f / kPi) + 360.0f, 360.0f);
                if (queueRealZombieAt(isBrute, dst, faceDeg)) ++queued;
            }
            pushToast("Queued Zombie Wave (" + std::to_string(queued) + " undead)!");
        } break;
        case ActionId::ZombieClearAll: {
            int prevCnt = (int)g_spawnedZombies.size();
            clearAllSpawnedZombies();
            pushToast("Cleared " + std::to_string(prevCnt) + " spawned zombies");
        } break;
        case ActionId::ZombieEquipHunterKit: {
            // Gives the TV Minigame's Klose K17 pistol (0x5875B5DC) + tactical shotgun kit + full ammo
            {
                shades::engine::ScriptCtxGuard ctx;
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, data::kLoadoutKits[7].hash); // Pistols
                N::WEAPON::GIVE_WEAPON_COLLECTION_TO_PED(player, data::kLoadoutKits[2].hash); // Cop Shotgun
                N::WEAPON::SET_PED_AMMO_BY_TYPE(player, 0x63573CFAu, 500, 0x694CF143u);
                N::WEAPON::SET_CURRENT_PED_WEAPON(player, kZombieHunterGun, true, 0, false, true, 0);
                N::WEAPON::REFILL_AMMO_IN_CURRENT_PED_WEAPON(player);
            }
            pushToast("Equipped Zombie Hunter Kit (Klose K17 + Shotgun)!");
        } break;
        case ActionId::TeleportPs5Place: {
            const auto& sp = data::kPs5AllPlaces[std::clamp(s.ps5PlaceIdx, 0, data::kPs5AllPlacesCount - 1)];
            safeTeleportEntity(moveEnt, Vec3{ sp.x, sp.y, sp.z, 0.0f }, true);
            pushToast(std::string("Warped: ") + sp.label);
        } break;
        case ActionId::TeleportPs5Secret: {
            const auto& sp = data::kPs5AllSecrets[std::clamp(s.ps5SecretIdx, 0, data::kPs5AllSecretsCount - 1)];
            safeTeleportEntity(moveEnt, Vec3{ sp.x, sp.y, sp.z, 0.0f }, true);
            pushToast(std::string("Secret Warp: ") + sp.label);
        } break;
        case ActionId::EquipIndividualWeapon: {
            constexpr int n = (int)(sizeof(data::kIndividualWeapons) / sizeof(data::kIndividualWeapons[0]));
            int idx = std::clamp(s.indivWeaponIdx, 0, n - 1);
            features::giveIndividualWeaponToPed(player, idx, true);
            pushToast(std::string("Equipped: ") + data::kIndividualWeapons[idx].label);
        } break;
        case ActionId::EquipAllIndividualWeapons: {
            constexpr int n = (int)(sizeof(data::kIndividualWeapons) / sizeof(data::kIndividualWeapons[0]));
            {
                shades::engine::ScriptCtxGuard ctx;
                for (int i = 0; i < n; ++i) {
                    const auto& w = data::kIndividualWeapons[i];
                    N::WEAPON::SET_PED_AMMO_BY_TYPE(player, w.weaponHash, 1, 0x694CF143u);
                    if (w.ammoHash != 0u) N::WEAPON::SET_PED_AMMO_BY_TYPE(player, w.ammoHash, 500, 0x694CF143u);
                }
                for (uint32_t ah : data::kAllAmmoTypeHashes) N::WEAPON::SET_PED_AMMO_BY_TYPE(player, ah, 999);
            }
            pushToast("Granted ALL 106 GTA VI weapons + full ammo!");
        } break;
        case ActionId::ChopshopScanVehicle:
            if (inVeh) {
                scanVehicleForChopshop(veh);
                pushToast(std::string("Chopshop scanned: ") + g_chopshopStatusCache);
            } else {
                scanVehicleForChopshop(Vehicle{});
                pushToast("Enter a vehicle first to customize");
            }
            break;
        case ActionId::ChopshopInstallCompat:
            if (inVeh) {
                if (g_chopshopCompatHashes.empty()) scanVehicleForChopshop(veh);
                if (!g_chopshopCompatHashes.empty()) {
                    int idx = std::clamp(s.chopshopCompatIdx, 0, (int)g_chopshopCompatHashes.size() - 1);
                    N::VEHICLE::ADD_VEHICLE_RECIPE(veh, g_chopshopCompatHashes[idx]);
                    scanVehicleForChopshop(veh);
                    pushToast("Installed Chopshop part!");
                }
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::ChopshopRemoveCompat:
            if (inVeh) {
                if (g_chopshopCompatHashes.empty()) scanVehicleForChopshop(veh);
                if (!g_chopshopCompatHashes.empty()) {
                    int idx = std::clamp(s.chopshopCompatIdx, 0, (int)g_chopshopCompatHashes.size() - 1);
                    N::VEHICLE::REMOVE_VEHICLE_RECIPE(veh, g_chopshopCompatHashes[idx]);
                    scanVehicleForChopshop(veh);
                    pushToast("Removed Chopshop part");
                }
            } else pushToast("Enter a vehicle first");
            break;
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
                scanVehicleForChopshop(veh);
                pushToast("Installed " + std::to_string(applied) + " compatible Chopshop mod(s) + repaired!");
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::ChopshopApplyPaintSwatch:
            if (inVeh) {
                constexpr int n = (int)(sizeof(data::kChopshopPaintSwatches) / sizeof(data::kChopshopPaintSwatches[0]));
                const auto& sw = data::kChopshopPaintSwatches[std::clamp(s.chopshopPaintSwatchIdx, 0, n - 1)];
                N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(veh, sw.r, sw.g, sw.b);
                pushToast(std::string("Chopshop Paint: ") + sw.label);
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::ChopshopApplyCustomRgb:
            if (inVeh) {
                N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(veh,
                    std::clamp(s.chopshopRgbR, 0, 255),
                    std::clamp(s.chopshopRgbG, 0, 255),
                    std::clamp(s.chopshopRgbB, 0, 255));
                pushToast("Applied custom RGB Chopshop paint!");
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::ChopshopApplyLookPreset:
            if (inVeh) {
                if (g_chopshopPresetIndices.empty()) scanVehicleForChopshop(veh);
                if (!g_chopshopPresetIndices.empty()) {
                    int idx = std::clamp(s.chopshopPresetIdx, 0, (int)g_chopshopPresetIndices.size() - 1);
                    const auto& vp = data::kVehicleLookPresets[g_chopshopPresetIndices[idx]];
                    N::VEHICLE::SET_VEHICLE_PRESET(veh, vp.presetHash);
                    pushToast(std::string("Applied Chopshop Build: ") + vp.label);
                }
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::ChopshopToggleExtra:
            if (inVeh) {
                static bool s_extraOff[16]{};
                int slot = std::clamp(s.chopshopExtraSlot, 1, 12);
                s_extraOff[slot] = !s_extraOff[slot];
                N::VEHICLE::SET_VEHICLE_EXTRA(veh, slot, s_extraOff[slot]);
                pushToast("Vehicle Extra #" + std::to_string(slot) + (s_extraOff[slot] ? ": OFF" : ": ON"));
            } else pushToast("Enter a vehicle first");
            break;
        case ActionId::TrafficKillNearbyEngines: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    N::VEHICLE::SET_VEHICLE_ENGINE_ON(v, false, true, true);
                    N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 0.0f);
                    N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 0.0f);
                    ++cnt;
                }
            }
            pushToast("Killed engines on " + std::to_string(cnt) + " nearby vehicles!");
        } break;
        case ActionId::TrafficBurstNearbyTyres: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    for (int t = 0; t < 6; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.0f);
                    ++cnt;
                }
            }
            pushToast("Burst tyres on " + std::to_string(cnt) + " nearby vehicles!");
        } break;
        case ActionId::TrafficTriggerNearbyAlarms: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    N::VEHICLE::SET_VEHICLE_ALARM(v, true);
                    N::VEHICLE::START_VEHICLE_ALARM(v);
                    ++cnt;
                }
            }
            pushToast("Triggered alarms on " + std::to_string(cnt) + " nearby vehicles!");
        } break;
        case ActionId::TrafficDiscoLightsBurst: {
            int cnt = 0;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                if (vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) <= 65.0f) {
                    int r = (i * 97 + (int)(g_simTime * 180.0f)) % 255;
                    int g = (i * 53 + (int)(g_simTime * 230.0f) + 85) % 255;
                    int b = (i * 131 + (int)(g_simTime * 140.0f) + 170) % 255;
                    N::VEHICLE::SET_VEHICLE_LIGHTS(v, 2);
                    N::VEHICLE::SET_VEHICLE_FULLBEAM(v, true);
                    N::ENTITY::_SET_LIGHTS_COLOR_FOR_ENTITY(v, r, g, b);
                    N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(v, r, g, b);
                    ++cnt;
                }
            }
            pushToast("Disco lights & paint on " + std::to_string(cnt) + " vehicles!");
        } break;

        case ActionId::UnloadScriptHook: shviRequestUnload(); break;
        default: break;
    }
}

} // anonymous namespace

// ============================================================================
// Main Per-Tick Script Fiber Execution
// ============================================================================
void tickFeatures() {
    auto t0 = std::chrono::steady_clock::now();
    if (!shviIsReady()) return;

    static ShadesState s;
    std::vector<ActionId> actions;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        s = g_state;
        actions.swap(g_pendingActions);
    }

    Ped player = N::PLAYER::PLAYER_PED_ID();
    if (!player.valid() || !N::ENTITY::DOES_ENTITY_EXIST(player)) return;

    float ft = std::clamp(N::WORLD::GET_FRAME_TIME(), 0.001f, 0.05f);
    g_simTime += ft;

    bool inVeh = N::PED::IS_PED_IN_ANY_VEHICLE(player);
    Vehicle veh = inVeh ? N::PED::GET_VEHICLE_PED_IS_USING(player) : Vehicle{};
    if (inVeh && (!veh.valid() || !N::ENTITY::DOES_ENTITY_EXIST(veh))) inVeh = false;
    Entity moveEnt = inVeh ? Entity(veh) : Entity(player);

    // Poll XInput controller once per script tick (used for Noclip, telemetry, etc.)
    static shades::engine::gamepad::PadTracker g_featPad;
    const auto& featPad = g_featPad.poll(0.016f);

    // Only fetch world entity pools when an action or active feature actually uses them!
    bool poolsReady = shades::engine::pools::isReady();
    const bool hasActions = !actions.empty();
    bool holdingMeleeOrFists = true;
    if ((s.superPunch || s.explosiveMelee) && !inVeh) {
        Hash curWep = 0;
        if (N::WEAPON::GET_CURRENT_PED_WEAPON(player, &curWep) && curWep != 0 && curWep != 0x5595784Fu) {
            holdingMeleeOrFists = N::WEAPON::IS_WEAPON_MELEE_WEAPON(curWep);
        }
    }
    const bool meleeSwingNow = (s.superPunch || s.explosiveMelee) && !inVeh && (
        N::PED::IS_PED_PERFORMING_MELEE_ACTION(player, -1, 0) ||
        N::PED::IS_PED_IN_MELEE_COMBAT(player) ||
        (holdingMeleeOrFists && !g_menuOpen.load() && (
            ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) ||
            ((GetAsyncKeyState('R') & 0x8000) != 0) ||
            ((GetAsyncKeyState('Q') & 0x8000) != 0) ||
            N::PAD::IS_CONTROL_PRESSED(0, 0x07CE1E61u) ||
            N::PAD::IS_CONTROL_PRESSED(0, 0xB2F377E8u))));
    if (meleeSwingNow) g_meleeWindowTicks = 24;
    else if (g_meleeWindowTicks > 0) --g_meleeWindowTicks;
    const bool meleeNeedPools = (s.superPunch || s.explosiveMelee) && !inVeh && (meleeSwingNow || g_meleeWindowTicks > 0);
    const bool needPedAuraLoop =
        s.chams3d || s.bowlingBallCrowd || s.hostileKillAura || s.cashPinata ||
        s.oneTapHeadshots || s.headshotLockOffset || s.targetLockThruCover ||
        s.enemyBlanksAura || s.enemiesDropWeapons || s.drunkCityAura ||
        s.pacifyHandsUpAura || s.piedPiperCrowd || s.stareDownAura ||
        s.iceSlideCorpses || s.muteNpcChatterAura || s.muteScriptedNpcChatter ||
        s.hunterTrackingTrails || s.buoyantRagdolls || s.tameWildlife || s.wildlifeTruce ||
        (s.avianFlockIdx > 0) || s.npcRiotMode || s.gangWars || s.meleeAutoBlock ||
        s.noEnemyMeleeSwings || s.politeCarjack || s.noPedCarDodging || s.npcDanceParty ||
        s.freezeNearbyWorld || s.worldZeroGFloat || s.tornadoVortex || s.repelForceField ||
        s.pedGravityOrbit || s.expTimeFreezeBubble;
    const bool needVehAuraLoop =
        s.distantTrafficLod || s.ghostThroughTraffic || s.trafficPlowAura ||
        s.impactShockwaveBumper || s.quicksandTraffic || s.freezeNearbyWorld ||
        s.worldZeroGFloat || s.tornadoVortex || s.repelForceField || s.vehicleMagnet ||
        (s.trafficChaosIdx > 0) || s.expTimeFreezeBubble || s.expDominoTraffic;

    // Stability: NEVER scan all 3 entity pools (especially CObject!) just because a menu button was clicked!
    // Submodule actions (Arthur, Scene Studio, Spawner, CharSwap, Telemetry) never use g_pedBuf/g_vehBuf/g_objBuf,
    // and scanning CObject mints hundreds of fwScriptGuid entries into GTA VI's internal allocator.
    const bool needPedPool = meleeNeedPools || needPedAuraLoop || s.zeusStormAura || s.aimAssistAds ||
                             s.showTacticalRadar || s.espPeds || s.espWildlife ||
                             s.zombieApocalypse || s.chaosModeEnabled || s.blackHoleGun;
    const bool needVehPool = meleeNeedPools || needVehAuraLoop || s.autoUnlockLockedVeh ||
                             s.showTacticalRadar || s.espVehicles ||
                             s.chaosModeEnabled || s.blackHoleGun || s.shootVehiclesGun;
    const bool needObjPool = meleeNeedPools || s.smartLootMagnet || s.espItems || s.blackHoleGun;

    int pedN = (poolsReady && needPedPool) ? shades::engine::pools::getAllPeds(g_pedBuf, kMaxPool) : 0;
    int vehN = (poolsReady && needVehPool) ? shades::engine::pools::getAllVehicles(g_vehBuf, kMaxPool) : 0;
    int objN = (poolsReady && needObjPool) ? shades::engine::pools::getAllObjects(g_objBuf, kMaxPool) : 0;
    bool legacyPoolsLoaded = (needPedPool && needVehPool && needObjPool);

    // Update toggle key if changed
    if (s.extraToggleKeyIdx != g_prevExtraKeyIdx && g_bridge && g_bridge->setToggleKeyVk) {
        static constexpr uint32_t kVks[7] = { VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10 };
        g_bridge->setToggleKeyVk(kVks[std::clamp(s.extraToggleKeyIdx, 0, 6)]);
        g_prevExtraKeyIdx = s.extraToggleKeyIdx;
    }

    // Execute queued one-shot actions (each action SEH-isolated by Crash Shield!)
    Vec3 pPos = N::ENTITY::GET_ENTITY_COORDS(player, true);
    float pHeadNow = N::ENTITY::GET_ENTITY_HEADING(player);
    float pHeadDeg = pHeadNow * (180.0f / kPi);
    if (hasActions) {
        Hash curWepForLog = 0;
        if (s.sessionTelemetryLog) N::WEAPON::GET_CURRENT_PED_WEAPON(player, &curWepForLog);
        for (ActionId a : actions) {
            if (a == ActionId::ResetCrashShield) {
                shades::engine::crash_shield::resetQuarantine();
                continue;
            }
            if (a == ActionId::ClearBookmarks) {
                { std::lock_guard<std::mutex> lk(g_mutex); g_bookmarks.clear(); }
                saveConfigIni(false);
                pushToast("Cleared all bookmarked options");
                continue;
            }
            if (a == ActionId::ClearAllKeybinds) {
                { std::lock_guard<std::mutex> lk(g_mutex); g_keybinds.clear(); }
                saveConfigIni(false);
                pushToast("Cleared all custom keybinds");
                continue;
            }
            if (a == ActionId::ResolveConflictsNow) {
                int fixed = 0;
                if (s.noclip && (s.freeCamEnabled || s.sceneStudioCam)) { s.noclip = false; ++fixed; }
                if (s.freeCamEnabled && s.sceneStudioCam) { s.freeCamEnabled = false; ++fixed; }
                if (arthur::isMorphedAsHorse() && s.superRun) { s.superRun = false; ++fixed; }
                if (s.ghostThroughTraffic && s.trafficPlowAura) { s.ghostThroughTraffic = false; ++fixed; }
                if (s.freezeNearbyWorld && (s.worldZeroGFloat || s.tornadoVortex || s.repelForceField)) { s.freezeNearbyWorld = false; ++fixed; }
                if (s.freezeClock && s.syncSystemClock) { s.syncSystemClock = false; ++fixed; }
                if (s.calmCity && (s.npcRiotMode || s.allPedsFlee)) { s.npcRiotMode = false; s.allPedsFlee = false; ++fixed; }
                if (s.invisiblePlayer && s.playerOutlineGlow) { s.playerOutlineGlow = false; ++fixed; }
                g_syncConflictResolve = true;
                pushToast(fixed > 0 ? ("Auto-resolved " + std::to_string(fixed) + " conflicting mod(s)!") : "No active mod conflicts detected");
                continue;
            }
            if (a == ActionId::PanicResetAll) {
                // Safely disable ALL active gameplay mods while keeping UI layout, bookmarks, keybinds & saved body!
                g_arenaStreamFreezeTicks = 0;
                arthur::handleAction(ActionId::ArthurDismissHorse, s, player, veh, pPos, pHeadDeg);
                charswap_econ::handleAction(ActionId::CharSwapRestoreOriginal, s, player, veh, pPos, pHeadDeg);
                // Refresh player handle after any character/horse restore!
                Ped freshPlayer = N::PLAYER::PLAYER_PED_ID();
                if (freshPlayer.valid()) player = freshPlayer;
                world_missions::resetAll(s);
                clearAllSpawnedZombies();
                spawner::cancelPendingSpawns();
                if (void* lp = shades::engine::rage::getLocalPlayerPed()) {
                    shades::engine::rage::setEntityAllProofs(lp, false);
                    shades::engine::rage::resetPedMovementStyle(lp);
                }
                N::WORLD::SET_TIME_SCALE(1.0f);
                N::WORLD::SET_GRAVITY_LEVEL(0);
                N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
                N::GRAPHICS::ANIMPOSTFX_STOP_ALL();
                N::ENTITY::FREEZE_ENTITY_POSITION(player, false);
                N::ENTITY::SET_ENTITY_INVINCIBLE(player, false);
                N::ENTITY::SET_ENTITY_VISIBLE(player, true);
                N::PED::RESET_PED_MOVE_RATE_OVERRIDE(player);
                shviClearAllControlLocks();
                // Immediately reset local tick state s so the remainder of THIS tick does not re-apply disabled mods!
                {
                    ShadesState keep = s;
                    s = ShadesState{};
                    s.themeIdx = keep.themeIdx; s.layoutIdx = keep.layoutIdx; s.bannerStyleIdx = keep.bannerStyleIdx;
                    s.cornerRadius = keep.cornerRadius; s.panelAlpha = keep.panelAlpha; s.uiScale = keep.uiScale;
                    s.menuPosX = keep.menuPosX; s.menuPosY = keep.menuPosY;
                    s.expShimmer = keep.expShimmer; s.expActiveHud = keep.expActiveHud; s.expSpring = keep.expSpring; s.expCompact = keep.expCompact;
                    s.lockControlsOpen = keep.lockControlsOpen; s.controllerOpenCombo = keep.controllerOpenCombo; s.controllerMenuNav = keep.controllerMenuNav;
                    s.showMiniHud = keep.showMiniHud; s.showTacticalRadar = keep.showTacticalRadar; s.showTopCompass = keep.showTopCompass;
                    s.showAimInspector = keep.showAimInspector; s.sessionTelemetryLog = keep.sessionTelemetryLog;
                    s.bodyMuscleSave = keep.bodyMuscleSave; s.bodyWeightSave = keep.bodyWeightSave; s.strengthStatSave = keep.strengthStatSave;
                    s.bodyHealthStatSave = keep.bodyHealthStatSave; s.bodyStaminaStatSave = keep.bodyStaminaStatSave;
                    s.relLevelSave = keep.relLevelSave; s.relScoreSave = keep.relScoreSave;
                    s.bodyAutoLockSave = false; s.bodyStatsLoadedFromIni = keep.bodyStatsLoadedFromIni;
                    s.savedSlots = keep.savedSlots;
                }
                g_syncPanicReset = true;
                pushToast("PANIC RESET — All active mods safely disabled & restored!");
                continue;
            }
            telemetry::logAction(a, inVeh, pPos, curWepForLog);
            shades::engine::crash_shield::runSlot(shades::engine::crash_shield::Slot::Actions, [&]() {
                if (!telemetry::handleAction(a, s, player, veh, inVeh, pPos, pHeadDeg, g_hud.scriptTickMs) &&
                    !meta_tuning::handleAction(a, s, player, veh, inVeh, pPos) &&
                    !inventory_armory::handleAction(a, s, player) &&
                    !wardrobe_morphs::handleAction(a, s, player) &&
                    !world_missions::handleAction(a, s, player, veh, inVeh) &&
                    !vehicle_customs_v2::handleAction(a, s, veh, inVeh) &&
                    !ptfx_spooner::handleAction(a, s, player, veh, pPos, pHeadDeg) &&
                    !spawner::handleAction(a, s, player, veh, pPos, pHeadDeg) &&
                    !charswap_econ::handleAction(a, s, player, veh, pPos, pHeadDeg) &&
                    !combat_veh_tweaks::handleAction(a, s, player, veh, pPos, pHeadDeg) &&
                    !scene_creator::handleAction(a, s, player, veh, pPos, pHeadDeg) &&
                    !arthur::handleAction(a, s, player, veh, pPos, pHeadDeg))
                {
                    // Lazily populate ped/veh/obj pools ONLY when a legacy action actually runs!
                    if (poolsReady && !legacyPoolsLoaded) {
                        if (!needPedPool) pedN = shades::engine::pools::getAllPeds(g_pedBuf, kMaxPool);
                        if (!needVehPool) vehN = shades::engine::pools::getAllVehicles(g_vehBuf, kMaxPool);
                        legacyPoolsLoaded = true;
                    }
                    if (poolsReady && objN == 0 &&
                        (a == ActionId::ShatterBreakableProps || a == ActionId::RepairBrokenProps ||
                         a == ActionId::UnanchorStreetProps || a == ActionId::ResetLootContainers))
                    {
                        objN = worldGetAllObjects(g_objBuf, kMaxPool);
                    }
                    handleAction(a, s, player, veh, inVeh, pedN, vehN, objN);
                }
            });
        }
        pPos = N::ENTITY::GET_ENTITY_COORDS(player, true);
        pHeadNow = N::ENTITY::GET_ENTITY_HEADING(player);
        pHeadDeg = pHeadNow * (180.0f / kPi);
    }
    // Drive deferred audio spam queues (stop settled on tick 1, play cleanly on tick 2!)
    if (g_pendingSpeechTicks >= 0) {
        if (g_pendingSpeechTicks == 1) {
            N::AUDIO::STOP_PED_SPEAKING(player, false);
            --g_pendingSpeechTicks;
        } else if (g_pendingSpeechTicks == 0) {
            g_pendingSpeechTicks = -1;
            constexpr int n = (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0]));
            const auto& sp = data::kAmbientSpeechLines[std::clamp(g_pendingSpeechIdx, 0, n - 1)];
            N::AUDIO::STOP_PED_SPEAKING(player, false);
            auto trySpeak = [&](const char* ctxName) -> bool {
                if (!ctxName || !ctxName[0]) return false;
                uint32_t h = joaat(ctxName);
                // ALWAYS try variation = 0 ("any valid clip") FIRST! Non-zero variations fail when a line has < 6 clips.
                static constexpr uint32_t kParamHashes[3] = {
                    0xE6C40413u, // SPEECH_PARAMS_FORCE (joaat)
                    0x29F21712u, // SPEECH_PARAMS_ALLOW_REPEAT
                    0u
                };
                shades::engine::ScriptCtxGuard ctx;
                for (int attempt = 0; attempt < 3; ++attempt) {
                    N::AUDIO::AmbientSpeechParams params{};
                    params.speechNameHash = h;
                    params.variation = 0;
                    params.speechParamsHash = (attempt == 0) ? joaat("SPEECH_PARAMS_FORCE")
                                            : (attempt == 1) ? joaat("SPEECH_PARAMS_ALLOW_REPEAT") : 0u;
                    params.priority = 1;
                    params.field1C = 0;
                    params.flags[4] = 2;
                    params.field40 = 0x102;
                    if (N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(player, &params)) return true;
                }
                (void)kParamHashes;
                return false;
            };
            bool ok = trySpeak(sp.value);
            const char* usedCtx = sp.value;
            // Smart fallback aliases for common categories if the ped's voice bank omits the primary tag
            if (!ok) {
                const char* fallbacks[3] = { nullptr, nullptr, nullptr };
                if (std::strstr(sp.value, "HI") || std::strstr(sp.value, "HOWS")) {
                    fallbacks[0] = "GENERIC_HOWS_IT_GOING"; fallbacks[1] = "GENERIC_HI"; fallbacks[2] = "CHAT_RESP";
                } else if (std::strstr(sp.value, "SCREAM") || std::strstr(sp.value, "SHOCKED") || std::strstr(sp.value, "FRIGHT")) {
                    fallbacks[0] = "SCREAM_PANIC"; fallbacks[1] = "GENERIC_FRIGHTENED_HIGH"; fallbacks[2] = "GENERIC_SHOCKED_HIGH";
                } else if (std::strstr(sp.value, "INSULT") || std::strstr(sp.value, "PROVOKE") || std::strstr(sp.value, "THREAT") || std::strstr(sp.value, "TAUNT")) {
                    fallbacks[0] = "GENERIC_INSULT_MED"; fallbacks[1] = "GENERIC_FUCK_YOU"; fallbacks[2] = "GENERIC_CURSE_HIGH";
                } else if (std::strstr(sp.value, "THANKS") || std::strstr(sp.value, "YES") || std::strstr(sp.value, "APOLOG")) {
                    fallbacks[0] = "GENERIC_YES"; fallbacks[1] = "CHAT_RESP"; fallbacks[2] = "GENERIC_WHATEVER";
                } else if (std::strstr(sp.value, "CURSE")) {
                    fallbacks[0] = "GENERIC_CURSE_HIGH"; fallbacks[1] = "GENERIC_CURSE_MED"; fallbacks[2] = "GENERIC_CURSE_LOW";
                }
                for (const char* fb : fallbacks) {
                    if (fb && std::strcmp(fb, sp.value) != 0 && trySpeak(fb)) {
                        ok = true; usedCtx = fb; break;
                    }
                }
            }
            {
                char sbuf[160]{};
                std::snprintf(sbuf, sizeof(sbuf), "[ShadesMenu] AmbientSpeech: req='%s' used='%s' ok=%d",
                    sp.value, usedCtx, ok ? 1 : 0);
                shviLog(sbuf);
            }
        } else {
            --g_pendingSpeechTicks;
        }
    }
    if (g_pendingPainTicks >= 0) {
        if (g_pendingPainTicks == 0) {
            g_pendingPainTicks = -1;
            constexpr int n = (int)(sizeof(data::kPainVoices) / sizeof(data::kPainVoices[0]));
            const auto& pv = data::kPainVoices[std::clamp(g_pendingPainIdx, 0, n - 1)];
            shades::engine::ScriptCtxGuard ctx;
            N::PED::PLAY_PAIN(player, pv.value, 1.0f, true);
        } else {
            --g_pendingPainTicks;
        }
    }
    if (g_pendingScannerTicks >= 0) {
        if (g_pendingScannerTicks == 0) {
            g_pendingScannerTicks = -1;
            shades::engine::ScriptCtxGuard ctx;
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            bool ret = true;
            if (g_pendingScannerMode == 1) {
                N::AUDIO::PLAY_SCANNER_DISPATCH_CHIRP();
                N::AUDIO::PLAY_POLICE_SCANNER_PLAYER_REPORT();
            } else if (g_pendingScannerMode == 2) {
                N::AUDIO::PLAY_SCANNER_DISPATCH_CHIRP();
                ret = N::AUDIO::PLAY_POLICE_SCANNER_VEHICLE_REPORT(player, true);
                if (!ret) ret = N::AUDIO::PLAY_POLICE_SCANNER_COORD_REPORT(g_pendingScannerPos);
            } else if (g_pendingScannerMode == 3) {
                N::AUDIO::PLAY_SCANNER_DISPATCH_CHIRP();
                ret = N::AUDIO::PLAY_POLICE_SCANNER_COORD_REPORT(g_pendingScannerPos);
            } else if (g_pendingScannerMode == 4) {
                N::AUDIO::PLAY_SCANNER_DISPATCH_CHIRP();
            }
            {
                char sbuf[128]{};
                std::snprintf(sbuf, sizeof(sbuf), "[ShadesMenu] PoliceScanner: mode=%d ret=%d inVeh=%d",
                    g_pendingScannerMode, ret ? 1 : 0, inVeh ? 1 : 0);
                shviLog(sbuf);
            }
        } else {
            N::AUDIO::SET_POLICE_SCANNER_ENABLED(true);
            --g_pendingScannerTicks;
        }
    }
    // Deferred Jason Loadout Kit verification & live pickup fallback
    if (g_pendingLoadoutTicks >= 0) {
        if (g_pendingLoadoutTicks == 3 && g_pendingLoadoutSpecHash != 0) {
            shades::engine::ScriptCtxGuard ctx;
            N::WEAPON::SET_CURRENT_PED_WEAPON(player, g_pendingLoadoutSpecHash, true, 0, false, true, 0);
            --g_pendingLoadoutTicks;
        } else if (g_pendingLoadoutTicks == 0) {
            g_pendingLoadoutTicks = -1;
            Hash afterWep = 0;
            N::WEAPON::GET_CURRENT_PED_WEAPON(player, &afterWep);
            const bool stillUnarmed = (afterWep == 0 || afterWep == 0x5595784Fu);
            if (stillUnarmed && g_pendingLoadoutKitIdx >= 0) {
                int dropped = spawner::dropWeaponKitAtPlayer(g_pendingLoadoutKitIdx, pPos, pHeadDeg);
                if (dropped > 0) {
                    pushToast("Protagonist inventory locked — dropped live weapon pickup at your feet!");
                }
            }
            {
                char lbuf[160]{};
                std::snprintf(lbuf, sizeof(lbuf), "[ShadesMenu] LoadoutVerify: kitIdx=%d before=0x%08X after=0x%08X unarmed=%d",
                    g_pendingLoadoutKitIdx, (unsigned)g_pendingLoadoutBeforeWep, (unsigned)afterWep, stillUnarmed ? 1 : 0);
                shviLog(lbuf);
            }
            g_pendingLoadoutKitIdx = -1;
            g_pendingLoadoutSpecHash = 0;
        } else {
            --g_pendingLoadoutTicks;
        }
    }

    const bool needCamFwd = s.controllableRagdoll || s.superRun || s.superSwim || s.superPunch || s.explosiveMelee ||
                            s.noclip || (s.specialGunIdx > 0) || (s.fireRateMult > 1.05f) ||
                            s.gravityGun || s.aimAssistAds || s.bowlingBallCrowd ||
                            s.tornadoVortex || (s.avianFlockIdx == 2);
    Vec3 fwd = needCamFwd ? camForwardVec() : Vec3{ 0.0f, 1.0f, 0.0f, 0.0f };

    // ---- 1. PLAYER CONTINUOUS FEATURES (Upgraded with Direct RAGE Calls!) ----
    void* localPedPtr = shades::engine::rage::getLocalPlayerPed();
    if (s.godMode || g_prevGodMode) {
        if (localPedPtr) shades::engine::rage::setEntityAllProofs(localPedPtr, s.godMode);
        N::PLAYER::SET_PLAYER_INVINCIBLE(player, s.godMode);
        N::ENTITY::SET_ENTITY_INVINCIBLE(player, s.godMode);
        g_prevGodMode = s.godMode;
    }
    if (s.autoHeal) {
        if (localPedPtr) shades::engine::rage::pedReplenishSilent(localPedPtr);
        int cur = N::ENTITY::GET_ENTITY_HEALTH(player), mx = N::ENTITY::GET_ENTITY_MAX_HEALTH(player);
        if (mx > 0 && cur > 0 && cur < mx) N::ENTITY::SET_ENTITY_HEALTH(player, mx);
    }
    if (s.allDamageProofs) {
        if (localPedPtr) shades::engine::rage::setEntityAllProofs(localPedPtr, true);
        N::ENTITY::SET_ENTITY_PROOFS(player, 0xFF, true);
    }
    if (s.infStamina) {
        if (localPedPtr) shades::engine::rage::pedReplenishStamina(localPedPtr);
        N::PED::SET_PED_STAMINA_FULL_FRACTION(player, 1.0f);
        N::PED::RESET_PED_STAMINA(player);
    }
    if (std::fabs(s.staminaRechargeMult - 1.0f) > 0.01f) N::PED::SET_STAMINA_RECHARGE_MULTIPLIER(player, s.staminaRechargeMult);
    if (s.infSpecialMeter) {
        shades::engine::rage::pedRefillSpecialBar(0);
        shades::engine::rage::pedRefillSpecialBar(1);
        N::PLAYER::VI_CHARGE_SPECIAL_ABILITY(player, 0, 1.0f);
    }
    if (s.infBreath) N::PLAYER::SET_PLAYER_UNDERWATER_BREATH_PERCENT(0, 100.0f);
    if (s.noRagdoll || g_prevNoRagdoll) { N::PED::SET_PED_CAN_RAGDOLL(player, !s.noRagdoll); g_prevNoRagdoll = s.noRagdoll; }
    if (s.bulletproofInVeh || g_prevBulletproofInVeh) { N::PED::SET_PED_CONFIG_FLAG(player, 0xD8, !s.bulletproofInVeh); g_prevBulletproofInVeh = s.bulletproofInVeh; }
    if (s.ironJaw || g_prevIronJaw) { N::PED::SET_PED_CONFIG_FLAG(player, 0x1A, s.ironJaw); g_prevIronJaw = s.ironJaw; }
    if (s.noHeadshotCrit || g_prevNoHeadshotCrit) {
        N::PED::SET_PED_CONFIG_FLAG(player, 0xD1, s.noHeadshotCrit);
        if (s.noHeadshotCrit) N::PED::_SET_PED_HEADSHOT_DAMAGE_MULTIPLIER(player, 0.0f);
        g_prevNoHeadshotCrit = s.noHeadshotCrit;
    }
    if (s.fireFallDrownImmunity) {
        N::PED::SET_PED_CONFIG_FLAG(player, 0xD3, false);
        N::PED::SET_PED_CONFIG_FLAG(player, 0xD5, false);
        N::PED::SET_PED_CONFIG_FLAG(player, 0xCE, true);
        if (N::ENTITY::IS_ENTITY_ON_FIRE(player)) N::ENTITY::STOP_ENTITY_FIRE(player, false, false);
    }
    if (s.antiGrabNoKo) {
        N::PED::SET_PED_CONFIG_FLAG(player, 0x69, true);
        N::PED::SET_PED_CONFIG_FLAG(player, 0x03, true);
        N::PED::SET_PED_CONFIG_FLAG(player, 0xF2, true);
    }
    if (s.explosionStunImmunity) {
        N::PED::SET_PED_CONFIG_FLAG(player, 0x3B, true);
        if (!s.allDamageProofs) N::ENTITY::SET_ENTITY_PROOFS(player, 0x04, false);
    }
    if (s.preventSeatShuffle || g_prevPreventSeatShuffle) { N::PED::SET_PED_CONFIG_FLAG(player, 0x33, s.preventSeatShuffle); g_prevPreventSeatShuffle = s.preventSeatShuffle; }
    if (s.blockPhoneInput) {
        N::PAD::DISABLE_CONTROL_ACTION(0, 0x4CF871D0u, true);
        N::PAD::DISABLE_CONTROL_ACTION(0, 0x59E9DC49u, true);
        N::PAD::DISABLE_CONTROL_ACTION(0, 0x360F061Bu, true);
    }
    if (s.silentFootsteps || g_prevSilentFootsteps) { N::PED::SET_PED_CONFIG_FLAG(player, 0x3D, !s.silentFootsteps); g_prevSilentFootsteps = s.silentFootsteps; }
    if (s.skydiveAutoBail || g_prevSkydiveAutoBail) { N::PED::SET_PED_CONFIG_FLAG(player, 0x41, s.skydiveAutoBail); g_prevSkydiveAutoBail = s.skydiveAutoBail; }
    if (s.mutePainAudio || g_prevMutePainAudio) { N::PED::DISABLE_PED_PAIN_AUDIO(player, s.mutePainAudio); g_prevMutePainAudio = s.mutePainAudio; }

    // Async Emote & Facial Anim Dict Streaming (runs inside ScriptCtxGuard & re-requests every 30 ticks!)
    if (g_pendingEmoteDict != 0) {
        shades::engine::ScriptCtxGuard ctx;
        if (N::STREAMING::HAS_ANIM_DICT_LOADED(g_pendingEmoteDict)) {
            N::PED::CLEAR_PED_TASKS(player, false);
            uint64_t aFlags = g_pendingEmoteLoop ? 1ull : 0ull;
            N::PED::TASK_PLAY_ANIM(player, g_pendingEmoteDict, g_pendingEmoteClip, 0.25f, 0.25f, -1, aFlags, 0.0f, 1.0f);
            g_activeEmoteDict = g_pendingEmoteDict;
            g_activeEmoteClip = g_pendingEmoteClip;
            g_pendingEmoteDict = 0;
            pushToast("Emote started!");
        } else {
            ++g_pendingEmoteTries;
            if (g_pendingEmoteTries >= 180) {
                g_pendingEmoteDict = 0;
                pushToast("Emote stream timed out");
            } else if ((g_pendingEmoteTries % 30) == 0) {
                N::STREAMING::REQUEST_ANIM_DICT(g_pendingEmoteDict);
            }
        }
    }
    if (g_pendingFacialDict != 0) {
        shades::engine::ScriptCtxGuard ctx;
        if (N::STREAMING::HAS_ANIM_DICT_LOADED(g_pendingFacialDict)) {
            N::PED::PLAY_FACIAL_ANIM(player, g_pendingFacialClip, g_pendingFacialDict);
            g_activeFacialDict = g_pendingFacialDict;
            g_pendingFacialDict = 0;
            pushToast("Facial expression applied!");
        } else {
            ++g_pendingFacialTries;
            if (g_pendingFacialTries >= 180) {
                N::PED::PLAY_FACIAL_ANIM(player, g_pendingFacialClip, 0);
                g_pendingFacialDict = 0;
            } else if ((g_pendingFacialTries % 30) == 0) {
                N::STREAMING::REQUEST_ANIM_DICT(g_pendingFacialDict);
            }
        }
    }

    // Unlock Interior Sprint & Auto-Sprint
    if (s.unlockInteriorSprint) { N::PED::SET_PED_MAX_MOVE_BLEND_RATIO(player, 3.0f); g_prevUnlockIntSprint = true; }
    else if (g_prevUnlockIntSprint) { N::PED::RESET_PED_MAX_MOVE_BLEND_RATIO(player); g_prevUnlockIntSprint = false; }

    if (s.autoSprintRun && !inVeh) {
        float mvX = std::fabs(N::PAD::GET_CONTROL_NORMAL(0, 0x4D8FB4C1u));
        float mvY = std::fabs(N::PAD::GET_CONTROL_NORMAL(0, 0xFDA83190u));
        if (mvX > 0.15f || mvY > 0.15f) { N::PED::SET_PED_MIN_MOVE_BLEND_RATIO(player, 3.0f); g_prevAutoSprint = true; }
        else if (g_prevAutoSprint) { N::PED::RESET_PED_MIN_MOVE_BLEND_RATIO(player); g_prevAutoSprint = false; }
    } else if (g_prevAutoSprint) {
        N::PED::RESET_PED_MIN_MOVE_BLEND_RATIO(player); g_prevAutoSprint = false;
    }

    // Controllable Ragdoll
    if (s.controllableRagdoll && N::PED::IS_PED_RAGDOLL(player)) {
        Vec3 right = vNorm({ fwd.y, -fwd.x, 0.0f, 0.0f });
        Vec3 push{ 0, 0, 0, 0 };
        if (GetAsyncKeyState('W') & 0x8000) push = vAdd(push, fwd);
        if (GetAsyncKeyState('S') & 0x8000) push = vSub(push, fwd);
        if (GetAsyncKeyState('D') & 0x8000) push = vAdd(push, right);
        if (GetAsyncKeyState('A') & 0x8000) push = vSub(push, right);
        if (GetAsyncKeyState(VK_SPACE) & 0x8000) push.z += 1.0f;
        if (vLen(push) > 0.01f) N::ENTITY::APPLY_FORCE_TO_ENTITY(player, 1, vScale(vNorm(push), 1.4f), { 0, 0, 0, 0 });
    }

    // Hold-to-Turbo-Mash QTE Assist & Keep Engine On Exit & Agile Vehicle Entry
    if (s.qteTurboMash) {
        if ((GetAsyncKeyState(VK_SPACE) & 0x8000) || (GetAsyncKeyState('E') & 0x8000)) {
            if (((int)(g_simTime * 30.0f) & 1) == 0) N::PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, 0x8AAA0AD4u, 1.0f);
        }
    }
    if (inVeh) g_lastDrivenKeepEngine = veh;
    else if (s.keepEngineOnExit && g_lastDrivenKeepEngine.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_lastDrivenKeepEngine)) {
        N::VEHICLE::SET_VEHICLE_ENGINE_ON(g_lastDrivenKeepEngine, true, true, false);
        N::VEHICLE::SET_VEHICLE_LIGHTS(g_lastDrivenKeepEngine, 2);
    }
    if (s.agileVehEntry && !inVeh && N::PED::IS_PED_TRYING_TO_ENTER_A_LOCKED_VEHICLE(player)) {
        N::PED::SET_PED_MOVE_RATE_OVERRIDE(player, 1.45f);
    }
    if (s.autoUnlockLockedVeh && N::PED::IS_PED_TRYING_TO_ENTER_A_LOCKED_VEHICLE(player)) {
        for (int i = 0; i < vehN; ++i) {
            Vehicle v(g_vehBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
            if (vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(v, true), pPos)) < 5.0f) {
                N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1);
                if (s.silentBreakIn) N::VEHICLE::SET_VEHICLE_ALARM(v, false);
            }
        }
    }
    if (!s.freeCamEnabled && (s.invisiblePlayer || g_prevInvisiblePlayer)) {
        N::ENTITY::SET_ENTITY_VISIBLE(player, !s.invisiblePlayer);
        g_prevInvisiblePlayer = s.invisiblePlayer;
    }
    if (s.ghostPlayer) { N::ENTITY::SET_ENTITY_ALPHA(player, 102, false); g_prevGhostPlayer = true; }
    else if (g_prevGhostPlayer) { N::ENTITY::RESET_ENTITY_ALPHA(player); g_prevGhostPlayer = false; }
    if (!s.noclip && !s.freeCamEnabled && (s.noCollisionPlayer || g_prevNoCollisionPlayer)) {
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(player, !s.noCollisionPlayer, true);
        g_prevNoCollisionPlayer = s.noCollisionPlayer;
    }
    if (s.everyoneIgnores || g_prevEveryoneIgnores) { N::PLAYER::SET_EVERYONE_IGNORE_PLAYER(player, s.everyoneIgnores); g_prevEveryoneIgnores = s.everyoneIgnores; }
    if (std::fabs(s.healthRegenMult - 1.0f) > 0.01f) N::PLAYER::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(0, s.healthRegenMult);
    if (s.maxHealthBoost > 0) N::PED::SET_PED_MAX_HEALTH(player, s.maxHealthBoost);
    if (s.playerHeightCm >= 100) N::PED::SET_PED_HEIGHT_CM(player, s.playerHeightCm);
    if (std::fabs(s.animMoveSpeed - 1.0f) > 0.01f) N::PED::SET_PED_MOVE_RATE_OVERRIDE(player, s.animMoveSpeed);
    if (std::fabs(s.aiDamageTakenMult - 1.0f) > 0.01f) N::PED::_SET_TOTAL_PED_DAMAGE_FROM_AI(player, s.aiDamageTakenMult);
    if (std::fabs(s.personalTimeScale - 1.0f) > 0.01f) N::PLAYER::SET_PLAYER_TIME_SCALE_OVERRIDE(0, s.personalTimeScale);
    if (s.infFocusVision) N::PLAYER::_MODIFY_INFINITE_TRAIL_VISION(player, 0, true);
    if (s.autoOpenParachute && N::PED::IS_PED_FALLING(player) && N::ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(player) < 60.0f) {
        N::PED::FORCE_PED_TO_OPEN_PARACHUTE(player);
    }
    if (s.noDecalsPlayer) N::ENTITY::SET_ENTITY_NOWEAPONDECALS(player, true);
    if (s.pedGlowEmissive >= 0.0f) N::PED::SET_PED_EMISSIVE_SCALE(player, s.pedGlowEmissive);
    if (s.wetnessHeight > 0.01f) N::PED::SET_PED_WETNESS_HEIGHT(player, s.wetnessHeight);
    if (s.sweatIntensity > 0.01f) N::PED::SET_PED_SWEAT(player, s.sweatIntensity);

    // Smooth Super Run (root-motion move-rate scaling + grounded adhesion — ZERO hopping!)
    if (s.superRun && !inVeh && !s.noclip) {
        N::PED::SET_PED_STAMINA_FULL_FRACTION(player, 1.0f);
        Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(player);
        bool inAir = N::ENTITY::IS_ENTITY_IN_AIR(player);
        if (inAir) ++g_superRunAirGrace;
        else g_superRunAirGrace = 0;

        float hSpd = std::sqrt(vel.x * vel.x + vel.y * vel.y);
        float rawX = featPad.connected ? featPad.lx : N::PAD::GET_CONTROL_NORMAL(0, 0x4D8FB4C1u);
        float rawY = featPad.connected ? featPad.ly : N::PAD::GET_CONTROL_NORMAL(0, 0xFDA83190u);
        float kFwd = 0.0f, kRight = 0.0f;
        if (!g_menuOpen.load()) {
            if (GetAsyncKeyState('W') & 0x8000) kFwd += 1.0f;
            if (GetAsyncKeyState('S') & 0x8000) kFwd -= 1.0f;
            if (GetAsyncKeyState('D') & 0x8000) kRight += 1.0f;
            if (GetAsyncKeyState('A') & 0x8000) kRight -= 1.0f;
            if (featPad.connected) {
                kFwd   += featPad.ly;
                kRight += featPad.lx;
            }
        }
        bool hasKeyDir = (std::fabs(kFwd) > 0.12f || std::fabs(kRight) > 0.12f);
        bool hasStick  = (std::fabs(rawX) > 0.12f || std::fabs(rawY) > 0.12f);
        bool moving    = hasKeyDir || hasStick || (hSpd > 0.45f && !inAir);

        if (moving && g_superRunAirGrace <= 4) {
            float targetRate = std::clamp(1.25f + (s.superRunSpeed - 8.0f) * 0.075f, 1.35f, 3.20f);
            float ramp = std::min(1.0f, ft * 9.0f);
            g_superRunRate += (targetRate - g_superRunRate) * ramp;
            N::PED::SET_PED_MOVE_RATE_OVERRIDE(player, g_superRunRate);
            g_prevSuperRunMoveRate = true;

            // Smooth velocity assist above 16 m/s (preserves vel.z so you NEVER hop or glue to slopes!)
            if (s.superRunSpeed > 16.0f && !inAir && hasKeyDir) {
                Vec3 camH = vNorm({ fwd.x, fwd.y, 0.0f, 0.0f });
                Vec3 camR = { camH.y, -camH.x, 0.0f, 0.0f };
                Vec3 wishDir = vNorm({ camH.x * kFwd + camR.x * kRight, camH.y * kFwd + camR.y * kRight, 0.0f, 0.0f });
                float targetSpd = std::min(s.superRunSpeed, 38.0f);
                N::ENTITY::SET_ENTITY_VELOCITY(player, {
                    vel.x + (wishDir.x * targetSpd - vel.x) * std::min(1.0f, ft * 8.0f),
                    vel.y + (wishDir.y * targetSpd - vel.y) * std::min(1.0f, ft * 8.0f),
                    std::min(vel.z, 0.0f),
                    0.0f
                });
            }
        } else {
            g_superRunRate += (1.0f - g_superRunRate) * std::min(1.0f, ft * 14.0f);
            if (g_prevSuperRunMoveRate && g_superRunRate <= 1.03f) {
                N::PED::RESET_PED_MOVE_RATE_OVERRIDE(player);
                g_superRunRate = 1.0f;
                g_prevSuperRunMoveRate = false;
            } else if (g_prevSuperRunMoveRate) {
                N::PED::SET_PED_MOVE_RATE_OVERRIDE(player, g_superRunRate);
            }
        }
    } else if (g_prevSuperRunMoveRate) {
        if (!arthur::isMorphedAsHorse()) N::PED::RESET_PED_MOVE_RATE_OVERRIDE(player);
        g_superRunRate = 1.0f;
        g_prevSuperRunMoveRate = false;
        g_superRunAirGrace = 0;
    }

    // Smooth Super Jump (works BOTH from idle standstill AND while walking/running, keyboard & controller!)
    if (s.superJumpMult > 1.05f && !inVeh && !s.noclip) {
        bool inAir = N::ENTITY::IS_ENTITY_IN_AIR(player);
        Vec3 vel = N::ENTITY::GET_ENTITY_VELOCITY(player);
        bool jumpKeyNow = !g_menuOpen.load() && (
            ((GetAsyncKeyState(VK_SPACE) & 0x8000) != 0) ||
            N::PAD::IS_CONTROL_JUST_PRESSED(0, 0xD9D0E1C0u) ||
            N::PAD::IS_CONTROL_JUST_PRESSED(0, 0xCEFD9220u));
        bool jumpJustPressed = (jumpKeyNow && !g_prevJumpKey);
        g_prevJumpKey = jumpKeyNow;

        if (jumpJustPressed && !g_superJumpApplied) {
            g_superJumpArmedTicks = 42; // ~0.7s window for idle standing-jump wind-up animation
        }
        if (g_superJumpArmedTicks > 0) --g_superJumpArmedTicks;

        if (!inAir && g_superJumpApplied && g_superJumpHoldTicks == 0) {
            if (vel.z <= 0.6f) {
                if (++g_superJumpGroundTicks >= 4) {
                    if (!s.noRagdoll) N::PED::SET_PED_CAN_RAGDOLL(player, true);
                    g_superJumpApplied = false;
                    g_superJumpGlideTicks = 0;
                    g_superJumpTargetVz = 0.0f;
                }
            }
        } else {
            g_superJumpGroundTicks = 0;
        }

        // Catch standing idle jump on the first upward vel.z pop EVEN before IS_ENTITY_IN_AIR flips true!
        const bool idleTakeoffPop = (vel.z > 0.50f && (vel.z - g_prevPlayerVelZ) > 0.25f);
        const bool armedTakeoff   = (g_superJumpArmedTicks > 0 && (inAir || (vel.z > 0.20f && vel.z > g_prevPlayerVelZ + 0.06f)));
        const bool airTakeoff     = (inAir && vel.z > 0.30f);
        const bool takeoffNow     = !g_superJumpApplied && (airTakeoff || idleTakeoffPop || armedTakeoff);

        if (takeoffNow) {
            g_superJumpApplied = true;
            g_superJumpArmedTicks = 0;
            g_superJumpHoldTicks = 7;  // Re-enforce if GTA VI's idle-jump anim overwrites vel.z on ticks 1..7!
            g_superJumpGlideTicks = 8;
            float mult = std::clamp(s.superJumpMult, 1.0f, 10.0f);
            g_superJumpTargetVz = std::sqrt(mult * 19.62f) * 1.18f;
            float hSpd = std::sqrt(vel.x * vel.x + vel.y * vel.y);
            float horizBoost = (hSpd > 0.4f) ? (1.0f + (mult - 1.0f) * 0.20f) : 1.0f;
            N::ENTITY::SET_ENTITY_VELOCITY(player, { vel.x * horizBoost, vel.y * horizBoost, g_superJumpTargetVz, 0.0f });
        } else if (g_superJumpApplied && g_superJumpHoldTicks > 0) {
            --g_superJumpHoldTicks;
            // Standing idle jump animation often clamps vel.z back down for 2-5 frames — re-apply smoothly!
            if (vel.z < g_superJumpTargetVz * 0.78f && vel.z > -1.0f) {
                N::ENTITY::SET_ENTITY_VELOCITY(player, { vel.x, vel.y, g_superJumpTargetVz, 0.0f });
            }
        } else if (g_superJumpApplied && g_superJumpGlideTicks > 0 && vel.z > 0.4f) {
            --g_superJumpGlideTicks;
            N::ENTITY::APPLY_FORCE_TO_ENTITY(player, 1, { 0.0f, 0.0f, 0.12f * (s.superJumpMult - 1.0f), 0.0f }, { 0, 0, 0, 0 });
        }
        if (g_superJumpApplied && !s.noRagdoll) {
            N::PED::SET_PED_CAN_RAGDOLL(player, false);
        }
        g_prevPlayerVelZ = vel.z;
    } else {
        g_superJumpApplied = false;
        g_superJumpGroundTicks = 0;
        g_superJumpGlideTicks = 0;
        g_superJumpArmedTicks = 0;
        g_superJumpHoldTicks = 0;
        g_superJumpTargetVz = 0.0f;
        g_prevPlayerVelZ = 0.0f;
        g_prevJumpKey = false;
    }
    if (s.superSwim && N::PED::IS_PED_SWIMMING(player)) {
        N::ENTITY::SET_ENTITY_VELOCITY(player, vScale(fwd, 14.0f));
    }
    if (s.walkOnWater && !inVeh) {
        float wz = 0.0f;
        if (N::WEATHER::GET_WATER_HEIGHT(pPos, &wz) &&
            wz > -20.0f && wz < 45.0f &&
            pPos.z < wz + 0.85f && pPos.z > wz - 2.5f)
        {
            Vec3 wv = N::ENTITY::GET_ENTITY_VELOCITY(player);
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(player, { pPos.x, pPos.y, wz + 0.88f, 0 }, true, false, false, 0);
            if (wv.z < 0.0f) N::ENTITY::SET_ENTITY_VELOCITY(player, { wv.x, wv.y, 0.0f, 0.0f });
        }
    }
    if (g_meleeBlastCooldown > 0) --g_meleeBlastCooldown;
    if ((s.superPunch || s.explosiveMelee) && !inVeh) {
        bool inMelee = N::PED::IS_PED_IN_MELEE_COMBAT(player);
        bool performingMelee = (g_meleeWindowTicks > 0) || N::PED::IS_PED_PERFORMING_MELEE_ACTION(player, -1, 0);
        Vec3 pf = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(player);
        Vec3 launchDir = vNorm({ pf.x * 0.72f + fwd.x * 0.28f, pf.y * 0.72f + fwd.y * 0.28f, 0.0f, 0.0f });

        // 1) NPCs via melee target + damaged-by-player fallback
        if (inMelee || performingMelee) {
            Ped mt = N::PED::GET_MELEE_TARGET_FOR_PED(player);
            if (mt.valid() && N::ENTITY::DOES_ENTITY_EXIST(mt) && N::ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(mt, player)) {
                if (s.superPunch) { N::PED::SET_PED_TO_RAGDOLL(mt, 2000, 3500); N::ENTITY::SET_ENTITY_VELOCITY(mt, vAdd(vScale(launchDir, 34.f), { 0, 0, 13.f, 0 })); }
                if (s.explosiveMelee) N::WORLD::ADD_OWNED_EXPLOSION(player, N::ENTITY::GET_ENTITY_COORDS(mt, true), 0, 0.8f, true, false, 0.3f);
                N::ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(mt);
            }
        }

        // 2) Vehicles & unanchored props punched or kicked (works WITHOUT IS_PED_IN_MELEE_COMBAT!)
        if (performingMelee) {
            bool blastedNonPed = false;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (!v.valid() || v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, true);
                Vec3 diff = vSub(vp, pPos);
                float dist = vLen(diff);
                if (dist > 6.2f) continue;
                bool dmgByMe = N::ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(v, player);
                Vec3 toEnt = vNorm({ diff.x, diff.y, 0.0f, 0.0f });
                float dotFwd = toEnt.x * pf.x + toEnt.y * pf.y;
                if (dmgByMe || (g_meleeBlastCooldown == 0 && ((dist < 5.0f && dotFwd > 0.15f) || dist < 3.1f))) {
                    if (s.superPunch) {
                        N::WORLD::ACTIVATE_PHYSICS(v);
                        N::VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, true);
                        N::VEHICLE::SET_VEHICLE_CAN_BREAK(v, true);
                        N::VEHICLE::SET_VEHICLE_ACT_AS_IF_HIGH_SPEED_FOR_FRAG_SMASHING(v, true);
                        // Super-stomp total vehicle crunch: shatter glass, rip doors/hood, burst tyres, crush engine!
                        for (int w = 0; w < 6; ++w) N::VEHICLE::SMASH_VEHICLE_WINDOW(v, w);
                        N::ENTITY::BREAK_ENTITY_GLASS(v, vp, 8.0f, { launchDir.x * 10.0f, launchDir.y * 10.0f, 6.0f, 0.0f }, 0, true);
                        for (int d = 0; d < 6; ++d) {
                            N::VEHICLE::SET_DOOR_ALLOWED_TO_BE_BROKEN_OFF(v, d, true);
                            N::VEHICLE::SET_VEHICLE_DOOR_BROKEN(v, d, false);
                        }
                        for (int t = 0; t < 4; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.0f);
                        float eh = N::VEHICLE::GET_VEHICLE_ENGINE_HEALTH(v);
                        N::VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, std::max(0.05f, eh - 0.50f));
                        N::VEHICLE::START_VEHICLE_ALARM(v);
                        // Massive super-punch launch (force + velocity + spin + punchy cam shake!)
                        N::ENTITY::APPLY_FORCE_TO_ENTITY(v, 1, { launchDir.x * 45.0f, launchDir.y * 45.0f, 18.0f, 0.0f }, { 0.0f, 0.0f, 0.35f, 0.0f });
                        N::ENTITY::SET_ENTITY_VELOCITY(v, { launchDir.x * 40.0f, launchDir.y * 40.0f, 16.5f, 0.0f });
                        N::ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, { 4.2f, 5.4f, 6.2f, 0.0f });
                        N::CAMERA::SHAKE_GAMEPLAY_CAM(joaat("SMALL_EXPLOSION_SHAKE"), 0.55f);
                    }
                    if (s.explosiveMelee) {
                        N::WORLD::ADD_OWNED_EXPLOSION(player, vp, 0, 1.0f, true, false, 0.45f);
                    }
                    N::ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(v);
                    blastedNonPed = true;
                }
            }
            for (int i = 0; i < objN; ++i) {
                Object o(g_objBuf[i]);
                if (!o.valid() || !N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                Vec3 op = N::ENTITY::GET_ENTITY_COORDS(o, false);
                Vec3 diff = vSub(op, pPos);
                float dist = vLen(diff);
                if (dist > 4.6f) continue;
                bool dmgByMe = N::ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(o, player);
                Vec3 toEnt = vNorm({ diff.x, diff.y, 0.0f, 0.0f });
                float dotFwd = toEnt.x * pf.x + toEnt.y * pf.y;
                if (dmgByMe || (g_meleeBlastCooldown == 0 && ((dist < 3.6f && dotFwd > 0.25f) || dist < 2.2f))) {
                    if (s.superPunch) {
                        N::ENTITY::SET_ENTITY_DYNAMIC(o, true);
                        N::WORLD::ACTIVATE_PHYSICS(o);
                        N::ENTITY::BREAK_ALL_OBJECT_FRAGMENT_BONES(o);
                        N::ENTITY::APPLY_FORCE_TO_ENTITY(o, 1, { launchDir.x * 38.0f, launchDir.y * 38.0f, 15.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 0.0f });
                        N::ENTITY::SET_ENTITY_VELOCITY(o, { launchDir.x * 36.0f, launchDir.y * 36.0f, 14.5f, 0.0f });
                    }
                    if (s.explosiveMelee) {
                        N::WORLD::ADD_OWNED_EXPLOSION(player, op, 0, 0.7f, true, false, 0.25f);
                    }
                    N::ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(o);
                    blastedNonPed = true;
                }
            }
            if (blastedNonPed) g_meleeBlastCooldown = 16;
        }
    }

    // Wanted, Law & Factions
    if (s.neverWanted) {
        shades::engine::rage::setWantedLevel(shades::engine::rage::getLocalPlayerPed(), 0);
        N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
    }
    if (s.antiArrest && N::PLAYER::IS_PLAYER_BEING_ARRESTED(player, false)) N::PLAYER::RESET_PLAYER_ARREST_STATE(player);
    if (s.disablePoliceDispatch != g_prevDisablePolice) { N::WORLD::SET_POLICE_DISPATCH_DISABLED(s.disablePoliceDispatch); g_prevDisablePolice = s.disablePoliceDispatch; }
    if (s.disableLawEscalation != g_prevDisableLawEsc) { N::PLAYER::_SET_LAW_INCIDENT_RESPONSE_DISABLED(s.disableLawEscalation); g_prevDisableLawEsc = s.disableLawEscalation; }
    if (s.noCrimeReports) N::WORLD::SUPPRESS_CRIME_REPORTS_THIS_FRAME();
    if (s.offDutyCops) {
        N::PLAYER::SET_RELATIONSHIP_GROUP_AFFECTS_WANTED_LEVEL(0x6F0783F5u, false);
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(0, 0xA49E591Cu, 0x6F0783F5u);
        N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(0, 0x6F0783F5u, 0xA49E591Cu);
        g_prevOffDutyCops = true;
    } else if (g_prevOffDutyCops) {
        N::PLAYER::SET_RELATIONSHIP_GROUP_AFFECTS_WANTED_LEVEL(0x6F0783F5u, true);
        g_prevOffDutyCops = false;
    }
    if (s.factionDisguiseIdx != g_prevFactionIdx) {
        constexpr int fn = (int)(sizeof(data::kFactions) / sizeof(data::kFactions[0]));
        int idx = std::clamp(s.factionDisguiseIdx, 0, fn - 1);
        N::PED::SET_PED_RELATIONSHIP_GROUP_HASH(player, data::kFactions[idx].hash);
        g_prevFactionIdx = idx;
    }
    if (s.friendlyGangs) {
        Hash pg = N::PED::GET_PED_RELATIONSHIP_GROUP_HASH(player);
        for (uint32_t gh : data::kGangGroupHashes) {
            N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(1, gh, pg);
            N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(1, pg, gh);
        }
        g_prevFriendlyGangs = true;
    } else if (g_prevFriendlyGangs) {
        Hash pg = N::PED::GET_PED_RELATIONSHIP_GROUP_HASH(player);
        for (uint32_t gh : data::kGangGroupHashes) N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(3, gh, pg);
        g_prevFriendlyGangs = false;
    }
    if (s.gangWars) {
        constexpr int gn = (int)(sizeof(data::kGangGroupHashes) / sizeof(data::kGangGroupHashes[0]));
        for (int a = 0; a < gn; ++a)
            for (int b = a + 1; b < gn; ++b) {
                N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, data::kGangGroupHashes[a], data::kGangGroupHashes[b]);
                N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(5, data::kGangGroupHashes[b], data::kGangGroupHashes[a]);
            }
        g_prevGangWars = true;
    } else if (g_prevGangWars) {
        constexpr int gn = (int)(sizeof(data::kGangGroupHashes) / sizeof(data::kGangGroupHashes[0]));
        for (int a = 0; a < gn; ++a)
            for (int b = a + 1; b < gn; ++b)
                N::PED::SET_RELATIONSHIP_BETWEEN_GROUPS(3, data::kGangGroupHashes[a], data::kGangGroupHashes[b]);
        g_prevGangWars = false;
    }
    if (s.maxWantedCap != g_prevMaxWantedCap) {
        shades::engine::rage::setMaxWantedLevel(s.maxWantedCap);
        N::PLAYER::SET_MAX_WANTED_LEVEL(s.maxWantedCap);
        g_prevMaxWantedCap = s.maxWantedCap;
    }
    if (s.wantedLevel != g_prevWantedLevel) {
        if (s.wantedLevel > s.maxWantedCap) {
            shades::engine::rage::setMaxWantedLevel(s.wantedLevel);
            N::PLAYER::SET_MAX_WANTED_LEVEL(s.wantedLevel);
            g_prevMaxWantedCap = s.wantedLevel;
        }
        shades::engine::rage::setWantedLevel(shades::engine::rage::getLocalPlayerPed(), s.wantedLevel);
        if (s.wantedLevel == 0) N::PLAYER::CLEAR_PLAYER_WANTED_LEVEL(player);
        g_prevWantedLevel = s.wantedLevel;
    }
    if (s.wantedDifficulty >= 0.0f) N::PLAYER::SET_WANTED_LEVEL_DIFFICULTY(player, s.wantedDifficulty);
    if (s.stormtrooperAi) N::PED::SET_ACCURACY_AGAINST_LOCAL_PLAYER_MODIFIER(player, 0.05f);

    // Actions, Armour & QOL
    if (s.drunkWalk || g_prevDrunkWalk) { N::PED::SET_PED_DRUNKNESS(player, s.drunkWalk ? 1 : 0, s.drunkWalk ? 1.0f : 0.0f); g_prevDrunkWalk = s.drunkWalk; }
    if (s.injuredLimp || g_prevInjuredLimp) { N::PED::FAKE_SET_PED_LOCO_INJURED(player, s.injuredLimp, 1.0f); g_prevInjuredLimp = s.injuredLimp; }
    if (s.combatActionStance || g_prevCombatAction) { N::PED::SET_PED_USING_ACTION_MODE(player, s.combatActionStance, -1); g_prevCombatAction = s.combatActionStance; }
    if (s.inf6SlotArmour) {
        for (int sl = 0; sl < 6; ++sl) {
            float mx = N::PED::GET_PED_MAX_ARMOUR_IN_SLOT(player, sl);
            if (mx > 0.0f) N::PED::SET_PED_ARMOUR_IN_SLOT(player, mx, sl);
        }
    }
    {
        static constexpr float kDefScale[4] = { 1.0f, 0.5f, 0.15f, 2.5f };
        float dm = kDefScale[std::clamp(s.defenseTierIdx, 0, 3)];
        if (s.defenseTierIdx != 0) for (int dt = 0; dt < 19; ++dt) N::PLAYER::_SET_PLAYER_DEFENSE_TYPE_MODIFIER(0, dt, dm);
    }
    if (s.upperBodyOnly || g_prevUpperBodyOnly) { N::PED::SET_PED_UPPER_BODY_DAMAGE_ONLY(player, s.upperBodyOnly); g_prevUpperBodyOnly = s.upperBodyOnly; }
    if (s.infWaterEndurance) N::PED::SET_PED_MAX_TIME_IN_WATER(player, 99999.0f);
    if (s.noDownedWrithing) { N::PED::DISABLE_PED_INJURED_ON_GROUND_BEHAVIOUR(player); N::PED::SET_PED_CAN_BE_TARGETED_WHEN_INJURED(player, false); }
    if (s.antiGrapple && N::PED::GET_PED_IS_BEING_GRAPPLED(player)) {
        Ped g = N::PED::_GET_PED_GRAPPLER(player);
        if (g.valid()) N::PED::SET_PED_TO_RAGDOLL(g, 1500, 2500);
        N::PED::CLEAR_PED_TASKS_IMMEDIATELY(player);
    }
    if (s.antiCarjack && N::PED::IS_PED_BEING_JACKED(player)) {
        Ped j = N::PED::GET_PEDS_JACKER(player);
        if (j.valid()) N::PED::SET_PED_TO_RAGDOLL(j, 2000, 3000);
    }
    if (s.handsFreeAutoWalk && !inVeh) N::PLAYER::SIMULATE_PLAYER_INPUT_GAIT(0, 2.0f, 150, 0.0f, false, false);
    if (s.capsuleModeIdx == 1) N::PED::SET_PED_CAPSULE(player, 0.18f, true);
    else if (s.capsuleModeIdx == 2) N::PED::SET_PED_CAPSULE(player, 1.35f, true);
    if (s.stiffNoIk || g_prevStiffNoIk) { N::PED::_INVERSE_KINEMATICS_SET_DISABLED_FOR_PED(player, 0, s.stiffNoIk); g_prevStiffNoIk = s.stiffNoIk; }
    if (s.spotlessClean || g_prevSpotlessClean) { N::PED::SET_ENABLE_PED_ENVEFF_SCALE(player, !s.spotlessClean); g_prevSpotlessClean = s.spotlessClean; }
    if (s.ignoreAutoDoors || g_prevIgnoreAutoDoors) { N::PED::SET_PED_IS_IGNORED_BY_AUTO_OPEN_DOORS(player, s.ignoreAutoDoors); g_prevIgnoreAutoDoors = s.ignoreAutoDoors; }
    if (s.disableVibration) N::PAD::STOP_CONTROL_SHAKE(0);

    // Partner & Bodyguard Maintenance
    if (s.partnerGodMode || s.partnerInfAmmo || s.partnerOverdrive) {
        Ped part = N::PLAYER::VI_GET_SECONDARY_PLAYER_PED();
        if (part.valid() && N::ENTITY::DOES_ENTITY_EXIST(part)) {
            if (s.partnerGodMode) { N::ENTITY::SET_ENTITY_INVINCIBLE(part, true); N::PED::_SET_HEALTH_RECHARGE_MULTIPLIER(part, 10.0f); }
            if (s.partnerInfAmmo) { N::WEAPON::SET_PED_INFINITE_AMMO_ALL(part, true); N::WEAPON::SET_PED_INFINITE_AMMO_CLIP(part, true); }
            if (s.partnerOverdrive) { N::PED::SET_PED_ACCURACY(part, 100); N::PED::SET_PED_CAN_RAGDOLL(part, false); N::PED::_SET_PED_HEADSHOT_DAMAGE_MULTIPLIER(part, 0.0f); }
        }
    }
    if (!g_bodyguards.empty()) {
        Guid grp = N::PED::GET_PED_GROUP_INDEX(player);
        if (grp.valid()) N::PED::SET_GROUP_FORMATION(grp, s.squadFormationIdx);
        for (Ped bg : g_bodyguards) {
            if (!N::ENTITY::DOES_ENTITY_EXIST(bg)) continue;
            N::ENTITY::SET_ENTITY_INVINCIBLE(bg, s.bodyguardGodMode);
            N::ENTITY::SET_ENTITY_IS_TARGET_PRIORITY(bg, s.bodyguardAggroDecoy);
        }
    }

    // ---- 2. TELEPORT / NOCLIP / FREEZE (KB + Full XInput Controller) ----
    if (s.noclip && !s.sceneStudioCam) {
        N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, true);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(moveEnt, false, false);
        const bool padFly = featPad.connected && !g_menuOpen.load();
        const bool boost  = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) ||
                            (padFly && (featPad.held(shades::engine::gamepad::kLeftThumb) || featPad.held(shades::engine::gamepad::kBtnA)));
        const bool slow   = ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0) ||
                            (padFly && featPad.held(shades::engine::gamepad::kLeftShoulder));
        float spd = s.noclipSpeed * (boost ? 3.0f : (slow ? 0.30f : 1.0f));
        Vec3 right = vNorm({ fwd.y, -fwd.x, 0.0f, 0.0f });
        float mFwd = 0.0f, mRight = 0.0f, mUp = 0.0f;
        if (GetAsyncKeyState('W') & 0x8000) mFwd += 1.0f;
        if (GetAsyncKeyState('S') & 0x8000) mFwd -= 1.0f;
        if (GetAsyncKeyState('D') & 0x8000) mRight += 1.0f;
        if (GetAsyncKeyState('A') & 0x8000) mRight -= 1.0f;
        if (GetAsyncKeyState(VK_SPACE) & 0x8000)   mUp += 1.0f;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) mUp -= 1.0f;
        if (padFly) {
            mFwd   += featPad.ly;
            mRight += featPad.lx;
            mUp    += (featPad.rt - featPad.lt);
        }
        mFwd   = std::clamp(mFwd,   -1.0f, 1.0f);
        mRight = std::clamp(mRight, -1.0f, 1.0f);
        mUp    = std::clamp(mUp,    -1.0f, 1.0f);
        Vec3 delta{
            fwd.x * mFwd + right.x * mRight,
            fwd.y * mFwd + right.y * mRight,
            fwd.z * mFwd + mUp,
            0.0f
        };
        if (vLen(delta) > 0.01f) {
            Vec3 cur = N::ENTITY::GET_ENTITY_COORDS(moveEnt, true);
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(moveEnt, vAdd(cur, vScale(delta, spd * ft)), true, false, false, 0);
        }
    } else if (g_prevNoclip) {
        N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, false);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(moveEnt, true, true);
        if (s.noclipGroundSnap) safeTeleportEntity(moveEnt, N::ENTITY::GET_ENTITY_COORDS(moveEnt, true), true);
    }
    g_prevNoclip = (s.noclip && !s.sceneStudioCam);

    if (s.freezePos || g_prevFreeze) { N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, s.freezePos); g_prevFreeze = s.freezePos; }
    if (s.zeroPlayerGravity && !inVeh && !s.noclip) {
        // Pure velocity buoyancy (avoids faulting PED::SET_PED_GRAVITY 0x495269F5600BB849)
        Vec3 zv = N::ENTITY::GET_ENTITY_VELOCITY(player);
        float nz = std::clamp(zv.z + 0.34f, -0.35f, 2.2f);
        N::ENTITY::SET_ENTITY_VELOCITY(player, { zv.x, zv.y, nz, 0.0f });
        g_prevZeroG = true;
    } else if (g_prevZeroG) {
        g_prevZeroG = false;
    }
    if (s.lockInteriorRoom) {
        int iid = N::INTERIOR::GET_INTERIOR_FROM_ENTITY(player);
        if (N::INTERIOR::IS_VALID_INTERIOR(iid)) N::INTERIOR::RETAIN_ENTITY_IN_INTERIOR(player, iid);
    }
    if (s.pauseMapZoomLock != g_prevPauseMapZoom) { N::MAP::_SET_PAUSEMAP_ZOOM_LOCK(s.pauseMapZoomLock); g_prevPauseMapZoom = s.pauseMapZoomLock; }

    // ---- 3. WEAPONS, SPECIAL GUNS, GRAVITY GUN & AIM ASSIST ----
    if (s.noReload || g_prevNoReload) {
        if (localPedPtr) shades::engine::rage::wepSetInfClip(localPedPtr, s.noReload);
        N::WEAPON::SET_PED_INFINITE_AMMO_CLIP(player, s.noReload);
        g_prevNoReload = s.noReload;
    }
    if (s.infAllAmmo || g_prevInfAllAmmo) {
        if (localPedPtr) shades::engine::rage::wepSetInfAmmo(localPedPtr, s.infAllAmmo);
        N::WEAPON::SET_PED_INFINITE_AMMO_ALL(player, s.infAllAmmo);
        g_prevInfAllAmmo = s.infAllAmmo;
    }
    Hash curWep = 0;
    const bool needCurWep = (!s.wpnOneHitKill && !s.wpnNonLethal && std::fabs(s.weaponDamageMult - 1.0f) > 0.01f) ||
                            (s.specialGunIdx > 0) || (s.fireRateMult > 1.05f);
    if (needCurWep && N::WEAPON::GET_CURRENT_PED_WEAPON(player, &curWep) && curWep != 0) {
        if (!s.wpnOneHitKill && !s.wpnNonLethal && std::fabs(s.weaponDamageMult - 1.0f) > 0.01f)
            N::WEAPON::SET_PED_WEAPON_DAMAGE_MODIFIER(player, curWep, s.weaponDamageMult);
    }
    if (s.accuracyFloor > 0.01f) N::PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(0, s.accuracyFloor);
    if (s.hideHeldWeapon || g_prevHideHeldWeapon) { N::WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(player, !s.hideHeldWeapon); g_prevHideHeldWeapon = s.hideHeldWeapon; }
    if (s.flashlightAlwaysOn) {
        Object wo = N::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX(player, 0);
        if (wo.valid()) N::WEAPON::SET_CUTSCENES_WEAPON_FLASHLIGHT_ON_THIS_FRAME(wo, true);
    }
    if (std::fabs(s.bulletImpactVfxScale - 1.0f) > 0.01f) N::GRAPHICS::SET_PARTICLE_FX_BULLET_IMPACT_SCALE(s.bulletImpactVfxScale);
    if (s.autoExtinguishFire) N::WORLD::STOP_FIRE_IN_RANGE(pPos, 10.0f);
    if (g_prevTargetingMode >= 0 && s.gameTargetingModeIdx != g_prevTargetingMode) {
        N::PLAYER::SET_PLAYER_TARGETING_MODE(s.gameTargetingModeIdx, false);
    }
    g_prevTargetingMode = s.gameTargetingModeIdx;

    const bool needAimState = s.adsBulletTime || s.gravityGun || s.aimAssistAds || (s.fireRateMult > 1.05f);
    const bool needShootState = (s.specialGunIdx > 0) || s.gravityGun || (s.fireRateMult > 1.05f);
    bool isAiming = needAimState ? N::PLAYER::IS_PLAYER_FREE_AIMING(0) : false;
    bool isShooting = needShootState ? N::PED::IS_PED_SHOOTING(player) : false;

    // Fire Rate Amplifier (1.5x - 5.0x): boosts weapon cycle speed + fires real amplified bonus rounds along aim!
    if (s.fireRateMult > 1.05f && curWep != 0 && !N::WEAPON::IS_WEAPON_MELEE_WEAPON(curWep)) {
        const bool holdingTrigger = isShooting ||
            (isAiming && (((GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0) || (N::PAD::GET_CONTROL_NORMAL(0, 0x07CE1E61u) > 0.35f)));
        if (holdingTrigger) {
            N::PED::SET_PED_MOVE_RATE_OVERRIDE(player, std::clamp(s.fireRateMult, 1.0f, 3.0f));
            g_prevFireRateMoveRate = true;
            int cadence = std::max(1, static_cast<int>(std::round(6.0f / s.fireRateMult)));
            if (++g_fireRateTick >= cadence) {
                g_fireRateTick = 0;
                Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
                Vec3 hitP{}; Entity hitE{};
                raycastFromCam(moveEnt, 150.0f, hitP, hitE);
                Vec3 startP = vAdd(pPos, vAdd(vScale(fwd, 0.9f), Vec3{ 0.0f, 0.0f, 0.55f, 0.0f }));
                if (vLen(vSub(hitP, startP)) < 2.0f) hitP = vAdd(camPos, vScale(fwd, 90.0f));
                int extraRounds = (s.fireRateMult >= 4.0f) ? 2 : 1;
                for (int r = 0; r < extraRounds; ++r) {
                    float jitter = (r == 0) ? 0.0f : 0.12f;
                    Vec3 aimPt{ hitP.x + jitter, hitP.y - jitter, hitP.z + jitter * 0.5f, 0.0f };
                    N::WEAPON::SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
                        startP, aimPt, 45, true, curWep, player, true, 240.0f, false, player, veh);
                }
            }
        } else {
            g_fireRateTick = 0;
            if (g_prevFireRateMoveRate && !g_prevSuperRunMoveRate) {
                if (!arthur::isMorphedAsHorse()) N::PED::RESET_PED_MOVE_RATE_OVERRIDE(player);
                g_prevFireRateMoveRate = false;
            }
        }
    } else if (g_prevFireRateMoveRate) {
        if (!g_prevSuperRunMoveRate) N::PED::RESET_PED_MOVE_RATE_OVERRIDE(player);
        g_prevFireRateMoveRate = false;
        g_fireRateTick = 0;
    }
    float desiredTs = (s.adsBulletTime && isAiming) ? 0.30f : s.worldTimeScale;
    if (std::fabs(desiredTs - g_prevWorldTimeScale) > 0.01f || std::fabs(desiredTs - 1.0f) > 0.01f) {
        N::WORLD::SET_TIME_SCALE(desiredTs);
        g_prevWorldTimeScale = desiredTs;
    }

    // Active Trophy System & Return-to-Sender Projectile Shield
    if (s.trophySystem || s.returnToSenderShield) {
        static constexpr uint32_t kProjTypes[] = { 0xB1CA77B1u, 0x93E220BDu, 0x2C3731D9u, 0xA284510Bu, 0x63AB0442u };
        for (uint32_t pt : kProjTypes) {
            if (s.returnToSenderShield) {
                Entity proj{}; float pp4[4]{};
                if (N::WEAPON::GET_PROJECTILE_OF_PROJECTILE_TYPE_WITHIN_DISTANCE(player, pt, 16.0f, pp4, &proj, false, false) && proj.valid()) {
                    Vec3 pp{ pp4[0], pp4[1], pp4[2], 0.0f };
                    Vec3 away = vAdd(pp, vScale(vNorm(vSub(pp, pPos)), 22.0f));
                    N::WORLD::ADD_OWNED_EXPLOSION(player, away, 0, 1.0f, true, false, 0.2f);
                    N::WEAPON::REMOVE_ALL_PROJECTILES_OF_TYPE(pt, false);
                }
            }
            if (s.trophySystem) N::WEAPON::REMOVE_ALL_PROJECTILES_OF_TYPE(pt, false);
        }
    }

    // All 21 Special Guns on Shoot (100% NodMenu Parity + Radian Camera & ScriptCtx PTFX!)
    if (s.specialGunIdx == 5) {
        // Pre-stream core explosion VFX asset (0x4F527C3C) used by all 6 Custom-VFX Blasts
        if (!shades::xnat::hasNamedPtfxAssetLoaded(0x4F527C3Cu)) {
            shades::xnat::requestNamedPtfxAsset(0x4F527C3Cu);
        }
    }
    if (g_specialGunCooldown > 0) --g_specialGunCooldown;
    if (s.specialGunIdx > 0 && isShooting && g_specialGunCooldown == 0) {
        g_specialGunCooldown = 3;
        Vec3 hitP{}; Entity hitE{};
        bool hit = raycastFromCam(moveEnt, 160.0f, hitP, hitE);
        // Prefer directly aimed entity if raycast missed a narrow or moving target
        Entity aimed{};
        if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) &&
            aimed.valid() && aimed != player && aimed != veh && N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
            if (!hitE.valid() || hitE == player || hitE == veh) {
                hitE = aimed;
                hitP = N::ENTITY::GET_ENTITY_COORDS(aimed, true);
                hit = true;
            }
        }
        switch (s.specialGunIdx) {
            case 1: // Airstrike Gun (RPG Rain)
                for (int k = 0; k < 5; ++k) {
                    float ox = (k - 2) * 3.5f;
                    N::WORLD::ADD_OWNED_EXPLOSION(player, { hitP.x + ox, hitP.y + ((k & 1) ? 3.0f : -3.0f), hitP.z, 0 }, 38, 1.0f, true, false, 0.35f);
                }
                break;
            case 2: // Car Slingshot Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_VEHICLE(hitE)) {
                    N::ENTITY::SET_ENTITY_VELOCITY(hitE, vAdd(vScale(fwd, 75.0f), { 0, 0, 18.0f, 0 }));
                }
                break;
            case 3: // Crimson Execution Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_PED(hitE)) {
                    N::GRAPHICS::_ADD_BLOOD_POOLS_FOR_PED_WITH_PARAMS(hitE, 2.5f, 1.8f, 1.0f, 0);
                    N::PED::EXPLODE_PED_HEAD(hitE, curWep);
                    N::PED::_FORCE_PED_DEATH(hitE, player, curWep);
                }
                break;
            case 4: // Custom Explosion Type Gun
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, currentExplosionTypeId(s), 1.0f, true, false, 0.45f);
                break;
            case 5: { // Custom-VFX Blast Gun
                constexpr int vn = (int)(sizeof(data::kCustomVfxBlasts) / sizeof(data::kCustomVfxBlasts[0]));
                const auto& vf = data::kCustomVfxBlasts[std::clamp(s.customVfxBlastIdx, 0, vn - 1)];
                shades::engine::ScriptCtxGuard ctx;
                N::WORLD::ADD_EXPLOSION_WITH_USER_VFX(hitP, vf.expType, vf.vfxHash, 1.0f, true, false, 0.35f);
                if (ctx.active() && shades::xnat::hasNamedPtfxAssetLoaded(0x4F527C3Cu)) {
                    shades::xnat::useParticleFxAsset(0x4F527C3Cu);
                    shades::xnat::startParticleFxNonLoopedAtCoord(vf.vfxHash, hitP, Vec3{ 0, 0, 0 }, 1.25f);
                }
            } break;
            case 6: // Demolition Shatter & Scorch Gun
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 25, 1.2f, true, false, 0.5f);
                if (hit && hitE.valid()) {
                    if (N::ENTITY::IS_ENTITY_AN_OBJECT(hitE)) N::ENTITY::BREAK_ALL_OBJECT_FRAGMENT_BONES(hitE);
                    else if (N::ENTITY::IS_ENTITY_A_VEHICLE(hitE)) N::ENTITY::BREAK_ENTITY_GLASS(hitE, hitP, 6.0f, { 0,0,6.f,0 }, 0, true);
                }
                break;
            case 7: // Disarm & Surrender Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_PED(hitE)) {
                    N::WEAPON::MAKE_PED_DROP_WEAPON(hitE);
                    N::PED::TASK_HANDS_UP(hitE, 10000, player);
                }
                break;
            case 8: // Explosive Gun
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 12, 1.0f, true, false, 0.35f);
                break;
            case 9: // Fire-Impact Gun (Molotov)
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 2, 0.9f, true, false, 0.25f);
                N::WORLD::START_WORLD_FIRE(hitP);
                break;
            case 10: // Force-Push Gun
                if (hit && hitE.valid()) {
                    if (N::ENTITY::IS_ENTITY_A_PED(hitE)) N::PED::SET_PED_TO_RAGDOLL(hitE, 2000, 3500);
                    N::ENTITY::SET_ENTITY_VELOCITY(hitE, vAdd(vScale(fwd, 50.0f), { 0, 0, 10.0f, 0 }));
                }
                break;
            case 11: // Freeze-Target Gun
                if (hit && hitE.valid()) N::ENTITY::FREEZE_ENTITY_POSITION(hitE, true);
                break;
            case 12: // Ghost / Vanish Gun
                if (hit && hitE.valid() && hitE != player) {
                    N::ENTITY::SET_ENTITY_VISIBLE(hitE, false);
                    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(hitE, false, false);
                }
                break;
            case 13: // Grappling Hook / Zip-Line Gun
                if (hit) {
                    Vec3 dir = vSub(hitP, pPos);
                    N::ENTITY::SET_ENTITY_VELOCITY(moveEnt, vAdd(vScale(vNorm(dir), 32.0f), { 0, 0, 6.0f, 0 }));
                }
                break;
            case 14: // Grenade Launcher Gun
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 0, 1.1f, true, false, 0.4f);
                break;
            case 15: // Head-Pop Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_PED(hitE)) N::PED::EXPLODE_PED_HEAD(hitE, curWep);
                break;
            case 16: // Launch-Sky Gun
                if (hit && hitE.valid()) {
                    if (N::ENTITY::IS_ENTITY_A_PED(hitE)) N::PED::SET_PED_TO_RAGDOLL(hitE, 2500, 4000);
                    N::ENTITY::SET_ENTITY_VELOCITY(hitE, { 0, 0, 45.0f, 0 });
                }
                break;
            case 17: // Lightning Strike Gun
                N::WEATHER::FORCE_LIGHTNING_FLASH_AT_COORDS(hitP);
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 33, 1.0f, true, false, 0.35f);
                break;
            case 18: // Revive & Heal Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_PED(hitE)) {
                    if (N::ENTITY::IS_ENTITY_DEAD(hitE)) N::PED::RESURRECT_PED(hitE);
                    N::PED::REVIVE_INJURED_PED(hitE);
                    int mh = N::ENTITY::GET_ENTITY_MAX_HEALTH(hitE);
                    N::ENTITY::SET_ENTITY_HEALTH(hitE, mh > 0 ? mh : 200);
                }
                break;
            case 19: // Rocket Cannon (RPG)
                N::WORLD::ADD_OWNED_EXPLOSION(player, hitP, 38, 1.3f, true, false, 0.55f);
                break;
            case 20: // Teleport Gun
                if (hit) safeTeleportEntity(moveEnt, { hitP.x, hitP.y, hitP.z + 1.0f, 0 }, false);
                break;
            case 21: // Tranq / Knockout Gun
                if (hit && hitE.valid() && N::ENTITY::IS_ENTITY_A_PED(hitE)) {
                    N::PED::TASK_KNOCKED_OUT(hitE, 15000, false);
                }
                break;
            default: break;
        }
    }

    // Gravity Gun
    if (s.gravityGun && isAiming) {
        if (!g_gravHeldEnt.valid() || !N::ENTITY::DOES_ENTITY_EXIST(g_gravHeldEnt)) {
            Entity aimed{};
            if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && aimed != player && aimed != veh) g_gravHeldEnt = aimed;
        }
        if (g_gravHeldEnt.valid() && N::ENTITY::DOES_ENTITY_EXIST(g_gravHeldEnt)) {
            Vec3 holdPos = vAdd(N::CAMERA::GET_GAMEPLAY_CAM_COORD(), vScale(fwd, 9.0f));
            Vec3 curPos = N::ENTITY::GET_ENTITY_COORDS(g_gravHeldEnt, true);
            N::ENTITY::SET_ENTITY_VELOCITY(g_gravHeldEnt, vScale(vSub(holdPos, curPos), 6.0f));
            if (isShooting) { N::ENTITY::SET_ENTITY_VELOCITY(g_gravHeldEnt, vScale(fwd, 60.0f)); g_gravHeldEnt = Entity{}; }
        }
    } else {
        g_gravHeldEnt = Entity{};
    }

    // Pure-Native Aim Assist (ADS)
    if (s.aimAssistAds && isAiming) {
        Vec3 camPos = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
        float bestMetric = 1e9f; Vec3 bestAim{}; bool found = false;
        for (int i = 0; i < pedN; ++i) {
            Ped p(g_pedBuf[i]);
            if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
            if (s.aimIgnoreAllies && N::PED::IS_PED_FRIENDLY_WITH(player, p)) continue;
            Vec3 tp = N::ENTITY::GET_ENTITY_COORDS(p, true);
            tp.z += (s.aimTargetZoneIdx == 0 ? 0.65f : 0.25f);
            Vec3 diff = vSub(tp, camPos);
            float dist = vLen(diff);
            if (dist < 1.5f || dist > s.aimMaxDist) continue;
            Vec3 dn = vNorm(diff);
            float dot = std::clamp(dn.x * fwd.x + dn.y * fwd.y + dn.z * fwd.z, -1.0f, 1.0f);
            float angDeg = std::acos(dot) * (180.0f / kPi);
            if (angDeg > s.aimFovDeg) continue;
            if (s.aimLosCheck) {
                int sh = N::SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(camPos, tp, 1, moveEnt, 7);
                int hit = 0; float e4[4]{}, n4[4]{}; Entity he{};
                N::SHAPETEST::GET_SHAPE_TEST_RESULT(sh, &hit, e4, n4, &he, true);
                if (hit && he.valid() && he != p) continue;
            }
            float metric = (s.aimPriorityIdx == 0) ? angDeg : (s.aimPriorityIdx == 1 ? dist : (float)N::ENTITY::GET_ENTITY_HEALTH(p));
            if (metric < bestMetric) { bestMetric = metric; bestAim = dn; found = true; }
        }
        if (found) {
            float heading = std::atan2(-bestAim.x, bestAim.y);
            float pitch = std::asin(std::clamp(bestAim.z, -0.99f, 0.99f));
            N::CAMERA::REQUEST_CAM_AIM(heading, pitch, s.aimSmoothness, false);
        }
    }

    // ---- 4. VEHICLES CONTINUOUS FEATURES ----
    if (s.vehSeatbelt) N::PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(player, 1);
    if (inVeh) {
        void* curVehPtr = shades::engine::rage::getCurrentVehicle();
        if (s.vehInvincible || g_prevVehInvinc) {
            if (curVehPtr) shades::engine::rage::setEntityAllProofs(curVehPtr, s.vehInvincible);
            N::ENTITY::SET_ENTITY_INVINCIBLE(veh, s.vehInvincible);
            N::VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(veh, !s.vehInvincible);
            N::VEHICLE::SET_VEHICLE_HAS_STRONG_AXLES(veh, s.vehInvincible);
            N::VEHICLE::SET_VEHICLE_WHEELS_CAN_BREAK(veh, !s.vehInvincible);
            N::VEHICLE::SET_VEHICLE_STRONG(veh, s.vehInvincible);
            N::VEHICLE::SET_VEHICLE_HAS_UNBREAKABLE_LIGHTS(veh, s.vehInvincible);
            g_prevVehInvinc = s.vehInvincible;
        }
        if (s.vehInvincible || s.vehBulletproofTyres) N::VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(veh, false);
        if (s.vehInfFuel) N::VEHICLE::SET_VEHICLE_FUEL_FRACTION(veh, 1.0f);
        if (s.vehNoEngineFires) {
            N::VEHICLE::SET_DISABLE_VEHICLE_ENGINE_FIRES(veh, true);
            N::VEHICLE::SET_DISABLE_VEHICLE_PETROL_TANK_FIRES(veh, true);
        }
        if (s.vehNoContactExplode) N::VEHICLE::SET_ALLOW_VEHICLE_EXPLODES_ON_CONTACT(veh, false);
        if (s.vehAutoSkipHotwire) { N::VEHICLE::SET_VEHICLE_NEEDS_HOTWIRE(veh, false); N::VEHICLE::SET_VEHICLE_ENGINE_ON(veh, true, true, false); }
        if (s.vehAutoRepairClean) {
            if (curVehPtr) shades::engine::rage::vehicleRepairSilent(curVehPtr);
            N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, 0.0f);
        }
        if (s.vehAutoFlip && N::ENTITY::IS_ENTITY_UPSIDEDOWN(veh)) N::VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(veh);
        if (s.vehAntiMissileLock) N::VEHICLE::SET_VEHICLE_ALLOW_HOMING_MISSLE_LOCKON(veh, false);
        if (s.vehNoEngineWear) N::VEHICLE::SET_VEHICLE_ENGINE_CAN_DEGRADE(veh, false);
        if (s.boatNeverSinks) N::VEHICLE::SET_BOAT_SINKS_WHEN_WRECKED(veh, false);
        if (s.vehInvisible || g_prevVehInvisible) { N::ENTITY::SET_ENTITY_VISIBLE(veh, !s.vehInvisible); g_prevVehInvisible = s.vehInvisible; }
        if (s.vehGhost) { N::ENTITY::SET_ENTITY_ALPHA(veh, 102, false); g_prevVehGhost = true; }
        else if (g_prevVehGhost) { N::ENTITY::RESET_ENTITY_ALPHA(veh); g_prevVehGhost = false; }
        if (s.vehTintRgbIdx > 0) { int r, g, b; colorFromPreset(s.vehTintRgbIdx, g_simTime, r, g, b); N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(veh, r, g, b); }
        if (s.vehDirtOverride >= 0.0f) N::VEHICLE::SET_VEHICLE_DIRT_LEVEL(veh, s.vehDirtOverride);
        if (s.vehMudOverride >= 0.0f) N::VEHICLE::SET_VEHICLE_MUD_LEVEL(veh, s.vehMudOverride);
        if (s.vehWetOverride >= 0.0f) N::VEHICLE::_SET_VEHICLE_WET_LEVEL(veh, s.vehWetOverride);
        if (s.vehWearOverride >= 0.0f) N::VEHICLE::_SET_VEHICLE_ENVEFF_WEAR_LEVEL(veh, s.vehWearOverride);
        if (s.vehLightIntensity > 1.05f) N::ENTITY::_SET_LIGHTS_INTENSITY_FOR_ENTITY(veh, s.vehLightIntensity);
        if (s.vehLightRgbIdx > 0) { int r, g, b; colorFromPreset(s.vehLightRgbIdx, g_simTime, r, g, b); N::ENTITY::_SET_LIGHTS_COLOR_FOR_ENTITY(veh, r, g, b); }
        if (std::fabs(s.vehPowerMult - 1.0f) > 0.05f) N::VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(veh, s.vehPowerMult);
        if (s.vehTopSpeedBonus > 0.5f) N::VEHICLE::MODIFY_VEHICLE_TOP_SPEED(veh, s.vehTopSpeedBonus);
        if (s.vehSpeedLimiter > 1.0f) N::ENTITY::SET_ENTITY_MAX_SPEED(veh, s.vehSpeedLimiter);
        if (s.driftMode || g_prevVehDrift) { N::VEHICLE::_SET_VEHICLE_REDUCE_GRIP(veh, s.driftMode); g_prevVehDrift = s.driftMode; }
        if (s.gearboxLockIdx > 0) N::VEHICLE::_SET_VEHICLE_GEAR_RANGE(veh, s.gearboxLockIdx, s.gearboxLockIdx);
        if (s.burnoutMode || g_prevVehBurnout) { N::VEHICLE::SET_VEHICLE_BURNOUT(veh, s.burnoutMode); g_prevVehBurnout = s.burnoutMode; }
        if (s.handbrakeLock || g_prevVehHandbrake) { N::VEHICLE::SET_VEHICLE_HANDBRAKE(veh, s.handbrakeLock); g_prevVehHandbrake = s.handbrakeLock; }
        if (s.vehBrakeLock || g_prevVehBrakeLock) { N::VEHICLE::_SET_VEHICLE_BRAKE_LOCK(veh, s.vehBrakeLock); g_prevVehBrakeLock = s.vehBrakeLock; }
        if (s.superBrake && (N::PAD::IS_CONTROL_PRESSED(0, joaat("input_veh_brake")) || (GetAsyncKeyState(VK_SPACE) & 0x8000))) {
            N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, 0.0f);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, { 0, 0, 0, 0 });
        }
        if (s.boatKeepAnchorDriving) N::VEHICLE::SET_BOAT_ANCHOR(veh, true);
        if (s.boatStabilityScalar >= 0.0f) N::VEHICLE::_SET_BOAT_STABILITY_SCALAR(veh, s.boatStabilityScalar);
        if (s.ghostSirenTrafficPart) N::VEHICLE::SET_VEHICLE_ACT_AS_IF_HAS_SIREN_ON(veh, true);
        if (s.propSmashingRam) N::VEHICLE::SET_VEHICLE_ACT_AS_IF_HIGH_SPEED_FOR_FRAG_SMASHING(veh, true);
        if (s.loweredStance || g_prevVehLowered) { N::VEHICLE::_SET_VEHICLE_LOWERED_SUSPENSION(veh, s.loweredStance); g_prevVehLowered = s.loweredStance; }
        if (s.muscleWheelie || g_prevVehWheelie) { N::VEHICLE::SET_WHEELIE_ENABLED(veh, s.muscleWheelie); g_prevVehWheelie = s.muscleWheelie; }
        if (s.slipstreamDraft || g_prevVehSlipstream) { N::VEHICLE::SET_ENABLE_VEHICLE_SLIPSTREAMING(s.slipstreamDraft); g_prevVehSlipstream = s.slipstreamDraft; }
        if (s.doorsNeverBreak) for (int d = 0; d < 6; ++d) N::VEHICLE::SET_DOOR_ALLOWED_TO_BE_BROKEN_OFF(veh, d, false);
        if (s.antiClimbHull) N::ENTITY::SET_CAN_CLIMB_ON_ENTITY(veh, false);
        if (!s.vehFlyMode && s.vehZeroGravity) {
            // Pure buoyancy force (avoids faulting VEHICLE::SET_VEHICLE_GRAVITY 0x588ADBCC60B33179)
            N::WORLD::ACTIVATE_PHYSICS(veh);
            Vec3 vv = N::ENTITY::GET_ENTITY_VELOCITY(veh);
            float nz = std::clamp(vv.z + 0.36f, -0.25f, 2.6f);
            N::ENTITY::SET_ENTITY_VELOCITY(veh, { vv.x, vv.y, nz, 0.0f });
            g_prevVehZeroG = true;
        } else if (g_prevVehZeroG) {
            g_prevVehZeroG = false;
        }
        if (s.vehFrictionOverride >= 0.0f) N::VEHICLE::SET_VEHICLE_FRICTION_OVERRIDE(veh, s.vehFrictionOverride);
        if (s.heliFlightAssist) N::VEHICLE::_SET_HELI_FLIGHT_ASSIST(veh, true);
        if (s.muteStallWarning) N::AUDIO::ENABLE_STALL_WARNING_SOUNDS(veh, false);
        if (s.boatAnchorLock) N::VEHICLE::SET_BOAT_ANCHOR(veh, true);
        if (s.boatIgnoreShallow) N::VEHICLE::SET_BOAT_IGNORE_LAND_PROBES(veh, true);
        if (s.vehHoodView || g_prevVehHoodView) { N::CAMERA::FORCE_HOOD_VIEW(s.vehHoodView); g_prevVehHoodView = s.vehHoodView; }
        if (s.headlightsModeIdx > 0) {
            N::VEHICLE::SET_VEHICLE_LIGHTS(veh, s.headlightsModeIdx == 1 ? 1 : 2);
            N::VEHICLE::SET_VEHICLE_FULLBEAM(veh, s.headlightsModeIdx == 3);
        }
        if (s.cabinLight || g_prevCabinLight) { N::VEHICLE::SET_VEHICLE_INTERIORLIGHT(veh, s.cabinLight); g_prevCabinLight = s.cabinLight; }
        if (s.hazardLights || g_prevHazardLights) {
            N::VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(veh, 0, s.hazardLights);
            N::VEHICLE::SET_VEHICLE_INDICATOR_LIGHTS(veh, 1, s.hazardLights);
            g_prevHazardLights = s.hazardLights;
        }
        if (s.sirenActive) N::VEHICLE::SET_VEHICLE_SIREN(veh, true);
        if (s.sirenNoDriver) N::AUDIO::SET_SIREN_WITH_NO_DRIVER(veh, true);
        if (s.muteSirens) N::VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(veh, true);
        if (s.elsLightbarStage > 0) N::VEHICLE::_SET_VEHICLE_EMERGENCY_LIGHT_STAGE(veh, s.elsLightbarStage);
        if (s.taxiRoofLight) N::VEHICLE::_SET_TAXI_LIGHTS(veh, true);
        if (s.forceHdVehicle) N::VEHICLE::SET_FORCE_HD_VEHICLE(veh, true);
        if (s.untargetableAntiTheft) {
            N::VEHICLE::SET_VEHICLE_CAN_BE_TARGETTED(veh, false);
            N::VEHICLE::SET_VEHICLE_NOT_STEALABLE_AMBIENTLY(veh, true);
        }
        if (s.autoUnlockCopRadio) N::VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh);
        if (std::fabs(s.airBrakeDragMult - 1.0f) > 0.05f) N::PLAYER::SET_AIR_DRAG_MULTIPLIER_FOR_PLAYERS_VEHICLE(0, s.airBrakeDragMult);
        if (s.vtolNozzleTilt >= 0.0f) N::VEHICLE::SET_VEHICLE_FLIGHT_NOZZLE_POSITION(veh, s.vtolNozzleTilt);
        if (s.forkliftHeight >= 0.0f) N::VEHICLE::SET_FORKLIFT_FORK_HEIGHT(veh, s.forkliftHeight);
        if (s.towArmHeight >= 0.0f) N::VEHICLE::_SET_VEHICLE_TOW_TRUCK_ARM_POSITION(veh, s.towArmHeight);
        if (!s.vehHornEnabled) N::AUDIO::SET_HORN_ENABLED(veh, false);
        if (std::fabs(s.stereoGain - 1.0f) > 0.02f) N::AUDIO::SET_ENTITY_RADIO_GAIN(veh, s.stereoGain, true);
        if (s.trainSpeedOverride >= 0.0f) { N::VEHICLE::SET_TRAIN_SPEED(veh, s.trainSpeedOverride); N::VEHICLE::SET_TRAIN_CRUISE_SPEED(veh, s.trainSpeedOverride); }
        if (!s.trainStopsAtStations) N::VEHICLE::SET_TRAIN_STOPS_FOR_STATIONS(veh, false);
        if (s.trainDestruction) N::VEHICLE::SET_TRAIN_DESTRUCTION_ENABLED(veh, true);

        bool hornHeld = N::PAD::IS_CONTROL_PRESSED(0, joaat("input_veh_horn")) || ((GetAsyncKeyState('E') & 0x8000) != 0);
        if (s.hornBoost && hornHeld) N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, s.hornBoostSpeed);
        if (s.vehRocketHorn && N::PAD::IS_CONTROL_JUST_PRESSED(0, joaat("input_veh_horn"))) {
            Vec3 vf = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(veh);
            N::WORLD::ADD_OWNED_EXPLOSION(player, vAdd(pPos, vScale(vf, 12.0f)), 20, 1.0f, true, false, 0.25f);
        }
        if (s.cruiseControl && !N::PAD::IS_CONTROL_PRESSED(0, joaat("input_veh_brake"))) {
            N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(veh, s.cruiseSpeedKmh / 3.6f);
        }
        if (s.driveOnWater) {
            float wz = 0.0f;
            if (N::WEATHER::GET_WATER_HEIGHT(pPos, &wz) && pPos.z < wz + 0.6f) {
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(veh, { pPos.x, pPos.y, wz + 0.65f, 0 }, true, false, false, 0);
            }
        }
        if (s.flamingTires && N::ENTITY::GET_ENTITY_SPEED(veh) > 3.0f) {
            Vec3 back = N::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(veh, { 0, -2.6f, -0.3f, 0 });
            N::WORLD::START_WORLD_FIRE(back);
        }
        if (s.hydraulicsBounce) {
            g_hydraulicsAccum += ft;
            if (g_hydraulicsAccum > 0.55f) {
                Vec3 hv = N::ENTITY::GET_ENTITY_VELOCITY(veh);
                if (std::fabs(hv.z) < 0.75f) {
                    g_hydraulicsAccum = 0.0f;
                    N::ENTITY::APPLY_FORCE_TO_ENTITY(veh, 1, { 0, 0, 3.8f, 0 }, { 0, 0, 0, 0 });
                }
            }
        }
        if (s.dancingDoors) {
            for (int d = 0; d < 6; ++d) {
                float ang = 0.5f + 0.5f * std::sin(g_simTime * 5.0f + d * 1.1f);
                N::VEHICLE::SET_VEHICLE_DOOR_CONTROL(veh, d, 1, ang);
            }
        }
        if (s.dynamicUnderglow) {
            int r, g, b; colorFromPreset(s.underglowColorIdx + 1, g_simTime, r, g, b);
            N::GRAPHICS::DRAW_LIGHT_WITH_RANGE({ pPos.x, pPos.y, pPos.z - 0.6f, 0 }, r, g, b, 6.0f, 8.0f);
        }
        if (s.autopilotWaypoint && N::MAP::IS_WAYPOINT_ACTIVE()) {
            N::PED::TASK_VEHICLE_DRIVE_TO_COORD(player, veh, N::MAP::GET_WAYPOINT_COORDS(), s.autopilotSpeed);
        } else if (s.chauffeurWander) {
            N::PED::TASK_VEHICLE_DRIVE_WANDER(player, veh, s.autopilotSpeed);
        }

        // Phase 8: Only refresh Chopshop from instant per-model cache on vehicle enter (NEVER freeze 550ms!)
        {
            uint64_t vm = N::ENTITY::GET_ENTITY_MODEL(veh);
            if (vm != 0 && vm != g_chopshopLastVehModel) {
                g_chopshopLastVehModel = vm;
                if (g_chopshopCompatIdxCache.find(vm) != g_chopshopCompatIdxCache.end()) {
                    scanVehicleForChopshop(veh);
                } else {
                    std::snprintf(g_chopshopStatusCache, sizeof(g_chopshopStatusCache), "Press Scan Current Vehicle to probe mods");
                }
            }
        }
        // Phase 8: Rainbow Car Paint (HSV smooth cycle from LeonidaLoader)
        if (s.vehRainbowPaint) {
            float hue = std::fmod(g_simTime * s.vehRainbowSpeed * 60.0f, 360.0f);
            float c = 1.0f;
            float x = c * (1.0f - std::fabs(std::fmod(hue / 60.0f, 2.0f) - 1.0f));
            float rf = 0, gf = 0, bf = 0;
            if      (hue < 60.0f)  { rf = c; gf = x; bf = 0; }
            else if (hue < 120.0f) { rf = x; gf = c; bf = 0; }
            else if (hue < 180.0f) { rf = 0; gf = c; bf = x; }
            else if (hue < 240.0f) { rf = 0; gf = x; bf = c; }
            else if (hue < 300.0f) { rf = x; gf = 0; bf = c; }
            else                   { rf = c; gf = 0; bf = x; }
            N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(veh, (int)(rf * 255.0f), (int)(gf * 255.0f), (int)(bf * 255.0f));
        }
        // Phase 8: Drive in Air / Sky Flight (velocity buoyancy — avoids faulting SET_VEHICLE_GRAVITY native in GTA VI!)
        if (s.vehDriveInAir) {
            g_vehDriveAirActive = true;
            const bool padFly = featPad.connected && !g_menuOpen.load();
            const bool kbFly  = !g_menuOpen.load();

            float mFwd = 0.0f, mRight = 0.0f, mUp = 0.0f;
            bool boost = false;
            if (kbFly) {
                if (GetAsyncKeyState('W') & 0x8000) mFwd += 1.0f;
                if (GetAsyncKeyState('S') & 0x8000) mFwd -= 1.0f;
                if (GetAsyncKeyState('D') & 0x8000) mRight += 1.0f;
                if (GetAsyncKeyState('A') & 0x8000) mRight -= 1.0f;
                if (GetAsyncKeyState(VK_SPACE) & 0x8000)    mUp += 1.0f;
                if (GetAsyncKeyState(VK_LCONTROL) & 0x8000) mUp -= 1.0f;
                if (GetAsyncKeyState(VK_SHIFT) & 0x8000)    boost = true;
            }
            if (padFly) {
                // Left stick moves/drives around; Right stick naturally rotates camera to look around!
                mFwd   += featPad.ly;
                mRight += featPad.lx;
                // DualSense X (kBtnA) = Climb Up | DualSense Circle (kBtnB) = Descend Down
                if (featPad.held(shades::engine::gamepad::kBtnA)) mUp += 1.0f;
                if (featPad.held(shades::engine::gamepad::kBtnB)) mUp -= 1.0f;
                if (featPad.rt > 0.25f) boost = true;
            }
            mFwd   = std::clamp(mFwd,   -1.0f, 1.0f);
            mRight = std::clamp(mRight, -1.0f, 1.0f);
            mUp    = std::clamp(mUp,    -1.0f, 1.0f);

            Vec3 camF = camForwardVec();
            Vec3 flatF = vNorm({ camF.x, camF.y, 0.0f, 0.0f });
            Vec3 flatR = vNorm({ flatF.y, -flatF.x, 0.0f, 0.0f });
            const float hSpeed = boost ? 58.0f : 28.0f;
            const float vSpeed = boost ? 26.0f : 15.0f;

            if (std::fabs(mFwd) > 0.02f || std::fabs(mRight) > 0.02f || std::fabs(mUp) > 0.02f) {
                Vec3 desiredVel{
                    (flatF.x * mFwd + flatR.x * mRight) * hSpeed,
                    (flatF.y * mFwd + flatR.y * mRight) * hSpeed,
                    mUp * vSpeed,
                    0.0f
                };
                N::ENTITY::SET_ENTITY_VELOCITY(veh, desiredVel);
                // Smoothly align vehicle heading with camera yaw while steering/moving in air
                if (std::fabs(mFwd) > 0.05f || std::fabs(mRight) > 0.05f) {
                    float targetYawRad = std::atan2(-flatF.x, flatF.y);
                    N::ENTITY::SET_ENTITY_HEADING(veh, targetYawRad);
                }
            } else {
                // Smooth hover-brake when no input is pressed (zero drift, zero drop)
                Vec3 curV = N::ENTITY::GET_ENTITY_VELOCITY(veh);
                N::ENTITY::SET_ENTITY_VELOCITY(veh, { curV.x * 0.84f, curV.y * 0.84f, 0.0f, 0.0f });
            }
        } else if (g_vehDriveAirActive) {
            g_vehDriveAirActive = false;
        }
    } else {
        g_vehDriveAirActive = false;
    }

    // Phase 8: Black Hole Gun & Shoot Vehicles Gun (Controller + KB reliable!)
    if (s.blackHoleGun) {
        const bool padAim = featPad.connected && !g_menuOpen.load() && featPad.lt > 0.35f;
        const bool aiming = N::PLAYER::IS_PLAYER_FREE_AIMING(0) || N::PED::IS_PED_SHOOTING(player) || padAim;
        if (aiming) {
            Vec3 camP = N::CAMERA::GET_GAMEPLAY_CAM_COORD();
            Vec3 camF = camForwardVec();
            Vec3 bhPos = vAdd(camP, vScale(camF, 24.0f));
            N::GRAPHICS::DRAW_LIGHT_WITH_RANGE(bhPos, 168, 85, 247, 18.0f, 22.0f);
            N::GRAPHICS::DRAW_LIGHT_WITH_RANGE(bhPos, 56, 189, 248, 8.0f, 14.0f);
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, true);
                Vec3 d = vSub(bhPos, vp);
                float dist = vLen(d);
                if (dist > 1.5f && dist < 58.0f) {
                    Vec3 dir = vScale(d, 1.0f / dist);
                    Vec3 swirl{ -dir.y * 10.0f, dir.x * 10.0f, 2.5f, 0 };
                    N::ENTITY::SET_ENTITY_VELOCITY(v, vAdd(vScale(dir, 26.0f), swirl));
                }
            }
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]);
                if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                Vec3 d = vSub(bhPos, ep);
                float dist = vLen(d);
                if (dist > 1.2f && dist < 48.0f) {
                    N::PED::SET_PED_TO_RAGDOLL(p, 1500, 1500, 0x4349E22Bu);
                    Vec3 dir = vScale(d, 1.0f / dist);
                    N::ENTITY::SET_ENTITY_VELOCITY(p, vAdd(vScale(dir, 24.0f), Vec3{ -dir.y * 8.0f, dir.x * 8.0f, 3.0f, 0 }));
                }
            }
            int objPulled = 0;
            for (int i = 0; i < objN && objPulled < 32; ++i) {
                Object o(g_objBuf[i]);
                if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
                Vec3 op = N::ENTITY::GET_ENTITY_COORDS(o, true);
                Vec3 d = vSub(bhPos, op);
                float dist = vLen(d);
                if (dist > 1.0f && dist < 32.0f) {
                    N::ENTITY::FREEZE_ENTITY_POSITION(o, false);
                    Vec3 dir = vScale(d, 1.0f / dist);
                    N::ENTITY::SET_ENTITY_VELOCITY(o, vAdd(vScale(dir, 20.0f), Vec3{ -dir.y * 6.0f, dir.x * 6.0f, 2.0f, 0 }));
                    ++objPulled;
                }
            }
        }
    }
    if (g_shootVehCooldown > 0) --g_shootVehCooldown;
    {
        const bool padShoot = featPad.connected && !g_menuOpen.load() && featPad.lt > 0.35f && featPad.rt > 0.55f;
        if (s.shootVehiclesGun && g_shootVehCooldown <= 0 && (N::PED::IS_PED_SHOOTING(player) || padShoot)) {
            Vec3 camF = camForwardVec();
            Vehicle ammoVeh{};
            float bestD = -1.0f;
            for (int i = 0; i < vehN; ++i) {
                Vehicle v(g_vehBuf[i]);
                if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                float d = vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true));
                if (d > 6.0f && d > bestD) { bestD = d; ammoVeh = v; }
            }
            if (ammoVeh.valid()) {
                Vec3 muzzle = vAdd(pPos, vAdd(vScale(camF, 6.2f), Vec3{ 0, 0, 1.2f, 0 }));
                N::ENTITY::FREEZE_ENTITY_POSITION(ammoVeh, false);
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(ammoVeh, muzzle, true, false, false, 0);
                N::ENTITY::SET_ENTITY_HEADING(ammoVeh, std::atan2(-camF.x, camF.y));
                N::ENTITY::SET_ENTITY_VELOCITY(ammoVeh, vScale(camF, 78.0f));
                N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(ammoVeh, 78.0f);
                g_shootVehCooldown = 14;
            } else {
                pushToast("Shoot Vehicles Gun: no ambient traffic nearby — spawn a car first");
                g_shootVehCooldown = 60;
            }
        }
    }

    // Hidden 3D Zombie Arena IMAP Stream-Settle Guard (holds player aloft for <=65 ticks until 3D arena floor collision lands!)
    if (g_arenaStreamFreezeTicks > 0) {
        --g_arenaStreamFreezeTicks;
        if ((g_arenaStreamFreezeTicks % 10) == 0) xnat::requestImap(kZombieArenaImap64);
        N::WORLD::REQUEST_COLLISION_AT_COORD(g_arenaStreamPos);
        float gz = 0.0f;
        bool floorReady = (g_arenaStreamFreezeTicks <= 50) &&
                          (N::WORLD::GET_GROUND_Z_FOR_3D_COORD(Vec3{ g_arenaStreamPos.x, g_arenaStreamPos.y, g_arenaStreamPos.z + 3.0f, 0.0f }, 0, &gz) != 0) &&
                          (gz > 140.0f && gz < 160.0f);
        if (floorReady) {
            N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(moveEnt, Vec3{ g_arenaStreamPos.x, g_arenaStreamPos.y, gz + 1.0f, 0.0f }, true, false, false, 0.0f);
            N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, false);
            g_arenaStreamFreezeTicks = 0;
            pushToast("Hidden 3D Zombie Arena loaded! Floor collision active.");
        } else if (g_arenaStreamFreezeTicks == 0) {
            N::ENTITY::FREEZE_ENTITY_POSITION(moveEnt, false);
        }
    }

    // Phase 8: Real GTA VI Zombie Horde Manager (TV Arena Walkers + Brutes in Open World!)
    if (s.zombieHordeAuto && !g_prevZombieHordeAuto) {
        g_zombieHordeTimer = 1.05f; // Spawn first zombie almost immediately when toggled ON!
    } else if (!s.zombieHordeAuto && g_prevZombieHordeAuto) {
        spawner::cancelQueuedByCallback(&onRealZombieSpawned);
    }
    g_prevZombieHordeAuto = s.zombieHordeAuto;

    if (!g_spawnedZombies.empty() || s.zombieHordeAuto || g_zombiePending > 0) {
        int aliveCount = 0;
        const bool reassert = (++g_zombieManageTick >= 25);
        if (reassert) g_zombieManageTick = 0;

        for (int i = (int)g_spawnedZombies.size() - 1; i >= 0; --i) {
            auto& z = g_spawnedZombies[i];
            if (!z.ped.valid() || !N::ENTITY::DOES_ENTITY_EXIST(z.ped)) {
                if (!z.countedDead) ++g_zombiesKilled;
                g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                continue;
            }
            if (N::ENTITY::IS_ENTITY_DEAD(z.ped)) {
                if (!z.countedDead) { z.countedDead = true; ++g_zombiesKilled; }
                z.deadTimer += ft;
                if (z.deadTimer >= 9.0f) {
                    N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
                    N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(z.ped, false, false);
                    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
                    g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                }
                continue;
            }
            float dist = vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(z.ped, false));
            if (dist > 115.0f) {
                // Despawn stragglers far behind player so endless horde stays around you
                N::ENTITY::SET_ENTITY_VISIBLE(z.ped, false);
                N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(z.ped, Vec3{ 0.0f, 0.0f, -500.0f, 0.0f });
                g_spawnedZombies.erase(g_spawnedZombies.begin() + i);
                continue;
            }
            ++aliveCount;
            if (!z.setupDone) {
                if (z.setupDelayTicks > 0) {
                    --z.setupDelayTicks;
                } else {
                    applyZombieBehavior(z.ped, player, s, z.isBrute, true);
                    z.setupDone = true;
                }
            } else if (reassert) {
                applyZombieBehavior(z.ped, player, s, z.isBrute, false);
            }
        }

        if (s.zombieHordeAuto) {
            g_zombieHordeTimer += ft;
            int cap = std::clamp(s.zombieWaveSize, 2, 16);
            // Cap to at most 2 pending spawns in flight so failed spawns NEVER flood the spawner queue!
            if (g_zombieHordeTimer >= 1.15f && g_zombiePending < 2 && (aliveCount + g_zombiePending) < cap) {
                g_zombieHordeTimer = 0.0f;
                static int s_hordeAngleIdx = 0;
                int k = s_hordeAngleIdx++;
                float ang = (k * 2.39996f) + g_simTime * 0.25f; // golden-angle ring spread
                const bool onSkyArena = (pPos.z > 120.0f);
                float rad = onSkyArena ? (6.5f + (k % 3) * 2.0f) : (12.0f + (k % 4) * 2.5f);
                Vec3 dst{ pPos.x + std::cos(ang) * rad, pPos.y + std::sin(ang) * rad, pPos.z, 0.0f };
                bool isBrute = ((k % 4) == 3);
                float faceDeg = std::fmod(std::atan2(pPos.x - dst.x, pPos.y - dst.y) * (180.0f / kPi) + 360.0f, 360.0f);
                queueRealZombieAt(isBrute, dst, faceDeg);
            }
        }
        std::snprintf(g_zombieStatusCache, sizeof(g_zombieStatusCache), "%d alive | %d killed", aliveCount, g_zombiesKilled);
    }

    // Apocalypse Fog & Blackout Atmosphere (cleanly restores on OFF!)
    if (s.zombieAtmosphere) {
        if (!g_prevZombieAtmo) {
            N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(true);
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER(joaat("NG_filmic04"));
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(0.75f);
            g_prevZombieAtmo = true;
        }
    } else if (g_prevZombieAtmo) {
        if (!s.cityBlackout) N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(false);
        if (s.timecycleFilterIdx == 0 && s.fpsClarityPresetIdx == 0) N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        g_prevZombieAtmo = false;
    }

    // Phase 8: Zombie Apocalypse Mode (converts nearby ambient NPCs into unarmed shambling swarm!)
    if (s.zombieApocalypse) {
        if (++g_zombieTick >= 20) {
            g_zombieTick = 0;
            int converted = 0;
            for (int i = 0; i < pedN && converted < 24; ++i) {
                Ped p(g_pedBuf[i]);
                if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                if (N::PED::IS_PED_IN_ANY_VEHICLE(p)) continue;
                float d = vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(p, true));
                if (d < 75.0f) {
                    applyZombieBehavior(p, player, s, false, false);
                    ++converted;
                }
            }
        }
    }

    // Phase 8: Chaos Mode — Random Timed Events
    static bool s_chaosPrevActive = false;
    if (s.chaosModeEnabled) {
        s_chaosPrevActive = true;
        g_chaosTimer += ft;
        if (g_chaosTimer >= std::max(4.0f, s.chaosIntervalSec)) {
            g_chaosTimer = 0.0f;
            static int s_chaosRoll = 0;
            int ev = (s_chaosRoll++ + (int)(g_simTime * 13.0f)) % 8;
            switch (ev) {
                case 0: // Sky Launch Nearby Peds
                    for (int i = 0; i < pedN; ++i) {
                        Ped p(g_pedBuf[i]);
                        if (p != player && N::ENTITY::DOES_ENTITY_EXIST(p) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(p, true)) < 50.0f) {
                            N::PED::SET_PED_TO_RAGDOLL(p, 2500, 2500, 0x4349E22Bu);
                            N::ENTITY::SET_ENTITY_VELOCITY(p, { 0, 0, 28.0f, 0 });
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Yeet All Nearby Peds!");
                    break;
                case 1: // Traffic Boost Madness
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(g_vehBuf[i]);
                        if (N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 65.0f) {
                            N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 55.0f);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Turbo Traffic Surge!");
                    break;
                case 2: // Lightning Strike Near Player
                    N::WEATHER::FORCE_LIGHTNING_FLASH_AT_COORDS(vAdd(pPos, Vec3{ 10.0f, 8.0f, 0.0f, 0 }));
                    N::WORLD::ADD_EXPLOSION(vAdd(pPos, Vec3{ 12.0f, 8.0f, 0.0f, 0 }), 33, 1.0f, true, false, 0.4f);
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Zeus Lightning Bolt!");
                    break;
                case 3: // Disco Traffic Paint + Alarms
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(g_vehBuf[i]);
                        if (N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 60.0f) {
                            N::VEHICLE::_SET_ENTITY_MATERIAL_TINT_RGB(v, (i * 83) % 255, (i * 151) % 255, (i * 211) % 255);
                            N::VEHICLE::START_VEHICLE_ALARM(v);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Disco Alarm Party!");
                    break;
                case 4: // Low Gravity Pulse
                    N::WORLD::SET_GRAVITY_LEVEL(2);
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Moon Gravity!");
                    break;
                case 5: // Restore Gravity + Super Hop
                    N::WORLD::SET_GRAVITY_LEVEL(0);
                    N::ENTITY::SET_ENTITY_VELOCITY(moveEnt, { 0, 0, 18.0f, 0 });
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Surprise Super Hop!");
                    break;
                case 6: // Burst All Traffic Tyres
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(g_vehBuf[i]);
                        if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 55.0f) {
                            for (int t = 0; t < 4; ++t) N::VEHICLE::SET_VEHICLE_TYRE_BURST(v, t, true, 1000.0f);
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Blown Traffic Tyres!");
                    break;
                default: // Nearby Vehicle Pop-Up (direct velocity wakes parked cars!)
                    for (int i = 0; i < vehN; ++i) {
                        Vehicle v(g_vehBuf[i]);
                        if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v) && vDist(pPos, N::ENTITY::GET_ENTITY_COORDS(v, true)) < 55.0f) {
                            N::ENTITY::SET_ENTITY_VELOCITY(v, { 0, 0, 18.0f, 0 });
                        }
                    }
                    std::snprintf(g_chaosEventCache, sizeof(g_chaosEventCache), "CHAOS: Bouncing Traffic!");
                    break;
            }
            pushToast(g_chaosEventCache);
        }
    } else {
        if (s_chaosPrevActive) {
            N::WORLD::SET_GRAVITY_LEVEL(s.worldGravityIdx);
            s_chaosPrevActive = false;
        }
        g_chaosTimer = 0.0f;
    }

    // ---- 5. WORLD, CHAOS SUBFOLDERS, EXPERIMENTAL SCRIPTS, ESP & CHAMS ----
    if (s.worldGravityIdx != g_prevWorldGravity) { N::WORLD::SET_GRAVITY_LEVEL(s.worldGravityIdx); g_prevWorldGravity = s.worldGravityIdx; }
    if (std::fabs(s.aiMeleeDamageScale - 1.0f) > 0.01f) N::PED::SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER(s.aiMeleeDamageScale);
    if (s.cityBlackout != g_prevCityBlackout) { N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(s.cityBlackout); g_prevCityBlackout = s.cityBlackout; }
    if (s.calmCity) N::WORLD::SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME();
    if (s.allPedsFlee) N::PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(player);
    if (s.publicEnemyBullseye || g_prevPublicEnemy) { N::ENTITY::SET_ENTITY_IS_TARGET_PRIORITY(player, s.publicEnemyBullseye); g_prevPublicEnemy = s.publicEnemyBullseye; }

    // Foliage Clearer & Navmesh Bubble & Dispatch Sanctuary
    if (s.foliageClearerAura) {
        if (g_vegSphereHandle == 0) g_vegSphereHandle = N::WORLD::ADD_VEG_MODIFIER_SPHERE(pPos, 18.0f, 1, -1, player);
    } else if (g_vegSphereHandle != 0) { N::WORLD::REMOVE_VEG_MODIFIER_SPHERE(&g_vegSphereHandle); g_vegSphereHandle = 0; }

    if (s.navmeshCrowdBubble) {
        if (g_navBlockId == 0) g_navBlockId = N::WORLD::ADD_NAVMESH_BLOCKING_OBJECT(pPos, { 8.f, 8.f, 4.f, 0 }, 0.0f, 7);
        else N::WORLD::UPDATE_NAVMESH_BLOCKING_OBJECT(g_navBlockId, pPos, { 8.f, 8.f, 4.f, 0 }, 0.0f, 7);
    } else if (g_navBlockId != 0) { N::WORLD::REMOVE_NAVMESH_BLOCKING_OBJECT(&g_navBlockId); g_navBlockId = 0; }

    if (s.policeFreeSanctuary) {
        if (g_dispatchBlockId == 0) {
            g_dispatchVol = N::WORLD::_CREATE_VOLUME_BY_HASH(joaat("volSphere"), pPos, { 0,0,0,0 }, { 85.f, 85.f, 85.f, 0 });
            if (g_dispatchVol != 0) g_dispatchBlockId = N::WORLD::_ADD_DISPATCH_SPAWN_BLOCKING_AREA(g_dispatchVol);
        }
    } else if (g_dispatchBlockId != 0) {
        N::WORLD::REMOVE_DISPATCH_SPAWN_BLOCKING_AREA(g_dispatchBlockId);
        if (g_dispatchVol != 0) N::WORLD::DELETE_VOLUME(g_dispatchVol);
        g_dispatchBlockId = 0; g_dispatchVol = 0;
    }

    // Meteor Shower
    if (s.meteorShower) {
        g_meteorAccum += ft;
        if (g_meteorAccum > 0.75f) {
            g_meteorAccum = 0.0f;
            float ang = std::fmod(g_simTime * 13.7f, 6.2831853f);
            float rad = 12.0f + std::fmod(g_simTime * 29.3f, 38.0f);
            N::WORLD::ADD_EXPLOSION({ pPos.x + std::cos(ang) * rad, pPos.y + std::sin(ang) * rad, pPos.z, 0 }, 1, 1.0f, true, false, 0.35f);
        }
    }

    // Zeus Storm Aura
    if (s.zeusStormAura) {
        g_zeusAccum += ft;
        if (g_zeusAccum > 1.4f) {
            g_zeusAccum = 0.0f;
            for (int i = 0; i < pedN; ++i) {
                Ped p(g_pedBuf[i]);
                if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                if (vLen(vSub(ep, pPos)) < 45.0f && N::PED::IS_PED_IN_COMBAT(p, player)) {
                    N::WEATHER::FORCE_LIGHTNING_FLASH_AT_COORDS(ep);
                    N::WORLD::ADD_OWNED_EXPLOSION(player, ep, 13, 1.0f, true, false, 0.3f);
                    break;
                }
            }
        }
    }

    // Orbital Slam Strike active targets (Experimental)
    for (int i = (int)g_orbitalTargets.size() - 1; i >= 0; --i) {
        auto& ot = g_orbitalTargets[i];
        ot.timer -= ft;
        if (!N::ENTITY::DOES_ENTITY_EXIST(ot.ent)) { g_orbitalTargets.erase(g_orbitalTargets.begin() + i); continue; }
        if (!ot.slammed && ot.timer <= 0.45f) {
            ot.slammed = true;
            N::ENTITY::SET_ENTITY_VELOCITY(ot.ent, { 0, 0, -65.0f, 0 });
        } else if (ot.timer <= 0.0f) {
            N::WORLD::ADD_OWNED_EXPLOSION(player, N::ENTITY::GET_ENTITY_COORDS(ot.ent, true), currentExplosionTypeId(s), 1.4f, true, false, 0.7f);
            g_orbitalTargets.erase(g_orbitalTargets.begin() + i);
        }
    }

    // Pool Loop: Peds (Chaos Auras + Wildlife + Time-Freeze Bubble + Chams)
    Vec3 vortexPos = vAdd(pPos, vScale(fwd, 22.0f));
    if (s.chams3d || s.playerOutlineGlow) {
        N::GRAPHICS::SET_ENTITY_MASK_ENABLED(true);
        N::GRAPHICS::ENABLE_ENTITYMASK();
        shviSetEntityMaskLayerColor(0, 0.22f, 0.74f, 0.97f, 1.0f, (float)s.chamsHaloRadius, 1.0f);
        shviSetEntityMaskLayerColor(1, 0.95f, 0.25f, 0.35f, 1.0f, (float)s.chamsHaloRadius, 1.0f);
        shviSetEntityMaskLayerColor(2, 0.98f, 0.80f, 0.15f, 1.0f, (float)s.chamsHaloRadius, 1.0f);
        if (s.playerOutlineGlow) N::GRAPHICS::SET_ENTITY_MASK_LAYER(player, 0);
        g_prevChams = true;
    } else if (g_prevChams) {
        N::GRAPHICS::DISABLE_ENTITYMASK(); N::GRAPHICS::SET_ENTITY_MASK_ENABLED(false);
        g_prevChams = false;
    }

    if (needPedAuraLoop) for (int i = 0; i < pedN; ++i) {
        Ped p(g_pedBuf[i]);
        if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p)) continue;
        Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
        Vec3 diff = vSub(ep, pPos);
        float dist = vLen(diff);
        if (dist > s.espMaxDist && dist > 65.0f) continue;

        if (s.chams3d && dist < s.espMaxDist) {
            bool isAn = N::PED::GET_IS_ANIMAL(p);
            N::GRAPHICS::SET_ENTITY_MASK_LAYER(p, isAn ? 2 : (N::PED::IS_PED_IN_COMBAT(p, player) ? 1 : 0));
        }
        if (dist < 45.0f) {
            if (s.bowlingBallCrowd && dist < 4.5f) {
                // Intense Bowling Ball Crowd: blast nearby NPCs flying like bowling pins!
                Vec3 pushDir = (dist > 0.15f) ? vNorm({ diff.x, diff.y, 0.0f, 0.0f }) : vNorm({ fwd.x, fwd.y, 0.0f, 0.0f });
                float pSpd = vLen(N::ENTITY::GET_ENTITY_VELOCITY(moveEnt));
                float power = std::clamp(22.0f + pSpd * 1.45f, 22.0f, 44.0f);
                float upSpd = std::clamp(9.0f + pSpd * 0.35f, 9.0f, 16.0f);
                N::PED::SET_PED_CAN_RAGDOLL(p, true);
                N::PED::SET_PED_TO_RAGDOLL(p, 2800, 4800);
                N::ENTITY::SET_ENTITY_VELOCITY(p, { pushDir.x * power, pushDir.y * power, upSpd, 0.0f });
            }
            if (s.hostileKillAura && dist < 18.0f && N::PED::IS_PED_IN_COMBAT(p, player)) N::PED::_FORCE_PED_DEATH(p, player, 0);
            if (s.cashPinata) N::PED::SET_PED_MONEY(p, 500);
            if (s.oneTapHeadshots) N::PED::_SET_PED_HEADSHOT_DAMAGE_MULTIPLIER(p, 10.0f);
            if (s.headshotLockOffset) N::ENTITY::_SET_ENTITY_LOCKON_POINT_OFFSET(p, { 0, 0, 0.55f, 0 });
            if (s.targetLockThruCover) N::ENTITY::SET_ENTITY_CAN_BE_TARGETED_WITHOUT_LOS(p, true);
            if (s.enemyBlanksAura) N::WEAPON::SET_PED_CHANCE_OF_FIRING_BLANKS(p, 1.0f, 1.0f);
            if (s.enemiesDropWeapons) N::WEAPON::SET_PED_DROPS_WEAPONS_WHEN_DEAD(p, true);
            if (s.drunkCityAura) N::PED::SET_PED_DRUNKNESS(p, 1, 1.0f);
            if (s.pacifyHandsUpAura) N::PED::TASK_HANDS_UP(p, 2000, player);
            if (s.piedPiperCrowd) N::PED::TASK_GO_TO_ENTITY(p, player, 2000, 3.0f, 2.5f);
            if (s.stareDownAura) N::PED::TASK_TURN_PED_TO_FACE_ENTITY(p, player, 1500);
            if (s.iceSlideCorpses) N::PED::SET_CORPSE_RAGDOLL_FRICTION(p, 0.01f);
            if (s.muteNpcChatterAura) N::AUDIO::STOP_PED_SPEAKING(p, true);
            if (s.muteScriptedNpcChatter) N::AUDIO::SET_IS_SCRIPTED_SPEECH_DISABLED(p, true);
            if (s.hunterTrackingTrails) N::ENTITY::_ADD_ENTITY_TRACKING_TRAILS(p);
            if (s.buoyantRagdolls && N::PED::IS_PED_RAGDOLL(p) && N::ENTITY::IS_ENTITY_IN_WATER(p)) {
                N::ENTITY::APPLY_FORCE_TO_ENTITY(p, 1, { 0, 0, 1.6f, 0 }, { 0, 0, 0, 0 });
            }
            if ((s.tameWildlife || s.wildlifeTruce) && N::PED::GET_IS_ANIMAL(p)) {
                N::PED::_SET_ANIMAL_IS_WILD(p, false); N::PED::TASK_ANIMAL_UNALERTED(p);
            }
            if (s.avianFlockIdx > 0 && N::PED::_GET_IS_BIRD(p)) {
                if (s.avianFlockIdx == 1) N::PED::TASK_FLYING_CIRCLE(p, 10.0f, { pPos.x, pPos.y, pPos.z + 12.f, 0 }, 14.0f);
                else if (s.avianFlockIdx == 2) N::PED::TASK_FLY_TO_COORD(p, 18.0f, vAdd(pPos, vScale(fwd, 20.f)));
                else N::PED::TASK_FLY_AWAY(p, player);
            }
            if (s.npcRiotMode && !N::PED::IS_PED_IN_COMBAT(p)) N::PED::TASK_COMBAT_HATED_TARGETS(p, ep, 45.0f);
            if (s.gangWars && !N::PED::IS_PED_IN_COMBAT(p) && !N::PED::GET_IS_ANIMAL(p) && dist < 35.0f) {
                N::PED::TASK_COMBAT_HATED_TARGETS(p, ep, 45.0f);
            }
            if (s.meleeAutoBlock && dist < 3.5f && N::PED::IS_PED_IN_MELEE_COMBAT(p) && N::PED::GET_MELEE_TARGET_FOR_PED(p) == player) {
                N::PED::SET_PED_TO_RAGDOLL(p, 900, 1400);
                N::ENTITY::SET_ENTITY_VELOCITY(p, vScale(vNorm(diff), 10.0f));
            }
            if (s.noEnemyMeleeSwings && dist < 8.0f && N::PED::IS_PED_PERFORMING_MELEE_ACTION(p)) {
                N::PED::CLEAR_PED_TASKS(p, false);
            }
            if (s.politeCarjack && dist < 6.0f && N::PED::IS_PED_IN_COMBAT(p, player) && !N::PED::IS_PED_IN_ANY_VEHICLE(p)) {
                N::PED::SET_PED_COMBAT_ATTRIBUTES(p, 46, false);
                N::PED::TASK_FLEE_PED(p, player, 0, 0);
            }
            if (s.noPedCarDodging) N::PED::SET_PED_CONFIG_FLAG(p, 0x1DD, true);
            if (s.npcDanceParty && !N::PED::GET_IS_ANIMAL(p) && !N::PED::IS_PED_IN_ANY_VEHICLE(p) && dist < 32.0f) {
                const auto& dp = data::kEmotePresets[i % 14];
                shades::engine::ScriptCtxGuard ctx;
                if (!N::STREAMING::HAS_ANIM_DICT_LOADED(dp.dictHash)) N::STREAMING::REQUEST_ANIM_DICT(dp.dictHash);
                else if (g_dancePartyAccum >= 2.0f) N::PED::TASK_PLAY_ANIM(p, dp.dictHash, dp.clipHash, 0.25f, 0.25f, -1, 1ull);
            }
            if (s.freezeNearbyWorld) N::ENTITY::FREEZE_ENTITY_POSITION(p, true);
            if (s.worldZeroGFloat && dist < 42.0f && !N::PED::IS_PED_IN_ANY_VEHICLE(p)) {
                // Safe pure-velocity zero-G buoyancy (never calls faulting SET_PED_GRAVITY)
                if (!N::ENTITY::IS_ENTITY_IN_AIR(p)) N::PED::SET_PED_TO_RAGDOLL(p, 1200, 2200);
                Vec3 pv = N::ENTITY::GET_ENTITY_VELOCITY(p);
                float nz = std::clamp(pv.z + 0.55f, 1.1f, 3.4f);
                N::ENTITY::SET_ENTITY_VELOCITY(p, { pv.x * 0.96f, pv.y * 0.96f, nz, 0.0f });
            }
            if (s.tornadoVortex) {
                Vec3 toV = vSub(vortexPos, ep);
                Vec3 tang = vNorm({ -toV.y, toV.x, 0, 0 });
                N::ENTITY::SET_ENTITY_VELOCITY(p, vAdd(vScale(vNorm(toV), 14.f), vAdd(vScale(tang, 16.f), { 0, 0, 6.f, 0 })));
            }
            if (s.repelForceField && dist < 24.0f) {
                N::PED::SET_PED_TO_RAGDOLL(p, 1000, 2000);
                N::ENTITY::SET_ENTITY_VELOCITY(p, vAdd(vScale(vNorm(diff), 22.f), { 0, 0, 6.f, 0 }));
            }
            if (s.pedGravityOrbit && dist < 28.0f) {
                float a = g_simTime * 1.8f + (float)i * 0.7f;
                Vec3 tgt{ pPos.x + std::cos(a) * 6.5f, pPos.y + std::sin(a) * 6.5f, pPos.z + 2.8f, 0 };
                N::ENTITY::SET_ENTITY_VELOCITY(p, vScale(vSub(tgt, ep), 5.0f));
            }
            // Experimental: Time-Freeze Bubble
            if (s.expTimeFreezeBubble) {
                bool inside = (dist <= s.expBubbleRadius);
                N::ENTITY::FREEZE_ENTITY_POSITION(p, inside);
            }
        }
    }

    // Pool Loop: Vehicles (Chaos + Traffic + Domino Chain Traffic + Time-Freeze Bubble)
    if (needVehAuraLoop) for (int i = 0; i < vehN; ++i) {
        Vehicle v(g_vehBuf[i]);
        if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
        Vec3 vp = N::ENTITY::GET_ENTITY_COORDS(v, true);
        Vec3 diff = vSub(vp, pPos);
        float dist = vLen(diff);

        if (s.distantTrafficLod && dist > 25.0f) N::VEHICLE::SET_VEHICLE_LOD_MULTIPLIER(v, 0.35f);
        if (dist > 75.0f) continue;

        if (s.ghostThroughTraffic && inVeh && dist < 20.0f) N::ENTITY::SET_ENTITY_NO_COLLISION_ENTITY(veh, v, true);
        if (s.trafficPlowAura && inVeh && dist < 14.0f) N::ENTITY::SET_ENTITY_VELOCITY(v, vAdd(vScale(vNorm(diff), 28.f), { 0, 0, 8.f, 0 }));
        if (s.impactShockwaveBumper && inVeh && dist < 12.0f && N::ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING(veh)) {
            N::ENTITY::SET_ENTITY_VELOCITY(v, vAdd(vScale(vNorm(diff), 36.f), { 0, 0, 12.f, 0 }));
        }
        if (s.quicksandTraffic) N::ENTITY::SET_ENTITY_MAX_SPEED(v, 2.0f);
        if (s.freezeNearbyWorld) N::ENTITY::FREEZE_ENTITY_POSITION(v, true);
        if (s.worldZeroGFloat && dist < 52.0f) {
            // Safe pure-velocity zero-G float (never calls faulting SET_VEHICLE_GRAVITY)
            N::WORLD::ACTIVATE_PHYSICS(v);
            Vec3 vv = N::ENTITY::GET_ENTITY_VELOCITY(v);
            float nz = std::clamp(vv.z + 0.45f, 1.0f, 3.6f);
            N::ENTITY::SET_ENTITY_VELOCITY(v, { vv.x * 0.97f, vv.y * 0.97f, nz, 0.0f });
            N::ENTITY::SET_ENTITY_ANGULAR_VELOCITY(v, { 0.12f, 0.09f, 0.16f, 0.0f });
        }
        if (s.tornadoVortex && dist < 50.0f) {
            Vec3 toV = vSub(vortexPos, vp); Vec3 tang = vNorm({ -toV.y, toV.x, 0, 0 });
            N::ENTITY::SET_ENTITY_VELOCITY(v, vAdd(vScale(vNorm(toV), 16.f), vAdd(vScale(tang, 18.f), { 0, 0, 7.f, 0 })));
        }
        if (s.repelForceField && dist < 28.0f) N::ENTITY::SET_ENTITY_VELOCITY(v, vAdd(vScale(vNorm(diff), 28.f), { 0, 0, 8.f, 0 }));
        if (s.vehicleMagnet && dist < 38.0f) {
            float a = g_simTime * 1.4f + (float)i * 0.9f;
            Vec3 tgt{ pPos.x + std::cos(a) * 11.0f, pPos.y + std::sin(a) * 11.0f, pPos.z + 5.0f, 0 };
            N::ENTITY::SET_ENTITY_VELOCITY(v, vScale(vSub(tgt, vp), 4.0f));
        }
        if (s.trafficChaosIdx > 0 && dist < 55.0f) {
            if (s.trafficChaosIdx == 1) N::VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, 45.0f);
            else if (s.trafficChaosIdx == 2) N::VEHICLE::SET_VEHICLE_STEER_BIAS(v, std::sin(g_simTime * 3.0f + i) * 0.8f);
            else if (s.trafficChaosIdx == 3) N::VEHICLE::SET_VEHICLE_OUT_OF_CONTROL(v, false, false);
            else if (s.trafficChaosIdx == 4) N::VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 5.0f);
            else if (s.trafficChaosIdx == 5) N::PED::TASK_EVERYONE_LEAVE_VEHICLE(v, false);
        }
        // Experimental: Time-Freeze Bubble
        if (s.expTimeFreezeBubble) {
            bool inside = (dist <= s.expBubbleRadius);
            N::ENTITY::FREEZE_ENTITY_POSITION(v, inside);
        }
        // Experimental: Domino Chain Traffic
        if (s.expDominoTraffic && N::ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING(v) && N::ENTITY::_GET_COLLISION_INTENSITY(v) > 2.0f) {
            Vec3 vf = N::ENTITY::GET_ENTITY_FORWARD_VECTOR(v);
            N::ENTITY::APPLY_FORCE_TO_ENTITY(v, 1, vAdd(vScale(vf, s.expDominoImpulse * 0.5f), { 0, 0, 4.0f, 0 }), { 0, 0, 0, 0 });
        }
    }

    // Smart Loot Magnet
    if (s.smartLootMagnet) {
        for (int i = 0; i < objN; ++i) {
            Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o)) continue;
            if (!data::lookupLootByModel(N::ENTITY::GET_ENTITY_MODEL(o))) continue;
            Vec3 op = N::ENTITY::GET_ENTITY_COORDS(o, false);
            if (vLen(vSub(op, pPos)) < 35.0f) {
                N::ENTITY::SET_ENTITY_DYNAMIC(o, true);
                N::ENTITY::SET_ENTITY_VELOCITY(o, vScale(vNorm(vSub(pPos, op)), 12.0f));
            }
        }
    }

    // Dance party timer
    if (s.npcDanceParty) { g_dancePartyAccum += ft; if (g_dancePartyAccum > 2.05f) g_dancePartyAccum = 0.0f; }
    else g_dancePartyAccum = 2.0f;

    // Camera, Filters & Visuals (95 Timecycles, 16 Official Screen Filters, 4 FPS Presets, Focus FX)
    if (s.nightVision != g_prevNightVision) {
        N::GRAPHICS::SET_NIGHTVISION(s.nightVision);
        g_prevNightVision = s.nightVision;
    }
    if (s.focusScreenFx != g_prevFocusFx) {
        if (s.focusScreenFx) N::GRAPHICS::ANIMPOSTFX_PLAY(0xC9B1AD37u, 0);
        else N::GRAPHICS::ANIMPOSTFX_STOP(0xC9B1AD37u);
        g_prevFocusFx = s.focusScreenFx;
    }
    if (s.timecycleFilterIdx != g_prevTimecycleIdx || std::fabs(s.filterStrength - g_prevFilterStrength) > 0.02f) {
        constexpr int tn = (int)(sizeof(data::kTimecycleFilters) / sizeof(data::kTimecycleFilters[0]));
        int idx = std::clamp(s.timecycleFilterIdx, 0, tn - 1);
        if (idx == 0) {
            if (s.smoothFilterFade) N::GRAPHICS::SET_TRANSITION_OUT_OF_TIMECYCLE_MODIFIER(0.6f);
            else N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        } else {
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(s.filterStrength);
            if (s.smoothFilterFade && g_prevTimecycleIdx != 0 && g_prevTimecycleIdx != idx)
                N::GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(data::kTimecycleFilters[idx].hash, 0.6f);
            else
                N::GRAPHICS::SET_TIMECYCLE_MODIFIER(data::kTimecycleFilters[idx].hash);
            N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(s.filterStrength);
        }
        g_prevTimecycleIdx = idx;
        g_prevFilterStrength = s.filterStrength;
    }
    if (s.officialScreenFilterIdx != g_prevOfficialFilterIdx) {
        constexpr int sn = (int)(sizeof(data::kOfficialScreenFilters) / sizeof(data::kOfficialScreenFilters[0]));
        if (g_prevOfficialFilterIdx > 0 && g_prevOfficialFilterIdx < sn)
            N::GRAPHICS::ANIMPOSTFX_STOP(data::kOfficialScreenFilters[g_prevOfficialFilterIdx].hash);
        int idx = std::clamp(s.officialScreenFilterIdx, 0, sn - 1);
        if (idx > 0) N::GRAPHICS::ANIMPOSTFX_PLAY(data::kOfficialScreenFilters[idx].hash, 0);
        g_prevOfficialFilterIdx = idx;
    }
    if (s.fpsClarityPresetIdx != g_prevFpsPresetIdx) {
        constexpr int fn = (int)(sizeof(data::kFpsClarityPresets) / sizeof(data::kFpsClarityPresets[0]));
        int idx = std::clamp(s.fpsClarityPresetIdx, 0, fn - 1);
        if (idx == 0) N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        else { N::GRAPHICS::SET_TIMECYCLE_MODIFIER(data::kFpsClarityPresets[idx].hash); N::GRAPHICS::SET_TIMECYCLE_MODIFIER_STRENGTH(1.0f); }
        g_prevFpsPresetIdx = idx;
    }
    if (s.autoClearScreenGrade && s.timecycleFilterIdx == 0 && s.fpsClarityPresetIdx == 0) {
        if (N::GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() >= 0) N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    }
    if (s.forceFirstPerson || g_prevForceFirstPerson) {
        N::CAMERA::SET_FIRST_PERSON_VIEW(s.forceFirstPerson);
        g_prevForceFirstPerson = s.forceFirstPerson;
    }
    if (s.followCamDistIdx > 0) N::CAMERA::SET_FOLLOW_CAM_DISTANCE(s.followCamDistIdx - 1);
    if (s.noCameraShake) N::CAMERA::STOP_GAMEPLAY_CAM_SHAKING(true);
    if (s.hardLockFollowDist && s.followCamDistIdx > 0) N::CAMERA::_FORCE_FOLLOW_CAM_DISTANCE_OVERRIDE(s.followCamDistIdx - 1);
    if (s.gameplayCamRigIdx == 1) N::CAMERA::_SET_GAMEPLAY_CAM_RELATIVE_HEADING_AND_PITCH(std::fmod(g_simTime * 45.0f, 360.0f), -12.0f, 0.25f);
    else if (s.gameplayCamRigIdx == 2) N::CAMERA::_SET_GAMEPLAY_CAM_RELATIVE_HEADING_AND_PITCH(180.0f, 0.0f, 0.5f);
    else if (s.gameplayCamRigIdx == 3) N::CAMERA::_SET_GAMEPLAY_CAM_RELATIVE_HEADING_AND_PITCH(0.0f, -82.0f, 0.5f);

    if (s.ghostHighway) { N::WORLD::DISABLE_AMBIENT_ROAD_POPULATION(true, true); g_prevGhostHw = true; }
    else if (g_prevGhostHw) { N::WORLD::ENABLE_AMBIENT_ROAD_POPULATION(); g_prevGhostHw = false; }
    if (std::fabs(s.pedDensity - 1.0f) > 0.01f) N::WORLD::SET_PED_DENSITY_MULTIPLIER(s.pedDensity);
    if (std::fabs(s.trafficDensity - 1.0f) > 0.01f) N::WORLD::SET_VEHICLE_DENSITY_MULTIPLIER(s.trafficDensity);
    if (std::fabs(s.parkedDensity - 1.0f) > 0.01f) N::WORLD::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(s.parkedDensity);
    if (std::fabs(s.movingTrafficDensity - 1.0f) > 0.01f) N::WORLD::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(s.movingTrafficDensity);
    if (std::fabs(s.scenarioPedDensity - 1.0f) > 0.01f) N::WORLD::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(s.scenarioPedDensity);
    if (!s.randomCops) N::WORLD::SET_CREATE_RANDOM_COPS(false);
    if (!s.randomTrains) N::WORLD::SET_RANDOM_TRAINS(false);
    if (!s.randomBoats) N::WORLD::SET_RANDOM_BOATS(false);

    // ---- 6. WEATHER, CLOCK & RADIO ----
    // Safe zero-fault clock freeze (avoids broken 0x6D40C881B2E5A6F3 PAUSE_CLOCK fault in ScriptHookVI v1.0)
    if (s.freezeClock) {
        if (!g_prevFreezeClock) {
            g_frozenClockH = N::CLOCK::GET_CLOCK_HOURS();
            g_frozenClockM = N::CLOCK::GET_CLOCK_MINUTES();
            g_freezeClockTick = 0;
        }
        if (++g_freezeClockTick >= 20) {
            g_freezeClockTick = 0;
            N::CLOCK::SET_CLOCK_TIME(g_frozenClockH, g_frozenClockM, 0);
        }
    }
    g_prevFreezeClock = s.freezeClock;

    if (s.syncSystemClock) { SYSTEMTIME st{}; GetLocalTime(&st); N::CLOCK::SET_CLOCK_TIME(st.wHour, st.wMinute, st.wSecond); }
    if (s.clockSpeedIdx != g_prevClockSpeedIdx) {
        static constexpr int kClockMs[6] = { 60000, 15000, 5000, 1000, 200, 33 };
        N::CLOCK::SET_MILLISECONDS_PER_GAME_MINUTE(kClockMs[std::clamp(s.clockSpeedIdx, 0, 5)]);
        g_prevClockSpeedIdx = s.clockSpeedIdx;
    }
    if (s.lockWeather != g_prevLockWeather) { N::WEATHER::SET_WEATHER_LOCK(s.lockWeather); g_prevLockWeather = s.lockWeather; }
    if (s.windSpeed >= 0.0f) N::WEATHER::SET_WIND_SPEED(s.windSpeed);
    if (s.rainIntensity >= 0.0f) N::WEATHER::SET_RAIN(s.rainIntensity);
    if (s.roadWetness >= 0.0f) N::WEATHER::SET_ROAD_WETNESS(s.roadWetness);
    if (s.puddleLevel >= 0.0f) N::WEATHER::SET_PUDDLES(s.puddleLevel);
    if (s.calmOcean) N::WEATHER::SET_WATER_CALM_ZONE_ENTITY(player);
    if (std::fabs(s.seaLevelOffset) > 0.1f) N::WEATHER::SET_SEA_LEVEL_OFFSET(s.seaLevelOffset);
    if (s.oceanBeaufort >= 0) N::WEATHER::SET_OCEAN_BEAUFORT(s.oceanBeaufort, true);
    if (std::fabs(s.waveCalmDecay - 1.0f) > 0.05f) N::WEATHER::SET_OCEAN_WAVE_CALM_SCALER(s.waveCalmDecay);

    if (s.mobileRadio != g_prevMobileRadio) {
        g_prevMobileRadio = s.mobileRadio;
        g_mobileRadioWatchdog = 0;
        if (s.mobileRadio) {
            // Always tune explicitly to selected station on foot so Mobile Radio starts playing immediately!
            tuneRadioFully(s, player, veh, inVeh, inVeh ? resolveActiveStationHash(s) : selectedRadioHash(s));
        } else {
            shades::engine::ScriptCtxGuard ctx;
            N::AUDIO::SET_AUDIO_FLAG(0, false);
            N::AUDIO::SET_PED_MOBILE_RADIO(player, false);
            if (!inVeh) N::AUDIO::TURN_ENTITY_RADIO_OFF(player, true);
        }
    } else if (s.mobileRadio && !inVeh) {
        if (g_prevInVehForRadio) {
            // Exited vehicle while Mobile Radio is ON -> immediately re-attach entity radio to player ped!
            tuneRadioFully(s, player, veh, false, selectedRadioHash(s));
            g_mobileRadioWatchdog = 0;
        } else if (++g_mobileRadioWatchdog >= 60) {
            // Keep-alive watchdog: if GTA VI muted/killed on-foot radio after weapon swap, ped swap or interior, revive it!
            g_mobileRadioWatchdog = 0;
            if (!N::AUDIO::IS_RADIO_ACTIVE()) {
                tuneRadioFully(s, player, veh, false, selectedRadioHash(s));
            }
        }
    }
    g_prevInVehForRadio = inVeh;
    if (g_prevRadioStationIdx < 0) {
        g_prevRadioStationIdx = s.radioStationIdx;
    } else if (s.radioStationIdx != g_prevRadioStationIdx) {
        // Auto-tune immediately when user picks a new station from the Radio dropdown!
        g_prevRadioStationIdx = s.radioStationIdx;
        constexpr int rn = (int)(sizeof(data::kRadioPresets) / sizeof(data::kRadioPresets[0]));
        const auto& rp = data::kRadioPresets[std::clamp(s.radioStationIdx, 0, rn - 1)];
        tuneRadioFully(s, player, veh, inVeh, rp.hash);
        pushToast(std::string("Tuned: ") + rp.label);
    }
    if (s.mutePoliceScanner != g_prevMutePoliceScanner) { N::AUDIO::SET_POLICE_SCANNER_ENABLED(!s.mutePoliceScanner); g_prevMutePoliceScanner = s.mutePoliceScanner; }
    if (s.persistentCarConv != g_prevPersistentCarConv) { N::AUDIO::SET_VEHICLE_CONVERSATIONS_PERSIST(s.persistentCarConv); g_prevPersistentCarConv = s.persistentCarConv; }

    // ---- 7. HUD / SETTINGS NATIVES ----
    if (s.minimapZoomOverride != g_prevMinimapZoom) { N::MAP::_SET_MINIMAP_ZOOM_OVERRIDE(s.minimapZoomOverride); g_prevMinimapZoom = s.minimapZoomOverride; }
    if (s.hideAltimeter != g_prevHideAltimeter) { N::MAP::_SET_MINIMAP_ALTIMETER_HIDE(s.hideAltimeter); g_prevHideAltimeter = s.hideAltimeter; }
    if (!s.gfxHideHud && s.hideInfoCards != g_prevHideInfoCards) { N::HUD::_SET_SHOW_INFO_CARD(0, !s.hideInfoCards); g_prevHideInfoCards = s.hideInfoCards; }
    if (!s.gfxHideHud && s.movieSubtitles != g_prevMovieSubtitles) { N::HUD::ENABLE_MOVIE_SUBTITLES(s.movieSubtitles); g_prevMovieSubtitles = s.movieSubtitles; }
    if (s.autoClearSpinner && N::HUD::BUSYSPINNER_IS_ON()) N::GRAPHICS::BUSYSPINNER_OFF();

    // OOTB Game Blip Sprite HUD + OOTB Sprite ESP Mode (via TXD::kTxdBlip + GRAPHICS::DRAW_SPRITE_UV)
    if (s.showLiveBlipSprite || (s.espDrawModeIdx >= 1 && (s.espPeds || s.espVehicles || s.espItems || s.espWildlife))) {
        if (!N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) N::TXD::REQUEST_STREAMED_TXD(N::TXD::kTxdBlip, true);
        else {
            N::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER(4);
            if (s.showLiveBlipSprite) {
                N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipWantedStar, 0.965f, 0.045f, 0.024f, 0.042f, 0.0f, 122, 186, 164, 235);
            }
        }
    }

    // ---- 8. BUILD THREAD-SAFE HUD SNAPSHOT (Slow telemetry throttled to ~2 Hz for max FPS!) ----
    const bool menuOpenNow = g_menuOpen.load();
    const int slowInterval = menuOpenNow ? 8 : 20;
    if (++g_slowHudTick >= slowInterval) {
        g_slowHudTick = 0;
        g_slowHudCache.controllerConnected = featPad.connected || (N::PAD::GET_CONTROL_VALUE(0, 0x4D8FB4C1u) != 127 || N::PAD::GET_CONTROL_VALUE(0, 0xFDA83190u) != 127);
        g_slowHudCache.isOutside = N::INTERIOR::IS_COLLISION_MARKED_OUTSIDE(player);
        g_slowHudCache.clockH = N::CLOCK::GET_CLOCK_HOURS();
        g_slowHudCache.clockM = N::CLOCK::GET_CLOCK_MINUTES();
        g_slowHudCache.use24h = s.autoMatchUnits ? N::HUD::SHOULD_USE_24_HOUR_CLOCK() : true;
        g_slowHudCache.useMetric = s.autoMatchUnits ? N::HUD::SHOULD_USE_METRIC_MEASUREMENTS() : true;
        if (menuOpenNow) {
            g_slowHudCache.wantedScore = N::PLAYER::GET_WANTED_SCORE(player);
            g_slowHudCache.witnessesActive = N::PLAYER::ARE_WITNESSES_ACTIVE(player);
            g_slowHudCache.windSpeed = N::WEATHER::GET_WIND_SPEED();
            g_slowHudCache.rainLevel = N::WEATHER::GET_RAIN_LEVEL();
            g_slowHudCache.cityDensity = N::WORLD::GET_CITY_DENSITY();

            Hash stH = N::AUDIO::GET_PLAYER_RADIO_STATION();
            g_slowHudCache.radioActive = N::AUDIO::IS_RADIO_ACTIVE();
            g_slowHudCache.musicPlaying = N::AUDIO::AUDIO_IS_MUSIC_PLAYING();
            g_slowHudCache.trackElapsed = N::AUDIO::GET_TRACK_ELAPSED(stH);
            g_slowHudCache.trackDuration = N::AUDIO::GET_TRACK_DURATION(stH);
            g_slowHudCache.trackHash = N::AUDIO::GET_RADIO_TRACK_LABEL_HASH(stH);
            g_slowHudCache.radioStationName[0] = '\0';
            for (const auto& rp : data::kRadioPresets) {
                if (rp.hash == stH) { std::snprintf(g_slowHudCache.radioStationName, sizeof(g_slowHudCache.radioStationName), "%s", rp.label); break; }
            }

            g_slowHudCache.poolPeds = shades::engine::pools::getLiveCount(0);
            g_slowHudCache.poolVehs = shades::engine::pools::getLiveCount(1);
            g_slowHudCache.poolObjs = shades::engine::pools::getLiveCount(2);
            g_slowHudCache.streamReqs = N::STREAMING::GET_NUMBER_OF_STREAMING_REQUESTS();
            g_slowHudCache.nativeCount = shviGetNativeCount();
        }
        g_slowHudCache.poolsReady = poolsReady;
        g_slowHudCache.scriptTicks = shviGetTickCount();
    }

    static HudSnapshot snap;
    snap = g_slowHudCache;
    snap.espItems.clear();
    snap.radarDots.clear();
    snap.px = pPos.x; snap.py = pPos.y; snap.pz = pPos.z;
    snap.inVehicle = inVeh;
    float hRad = inVeh ? N::ENTITY::GET_ENTITY_HEADING(moveEnt) : pHeadNow;
    snap.headingDeg = std::fmod(hRad * (180.0f / kPi) + 360.0f, 360.0f);
    if (s.showMiniHud || menuOpenNow) {
        snap.speedMps = N::ENTITY::GET_ENTITY_SPEED(moveEnt);
        if (inVeh) {
            snap.vehEngHp = std::clamp(N::VEHICLE::GET_VEHICLE_ENGINE_HEALTH(veh) * 100.0f, 0.0f, 100.0f);
            snap.vehBodyHp = std::clamp(N::VEHICLE::GET_VEHICLE_BODY_HEALTH(veh) * 100.0f, 0.0f, 100.0f);
        } else {
            snap.hp = N::ENTITY::GET_ENTITY_HEALTH(player);
            snap.maxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(player);
            snap.armour = N::PED::GET_PED_ARMOUR(player);
            snap.stamina = N::PED::GET_PED_STAMINA(player);
            snap.maxStamina = N::PED::GET_PED_MAX_STAMINA(player);
        }
    }

    // Aimed Entity Inspector (uses entity_tables.h!)
    if (s.showAimInspector) {
        Entity aimed{};
        if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
            snap.hasAimedEntity = true;
            snap.aimedModelHash = N::ENTITY::GET_ENTITY_MODEL(aimed);
            snap.aimedType = N::ENTITY::GET_ENTITY_TYPE(aimed);
            snap.aimedHp = N::ENTITY::GET_ENTITY_HEALTH(aimed);
            snap.aimedMaxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(aimed);
            snap.aimedDist = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(aimed, true), pPos));
            snap.aimedSpeed = N::ENTITY::GET_ENTITY_SPEED(aimed);
            const char* nm = resolveEntityDisplayName(aimed, snap.aimedType, snap.aimedModelHash);
            std::snprintf(snap.aimedName, sizeof(snap.aimedName), "%s", nm ? nm : "Entity");
        }
    }

    // Proximity Keypad Check (within 25m)
    if (s.keypadProximityHud) {
        float bestD = 25.0f;
        for (const auto& kp : data::kKeypads) {
            float d = vLen(vSub({ kp.x, kp.y, kp.z, 0 }, pPos));
            if (d < bestD) {
                bestD = d; snap.hasNearKeypad = true; snap.nearKeypadDist = d;
                std::snprintf(snap.nearKeypadLabel, sizeof(snap.nearKeypadLabel), "%s", kp.label);
                std::snprintf(snap.nearKeypadCode, sizeof(snap.nearKeypadCode), "%s", kp.code);
            }
        }
    }

    // Tactical Radar Dots
    if (s.showTacticalRadar) {
        float ch = std::cos(hRad), sh = std::sin(hRad);
        auto addDot = [&](Vec3 ep, int kind) {
            float dx = ep.x - pPos.x, dy = ep.y - pPos.y;
            float rx = (dx * ch + dy * sh) / 65.0f;
            float ry = (-dx * sh + dy * ch) / 65.0f;
            if (rx * rx + ry * ry <= 1.0f) snap.radarDots.push_back({ rx, ry, kind });
        };
        for (int i = 0; i < pedN && snap.radarDots.size() < 48; ++i) {
            Ped p(g_pedBuf[i]); if (p != player && N::ENTITY::DOES_ENTITY_EXIST(p) && !N::ENTITY::IS_ENTITY_DEAD(p))
                addDot(N::ENTITY::GET_ENTITY_COORDS(p, true), N::PED::GET_IS_ANIMAL(p) ? 2 : 0);
        }
        for (int i = 0; i < vehN && snap.radarDots.size() < 72; ++i) {
            Vehicle v(g_vehBuf[i]); if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v))
                addDot(N::ENTITY::GET_ENTITY_COORDS(v, true), 1);
        }
    }

    // DX12 ESP Projection (normalized [0..1] screen coords scaled to DX12 viewport in shades_ui.cpp!)
    if (s.espPeds || s.espVehicles || s.espItems || s.espWildlife) {
        float vp[16]{};
        if (shviGetRenderViewProj(vp)) {
            if (s.espPeds || s.espWildlife) {
                for (int i = 0; i < pedN && snap.espItems.size() < 64; ++i) {
                    Ped p(g_pedBuf[i]); if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                    uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(p);
                    data::AnimalRarity rar = data::AnimalRarity::Normal;
                    bool isAn = N::PED::GET_IS_ANIMAL(p) || (data::lookupAnimal(mh) != nullptr);
                    if (isAn && !s.espWildlife) continue;
                    if (!isAn && !s.espPeds) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                    float d = vLen(vSub(ep, pPos)); if (d > s.espMaxDist) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d;
                        const char* nm = resolveEntityDisplayName(p, 1, mh, &rar);
                        ei.kind = isAn ? (rar != data::AnimalRarity::Normal ? 3 : 2) : 0;
                        if (rar == data::AnimalRarity::Legendary) std::snprintf(ei.label, sizeof(ei.label), "[LEG] %s", nm ? nm : "Animal");
                        else if (rar == data::AnimalRarity::Mutated) std::snprintf(ei.label, sizeof(ei.label), "[MUT] %s", nm ? nm : "Animal");
                        else std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "NPC");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            uint32_t tex = isAn ? N::TXD::kBlipTarget : N::TXD::kBlipHeart;
                            int cr = (ei.kind == 3) ? 255 : (isAn ? 80 : 122), cg = (ei.kind == 3) ? 210 : (isAn ? 220 : 186), cb = (ei.kind == 3) ? 40 : 164;
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, tex, nx, ny, 0.012f, 0.021f, 0.0f, cr, cg, cb, 220);
                        }
                    }
                }
            }
            if (s.espVehicles) {
                for (int i = 0; i < vehN && snap.espItems.size() < 96; ++i) {
                    Vehicle v(g_vehBuf[i]); if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(v, true);
                    float d = vLen(vSub(ep, pPos)); if (d > s.espMaxDist) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d; ei.kind = 1;
                        const char* nm = resolveEntityDisplayName(v, 2, N::ENTITY::GET_ENTITY_MODEL(v));
                        std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "Vehicle");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipCar, nx, ny, 0.013f, 0.022f, 0.0f, 56, 189, 248, 220);
                        }
                    }
                }
            }
            if (s.espItems) {
                for (int i = 0; i < objN && snap.espItems.size() < 120; ++i) {
                    Object o(g_objBuf[i]); if (!N::ENTITY::DOES_ENTITY_EXIST(o) || N::ENTITY::IS_ENTITY_FULLY_LOOTED(o)) continue;
                    const char* nm = data::lookupLootByModel(N::ENTITY::GET_ENTITY_MODEL(o));
                    if (s.espNamedLootOnly && !nm) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(o, false);
                    float d = vLen(vSub(ep, pPos)); if (d > std::min(80.0f, s.espMaxDist)) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d; ei.kind = 4;
                        std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "Item");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipChest, nx, ny, 0.012f, 0.021f, 0.0f, 250, 204, 21, 220);
                        }
                    }
                }
            }
        }
    }

    // ---- Phase 2..7 Submodules (Individually SEH-isolated by Crash Shield!) ----
    using CS = shades::engine::crash_shield::Slot;
    shades::engine::crash_shield::runSlot(CS::PtfxSpooner, [&]() {
        ptfx_spooner::tick(s, snap, player, veh, pPos, pHeadDeg);
    });
    shades::engine::crash_shield::runSlot(CS::Spawner, [&]() {
        spawner::tick(s, snap, player, veh, pPos, pHeadDeg);
    });
    shades::engine::crash_shield::runSlot(CS::CharSwap, [&]() {
        charswap_econ::tick(s, snap, player, veh, pPos, pHeadDeg);
    });
    shades::engine::crash_shield::runSlot(CS::CombatVeh, [&]() {
        combat_veh_tweaks::tick(s, snap, player, veh, pPos, pHeadDeg);
    });

    // ---- Phase 6: Scene Creator Studio ----
    static bool s_sceneInitDone = false;
    if (!s_sceneInitDone) { scene_creator::initDefaults(); s_sceneInitDone = true; }
    const int prevSelIdx = s.sceneSelectedIdx;
    const bool prevStudioFrozen = s.sceneFrozen;
    const float prevPlaceHead = s.scenePlaceHeading;
    const float prevRetDist = s.sceneReticleDist;
    const float prevEditOffX  = s.sceneEditOffX;
    const float prevEditOffY  = s.sceneEditOffY;
    const float prevEditOffZ  = s.sceneEditOffZ;
    const float prevEditPitch = s.sceneEditPitch;
    const float prevEditRoll  = s.sceneEditRoll;
    const float prevEditYaw   = s.sceneEditYaw;
    const bool prevEditFrz    = s.sceneEditFrozen;
    const bool prevEditInv    = s.sceneEditInvincible;
    const float prevEditSc    = s.sceneEditScale;
    const float prevEditScXY  = s.sceneEditScaleXY;
    const float prevEditScZ   = s.sceneEditScaleZ;
    const bool  prevEditVis   = s.sceneEditVisible;
    const bool  prevEditCol   = s.sceneEditCollision;
    const bool  prevEditDyn   = s.sceneEditDynamic;
    const bool  prevEditGrv   = s.sceneEditGravity;
    const bool  prevEditKck   = s.sceneEditKickable;
    const float prevEditAlp   = s.sceneEditAlpha;
    const float prevEditTnt   = s.sceneEditTintIdx;
    const float prevEditBrn   = s.sceneEditBurnLevel;
    const float prevEditMfl   = s.sceneEditMatFill;
    const float prevEditLod   = s.sceneEditLodDist;
    const float prevEditBrkSc = s.sceneEditBreakScale;
    const float prevEditVDirt = s.sceneEditVehDirt;
    const float prevEditVLiv  = s.sceneEditVehLivery;
    const bool  prevEditVNeon = s.sceneEditVehNeonOn;
    const int   prevEditVSec  = s.sceneEditVehSecIdx;
    const int   prevEditVNeoI = s.sceneEditVehNeonIdx;
    const int   prevActScen   = s.sceneActorScenIdx;
    const int   prevAttachBn  = s.sceneEditAttachBoneIdx;
    const bool  prevAttachCol = s.sceneEditAttachCol;
    const bool  hadBpDrag     = s.sceneBpDragPending;
    const bool hadSceneVpClick = s.sceneViewportClickPending;
    const float prevDragDX    = s.sceneDragDeltaX;
    const float prevDragDY    = s.sceneDragDeltaY;
    const float prevDragDZ    = s.sceneDragDeltaZ;
    const float prevDragYaw   = s.sceneDragRotYaw;
    const bool hadSceneDrag   = (std::fabs(prevDragDX) > 0.0001f || std::fabs(prevDragDY) > 0.0001f ||
                                 std::fabs(prevDragDZ) > 0.0001f || std::fabs(prevDragYaw) > 0.001f);
    shades::engine::crash_shield::runSlot(CS::SceneCreator, [&]() {
        scene_creator::tick(s, snap, player, veh, pPos, pHeadDeg);
    });
    // Live Current-Vehicle Native Resizer (works anytime outside Scene Studio!)
    static float s_prevLiveVehScale = 1.0f;
    if (inVeh && veh.valid()) {
        bool wantScaled = (std::fabs(s.liveVehScale - 1.0f) > 0.01f);
        if (wantScaled || std::fabs(s_prevLiveVehScale - 1.0f) > 0.01f) {
            float curXY = 1.0f, curZ = 1.0f;
            if (!shades::engine::rage::getEntityScaleNative(veh, curXY, curZ) ||
                std::fabs(curXY - s.liveVehScale) > 0.015f || std::fabs(curZ - s.liveVehScale) > 0.015f) {
                shades::engine::rage::setEntityScaleNative(veh, s.liveVehScale, s.liveVehScale, false);
            }
            s_prevLiveVehScale = s.liveVehScale;
        }
    }
    const bool sceneMutated = (s.sceneSelectedIdx != prevSelIdx) ||
                              (s.sceneFrozen != prevStudioFrozen) ||
                              (std::fabs(s.scenePlaceHeading - prevPlaceHead) > 0.01f) ||
                              (std::fabs(s.sceneReticleDist - prevRetDist) > 0.01f) ||
                              (std::fabs(s.sceneEditOffX - prevEditOffX) > 0.0005f) ||
                              (std::fabs(s.sceneEditOffY - prevEditOffY) > 0.0005f) ||
                              (std::fabs(s.sceneEditOffZ - prevEditOffZ) > 0.0005f) ||
                              (std::fabs(s.sceneEditPitch - prevEditPitch) > 0.005f) ||
                              (std::fabs(s.sceneEditRoll - prevEditRoll) > 0.005f) ||
                              (std::fabs(s.sceneEditYaw - prevEditYaw) > 0.005f) ||
                              (std::fabs(s.sceneEditScale - prevEditSc) > 0.005f) ||
                              (std::fabs(s.sceneEditScaleXY - prevEditScXY) > 0.005f) ||
                              (std::fabs(s.sceneEditScaleZ - prevEditScZ) > 0.005f) ||
                              (s.sceneEditFrozen != prevEditFrz) ||
                              (s.sceneEditInvincible != prevEditInv) ||
                              (s.sceneEditVisible != prevEditVis) ||
                              (s.sceneEditCollision != prevEditCol) ||
                              (s.sceneEditDynamic != prevEditDyn) ||
                              (s.sceneEditGravity != prevEditGrv) ||
                              (s.sceneEditKickable != prevEditKck) ||
                              (std::fabs(s.sceneEditAlpha - prevEditAlp) > 0.5f) ||
                              (std::fabs(s.sceneEditTintIdx - prevEditTnt) > 0.5f) ||
                              (std::fabs(s.sceneEditBurnLevel - prevEditBrn) > 0.01f) ||
                              (std::fabs(s.sceneEditMatFill - prevEditMfl) > 0.01f) ||
                              (std::fabs(s.sceneEditLodDist - prevEditLod) > 1.0f) ||
                              (std::fabs(s.sceneEditBreakScale - prevEditBrkSc) > 0.01f) ||
                              (std::fabs(s.sceneEditVehDirt - prevEditVDirt) > 0.01f) ||
                              (std::fabs(s.sceneEditVehLivery - prevEditVLiv) > 0.5f) ||
                              (s.sceneEditVehNeonOn != prevEditVNeon) ||
                              (s.sceneEditVehSecIdx != prevEditVSec) ||
                              (s.sceneEditVehNeonIdx != prevEditVNeoI) ||
                              (s.sceneActorScenIdx != prevActScen) ||
                              (s.sceneEditAttachBoneIdx != prevAttachBn) ||
                              (s.sceneEditAttachCol != prevAttachCol) ||
                              hadBpDrag || hadSceneVpClick || hadSceneDrag;

    // ---- Phase 7: Arthur Morgan & Horse (Experimental) ----
    static bool s_arthurInitDone = false;
    if (!s_arthurInitDone) { arthur::initDefaults(); s_arthurInitDone = true; }
    shades::engine::crash_shield::runSlot(CS::Arthur, [&]() {
        arthur::tick(s, snap, player, veh, pPos, pHeadDeg);
    });

    auto t1 = std::chrono::steady_clock::now();
    snap.scriptTickMs = std::chrono::duration<float, std::milli>(t1 - t0).count();

    // Global Emergency Panic Hotkey: Ctrl + Backspace (works anytime, menu open or closed!)
    const bool panicCombo = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) && ((GetAsyncKeyState(VK_BACK) & 0x8000) != 0);
    if (panicCombo && !g_prevPanicHotkey) {
        pushAction(ActionId::PanicResetAll);
    }
    g_prevPanicHotkey = panicCombo;

    // Instant Live Body & Relationship Sync + Auto-Save (staggered ~1.25s after boot so ScriptCtx never fires on Tick #1!)
    static int s_bodyBootDelay = 0;
    if (s_bodyBootDelay < 75) ++s_bodyBootDelay;
    if (!arthur::isMorphedAsHorse() && s_bodyBootDelay >= 75) {
        if (!g_bodySynced || g_bodyLastPedLo != player.lo) {
            g_bodyLastPedLo = player.lo;
            if (!g_bodySynced) {
                g_bodySynced = true;
                if (s.bodyStatsLoadedFromIni && s.bodyAutoLockSave) {
                    applyBodyAndRelationshipNow(player, s, true, true);
                } else {
                    int m  = N::PED::GET_ATTRIBUTE_RANK(player, 29);
                    int w  = N::PED::GET_ATTRIBUTE_RANK(player, 14);
                    int st = N::PED::GET_ATTRIBUTE_RANK(player, 19);
                    int hp = N::PED::GET_ATTRIBUTE_RANK(player, 0);
                    int sm = N::PED::GET_ATTRIBUTE_RANK(player, 1);
                    if (m >= 0 && m <= 100) s.bodyMuscleSave = m;
                    if (w >= 0 && w <= 100) s.bodyWeightSave = w;
                    if (st >= 0 && st <= 100) s.strengthStatSave = st;
                    if (hp >= 0 && hp <= 100) s.bodyHealthStatSave = hp;
                    if (sm >= 0 && sm <= 100) s.bodyStaminaStatSave = sm;
                    g_syncBodyToState = true;
                }
                g_prevBodyMuscle = s.bodyMuscleSave;
                g_prevBodyWeight = s.bodyWeightSave;
                g_prevBodyStrength = s.strengthStatSave;
                g_prevBodyHealth = s.bodyHealthStatSave;
                g_prevBodyStamina = s.bodyStaminaStatSave;
                g_prevRelLevel = s.relLevelSave;
                g_prevRelScore = s.relScoreSave;
            } else if (s.bodyAutoLockSave) {
                applyBodyAndRelationshipNow(player, s, true, true);
            }
            refreshBodyStatsReadout(player);
        }

        const bool bodyChanged = (s.bodyMuscleSave != g_prevBodyMuscle) ||
                                 (s.bodyWeightSave != g_prevBodyWeight) ||
                                 (s.strengthStatSave != g_prevBodyStrength) ||
                                 (s.bodyHealthStatSave != g_prevBodyHealth) ||
                                 (s.bodyStaminaStatSave != g_prevBodyStamina);
        const bool relChanged  = (s.relLevelSave != g_prevRelLevel) ||
                                 (s.relScoreSave != g_prevRelScore);
        if (bodyChanged || relChanged) {
            applyBodyAndRelationshipNow(player, s, bodyChanged, relChanged, true);
            g_prevBodyMuscle = s.bodyMuscleSave;
            g_prevBodyWeight = s.bodyWeightSave;
            g_prevBodyStrength = s.strengthStatSave;
            g_prevBodyHealth = s.bodyHealthStatSave;
            g_prevBodyStamina = s.bodyStaminaStatSave;
            g_prevRelLevel = s.relLevelSave;
            g_prevRelScore = s.relScoreSave;
            refreshBodyStatsReadout(player);
            g_bodySaveDebounce = 0.60f; // Auto-save cleanly once slider finishes moving!
            if (!isProtagonistPed(player)) {
                pushToast("Note: Restore Jason/Lucia for full body morph!");
            }
        }

        // Periodic Auto-Lock re-assertion every ~1.5s — ONLY re-apply body stats if drifted;
        // NEVER re-call SET_RELATIONSHIP_* in the loop (that spams GTA VI's Lucia/Jason meter HUD)!
        if (s.bodyAutoLockSave && isProtagonistPed(player) && ++g_bodyRelLockTick >= 90) {
            g_bodyRelLockTick = 0;
            bool drifted = (N::PED::GET_ATTRIBUTE_RANK(player, 29) != std::clamp(s.bodyMuscleSave, 0, 100)) ||
                           (N::PED::GET_ATTRIBUTE_RANK(player, 14) != std::clamp(s.bodyWeightSave, 0, 100)) ||
                           (N::PED::GET_ATTRIBUTE_RANK(player, 19) != std::clamp(s.strengthStatSave, 0, 100));
            if (drifted) {
                applyBodyAndRelationshipNow(player, s, true, false, false);
            }
        }

        if (++g_bodyReadoutTick >= 30) {
            g_bodyReadoutTick = 0;
            refreshBodyStatsReadout(player);
        }
        if (g_bodySaveDebounce > 0.0f) {
            g_bodySaveDebounce -= ft;
            if (g_bodySaveDebounce <= 0.0f) {
                g_bodySaveDebounce = -1.0f;
                {
                    std::lock_guard<std::mutex> lk(g_mutex);
                    g_state.bodyMuscleSave = s.bodyMuscleSave;
                    g_state.bodyWeightSave = s.bodyWeightSave;
                    g_state.strengthStatSave = s.strengthStatSave;
                    g_state.bodyHealthStatSave = s.bodyHealthStatSave;
                    g_state.bodyStaminaStatSave = s.bodyStaminaStatSave;
                    g_state.relLevelSave = s.relLevelSave;
                    g_state.relScoreSave = s.relScoreSave;
                    g_state.bodyStatsLoadedFromIni = true;
                }
                saveConfigIni(false);
            }
        }
    }
    std::snprintf(snap.bodyStatsReadout, sizeof(snap.bodyStatsReadout), "%s", g_bodyReadoutCache);
    std::snprintf(snap.chopshopStatus, sizeof(snap.chopshopStatus), "%s", g_chopshopStatusCache);
    std::snprintf(snap.chaosEventLabel, sizeof(snap.chaosEventLabel), "%s", g_chaosEventCache);
    std::snprintf(snap.zombieStatus, sizeof(snap.zombieStatus), "%s", g_zombieStatusCache);

    // ---- Shades v2.0 Subsystems (each SEH-isolated in its own CrashShield slot, lazy catalog starts after 35-frame warmup!) ----
    static int s_v2CatalogDelay = 0;
    if (s_v2CatalogDelay < 35) {
        if (++s_v2CatalogDelay >= 35) {
            catalog::startAsyncLoad();
            sdata::startAsyncLoad();
        }
    }
    shades::engine::crash_shield::runSlot(CS::InventoryArmory, [&]() {
        inventory_armory::tick(s, snap, player);
    });
    shades::engine::crash_shield::runSlot(CS::MetaTuning, [&]() {
        meta_tuning::tick(s, snap, player, veh, inVeh, pPos, ft);
    });
    shades::engine::crash_shield::runSlot(CS::WardrobeMorphs, [&]() {
        wardrobe_morphs::tick(s, snap, player);
    });
    shades::engine::crash_shield::runSlot(CS::WorldMissions, [&]() {
        world_missions::tick(s, snap, player, veh, inVeh, ft);
    });
    shades::engine::crash_shield::runSlot(CS::VehCustomsV2, [&]() {
        vehicle_customs_v2::tick(s, veh, inVeh, ft);
    });

    // ---- Zero-Lag Session Telemetry, 1 Hz Mission Script Watcher & F10 Bug-Mark ----
    shades::engine::crash_shield::runSlot(CS::Telemetry, [&]() {
        telemetry::tick(s, player, veh, inVeh, pPos, pHeadDeg, snap.scriptTickMs);
    });
    shades::engine::crash_shield::pumpLogsAndHud(snap);

    {
        std::lock_guard<std::mutex> lk(g_mutex);
        std::swap(g_hud, snap);
        g_state.ptfxBodyAura = s.ptfxBodyAura;
        g_state.ptfxWheelTrails = s.ptfxWheelTrails;
        g_state.ptfxGhostRider = s.ptfxGhostRider;
        g_state.targetCashAmount = s.targetCashAmount;
        g_state.charSwapIdx = s.charSwapIdx;
        g_state.freeCamEnabled = s.freeCamEnabled;
        g_state.engineTweaks = s.engineTweaks;
        // Only sync action-mutated fields when an action actually ran (prevents slow ticks from overwriting UI toggle clicks!)
        if (hasActions) {
            g_state.savedSlots = s.savedSlots;
            g_state.wantedLevel = s.wantedLevel;
            g_state.weatherPresetIdx = s.weatherPresetIdx;
            g_state.clockHour = s.clockHour;
            g_state.clockMinute = s.clockMinute;
            g_state.menuPosX = s.menuPosX;
            g_state.menuPosY = s.menuPosY;
            g_state.ptfxAutoPulseFreq = s.ptfxAutoPulseFreq;
            g_state.ptfxRainbowMode = s.ptfxRainbowMode;
            g_state.sceneStudioCam = s.sceneStudioCam;
            g_state.sceneFrozen = s.sceneFrozen;
            g_state.sceneSelectedIdx = s.sceneSelectedIdx;
        }
        if (hadSceneVpClick) {
            g_state.sceneViewportClickPending = false;
        }
        if (hadBpDrag) {
            g_state.sceneBpDragPending = false;
            g_state.sceneBpDragSrcUid = 0;
            g_state.sceneBpDragDstUid = 0;
        }
        if (hadSceneDrag) {
            g_state.sceneDragDeltaX -= prevDragDX;
            g_state.sceneDragDeltaY -= prevDragDY;
            g_state.sceneDragDeltaZ -= prevDragDZ;
            g_state.sceneDragRotYaw -= prevDragYaw;
            if (std::fabs(g_state.sceneDragDeltaX) < 0.0001f) g_state.sceneDragDeltaX = 0.0f;
            if (std::fabs(g_state.sceneDragDeltaY) < 0.0001f) g_state.sceneDragDeltaY = 0.0f;
            if (std::fabs(g_state.sceneDragDeltaZ) < 0.0001f) g_state.sceneDragDeltaZ = 0.0f;
            if (std::fabs(g_state.sceneDragRotYaw) < 0.001f)  g_state.sceneDragRotYaw = 0.0f;
        }
        if (hasActions || sceneMutated) {
            g_state.sceneFrozen = s.sceneFrozen;
            g_state.sceneSelectedIdx = s.sceneSelectedIdx;
            g_state.scenePlaceHeading = s.scenePlaceHeading;
            g_state.sceneReticleDist = s.sceneReticleDist;
            g_state.sceneEditOffX = s.sceneEditOffX;
            g_state.sceneEditOffY = s.sceneEditOffY;
            g_state.sceneEditOffZ = s.sceneEditOffZ;
            g_state.sceneEditPitch = s.sceneEditPitch;
            g_state.sceneEditRoll = s.sceneEditRoll;
            g_state.sceneEditYaw = s.sceneEditYaw;
            g_state.sceneEditFrozen = s.sceneEditFrozen;
            g_state.sceneEditInvincible = s.sceneEditInvincible;
            g_state.sceneEditScale = s.sceneEditScale;
            g_state.sceneEditScaleXY = s.sceneEditScaleXY;
            g_state.sceneEditScaleZ = s.sceneEditScaleZ;
            g_state.sceneEditVisible = s.sceneEditVisible;
            g_state.sceneEditCollision = s.sceneEditCollision;
            g_state.sceneEditDynamic = s.sceneEditDynamic;
            g_state.sceneEditGravity = s.sceneEditGravity;
            g_state.sceneEditKickable = s.sceneEditKickable;
            g_state.sceneEditAlpha = s.sceneEditAlpha;
            g_state.sceneEditTintIdx = s.sceneEditTintIdx;
            g_state.sceneEditBurnLevel = s.sceneEditBurnLevel;
            g_state.sceneEditMatFill = s.sceneEditMatFill;
            g_state.sceneEditLodDist = s.sceneEditLodDist;
            g_state.sceneEditBreakScale = s.sceneEditBreakScale;
            g_state.sceneEditVehDirt = s.sceneEditVehDirt;
            g_state.sceneEditVehLivery = s.sceneEditVehLivery;
            g_state.sceneEditVehNeonOn = s.sceneEditVehNeonOn;
            g_state.sceneEditVehPaintIdx = s.sceneEditVehPaintIdx;
            g_state.sceneEditVehSecIdx = s.sceneEditVehSecIdx;
            g_state.sceneEditVehNeonIdx = s.sceneEditVehNeonIdx;
            g_state.sceneActorScenIdx = s.sceneActorScenIdx;
            g_state.sceneEditFxPresetIdx = s.sceneEditFxPresetIdx;
            g_state.sceneEditFxScale = s.sceneEditFxScale;
            g_state.sceneEditFxPulse = s.sceneEditFxPulse;
            g_state.sceneActorKitIdx = s.sceneActorKitIdx;
            g_state.sceneActorAnimIdx = s.sceneActorAnimIdx;
            g_state.sceneActorFactionIdx = s.sceneActorFactionIdx;
            g_state.sceneActorRoleIdx = s.sceneActorRoleIdx;
            g_state.sceneActorSpeechIdx = s.sceneActorSpeechIdx;
            g_state.sceneEditAttachBoneIdx = s.sceneEditAttachBoneIdx;
            g_state.sceneEditAttachCol = s.sceneEditAttachCol;
        }
        if (g_syncBodyToState) {
            g_syncBodyToState = false;
            g_state.bodyMuscleSave = s.bodyMuscleSave;
            g_state.bodyWeightSave = s.bodyWeightSave;
            g_state.strengthStatSave = s.strengthStatSave;
            g_state.bodyHealthStatSave = s.bodyHealthStatSave;
            g_state.bodyStaminaStatSave = s.bodyStaminaStatSave;
            g_state.relLevelSave = s.relLevelSave;
            g_state.relScoreSave = s.relScoreSave;
        }
        if (g_syncConflictResolve) {
            g_syncConflictResolve = false;
            g_state.noclip = s.noclip;
            g_state.freeCamEnabled = s.freeCamEnabled;
            g_state.superRun = s.superRun;
            g_state.ghostThroughTraffic = s.ghostThroughTraffic;
            g_state.freezeNearbyWorld = s.freezeNearbyWorld;
            g_state.syncSystemClock = s.syncSystemClock;
            g_state.npcRiotMode = s.npcRiotMode;
            g_state.allPedsFlee = s.allPedsFlee;
            g_state.playerOutlineGlow = s.playerOutlineGlow;
        }
        if (g_syncPanicReset) {
            g_syncPanicReset = false;
            // Preserve UI appearance, HUD prefs, saved body/relationship & teleports; reset ALL active gameplay mods!
            static ShadesState fresh;
            fresh = ShadesState{};
            fresh.themeIdx = g_state.themeIdx;
            fresh.layoutIdx = g_state.layoutIdx;
            fresh.bannerStyleIdx = g_state.bannerStyleIdx;
            fresh.cornerRadius = g_state.cornerRadius;
            fresh.panelAlpha = g_state.panelAlpha;
            fresh.uiScale = g_state.uiScale;
            fresh.menuPosX = g_state.menuPosX;
            fresh.menuPosY = g_state.menuPosY;
            fresh.expShimmer = g_state.expShimmer;
            fresh.expActiveHud = g_state.expActiveHud;
            fresh.expSpring = g_state.expSpring;
            fresh.expCompact = g_state.expCompact;
            fresh.lockControlsOpen = g_state.lockControlsOpen;
            fresh.controllerOpenCombo = g_state.controllerOpenCombo;
            fresh.controllerMenuNav = g_state.controllerMenuNav;
            fresh.showMiniHud = g_state.showMiniHud;
            fresh.showTacticalRadar = g_state.showTacticalRadar;
            fresh.showTopCompass = g_state.showTopCompass;
            fresh.showAimInspector = g_state.showAimInspector;
            fresh.sessionTelemetryLog = g_state.sessionTelemetryLog;
            fresh.bodyMuscleSave = g_state.bodyMuscleSave;
            fresh.bodyWeightSave = g_state.bodyWeightSave;
            fresh.strengthStatSave = g_state.strengthStatSave;
            fresh.bodyHealthStatSave = g_state.bodyHealthStatSave;
            fresh.bodyStaminaStatSave = g_state.bodyStaminaStatSave;
            fresh.relLevelSave = g_state.relLevelSave;
            fresh.relScoreSave = g_state.relScoreSave;
            fresh.bodyAutoLockSave = false;
            fresh.bodyStatsLoadedFromIni = g_state.bodyStatsLoadedFromIni;
            fresh.savedSlots = g_state.savedSlots;
            g_state = fresh;
        }
        if (g_syncChaosReset) {
            g_syncChaosReset = false;
            g_state.tornadoVortex = false;
            g_state.repelForceField = false;
            g_state.vehicleMagnet = false;
            g_state.pedGravityOrbit = false;
            g_state.meteorShower = false;
            g_state.npcRiotMode = false;
            g_state.worldZeroGFloat = false;
            g_state.freezeNearbyWorld = false;
            g_state.drunkCityAura = false;
            g_state.allPedsFlee = false;
            g_state.zeusStormAura = false;
            g_state.expTimeFreezeBubble = false;
            g_state.expDominoTraffic = false;
            g_state.zombieApocalypse = false;
            g_state.zombieHordeAuto = false;
            g_state.zombieAtmosphere = false;
            g_state.chaosModeEnabled = false;
            g_state.npcDanceParty = false;
            g_state.pacifyHandsUpAura = false;
            g_state.piedPiperCrowd = false;
            g_state.stareDownAura = false;
            g_state.gangWars = false;
            g_state.trafficChaosIdx = 0;
            g_state.worldTimeScale = 1.0f;
            g_state.worldGravityIdx = 0;
        }
    }

    if (g_configSavePending.exchange(false, std::memory_order_acq_rel)) {
        saveConfigIni(false);
    }
}

void shutdownRestore() {
    if (g_configSavePending.exchange(false, std::memory_order_acq_rel)) {
        saveConfigIni(false);
    }
    // Always join background loader threads FIRST so FreeLibrary never unmaps live thread code!
    catalog::shutdown();
    sdata::shutdown();
    clearAllSpawnedZombies();
    if (g_prevZombieAtmo) {
        N::WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED(false);
        N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        g_prevZombieAtmo = false;
    }
    telemetry::shutdown();
    meta_tuning::shutdown();
    vehicle_customs_v2::shutdown();
    world_missions::shutdown();
    wardrobe_morphs::shutdown();
    inventory_armory::shutdown();
    arthur::shutdown();
    scene_creator::shutdown();
    combat_veh_tweaks::shutdown();
    charswap_econ::shutdown();
    spawner::shutdown();
    ptfx_spooner::shutdown();
    shviClearAllControlLocks();
    if (g_vegSphereHandle != 0) { N::WORLD::REMOVE_VEG_MODIFIER_SPHERE(&g_vegSphereHandle); g_vegSphereHandle = 0; }
    if (g_navBlockId != 0) { N::WORLD::REMOVE_NAVMESH_BLOCKING_OBJECT(&g_navBlockId); g_navBlockId = 0; }
    if (g_dispatchBlockId != 0) {
        N::WORLD::REMOVE_DISPATCH_SPAWN_BLOCKING_AREA(g_dispatchBlockId);
        if (g_dispatchVol != 0) N::WORLD::DELETE_VOLUME(g_dispatchVol);
        g_dispatchBlockId = 0; g_dispatchVol = 0;
    }
    for (const auto& m : g_hiddenModels) N::WORLD::REMOVE_MODEL_HIDE(m.pos, 5.0f, m.hash, false);
    g_hiddenModels.clear();
    if (g_prevChams) { N::GRAPHICS::DISABLE_ENTITYMASK(); N::GRAPHICS::SET_ENTITY_MASK_ENABLED(false); }
    if (g_prevGhostHw) N::WORLD::ENABLE_AMBIENT_ROAD_POPULATION();
    if (g_prevFocusFx) { N::GRAPHICS::ANIMPOSTFX_STOP(0xC9B1AD37u); g_prevFocusFx = false; }
    if (g_prevTimecycleIdx > 0 || g_prevFpsPresetIdx > 0) { N::GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); g_prevTimecycleIdx = 0; g_prevFpsPresetIdx = 0; }
    if (g_prevOfficialFilterIdx > 0) { N::GRAPHICS::ANIMPOSTFX_STOP_ALL(); g_prevOfficialFilterIdx = 0; }
    if (g_activeEmoteDict) { N::STREAMING::REMOVE_ANIM_DICT(g_activeEmoteDict); g_activeEmoteDict = 0; }
    if (g_activeFacialDict) { N::STREAMING::REMOVE_ANIM_DICT(g_activeFacialDict); g_activeFacialDict = 0; }
    if (g_activeMusicCueHash) { N::AUDIO::CANCEL_MUSIC_EVENT(g_activeMusicCueHash); g_activeMusicCueHash = 0; }
    N::WORLD::SET_TIME_SCALE(1.0f);
    N::WORLD::SET_GRAVITY_LEVEL(0);
    Ped pl = N::PLAYER::PLAYER_PED_ID();
    if (pl.valid() && N::ENTITY::DOES_ENTITY_EXIST(pl)) {
        N::ENTITY::FREEZE_ENTITY_POSITION(pl, false);
        N::ENTITY::SET_ENTITY_INVINCIBLE(pl, false);
        N::ENTITY::SET_ENTITY_VISIBLE(pl, true);
        N::ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION(pl, true, true);
        N::PED::RESET_PED_MOVE_RATE_OVERRIDE(pl);
    }
}

} // namespace features
} // namespace shades
