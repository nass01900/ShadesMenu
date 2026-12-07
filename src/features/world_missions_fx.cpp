#include "features/world_missions_fx.h"
#include "data/catalog_loader.h"
#include "engine/rage_engine.h"
#include "engine/world_pools.h"
#include "natives.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace shvi;
namespace N = shvi::natives;
namespace R = shades::engine::rage;

namespace shades::features::world_missions {

std::vector<std::string> g_missionChapLabels = { "All" };
std::vector<std::string> g_missionLabels     = { "(Loading 145 missions...)" };
std::vector<std::string> g_locCatLabels      = { "All" };
std::vector<std::string> g_locLabels         = { "(Loading 152 locations...)" };
std::vector<std::string> g_macroLabels       = { "(Click Scan Scripts)" };

namespace {

static bool  g_synced = false;
static int   g_curChap = -1;
static int   g_curLocCat = -1;
static float g_prevWaterOffset = 0.0f;
static int   g_prevSeaState = -1;
static float g_prevPedDens = 1.0f;
static float g_prevVehDens = 1.0f;
static bool  g_prevGhostTown = false;
static float g_prevCamFov = 0.0f;
static float g_savedGameFov = 50.0f;
static bool  g_prevFreezeWorld = false;
static int   g_missionPollTick = 0;

// Async mission .ysc script streaming state
static uint32_t    g_pendingMissionHash      = 0u;
static uint32_t    g_pendingMissionStrIdx    = 0x0FFFFFFFu;
static uint32_t    g_pendingMissionReqHandle = 0x0FFFFFFFu;
static int         g_pendingMissionTicks     = 0;
static std::string g_pendingMissionName;

static std::vector<size_t>      g_filtMissions;
static std::vector<size_t>      g_filtLocs;
static std::vector<std::string> g_macroPaths;
static std::vector<Entity>      g_frozenEntities;

static char g_missionStatusBuf[80] = "Active Mission: Free Roam";
static char g_macroStatusBuf[80]   = "Idle (scripts\\ShadesScripts\\*.ms)";

// Non-blocking tick-driven .ms macro runner
struct MacroRunner {
    bool                     running = false;
    std::string              name;
    std::vector<std::string> lines;
    size_t                   pc = 0;
    float                    waitSec = 0.0f;
    struct LoopFrame { size_t startPc; int remaining; };
    std::vector<LoopFrame>   loops;
};
static MacroRunner g_macro;

static std::string getScriptsDir() {
    HMODULE hm = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(&getScriptsDir), &hm) && hm)
    {
        char path[MAX_PATH]{};
        if (GetModuleFileNameA(hm, path, MAX_PATH) > 0) {
            std::string dir(path);
            size_t slash = dir.find_last_of("\\/");
            if (slash != std::string::npos) {
                dir.resize(slash + 1);
                dir += "ShadesScripts";
                CreateDirectoryA(dir.c_str(), nullptr);
                return dir;
            }
        }
    }
    CreateDirectoryA("scripts\\ShadesScripts", nullptr);
    return "scripts\\ShadesScripts";
}

static void scanMacroFiles() {
    std::string dir = getScriptsDir();
    std::string pat = dir + "\\*.ms";
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA(pat.c_str(), &fd);
    std::vector<std::string> names, paths;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                names.push_back(fd.cFileName);
                paths.push_back(dir + "\\" + fd.cFileName);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    if (names.empty()) names.push_back("(No .ms files in scripts\\ShadesScripts)");
    g_macroPaths = std::move(paths);
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_macroLabels = std::move(names);
    }
}

