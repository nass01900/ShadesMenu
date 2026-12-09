#include "features/config_ini.h"
#include "state.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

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

void pollPendingConfigSave() {
    if (g_configSavePending.exchange(false, std::memory_order_acq_rel)) {
        saveConfigIni(false);
    }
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
      << "menuAdvancedMode=" << (s.menuAdvancedMode ? 1 : 0) << "\n"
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
      << "bodyAutoLockSave=" << (s.bodyAutoLockSave ? 1 : 0) << "\n"
      << "rxStayCleanDry=" << (s.rxStayCleanDry ? 1 : 0) << "\n"
      << "rxEngineShield=" << (s.rxEngineShield ? 1 : 0) << "\n"
      << "rxRigidWheels=" << (s.rxRigidWheels ? 1 : 0) << "\n"
      << "rxNoWeaponBlock=" << (s.rxNoWeaponBlock ? 1 : 0) << "\n"
      << "rxPinBeacons=" << (s.rxPinBeacons ? 1 : 0) << "\n"
      << "rxPinIdx=" << s.rxPinIdx << "\n";
    for (int i = 0; i < (int)s.rxMapPins.size(); ++i) {
        if (!s.rxMapPins[i].valid) continue;
        f << "pin" << i << "X=" << s.rxMapPins[i].x << "\n"
          << "pin" << i << "Y=" << s.rxMapPins[i].y << "\n"
          << "pin" << i << "Z=" << s.rxMapPins[i].z << "\n";
    }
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
        else if (k == "menuAdvancedMode") s.menuAdvancedMode = asBool();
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
        else if (k == "rxStayCleanDry") s.rxStayCleanDry = asBool();
        else if (k == "rxEngineShield") s.rxEngineShield = asBool();
        else if (k == "rxRigidWheels") s.rxRigidWheels = asBool();
        else if (k == "rxNoWeaponBlock") s.rxNoWeaponBlock = asBool();
        else if (k == "rxPinBeacons") s.rxPinBeacons = asBool();
        else if (k == "rxPinIdx") s.rxPinIdx = std::clamp(asInt(), 0, 7);
        else if (k.size() == 5 && k.rfind("pin", 0) == 0 && k[3] >= '0' && k[3] <= '7') {
            // pin<N><X|Y|Z>: a pin is valid once any of its coordinates loads as a finite number
            const int pi = k[3] - '0';
            const float fv = asFlt();
            if (std::isfinite(fv) && std::fabs(fv) < 100000.0f) {
                if (k[4] == 'X') s.rxMapPins[pi].x = fv;
                else if (k[4] == 'Y') s.rxMapPins[pi].y = fv;
                else if (k[4] == 'Z') s.rxMapPins[pi].z = fv;
                else continue;
                s.rxMapPins[pi].valid = true;
            }
        }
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

} // namespace shades