static void rebuildMissionFilter(int chapIdx, int& missionIdxRef) {
    g_filtMissions.clear();
    const auto& chaps = catalog::missionChapters();
    const auto& ms    = catalog::missions();
    if (ms.empty()) return;
    int ci = std::clamp(chapIdx, 0, std::max(0, (int)chaps.size() - 1));
    std::string want = (!chaps.empty()) ? chaps[ci] : "All";
    std::vector<std::string> labels;
    for (size_t i = 0; i < ms.size(); ++i) {
        if (ci == 0 || want == "All" || ms[i].chapter == want) {
            g_filtMissions.push_back(i);
            labels.push_back("[" + ms[i].chapter + "] " + ms[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No missions)");
    if (missionIdxRef >= (int)labels.size()) missionIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_missionLabels = std::move(labels);
    }
    g_curChap = ci;
}

static void rebuildLocFilter(int catIdx, int& locIdxRef) {
    g_filtLocs.clear();
    const auto& cats = catalog::locationCategories();
    const auto& locs = catalog::locations();
    if (locs.empty()) return;
    int ci = std::clamp(catIdx, 0, std::max(0, (int)cats.size() - 1));
    std::string want = (!cats.empty()) ? cats[ci] : "All";
    std::vector<std::string> labels;
    for (size_t i = 0; i < locs.size(); ++i) {
        if (ci == 0 || want == "All" || locs[i].category == want) {
            g_filtLocs.push_back(i);
            labels.push_back(locs[i].name);
        }
    }
    if (labels.empty()) labels.push_back("(No locations)");
    if (locIdxRef >= (int)labels.size()) locIdxRef = 0;
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_locLabels = std::move(labels);
    }
    g_curLocCat = ci;
}

static void syncCatalogOnce(ShadesState& s) {
    if (g_synced || !catalog::isLoaded()) return;
    g_synced = true;

    std::vector<std::string> chaps = catalog::missionChapters();
    std::vector<std::string> lcats = catalog::locationCategories();
    if (chaps.empty()) chaps.push_back("All");
    if (lcats.empty()) lcats.push_back("All");
    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_missionChapLabels = std::move(chaps);
        g_locCatLabels      = std::move(lcats);
    }
    rebuildMissionFilter(s.v2MissionChapIdx, s.v2MissionIdx);
    rebuildLocFilter(s.v2LocCatIdx, s.v2LocIdx);
    scanMacroFiles();
}

static void warpEntitySafe(Entity moveEnt, float x, float y, float z) {
    N::WORLD::REQUEST_COLLISION_AT_COORD(Vec3{ x, y, z, 0.0f });
    N::ENTITY::SET_ENTITY_COORDS_NO_OFFSET(moveEnt, Vec3{ x, y, z + 0.5f, 0.0f }, true, false, false, 0.0f);
}

static std::string trimCopy(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

static void stepMacro(ShadesState& s, Ped player, Vehicle veh, bool inVeh, float ft) {
    if (!g_macro.running) return;
    if (g_macro.waitSec > 0.0f) {
        g_macro.waitSec -= ft;
        return;
    }
    int budget = 16; // Execute up to 16 commands per tick until a 'wait' or EOF
    while (g_macro.running && budget-- > 0) {
        if (g_macro.pc >= g_macro.lines.size()) {
            g_macro.running = false;
            std::snprintf(g_macroStatusBuf, sizeof(g_macroStatusBuf), "Finished: %s", g_macro.name.c_str());
            pushToast("Macro finished: " + g_macro.name);
            break;
        }
        std::string raw = trimCopy(g_macro.lines[g_macro.pc++]);
        if (raw.empty() || raw[0] == '#' || (raw.size() >= 2 && raw[0] == '/' && raw[1] == '/')) continue;

        std::istringstream iss(raw);
        std::string cmd;
        iss >> cmd;
        for (char& c : cmd) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        void* localPed = R::getLocalPlayerPed();
        void* curVeh   = R::getCurrentVehicle();
        Entity moveEnt = inVeh ? Entity(veh) : Entity(player);

        if (cmd == "wait") {
            float ms = 500.0f;
            iss >> ms;
            g_macro.waitSec = std::clamp(ms / 1000.0f, 0.01f, 30.0f);
            break;
        } else if (cmd == "toast" || cmd == "print") {
            std::string rest;
            std::getline(iss, rest);
            pushToast(trimCopy(rest));
        } else if (cmd == "tp" || cmd == "teleport") {
            float x = 0, y = 0, z = 0;
            if ((iss >> x >> y >> z) && std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
                warpEntitySafe(moveEnt, x, y, z);
            }
        } else if (cmd == "heal") {
            if (localPed) { R::pedReplenishSilent(localPed); R::pedReplenishArmor(localPed); R::pedReplenishStamina(localPed); }
        } else if (cmd == "repair") {
            if (curVeh) R::vehicleRepairSilent(curVeh);
        } else if (cmd == "god") {
            std::string v; iss >> v;
            for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            bool on = (v == "1" || v == "on" || v == "true");
            s.godMode = on;
            { std::lock_guard<std::mutex> lk(g_mutex); g_state.godMode = on; }
        } else if (cmd == "wanted") {
            int lvl = 0; iss >> lvl;
            if (localPed) R::setWantedLevel(localPed, std::clamp(lvl, 0, 5));
        } else if (cmd == "water") {
            float off = 0.0f;
            if ((iss >> off) && std::isfinite(off)) {
                s.v2WaterOffset = std::clamp(off, -100.0f, 120.0f);
                R::setWaterHeightOffset(s.v2WaterOffset);
                g_prevWaterOffset = s.v2WaterOffset;
                { std::lock_guard<std::mutex> lk(g_mutex); g_state.v2WaterOffset = s.v2WaterOffset; }
            }
        } else if (cmd == "seastate") {
            int st = -1;
            if (iss >> st) {
                s.v2SeaState = std::clamp(st, -1, 12);
                R::setWaterSeaState(s.v2SeaState);
                g_prevSeaState = s.v2SeaState;
                { std::lock_guard<std::mutex> lk(g_mutex); g_state.v2SeaState = s.v2SeaState; }
            }
        } else if (cmd == "fov") {
            float f = 0.0f;
            if ((iss >> f) && std::isfinite(f)) {
                f = (f <= 0.0f) ? 0.0f : std::clamp(f, 20.0f, 130.0f);
                s.v2CamFovDeg = f;
                { std::lock_guard<std::mutex> lk(g_mutex); g_state.v2CamFovDeg = f; }
            }
        } else if (cmd == "time") {
            int h = 12, m = 0; iss >> h >> m;
            N::CLOCK::SET_CLOCK_TIME(std::clamp(h, 0, 23), std::clamp(m, 0, 59), 0);
        } else if (cmd == "giveweapon") {
            std::string hs; iss >> hs;
            uint32_t h = static_cast<uint32_t>(std::strtoull(hs.c_str(), nullptr, 0));
            if (h != 0 && localPed) R::invGiveWeapon(localPed, h, 500, true);
        } else if (cmd == "cash") {
            uint32_t amt = 0; iss >> amt;
            if (amt > 0 && localPed) R::invAddCash(localPed, amt, R::hashes::kSlotCashWallet);
        } else if (cmd == "repeat") {
            int cnt = 1; iss >> cnt;
            cnt = std::clamp(cnt, 1, 1000);
            if (g_macro.loops.size() < 16) {
                g_macro.loops.push_back(MacroRunner::LoopFrame{ g_macro.pc, cnt - 1 });
            }
        } else if (cmd == "end") {
            if (!g_macro.loops.empty()) {
                auto& top = g_macro.loops.back();
                if (top.remaining > 0) {
                    --top.remaining;
                    g_macro.pc = top.startPc;
                } else {
                    g_macro.loops.pop_back();
                }
            }
        }
    }
    if (g_macro.running) {
        std::snprintf(g_macroStatusBuf, sizeof(g_macroStatusBuf), "Running %s (%zu/%zu)",
            g_macro.name.c_str(), g_macro.pc, g_macro.lines.size());
    }
}

static void unfreezeAllTracked() {
    for (Entity e : g_frozenEntities) {
        if (e.valid() && N::ENTITY::DOES_ENTITY_EXIST(e)) {
            N::ENTITY::FREEZE_ENTITY_POSITION(e, false);
        }
    }
    g_frozenEntities.clear();
}

} // namespace

void tick(ShadesState& s, HudSnapshot& snap, Ped player, Vehicle veh, bool inVeh, float ft) {
    syncCatalogOnce(s);
    if (g_synced) {
        if (s.v2MissionChapIdx != g_curChap) rebuildMissionFilter(s.v2MissionChapIdx, s.v2MissionIdx);
        if (s.v2LocCatIdx != g_curLocCat)    rebuildLocFilter(s.v2LocCatIdx, s.v2LocIdx);
    }

    // Direct Water Height Offset & Storm Sea State
    if (std::fabs(s.v2WaterOffset - g_prevWaterOffset) > 0.05f) {
        R::setWaterHeightOffset(s.v2WaterOffset);
        g_prevWaterOffset = s.v2WaterOffset;
    }
    if (s.v2SeaState != g_prevSeaState) {
        R::setWaterSeaState(s.v2SeaState);
        g_prevSeaState = s.v2SeaState;
    }

    // Direct World Ped & Vehicle Density + Ghost Town (unified with Population sliders!)
    if (s.v2GhostTown) {
        if (!g_prevGhostTown) {
            R::setPedDensityMult(0.0f);
            R::setVehDensityMult(0.0f);
            g_prevGhostTown = true;
        }
    } else if (g_prevGhostTown) {
        R::setPedDensityMult(s.pedDensity);
        R::setVehDensityMult(s.trafficDensity);
        g_prevGhostTown = false;
        g_prevPedDens = s.pedDensity;
        g_prevVehDens = s.trafficDensity;
    } else {
        if (std::fabs(s.pedDensity - g_prevPedDens) > 0.02f) {
            R::setPedDensityMult(s.pedDensity);
            g_prevPedDens = s.pedDensity;
        }
        if (std::fabs(s.trafficDensity - g_prevVehDens) > 0.02f) {
            R::setVehDensityMult(s.trafficDensity);
            g_prevVehDens = s.trafficDensity;
        }
    }

    // Direct Live Camera FOV
    if (s.v2CamFovDeg >= 20.0f) {
        if (g_prevCamFov < 20.0f) g_savedGameFov = R::getCamFovDeg();
        R::setCamFovDeg(s.v2CamFovDeg);
        g_prevCamFov = s.v2CamFovDeg;
    } else if (g_prevCamFov >= 20.0f) {
        R::setCamFovDeg(std::clamp(g_savedGameFov, 45.0f, 65.0f));
        g_prevCamFov = 0.0f;
    }

    // Per-frame World LOD Scale override
    if (std::fabs(s.v2LodScale - 1.0f) > 0.03f) {
        R::overrideLodScaleThisFrame(s.v2LodScale);
    }

    // Freeze Nearby World (Mannequin Photo Mode) — freezes nearby peds & vehicles cleanly and restores on OFF!
    const bool wantFreeze = s.v2FreezeWorld || s.freezeNearbyWorld;
    if (wantFreeze) {
        if (!g_prevFreezeWorld) {
            g_prevFreezeWorld = true;
            static ShviGuid pBuf[128], vBuf[128];
            int pn = shades::engine::pools::getAllPeds(pBuf, 128);
            int vn = shades::engine::pools::getAllVehicles(vBuf, 128);
            for (int i = 0; i < pn; ++i) {
                Entity e(pBuf[i]);
                if (!e.valid() || e == player || !N::ENTITY::DOES_ENTITY_EXIST(e)) continue;
                N::ENTITY::FREEZE_ENTITY_POSITION(e, true);
                g_frozenEntities.push_back(e);
            }
            for (int i = 0; i < vn; ++i) {
                Entity e(vBuf[i]);
                if (!e.valid() || (inVeh && e == veh) || !N::ENTITY::DOES_ENTITY_EXIST(e)) continue;
                N::ENTITY::FREEZE_ENTITY_POSITION(e, true);
                g_frozenEntities.push_back(e);
            }
        }
    } else if (g_prevFreezeWorld) {
        unfreezeAllTracked();
        g_prevFreezeWorld = false;
    }

    // Step async mission .ysc script streaming & launch
    if (g_pendingMissionHash != 0u) {
        ++g_pendingMissionTicks;
        if (R::isScriptStreamLoaded(g_pendingMissionStrIdx)) {
            uint32_t tid = R::startScriptByHash(g_pendingMissionHash);
            char logBuf[160]{};
            std::snprintf(logBuf, sizeof(logBuf), "[ShadesMenu] MissionStream ready: hash=0x%08X (%s) ticks=%d tid=%u",
                g_pendingMissionHash, g_pendingMissionName.c_str(), g_pendingMissionTicks, tid);
            shviLog(logBuf);
            R::releaseScriptStreamHandle(g_pendingMissionReqHandle);
            if (tid != 0u) {
                pushToast("Launched Mission: " + g_pendingMissionName + " (#" + std::to_string(tid) + ")");
            } else {
                pushToast("Script loaded (check mission state): " + g_pendingMissionName);
            }
            g_pendingMissionHash   = 0u;
            g_pendingMissionStrIdx = 0x0FFFFFFFu;
            g_pendingMissionTicks  = 0;
            g_missionPollTick      = 60;
        } else if (g_pendingMissionTicks >= 240) {
            R::releaseScriptStreamHandle(g_pendingMissionReqHandle);
            pushToast("Mission stream timed out: " + g_pendingMissionName);
            g_pendingMissionHash   = 0u;
            g_pendingMissionStrIdx = 0x0FFFFFFFu;
            g_pendingMissionTicks  = 0;
        }
    }

    // Poll active mission hash at 1 Hz
    if (++g_missionPollTick >= 60) {
        g_missionPollTick = 0;
        uint32_t activeH = R::getActiveMissionHash();
        if (activeH == 0u) {
            std::snprintf(g_missionStatusBuf, sizeof(g_missionStatusBuf), "Active Mission: Free Roam");
        } else {
            const char* mName = nullptr;
            for (const auto& m : catalog::missions()) {
                if (m.scriptHash == activeH) { mName = m.name.c_str(); break; }
            }
            if (mName) std::snprintf(g_missionStatusBuf, sizeof(g_missionStatusBuf), "Mission: %s", mName);
            else       std::snprintf(g_missionStatusBuf, sizeof(g_missionStatusBuf), "Mission Hash: 0x%08X", activeH);
        }
    }

    // Step active .ms macro
    stepMacro(s, player, veh, inVeh, ft);

    std::snprintf(snap.v2MissionStatus, sizeof(snap.v2MissionStatus), "%s", g_missionStatusBuf);
    std::snprintf(snap.v2MacroStatus,   sizeof(snap.v2MacroStatus),   "%s", g_macroStatusBuf);
}

bool handleAction(ActionId act, ShadesState& s, Ped player, Vehicle veh, bool inVeh) {
    Entity moveEnt = inVeh ? Entity(veh) : Entity(player);
    auto setWaterPreset = [&](float meters, const char* label) {
        s.v2WaterOffset = meters;
        g_prevWaterOffset = meters;
        R::setWaterHeightOffset(meters);
        { std::lock_guard<std::mutex> lk(g_mutex); g_state.v2WaterOffset = meters; }
        pushToast(std::string("Water Level: ") + label);
    };

    switch (act) {
        case ActionId::V2MissionLaunch: {
            if (g_filtMissions.empty()) { pushToast("Mission catalog loading..."); return true; }
            int idx = std::clamp(s.v2MissionIdx, 0, (int)g_filtMissions.size() - 1);
            const auto& m = catalog::missions()[g_filtMissions[idx]];

            // Cancel any previous pending stream first
            if (g_pendingMissionReqHandle != 0x0FFFFFFFu) {
                R::releaseScriptStreamHandle(g_pendingMissionReqHandle);
            }
            g_pendingMissionHash   = 0u;
            g_pendingMissionStrIdx = 0x0FFFFFFFu;
            g_pendingMissionTicks  = 0;

            // Fast path: if script .ysc is already streamed in memory, start immediately
            uint32_t tid = R::startScriptByHash(m.scriptHash);
            if (tid != 0u) {
                g_missionPollTick = 60;
                pushToast("Launched Mission: " + m.name + " (#" + std::to_string(tid) + ")");
                return true;
            }

            // Async stream via g_script_store + str_request_set (0x4FEFC40)
            uint32_t strIdx = 0x0FFFFFFFu;
            if (R::requestScriptStreamByHash(m.scriptHash, g_pendingMissionReqHandle, strIdx)) {
                g_pendingMissionHash   = m.scriptHash;
                g_pendingMissionStrIdx = strIdx;
                g_pendingMissionName   = m.name;
                g_pendingMissionTicks  = 0;
                pushToast("Streaming Mission Script: " + m.name + "...");
            } else {
                pushToast("Mission script not found in script store: " + m.name);
            }
            return true;
        }
        case ActionId::V2MissionSkipStage:
            R::dispatchUiScriptEvent(R::hashes::kUiChanPause, R::hashes::kUiEventItemSelected, R::hashes::kUiParamSkipStage);
            pushToast("Dispatched: Skip Mission Stage");
            return true;
        case ActionId::V2MissionRestartStage:
            R::dispatchUiScriptEvent(R::hashes::kUiChanPause, R::hashes::kUiEventItemSelected, R::hashes::kUiParamRestartStage);
            pushToast("Dispatched: Restart Mission Stage");
            return true;
        case ActionId::V2MissionRestart:
            R::dispatchUiScriptEvent(R::hashes::kUiChanPause, R::hashes::kUiEventItemSelected, R::hashes::kUiParamRestartMission);
            pushToast("Dispatched: Restart Mission");
            return true;
        case ActionId::V2MissionQuit:
            R::dispatchUiScriptEvent(R::hashes::kUiChanPause, R::hashes::kUiEventItemSelected, R::hashes::kUiParamQuitMission);
            pushToast("Dispatched: Quit Active Mission");
            return true;

        case ActionId::V2WaterPresetNormal:   setWaterPreset(0.0f,    "Normal (0 m)"); return true;
        case ActionId::V2WaterPresetAnkle:    setWaterPreset(3.0f,    "Ankle Deep (+3 m)"); return true;
        case ActionId::V2WaterPresetFlood:    setWaterPreset(12.0f,   "Flooded Vice City (+12 m)"); return true;
        case ActionId::V2WaterPresetAtlantis: setWaterPreset(45.0f,   "Atlantis (+45 m)"); return true;
        case ActionId::V2WaterPresetSky:      setWaterPreset(110.0f,  "Sky Ocean (+110 m)"); return true;
        case ActionId::V2WaterPresetDry:      setWaterPreset(-100.0f, "Dry Ocean (-100 m)"); return true;

        case ActionId::V2WarpCatalogLoc: {
            if (g_filtLocs.empty()) { pushToast("Location catalog loading..."); return true; }
            int idx = std::clamp(s.v2LocIdx, 0, (int)g_filtLocs.size() - 1);
            const auto& loc = catalog::locations()[g_filtLocs[idx]];
            warpEntitySafe(moveEnt, loc.x, loc.y, loc.z);
            pushToast("Warped: " + loc.name);
            return true;
        }
        case ActionId::V2GpsCatalogLoc: {
            if (g_filtLocs.empty()) { pushToast("Location catalog loading..."); return true; }
            int idx = std::clamp(s.v2LocIdx, 0, (int)g_filtLocs.size() - 1);
            const auto& loc = catalog::locations()[g_filtLocs[idx]];
            N::MAP::_SET_NEW_WAYPOINT(loc.x, loc.y, loc.z, 0);
            pushToast("GPS set: " + loc.name);
            return true;
        }
        case ActionId::V2MacroRescan:
            scanMacroFiles();
            pushToast("Scanned scripts\\ShadesScripts\\*.ms (" + std::to_string(g_macroPaths.size()) + " found)");
            return true;
        case ActionId::V2MacroRun: {
            if (g_macroPaths.empty()) { scanMacroFiles(); }
            if (g_macroPaths.empty()) { pushToast("No .ms scripts found in scripts\\ShadesScripts\\"); return true; }
            int idx = std::clamp(s.v2MacroIdx, 0, (int)g_macroPaths.size() - 1);
            std::ifstream ifs(g_macroPaths[idx]);
            if (!ifs.is_open()) { pushToast("Failed to open macro script"); return true; }
            g_macro = MacroRunner{};
            g_macro.name = (idx < (int)g_macroLabels.size()) ? g_macroLabels[idx] : "script.ms";
            std::string line;
            while (std::getline(ifs, line)) g_macro.lines.push_back(line);
            g_macro.running = !g_macro.lines.empty();
            pushToast("Running Macro: " + g_macro.name);
            return true;
        }
        case ActionId::V2MacroStop:
            g_macro.running = false;
            std::snprintf(g_macroStatusBuf, sizeof(g_macroStatusBuf), "Stopped");
            pushToast("Stopped macro script");
            return true;
        default:
            return false;
    }
}

void resetAll(ShadesState& s) {
    g_macro.running = false;
    g_pendingMissionHash = 0u;
    g_pendingMissionStrIdx = 0x0FFFFFFFu;
    if (g_pendingMissionReqHandle != 0x0FFFFFFFu) {
        R::releaseScriptStreamHandle(g_pendingMissionReqHandle);
        g_pendingMissionReqHandle = 0x0FFFFFFFu;
    }
    unfreezeAllTracked();
    g_prevFreezeWorld = false;
    R::setWaterHeightOffset(0.0f);
    R::setWaterSeaState(-1);
    R::setPedDensityMult(1.0f);
    R::setVehDensityMult(1.0f);
    if (g_prevCamFov >= 20.0f) {
        R::setCamFovDeg(std::clamp(g_savedGameFov, 45.0f, 65.0f));
        g_prevCamFov = 0.0f;
    }
    g_prevWaterOffset = 0.0f;
    g_prevSeaState = -1;
    g_prevPedDens = 1.0f;
    g_prevVehDens = 1.0f;
    g_prevGhostTown = false;
    s.v2WaterOffset = 0.0f;
    s.v2SeaState = -1;
    s.pedDensity = 1.0f;
    s.trafficDensity = 1.0f;
    s.v2DirectPedDensity = 1.0f;
    s.v2DirectVehDensity = 1.0f;
    s.v2GhostTown = false;
    s.v2CamFovDeg = 0.0f;
    s.v2LodScale = 1.0f;
    s.v2FreezeWorld = false;
}

void shutdown() {
    g_macro.running = false;
    g_pendingMissionHash = 0u;
    g_pendingMissionStrIdx = 0x0FFFFFFFu;
    if (g_pendingMissionReqHandle != 0x0FFFFFFFu) {
        R::releaseScriptStreamHandle(g_pendingMissionReqHandle);
    }
    unfreezeAllTracked();
    if (std::fabs(g_prevWaterOffset) > 0.05f) R::setWaterHeightOffset(0.0f);
    if (g_prevSeaState != -1) R::setWaterSeaState(-1);
    if (g_prevGhostTown || std::fabs(g_prevPedDens - 1.0f) > 0.02f) R::setPedDensityMult(1.0f);
    if (g_prevGhostTown || std::fabs(g_prevVehDens - 1.0f) > 0.02f) R::setVehDensityMult(1.0f);
    if (g_prevCamFov >= 20.0f) R::setCamFovDeg(std::clamp(g_savedGameFov, 45.0f, 65.0f));
}

} // namespace shades::features::world_missions
