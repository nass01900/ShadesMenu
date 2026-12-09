#include "ui/shades_ui.h"
#include "ui/scene_studio_ui.h"
#include "engine/scene_log.h"
#include "state.h"
#include "features/spawner_fx.h"
#include "features/scene_creator_fx.h"
#include "engine/gamepad.h"
#include "data/world_presets.h"
#include "data/nod_presets_extra.h"
#include "data/gta6_tables.h"
#include "data/leonida_extracted.h"
#include "data/leonida_places.h"
#include "ui/shades_logo.h"
#include "engine/native_firewall.h"
#include "engine/feature_guard.h"
#include "data/map_regions.h"
#include "features/shades_features.h"
#include "features/charswap_economy_fx.h"
#include "features/inventory_armory_fx.h"
#include "features/wardrobe_morphs_fx.h"
#include "features/world_missions_fx.h"
#include "features/vehicle_customs_v2_fx.h"
#include "features/meta_tuning_fx.h"
#include "features/rage_extras_fx.h"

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
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace shades::ui {

namespace {

// ============================================================================
// Theme Definitions (1:1 NodColor)
// ============================================================================
struct Theme {
    const char* name;
    float bg[3], sidebar[3], surface[3], surfaceHi[3], border[3];
    float accent[3], accent2[3], text[3], muted[3], success[3], warn[3];
};

static constexpr Theme kThemes[] = {
    { "GTA VI Vice Sunset",
      {22/255.f, 8/255.f,34/255.f}, {28/255.f,10/255.f,44/255.f}, {42/255.f,16/255.f,64/255.f},
      {68/255.f,24/255.f,96/255.f}, {210/255.f,62/255.f,168/255.f}, {255/255.f,45/255.f,149/255.f},
      {92/255.f,225/255.f,230/255.f}, {255/255.f,250/255.f,242/255.f}, {222/255.f,184/255.f,236/255.f},
      {46/255.f,230/255.f,184/255.f}, {255/255.f,122/255.f,47/255.f} },
    { "Shades Midnight",
      {11/255.f,13/255.f,21/255.f}, {15/255.f,18/255.f,30/255.f}, {23/255.f,27/255.f,44/255.f},
      {36/255.f,42/255.f,68/255.f}, {72/255.f,80/255.f,124/255.f}, {139/255.f,92/255.f,246/255.f},
      {56/255.f,189/255.f,248/255.f}, {246/255.f,247/255.f,254/255.f}, {148/255.f,158/255.f,188/255.f},
      {52/255.f,211/255.f,153/255.f}, {251/255.f,191/255.f,36/255.f} },
    { "Carbon Ember",
      {15/255.f,13/255.f,13/255.f}, {21/255.f,19/255.f,18/255.f}, {34/255.f,29/255.f,27/255.f},
      {52/255.f,43/255.f,38/255.f}, {96/255.f,78/255.f,64/255.f}, {245/255.f,158/255.f,11/255.f},
      {249/255.f,115/255.f,22/255.f}, {252/255.f,248/255.f,244/255.f}, {172/255.f,160/255.f,148/255.f},
      {74/255.f,222/255.f,128/255.f}, {251/255.f,191/255.f,36/255.f} },
    { "Cyber Emerald",
      {10/255.f,16/255.f,16/255.f}, {13/255.f,22/255.f,22/255.f}, {20/255.f,34/255.f,34/255.f},
      {28/255.f,50/255.f,48/255.f}, {52/255.f,102/255.f,92/255.f}, {16/255.f,185/255.f,129/255.f},
      {56/255.f,189/255.f,248/255.f}, {242/255.f,252/255.f,248/255.f}, {140/255.f,174/255.f,166/255.f},
      {52/255.f,211/255.f,153/255.f}, {250/255.f,204/255.f,21/255.f} },
    { "Stealth Mono",
      {11/255.f,12/255.f,15/255.f}, {16/255.f,17/255.f,21/255.f}, {26/255.f,28/255.f,34/255.f},
      {42/255.f,45/255.f,54/255.f}, {78/255.f,84/255.f,98/255.f}, {226/255.f,232/255.f,240/255.f},
      {148/255.f,163/255.f,184/255.f}, {248/255.f,250/255.f,252/255.f}, {148/255.f,156/255.f,170/255.f},
      {52/255.f,211/255.f,153/255.f}, {251/255.f,191/255.f,36/255.f} },
    { "Original Nod Slate",
      {16/255.f,20/255.f,22/255.f}, {20/255.f,25/255.f,28/255.f}, {29/255.f,36/255.f,40/255.f},
      {40/255.f,50/255.f,56/255.f}, {74/255.f,92/255.f,98/255.f}, {122/255.f,186/255.f,164/255.f},
      {156/255.f,208/255.f,192/255.f}, {238/255.f,244/255.f,242/255.f}, {146/255.f,164/255.f,160/255.f},
      {110/255.f,214/255.f,164/255.f}, {245/255.f,188/255.f,92/255.f} }
};

inline NodColor col(const float rgb[3], float a = 1.0f) {
    return NodColor{ rgb[0], rgb[1], rgb[2], std::clamp(a, 0.0f, 1.0f) };
}
inline NodColor colRgb(float r, float g, float b, float a = 1.0f) {
    return NodColor{ r, g, b, std::clamp(a, 0.0f, 1.0f) };
}
inline NodSprite makeIcon(uint32_t id) { return NodSprite{ 0, 0, id }; }

// ============================================================================
// Temporary Yellow Highlight Switch for Newly Added Features
// Flip to `false` anytime to strip all temporary yellow text / NEW bubbles.
// ============================================================================
static constexpr bool kHighlightNewItems = false;
static constexpr float kNewTextRgb[3]    = { 253/255.f, 224/255.f,  71/255.f }; // #FDE047 warm yellow
static constexpr float kNewAccentRgb[3]  = { 250/255.f, 204/255.f,  21/255.f }; // #FACC15 amber gold
static constexpr float kNewPillBgRgb[3]  = { 234/255.f, 179/255.f,   8/255.f }; // #EAB308 pill fill

// ============================================================================
// Menu Node Model
// ============================================================================
enum class ItemType : uint8_t { Section, Folder, Toggle, SliderFloat, SliderInt, Cycler, Action, Info };

struct MenuItem {
    ItemType type = ItemType::Section;
    const char* label = "";
    const char* desc = "";
    const char* subtitle = "";
    const char* btnText = "Run";
    uint32_t iconId = NOD_ICON_BOLT;
    bool isNew = false;
    bool advanced = false;              // hidden in Simple mode
    bool mergedHidden = false;          // "Apply" row folded into the dropdown above it (still bindable/searchable)
    MenuItem* linkedAct = nullptr;      // dropdown -> its Apply action (fires on pick or inline button)
    const char* simpleDesc = nullptr;   // plain-English help shown in Simple mode (desc keeps the technical text)

    bool*  bPtr = nullptr;
    float* fPtr = nullptr;
    int*   iPtr = nullptr;
    float  fMin = 0.0f, fMax = 1.0f, fStep = 0.1f;
    int    iMin = 0, iMax = 10, iStep = 1;
    const char* fmt = "%.1f";

    std::vector<const char*> options;
    std::vector<std::string>* dynOptions = nullptr; // optional live-updated option list
    ActionId action = ActionId::None;
    std::function<std::string(const HudSnapshot&)> infoFn;
    std::vector<MenuItem> children;

    // Runtime UI animation state
    float animToggle = 0.0f;
    float animChev = 0.0f;
    float pulse = 0.0f;
};

struct MenuTab {
    const char* label;
    const char* shortLabel;
    const char* badge;
    uint32_t iconId;
    std::vector<MenuItem> items;
    bool isNew = false;
};

struct FolderFrame {
    MenuItem* folder = nullptr;
    int prevSel = 0;
    float prevScroll = 0.0f;
};

static std::vector<MenuTab>     g_tabs;
static std::vector<FolderFrame> g_folderStack;
static int   g_tabIdx = 0;
static int   g_selIdx = 1;
static float g_scrollY = 0.0f;
static float g_targetScrollY = 0.0f;
static float g_animSelY = 0.0f;
static float g_animTabIdx = 0.0f;
static float g_openAnim = 0.0f;
static float g_slideX = 0.0f;
static float g_contentAlpha = 1.0f;
static float g_time = 0.0f;
static bool  g_treeBuilt = false;
static MenuItem* g_dragSlider = nullptr;
static float g_dragBarX = 0.0f, g_dragBarW = 1.0f;

// Universal Searchable Dynamic Dropdown Picker state (for ALL ItemType::Cycler controls)
static MenuItem* g_ddItem = nullptr;
static int   g_ddHoverIdx = 0;
static float g_ddScroll = 0.0f;
static float g_ddTargetScroll = 0.0f;
static float g_ddAnim = 0.0f;
static float g_ddAnchorX = 0.0f, g_ddAnchorY = 0.0f, g_ddAnchorW = 166.0f, g_ddAnchorH = 22.0f;
static bool  g_ddJustOpened = false;
static std::string      g_ddFilterQuery;
static std::vector<int> g_ddFilteredIdx;

// AAA+ QoL Systems: Global Search, Bookmarks, Recently Used, Custom Keybinds, Conflict Detector
struct IndexedItem {
    MenuItem*   item = nullptr;
    std::string path; // e.g. "Player > Body & Relationship"
    std::string hay;  // lowercase "label|desc|path", built once so search never allocates per frame
};
struct DisplayRow {
    MenuItem*   item = nullptr;        // non-null for real interactive rows
    const char* secLabel = nullptr;    // non-null for dynamic section headers
    std::string subTag;                // optional breadcrumb tag (in Global Search / Bookmarks)
    ActionId    quickAction = ActionId::None;
    const char* quickBtn = nullptr;
    const char* quickDesc = nullptr;
};

static std::vector<IndexedItem> g_allIndexedItems;
static std::vector<std::string> g_recents; // last 10 interacted labels (MRU)
static std::vector<DisplayRow>  g_viewRows;
static bool        g_searchActive = false;
static std::string g_searchQuery;
static MenuItem*   g_bindingItem = nullptr; // non-null while waiting for user to press a bind key
static bool        g_prevVkState[256]{};
static bool        g_prevF2 = false, g_prevF3 = false, g_prevSlash = false, g_prevCtrlF = false;

static bool ciContains(const char* hay, const std::string& needle) {
    if (needle.empty()) return true;
    if (!hay || !hay[0]) return false;
    std::string h(hay), n = needle;
    for (char& c : h) c = (char)std::tolower((unsigned char)c);
    for (char& c : n) c = (char)std::tolower((unsigned char)c);
    return h.find(n) != std::string::npos;
}

static bool isBookmarked(const char* lbl) {
    if (!lbl || !lbl[0]) return false;
    for (const auto& b : g_bookmarks) if (b == lbl) return true;
    return false;
}

static void toggleBookmark(const char* lbl) {
    if (!lbl || !lbl[0]) return;
    auto it = std::find(g_bookmarks.begin(), g_bookmarks.end(), std::string(lbl));
    if (it != g_bookmarks.end()) {
        g_bookmarks.erase(it);
        g_toasts.insert(g_toasts.begin(), ToastEntry{ std::string("Unbookmarked: ") + lbl, 2.0f, 2.0f, 24.0f });
    } else {
        g_bookmarks.push_back(lbl);
        g_toasts.insert(g_toasts.begin(), ToastEntry{ std::string("Bookmarked: ") + lbl, 2.0f, 2.0f, 24.0f });
    }
    if (g_toasts.size() > 3) g_toasts.pop_back();
    requestConfigSave();
}

static void recordRecent(const char* lbl) {
    if (!lbl || !lbl[0]) return;
    auto it = std::find(g_recents.begin(), g_recents.end(), std::string(lbl));
    if (it != g_recents.end()) g_recents.erase(it);
    g_recents.insert(g_recents.begin(), lbl);
    if (g_recents.size() > 10) g_recents.resize(10);
}

// Runs an Action item exactly like pressing its button (used by linked "pick + apply" dropdowns).
static void fireMenuAction(MenuItem& a) {
    if (a.type != ItemType::Action || a.action == ActionId::None) return;
    a.pulse = 1.0f;
    recordRecent(a.label);
    if (a.action == ActionId::SceneOpenWorkspace) g_state.sceneWorkspaceOpen = true;
    else g_pendingActions.push_back(a.action);
}

static uint32_t getKeybindVk(const char* lbl) {
    if (!lbl || !lbl[0]) return 0;
    for (const auto& kb : g_keybinds) if (kb.itemLabel == lbl) return kb.vk;
    return 0;
}

static std::string vkToShortName(uint32_t vk) {
    if (vk == 0) return "";
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "N" + std::to_string(vk - VK_NUMPAD0);
    if (vk >= '0' && vk <= '9') return std::string(1, (char)vk);
    if (vk >= 'A' && vk <= 'Z') return std::string(1, (char)vk);
    if (vk == VK_HOME) return "HOME";
    if (vk == VK_PRIOR) return "PGUP";
    if (vk == VK_NEXT) return "PGDN";
    if (vk == VK_OEM_MINUS) return "-";
    if (vk == VK_OEM_PLUS) return "=";
    if (vk == VK_OEM_4) return "[";
    if (vk == VK_OEM_6) return "]";
    char b[16]; std::snprintf(b, sizeof(b), "K%02X", vk);
    return b;
}

static bool s_prevBindDown[256]{};
static bool s_prevBindCap[256]{};

static void syncBindCaptureKeys() {
    for (int vk = 0; vk < 256; ++vk) {
        s_prevBindCap[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
    }
}

static void setKeybind(const char* lbl, uint32_t vk) {
    if (!lbl || !lbl[0]) return;
    // Remove any existing bind for this label or this key
    g_keybinds.erase(std::remove_if(g_keybinds.begin(), g_keybinds.end(), [&](const KeybindEntry& kb) {
        return kb.itemLabel == lbl || (vk != 0 && kb.vk == vk);
    }), g_keybinds.end());
    if (vk != 0) {
        g_keybinds.push_back(KeybindEntry{ vk, lbl });
        if (vk < 256) s_prevBindDown[vk] = true; // prevent instant fire on next frame while key is still held
        g_toasts.insert(g_toasts.begin(), ToastEntry{ "Bound [" + vkToShortName(vk) + "] -> " + lbl, 2.4f, 2.4f, 24.0f });
    } else {
        g_toasts.insert(g_toasts.begin(), ToastEntry{ std::string("Unbound key for: ") + lbl, 2.0f, 2.0f, 24.0f });
    }
    if (g_toasts.size() > 3) g_toasts.pop_back();
    requestConfigSave();
}

// label -> first index in g_allIndexedItems (rebuilt with the index). Bookmarks, recents and keybinds
// resolve their rows every frame, so this replaces a linear scan of ~2,500 labels per lookup.
static std::unordered_map<std::string, size_t> g_labelToIndex;

static MenuItem* findIndexedItemByLabel(const std::string& lbl, std::string* outPath = nullptr) {
    const auto hit = g_labelToIndex.find(lbl);
    if (hit == g_labelToIndex.end() || hit->second >= g_allIndexedItems.size()) return nullptr;
    const auto& idx = g_allIndexedItems[hit->second];
    if (!idx.item) return nullptr;
    if (outPath) *outPath = idx.path;
    return idx.item;
}

static void indexItemsRec(std::vector<MenuItem>& list, const std::string& prefix) {
    for (auto& it : list) {
        if (it.type == ItemType::Folder) {
            std::string sub = prefix.empty() ? std::string(it.label) : (prefix + " > " + it.label);
            indexItemsRec(it.children, sub);
        } else if (it.type != ItemType::Section) {
            IndexedItem ix{ &it, prefix, {} };
            ix.hay = std::string(it.label ? it.label : "") + "|" + (it.desc ? it.desc : "") + "|" + prefix;
            for (char& c : ix.hay) c = (char)std::tolower((unsigned char)c);
            g_allIndexedItems.push_back(std::move(ix));
        }
    }
}

static void rebuildGlobalIndex() {
    g_allIndexedItems.clear();
    for (auto& t : g_tabs) {
        if (t.badge && std::strcmp(t.badge, "SAVED") == 0) continue;
        indexItemsRec(t.items, t.shortLabel);
    }
    g_labelToIndex.clear();
    g_labelToIndex.reserve(g_allIndexedItems.size());
    for (size_t k = 0; k < g_allIndexedItems.size(); ++k) {
        const MenuItem* it = g_allIndexedItems[k].item;
        if (it && it->label) g_labelToIndex.emplace(it->label, k);   // emplace keeps the first match
    }
}

static int collectActiveConflicts(std::vector<const char*>& out) {   // literals only: no per-frame allocation
    out.clear();
    const auto& s = g_state;
    if (s.noclip && (s.freeCamEnabled || s.sceneStudioCam)) out.push_back("Noclip + FreeCam/Studio Cam");
    if (s.freeCamEnabled && s.sceneStudioCam) out.push_back("FreeCam + Studio Cam");
    if (s.ghostThroughTraffic && s.trafficPlowAura) out.push_back("Ghost Traffic + Traffic Plow");
    if (s.freezeNearbyWorld && (s.worldZeroGFloat || s.tornadoVortex || s.repelForceField)) out.push_back("Freeze World + Zero-G/Vortex");
    if (s.freezeClock && s.syncSystemClock) out.push_back("Freeze Clock + Sync System Clock");
    if (s.calmCity && (s.npcRiotMode || s.allPedsFlee)) out.push_back("Calm City + Riot/Flee Crowd");
    if (s.invisiblePlayer && s.playerOutlineGlow) out.push_back("Invisible Player + Outline Glow");
    return (int)out.size();
}

// Clean edge-triggered Windows typing poller for Global Search & Dropdown Live Filter
static bool pollTypingIntoString(std::string& str, size_t maxLen, bool& outEscPressed) {
    outEscPressed = false;
    bool changed = false;
    auto edge = [](int vk) -> bool {
        bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool fired = down && !g_prevVkState[vk];
        g_prevVkState[vk] = down;
        return fired;
    };
    if (edge(VK_ESCAPE)) { outEscPressed = true; return false; }
    if (edge(VK_BACK) && !str.empty()) { str.pop_back(); changed = true; }
    if (edge(VK_SPACE) && str.size() < maxLen && !str.empty() && str.back() != ' ') { str.push_back(' '); changed = true; }
    for (int vk = 'A'; vk <= 'Z'; ++vk) {
        if (edge(vk) && str.size() < maxLen) { str.push_back((char)std::tolower(vk)); changed = true; }
    }
    for (int vk = '0'; vk <= '9'; ++vk) {
        if (edge(vk) && str.size() < maxLen) { str.push_back((char)vk); changed = true; }
    }
    if (edge(VK_OEM_MINUS) && str.size() < maxLen) { str.push_back('-'); changed = true; }
    return changed;
}

static void syncTypingKeyStates() {
    g_prevVkState[VK_ESCAPE] = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    g_prevVkState[VK_BACK]   = (GetAsyncKeyState(VK_BACK)   & 0x8000) != 0;
    g_prevVkState[VK_SPACE]  = (GetAsyncKeyState(VK_SPACE)  & 0x8000) != 0;
    g_prevVkState[VK_OEM_MINUS] = (GetAsyncKeyState(VK_OEM_MINUS) & 0x8000) != 0;
    for (int vk = 'A'; vk <= 'Z'; ++vk) g_prevVkState[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
    for (int vk = '0'; vk <= '9'; ++vk) g_prevVkState[vk] = (GetAsyncKeyState(vk) & 0x8000) != 0;
}

static void pollGlobalCustomKeybinds(bool suppress) {
    if (suppress) {
        for (const auto& kb : g_keybinds) {
            if (kb.vk < 256) s_prevBindDown[kb.vk] = (GetAsyncKeyState((int)kb.vk) & 0x8000) != 0;
        }
        return;
    }
    for (const auto& kb : g_keybinds) {
        if (kb.vk == 0 || kb.vk >= 256) continue;
        bool down = (GetAsyncKeyState((int)kb.vk) & 0x8000) != 0;
        bool pressed = down && !s_prevBindDown[kb.vk];
        s_prevBindDown[kb.vk] = down;
        if (!pressed) continue;

        MenuItem* it = findIndexedItemByLabel(kb.itemLabel);
        if (!it) continue;
        if (it->type == ItemType::Toggle && it->bPtr) {
            *it->bPtr = !(*it->bPtr);
            it->pulse = 1.0f;
            recordRecent(it->label);
            std::string tMsg = "[" + vkToShortName(kb.vk) + "] " + std::string(it->label) + (*it->bPtr ? ": ON" : ": OFF");
            g_toasts.insert(g_toasts.begin(), ToastEntry{ tMsg, 2.2f, 2.2f, 26.0f });
            if (g_toasts.size() > 3) g_toasts.pop_back();
            features::telemetry::logToast("[KEYBIND] " + tMsg);
        } else if (it->type == ItemType::Action && it->action != ActionId::None) {
            it->pulse = 1.0f;
            recordRecent(it->label);
            if (it->action == ActionId::SceneOpenWorkspace) g_state.sceneWorkspaceOpen = true;
            else g_pendingActions.push_back(it->action);
            std::string tMsg = "[" + vkToShortName(kb.vk) + "] " + std::string(it->label);
            g_toasts.insert(g_toasts.begin(), ToastEntry{ tMsg, 2.0f, 2.0f, 26.0f });
            if (g_toasts.size() > 3) g_toasts.pop_back();
        }
    }
}

static int cyclerCount(const MenuItem& it) {
    if (it.dynOptions) return (int)it.dynOptions->size();
    return (int)it.options.size();
}
static const char* cyclerLabel(const MenuItem& it, int idx) {
    if (it.dynOptions) {
        if (it.dynOptions->empty()) return "(Empty)";
        idx = std::clamp(idx, 0, (int)it.dynOptions->size() - 1);
        return (*it.dynOptions)[idx].c_str();
    }
    if (it.options.empty()) return "(None)";
    idx = std::clamp(idx, 0, (int)it.options.size() - 1);
    return it.options[idx];
}
static void rebuildDropdownFilter() {
    g_ddFilteredIdx.clear();
    if (!g_ddItem) return;
    int cnt = cyclerCount(*g_ddItem);
    for (int i = 0; i < cnt; ++i) {
        if (g_ddFilterQuery.empty() || ciContains(cyclerLabel(*g_ddItem, i), g_ddFilterQuery)) {
            g_ddFilteredIdx.push_back(i);
        }
    }
    if (g_ddHoverIdx >= (int)g_ddFilteredIdx.size()) g_ddHoverIdx = std::max(0, (int)g_ddFilteredIdx.size() - 1);
    g_ddScroll = g_ddTargetScroll = 0.0f;
}
static void closeDropdown() {
    g_ddItem = nullptr;
    g_ddAnim = 0.0f;
    g_ddScroll = g_ddTargetScroll = 0.0f;
    g_ddFilterQuery.clear();
    g_ddFilteredIdx.clear();
}
static void openDropdown(MenuItem* item, float ax, float ay, float aw, float ah) {
    if (!item || !item->iPtr || cyclerCount(*item) <= 0) return;
    g_ddItem = item;
    g_ddAnchorX = ax; g_ddAnchorY = ay; g_ddAnchorW = aw; g_ddAnchorH = ah;
    g_ddFilterQuery.clear();
    rebuildDropdownFilter();
    int cnt = (int)g_ddFilteredIdx.size();
    int cur = std::clamp(*item->iPtr, 0, std::max(0, cnt - 1));
    g_ddHoverIdx = cur;
    g_ddAnim = 0.01f;
    g_ddJustOpened = true;
    g_ddTargetScroll = std::max(0.0f, (float)(cur - 3));
    g_ddScroll = g_ddTargetScroll;
    syncTypingKeyStates();
}

// Helpers to build menu items cleanly (__declspec(noinline) prevents giant stack frames on script fibers!)
__declspec(noinline) static MenuItem makeSec(const char* label) {
    MenuItem m; m.type = ItemType::Section; m.label = label; return m;
}
__declspec(noinline) static MenuItem makeTog(const char* label, const char* desc, bool* ptr) {
    MenuItem m; m.type = ItemType::Toggle; m.label = label; m.desc = desc; m.bPtr = ptr;
    m.animToggle = (ptr && *ptr) ? 1.0f : 0.0f;
    return m;
}
__declspec(noinline) static MenuItem makeSldF(const char* label, const char* desc, float* ptr, float mn, float mx, float st, const char* fmt) {
    MenuItem m; m.type = ItemType::SliderFloat; m.label = label; m.desc = desc;
    m.fPtr = ptr; m.fMin = mn; m.fMax = mx; m.fStep = st; m.fmt = fmt; return m;
}
__declspec(noinline) static MenuItem makeSldI(const char* label, const char* desc, int* ptr, int mn, int mx, int st, const char* fmt) {
    MenuItem m; m.type = ItemType::SliderInt; m.label = label; m.desc = desc;
    m.iPtr = ptr; m.iMin = mn; m.iMax = mx; m.iStep = st; m.fmt = fmt; return m;
}
__declspec(noinline) static MenuItem makeCyc(const char* label, const char* desc, int* ptr, std::vector<const char*> opts) {
    MenuItem m; m.type = ItemType::Cycler; m.label = label; m.desc = desc;
    m.iPtr = ptr; m.options = std::move(opts); return m;
}
__declspec(noinline) static MenuItem makeDynCyc(const char* label, const char* desc, int* ptr, std::vector<std::string>* dynOpts) {
    MenuItem m; m.type = ItemType::Cycler; m.label = label; m.desc = desc;
    m.iPtr = ptr; m.dynOptions = dynOpts; return m;
}
__declspec(noinline) static MenuItem makeAct(const char* label, const char* desc, ActionId id, const char* btn = "Run") {
    MenuItem m; m.type = ItemType::Action; m.label = label; m.desc = desc; m.action = id; m.btnText = btn; return m;
}
__declspec(noinline) static MenuItem makeInf(const char* label, const char* desc, std::function<std::string(const HudSnapshot&)> fn) {
    MenuItem m; m.type = ItemType::Info; m.label = label; m.desc = desc; m.infoFn = std::move(fn); return m;
}
__declspec(noinline) static MenuItem makeFld(const char* label, const char* sub, uint32_t icon, std::vector<MenuItem> kids) {
    MenuItem m; m.type = ItemType::Folder; m.label = label; m.subtitle = sub; m.desc = sub;
    m.iconId = icon; m.children = std::move(kids); return m;
}
__declspec(noinline) static MenuItem markNew(MenuItem m) {
    m.isNew = true;
    return m;
}
__declspec(noinline) static MenuItem markNewTree(MenuItem m) {
    m.isNew = true;
    for (auto& ch : m.children) ch = markNewTree(std::move(ch));
    return m;
}

static int countActiveInList(const std::vector<MenuItem>& list) {
    int n = 0;
    for (const auto& it : list) {
        if (it.type == ItemType::Folder) n += countActiveInList(it.children);
        else if (it.type == ItemType::Toggle && it.bPtr && *it.bPtr) ++n;
    }
    return n;
}

static void collectActiveLabels(const std::vector<MenuItem>& list, std::vector<const char*>& out, size_t maxN) {
    for (const auto& it : list) {
        if (out.size() >= maxN) return;
        if (it.type == ItemType::Folder) collectActiveLabels(it.children, out, maxN);
        else if (it.type == ItemType::Toggle && it.bPtr && *it.bPtr) out.push_back(it.label);
    }
}

static std::vector<MenuItem>& currentItems() {
    if (!g_folderStack.empty()) return g_folderStack.back().folder->children;
    return g_tabs[g_tabIdx].items;
}

static void selectFirstNonSection() {
    auto& items = currentItems();
    for (int i = 0; i < (int)items.size(); ++i) {
        if (items[i].type != ItemType::Section) { g_selIdx = i; return; }
    }
    g_selIdx = 0;
}

static void switchTab(int nextIdx) {
    if (g_tabs.empty()) return;
    closeDropdown();
    nextIdx = (nextIdx % (int)g_tabs.size() + (int)g_tabs.size()) % (int)g_tabs.size();
    int dir = (nextIdx >= g_tabIdx) ? 1 : -1;
    g_folderStack.clear();
    g_tabIdx = nextIdx;
    selectFirstNonSection();
    g_scrollY = g_targetScrollY = 0.0f;
    if (g_state.expSpring) { g_slideX = dir * 18.0f; g_contentAlpha = 0.2f; }
}

static void openFolder(MenuItem* fld) {
    closeDropdown();
    g_folderStack.push_back(FolderFrame{ fld, g_selIdx, g_targetScrollY });
    selectFirstNonSection();
    g_scrollY = g_targetScrollY = 0.0f;
    if (g_state.expSpring) { g_slideX = 24.0f; g_contentAlpha = 0.15f; }
}

static void closeFolder() {
    closeDropdown();
    if (g_folderStack.empty()) return;
    auto prev = g_folderStack.back();
    g_folderStack.pop_back();
    g_selIdx = prev.prevSel;
    g_scrollY = g_targetScrollY = prev.prevScroll;
    if (g_state.expSpring) { g_slideX = -24.0f; g_contentAlpha = 0.15f; }
}

static void drawTextRight(const NodDrawApi* d, float rightX, float y, float sz, NodColor c, const char* txt) {
    float w = d->measureText(d->user, sz, txt);
    d->drawText(d->user, rightX - w, y, sz, c, txt);
}

static void drawTextCenter(const NodDrawApi* d, float cx, float y, float sz, NodColor c, const char* txt) {
    float w = d->measureText(d->user, sz, txt);
    d->drawText(d->user, cx - w * 0.5f, y, sz, c, txt);
}

// ============================================================================
// Menu Organizer (runs once after the tree is built)
//  - Simple / Advanced: tags expert-only sliders so Simple mode can hide them
//  - "Pick + Apply" pairs: the Apply row folds into the dropdown above it
//  - Label cleanup: drops "(1,458 - Searchable!)" style noise from labels
//  - Old labels are kept as aliases so saved bookmarks & keybinds keep working
// ============================================================================
static std::deque<std::string> g_labelPool;   // stable storage for cleaned labels
static std::vector<std::pair<std::string, std::string>> g_labelAliases;   // old -> new

static bool containsAny(const char* s, std::initializer_list<const char*> keys) {
    if (!s) return false;
    for (const char* k : keys) if (std::strstr(s, k)) return true;
    return false;
}

static bool isExpertSlider(const MenuItem& m) {
    if (m.type != ItemType::SliderFloat && m.type != ItemType::SliderInt) return false;
    return containsAny(m.label, { "Multiplier", "Scalar", "<0 def", "0 = def", "Emissive" });
}

// Drops a trailing "(...)" when it only carries counts / jargon, e.g. "Tattoo Design (1,458 - Searchable!)".
static std::string cleanMenuLabel(const char* label) {
    std::string s = label ? label : "";
    for (int pass = 0; pass < 2; ++pass) {
        if (s.size() < 4 || s.back() != ')') break;
        const size_t open = s.rfind(" (");
        if (open == std::string::npos || open == 0) break;
        const std::string inner = s.substr(open + 2, s.size() - open - 3);
        bool noise = false;
        for (char c : inner) if (c >= '0' && c <= '9') { noise = true; break; }
        if (!noise) noise = containsAny(inner.c_str(), { "Searchable", "Incl.", "Auto-Matched", "Direct Batch", "TX", "INI" });
        if (!noise) break;
        s.erase(open);
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s.empty() ? std::string(label ? label : "") : s;
}

static void linkApplyPairs(std::vector<MenuItem>& v) {
    // Dropdowns whose next row is NOT "apply the picked thing" (picking must not fire it).
    static const char* const kNoLink[] = {
        "Target Currency Slot", "Saved Position Slot", "Projectile Impact Override",
        "Special Gun Explosion Style", "Mod Category to Remove", "Attach Bone", "Clock Speed",
        "Pin Slot",
    };
    for (size_t i = 0; i + 1 < v.size(); ++i) {
        MenuItem& c = v[i];
        MenuItem& a = v[i + 1];
        if (c.type != ItemType::Cycler || a.type != ItemType::Action || a.action == ActionId::None) continue;
        bool skip = false;
        for (const char* k : kNoLink) if (c.label && std::strncmp(c.label, k, std::strlen(k)) == 0) { skip = true; break; }
        if (skip) continue;
        c.linkedAct = &a;
        a.mergedHidden = true;
        if (!c.desc || !c.desc[0]) c.desc = a.desc;
    }
}

static void organizeList(std::vector<MenuItem>& v, bool parentAdv) {
    for (auto& m : v) {
        if (parentAdv) m.advanced = true;
        if (isExpertSlider(m)) m.advanced = true;
        if (m.type == ItemType::Folder) organizeList(m.children, m.advanced);
    }
    linkApplyPairs(v);
}

// ---- Plain-English help for Simple mode ---------------------------------------------------------
// Many option descriptions were written for modders ("PED::SET_PED_DRUNKNESS", "writes CPed*").
// Simple mode shows them without engine names; when nothing readable is left it shows a short how-to
// for that kind of row instead. Advanced mode keeps the original text. Runs once when the menu is built.
namespace plain_text {

constexpr char kGap = 1;   // marks where engine jargon was cut out

inline bool isUpTok(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
inline bool isAlnum(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }
inline bool isIdCh(char c) { return isAlnum(c) || c == '_'; }
inline bool isHexCh(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
inline char lowerCh(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

inline size_t skipArgs(const std::string& d, size_t j) {   // "(...)" right after a call name
    if (j < d.size() && d[j] == '(') {
        const size_t k = d.find(')', j);
        if (k != std::string::npos && k - j <= 48) return k + 1;
    }
    return j;
}

// Length of an engine name starting at i, 0 if it is an ordinary word.
inline size_t codeTokenLen(const std::string& d, size_t i) {
    const size_t n = d.size();
    if (d[i] == '0' && i + 2 < n && (d[i + 1] == 'x' || d[i + 1] == 'X') && isHexCh(d[i + 2])) {   // 0xHEX
        size_t j = i + 2;
        while (j < n && isHexCh(d[j])) ++j;
        return (j < n && isIdCh(d[j])) ? 0 : j - i;
    }
    if (!isIdCh(d[i])) return 0;
    size_t j = i;
    bool scoped = false;
    int unders = 0, lowerN = 0;
    while (j < n) {
        const char c = d[j];
        if (isIdCh(c)) {
            if (c == '_') ++unders;
            else if (c >= 'a' && c <= 'z') ++lowerN;
            ++j;
        } else if (c == ':' && j + 2 < n && d[j + 1] == ':' && isIdCh(d[j + 2])) {
            scoped = true;
            j += 2;
        } else {
            break;
        }
    }
    const size_t len = j - i;
    bool code = false;
    if (scoped) {
        code = true;                                   // PED::SET_PED_SWEAT, fwEntity::SetMatrix
    } else if (lowerN == 0 && unders >= 1 && len >= 5) {
        code = true;                                   // SET_PED_SWEAT, FLY_TO, _SET_VEHICLE_FIXED_2
    } else if (lowerN > 0 && unders >= 1 && len >= 6 && d[i] >= 'a' && d[i] <= 'z') {
        code = true;                                   // g_script_store, str_request_set
    } else if (unders == 0 && len >= 8 && d[i] >= 'a' && d[i] <= 'z') {
        size_t k = i;                                  // fInitialDriveMaxFlatVel: short lower prefix + Capital
        while (k < j && d[k] >= 'a' && d[k] <= 'z') ++k;
        code = (k - i) <= 3 && k < j && d[k] >= 'A' && d[k] <= 'Z';
    }
    if (code && !scoped) {
        if (i > 0 && (d[i - 1] == '/' || d[i - 1] == static_cast<char>(92))) return 0;   // inside a file path
        if (j + 1 < n && d[j] == '.' && isAlnum(d[j + 1])) {                           // a file name
            size_t e = j + 1;
            while (e < n && isAlnum(d[e])) ++e;
            const std::string ext = d.substr(j + 1, e - j - 1);
            return (ext == "h" || ext == "cpp" || ext == "hpp") ? e - i : 0;   // source files are jargon; keep the rest
        }
    }
    return code ? skipArgs(d, j) - i : 0;
}

// Engine names, their call arguments and chains like "A + B" / "A / B" become one gap each.
inline bool cutCodeTokens(std::string& d) {
    bool cut = false;
    std::string o;
    o.reserve(d.size());
    const size_t n = d.size();
    size_t i = 0;
    while (i < n) {
        const bool boundary = (i == 0) || !isIdCh(d[i - 1]);
        const size_t len = boundary ? codeTokenLen(d, i) : 0;
        if (len) {
            size_t j = i + len;
            for (;;) {   // "... + ENV_DIRT + WETNESS", "TASK_FLYING_CIRCLE / FLY_TO / AWAY", "0xD3/0xD5"
                size_t k = j;
                while (k < n && d[k] == ' ') ++k;
                if (k >= n || (d[k] != '/' && d[k] != '+')) break;
                size_t m = k + 1;
                while (m < n && d[m] == ' ') ++m;
                if (m >= n) break;
                size_t l2 = codeTokenLen(d, m);
                if (!l2) {   // an all-caps word in the chain
                    size_t e = m;
                    while (e < n && isUpTok(d[e])) ++e;
                    if (e - m >= 2 && (e >= n || !isIdCh(d[e]))) l2 = skipArgs(d, e) - m;
                }
                if (!l2) break;
                j = m + l2;
            }
            o.push_back(kGap);
            i = j;
            cut = true;
            continue;
        }
        if (boundary && isIdCh(d[i])) {   // copy an ordinary word whole
            size_t j = i;
            while (j < n && isIdCh(d[j])) ++j;
            o.append(d, i, j - i);
            i = j;
            continue;
        }
        o.push_back(d[i]);
        ++i;
    }
    d.swap(o);
    return cut;
}

inline bool replaceAll(std::string& d, const char* from, const char* to, bool asGap) {
    const size_t fl = std::strlen(from);
    bool any = false;
    for (size_t p = d.find(from); p != std::string::npos; p = d.find(from, p)) {
        const bool leftOk  = p == 0 || !isAlnum(d[p - 1]) || !isAlnum(from[0]);
        const bool rightOk = p + fl >= d.size() || !isAlnum(d[p + fl]) || !isAlnum(from[fl - 1]);
        if (!leftOk || !rightOk) { p += fl; continue; }
        if (asGap) { d.replace(p, fl, 1, kGap); p += 1; }
        else       { d.replace(p, fl, to); p += std::strlen(to); }
        any = true;
    }
    return any;
}

struct Swap { const char* from; const char* to; };
inline constexpr Swap kSwaps[] = {   // jargon with a plain word for it
    { "MetaPed asset", "item" }, { "ped archetype", "character model" }, { "Streams ", "Loads " }, { "streams ", "loads " },
};
inline constexpr const char* kCutWords[] = {   // engine words with no meaning to players, longest first
    "RAGE script runtime", "Batch Transaction", "CPed* expression graph", "expression graph", "ScriptCtxGuard",
    "CHandlingData", "(SEH + VEH)", "Direct Batch TX", "Direct Batch", "Batch TX", "MetaPed", "CPed*", "RAGE",
};

// Words that only lead into the jargon that was cut ("... directly via <cut>").
inline bool isLeadIn(const std::string& w) {
    static const char* kLead[] = { "directly", "via", "on", "to", "in", "into", "through", "using", "from", "the",
                                   "invokes", "calls", "with", "and", "&", "+", "of", "by", "direct" };
    for (const char* l : kLead) if (w == l) return true;
    return false;
}

inline void dropLeadIns(std::string& d) {
    for (size_t g = d.find(kGap); g != std::string::npos; g = d.find(kGap, g + 1)) {
        for (;;) {
            size_t e = g;
            while (e > 0 && d[e - 1] == ' ') --e;
            size_t s = e;
            while (s > 0 && d[s - 1] != ' ' && d[s - 1] != kGap) --s;
            if (s == e) break;
            std::string w = d.substr(s, e - s);
            for (char& c : w) c = lowerCh(c);
            if (!isLeadIn(w)) break;
            d.erase(s, g - s);
            g = s;
        }
    }
    for (char& c : d) if (c == kGap) c = ' ';
}

inline bool isDash(const std::string& d, size_t p) {   // UTF-8 en / em dash
    return p + 2 < d.size() && static_cast<unsigned char>(d[p]) == 0xE2 && static_cast<unsigned char>(d[p + 1]) == 0x80 &&
           (static_cast<unsigned char>(d[p + 2]) == 0x93 || static_cast<unsigned char>(d[p + 2]) == 0x94);
}

inline void collapseSpaces(std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        if (c == ' ' && (o.empty() || o.back() == ' ' || o.back() == '(')) continue;
        if ((c == ',' || c == '.' || c == ')' || c == ';' || c == ':') && !o.empty() && o.back() == ' ') o.pop_back();
        o.push_back(c);
    }
    s.swap(o);
}

inline void tidySpaces(std::string& s) {
    collapseSpaces(s);
    for (size_t p = s.find('('); p != std::string::npos;) {   // "()", "(+ /+)": brackets with nothing left inside
        const size_t q = s.find(')', p);
        if (q == std::string::npos) break;
        bool keep = false;
        for (size_t k = p + 1; k < q && !keep; ++k) keep = isAlnum(s[k]);
        if (!keep) { s.erase(p, q - p + 1); p = s.find('(', p); }
        else       { p = s.find('(', q); }
    }
    for (size_t p = s.find("[]"); p != std::string::npos; p = s.find("[]")) s.erase(p, 2);
    collapseSpaces(s);
}

inline bool isEdge(char c) { return c == ' ' || c == ',' || c == ';' || c == ':' || c == '-' || c == '/' || c == '|' || c == '.'; }

inline void trimTail(std::string& d) {
    static const char* kTails[] = { " via", " using", " through", " on", " in", " to", " and", " with", " directly",
                                    " beside", " from", " for", " at", " of", " into", " by", " across", " the", " a",
                                    " an", " above", " below", " beyond", " behind", " beneath", " under", " over",
                                    " near", " around", " toward", " towards" };
    for (bool again = true; again;) {
        again = false;
        while (!d.empty() && (isEdge(d.back()) || d.back() == '&' || d.back() == '+')) d.pop_back();
        for (const char* t : kTails) {
            const size_t n = std::strlen(t);
            if (d.size() > n && d.compare(d.size() - n, n, t) == 0) { d.erase(d.size() - n); again = true; }
        }
    }
}

inline bool startsWithConnector(const std::string& d) {
    static const char* kWords[] = { "across", "when", "while", "every", "on", "via", "with", "for", "to", "from", "and",
                                    "then", "per", "at", "into", "using", "through", "directly", "in", "after", "before",
                                    "if", "plus", "behind", "beneath", "toward", "towards", "under", "over", "near",
                                    "around", "inside", "by", "of", "onto", "within", "up", "down", "as", "beyond" };
    size_t e = 0;
    while (e < d.size() && d[e] != ' ' && d[e] != ',') ++e;
    std::string w = d.substr(0, e);
    for (char& c : w) c = lowerCh(c);
    for (const char* k : kWords) if (w == k) return true;
    return false;
}

// Plain version of `desc`, or "" when nothing readable is left. `changed`: something was rewritten.
inline std::string plainEnglish(const char* desc, bool& changed) {
    changed = false;
    if (!desc || !desc[0]) return std::string();
    std::string d = desc;
    bool swapped = false, cut = false;
    for (const Swap& s : kSwaps) swapped |= replaceAll(d, s.from, s.to, false);
    for (const char* w : kCutWords) cut |= replaceAll(d, w, nullptr, true);
    cut |= cutCodeTokens(d);
    if (!cut && !swapped) return d;
    changed = true;
    if (!cut) return d;   // only words swapped: the sentence is still whole
    dropLeadIns(d);
    tidySpaces(d);
    bool frag = false;
    for (;;) {   // leading separators; '+' / '&' mean "and also <cut>": what follows is an add-on, not a sentence
        if (!d.empty() && (isEdge(d[0]) || d[0] == '+' || d[0] == '&')) {
            if (d[0] == '+' || d[0] == '&') frag = true;
            d.erase(0, 1);
        } else if (isDash(d, 0)) {
            d.erase(0, 3);
        } else {
            break;
        }
    }
    trimTail(d);
    if (d.empty() || startsWithConnector(d)) return std::string();
    int words = 0, lower = 0;
    bool inWord = false;
    for (char c : d) {
        if (c == ' ') inWord = false;
        else if (!inWord) { inWord = true; ++words; }
        if (c >= 'a' && c <= 'z') ++lower;
    }
    if ((frag && words < 4) || words < 2 || lower < 6) return std::string();
    if (d.front() == '(' && d.back() == ')' && std::count(d.begin(), d.end(), '(') == 1) d = d.substr(1, d.size() - 2);
    if (!d.empty() && d[0] >= 'a' && d[0] <= 'z') d[0] = static_cast<char>(d[0] - 32);
    return d;
}

} // namespace plain_text

static const char* plainDescFor(const MenuItem& m) {
    if (m.type == ItemType::Folder || m.type == ItemType::Section) return nullptr;
    bool changed = false;
    std::string out = plain_text::plainEnglish(m.desc, changed);
    const bool noDesc = !m.desc || !m.desc[0];
    if ((changed && out.empty()) || noDesc) {   // nothing readable: a how-to for this kind of row
        switch (m.type) {
            case ItemType::Toggle:      out = "Press Enter / A to turn it on or off."; break;
            case ItemType::Action:      out = "Press Enter / A to do it now."; break;
            case ItemType::SliderFloat:
            case ItemType::SliderInt:   out = "Use Left / Right to change the value."; break;
            case ItemType::Cycler:      out = "Left / Right to change, Enter / A to pick from the list."; break;
            case ItemType::Info:        out = "Live info, updates by itself."; break;
            default: break;
        }
    } else if (!out.empty() && out.back() != '.' && out.back() != '!' && out.back() != '?' && out.back() != ')') {
        out += '.';
    }
    std::string hint;
    if (m.type == ItemType::Cycler && m.linkedAct) hint += " Picking from the list applies it.";
    if (m.label && std::strstr(m.label, "<0 def")) hint += " All the way left keeps the game default.";
    else if (m.label && std::strstr(m.label, "0 = def")) hint += " 0 keeps the game default.";
    if (!changed && !noDesc && hint.empty()) return nullptr;   // already plain: Simple mode shows it as is
    out += hint;
    if (!out.empty() && out[0] == ' ') out.erase(0, 1);
    if (out.empty()) return nullptr;
    g_labelPool.push_back(std::move(out));
    return g_labelPool.back().c_str();
}

static void simplifyDescsRec(std::vector<MenuItem>& v) {
    for (auto& m : v) {
        if (m.type == ItemType::Folder) simplifyDescsRec(m.children);
        else m.simpleDesc = plainDescFor(m);
    }
}

static void collectLabelsRec(std::vector<MenuItem>& v, std::vector<MenuItem*>& out) {
    for (auto& m : v) {
        if (m.type == ItemType::Folder) collectLabelsRec(m.children, out);
        else if (m.type != ItemType::Section) out.push_back(&m);
    }
}

static void organizeMenuTree() {
    for (auto& t : g_tabs) organizeList(t.items, false);
    for (auto& t : g_tabs) simplifyDescsRec(t.items);   // before labels are cleaned (reads "<0 def" hints)

    // Clean labels, keeping every label unique (search / bookmarks / keybinds key on labels).
    std::vector<MenuItem*> all;
    for (auto& t : g_tabs) collectLabelsRec(t.items, all);
    std::unordered_map<std::string, int> taken;
    for (MenuItem* m : all) if (m->label) taken[m->label]++;
    for (MenuItem* m : all) {
        if (!m->label) continue;
        std::string cl = cleanMenuLabel(m->label);
        if (cl == m->label || taken.count(cl)) continue;
        taken[cl]++;
        g_labelPool.push_back(cl);
        g_labelAliases.emplace_back(m->label, cl);
        m->label = g_labelPool.back().c_str();
    }

    // Options renamed by hand (old label -> new label) so saved stars / hotkeys follow them.
    static const char* const kRenamed[][2] = {
        { "Reset Quarantined Modules", "Allow Crashed Options Again" },
    };
    for (const auto& r : kRenamed) g_labelAliases.emplace_back(r[0], r[1]);

    // Migrate saved bookmarks & keybinds that still use old labels.
    bool changed = false;
    for (const auto& al : g_labelAliases) {
        for (auto& b : g_bookmarks) if (b == al.first) { b = al.second; changed = true; }
        for (auto& k : g_keybinds) if (k.itemLabel == al.first) { k.itemLabel = al.second; changed = true; }
    }
    if (changed) requestConfigSave();
}

// Simple / Advanced visibility
static bool itemVisible(const MenuItem& m);
static int visibleChildCount(const MenuItem& f) {
    int n = 0;
    for (const auto& c : f.children) if (c.type != ItemType::Section && itemVisible(c)) ++n;
    return n;
}
static bool itemVisible(const MenuItem& m) {
    if (m.mergedHidden) return false;
    if (m.advanced && !g_state.menuAdvancedMode) return false;
    if (m.type == ItemType::Folder) return visibleChildCount(m) > 0;
    return true;
}

// "Switched off after a crash" list for the Safety page (runs under g_mutex in render).
static std::string crashedOptionsSummary() {
    namespace FG = shades::engine::feature_guard;
    std::string out;
    for (long off : FG::disabledOffsets()) {
        const bool* f = reinterpret_cast<const bool*>(reinterpret_cast<const char*>(&g_state) + off);
        if (!out.empty()) out += ", ";
        out += labelForStateFlag(f);
    }
    for (uint32_t a : FG::blockedActions()) {
        if (!out.empty()) out += ", ";
        out += labelForAction(static_cast<ActionId>(a));
    }
    return out.empty() ? std::string("None") : out;
}

// ============================================================================
// Build Complete 100%-Functional Menu Tree (Zero Placeholders)
// ============================================================================
void buildMenuTreeLocked() {
    g_tabs.clear();
    auto& s = g_state;

    // Build preset label vectors from world_presets.h & nod_presets_extra.h
    std::vector<const char*> keypadLabels;
    for (const auto& x : data::kKeypads)          keypadLabels.push_back(x.label);

    std::vector<const char*> factionLabels, explosionLabels, loadoutLabels;
    std::vector<const char*> customVfxLabels, speechLabels;
    std::vector<const char*> fpsPresetLabels, musicCueLabels, scenarioLabels, painLabels, emoteLabels, facialLabels;
    for (const auto& x : data::kFactions)               factionLabels.push_back(x.label);
    for (const auto& x : data::kExplosionTypes)         explosionLabels.push_back(x.label);
    for (const auto& x : data::kLoadoutKits)            loadoutLabels.push_back(x.label);
    for (const auto& x : data::kCustomVfxBlasts)        customVfxLabels.push_back(x.label);
    for (const auto& x : data::kAmbientSpeechLines)     speechLabels.push_back(x.label);
    for (const auto& x : data::kFpsClarityPresets)      fpsPresetLabels.push_back(x.label);
    for (const auto& x : data::kDynamicMusicCues)       musicCueLabels.push_back(x.label);
    for (const auto& x : data::kAmbientScenarios)       scenarioLabels.push_back(x.label);
    for (const auto& x : data::kPainVoices)             painLabels.push_back(x.label);
    for (const auto& x : data::kEmotePresets)           emoteLabels.push_back(x.label);
    for (const auto& x : data::kFacialPresets)          facialLabels.push_back(x.label);

    std::vector<const char*> ptfxOneShotLabels, ptfxLoopLabels, ptfxImpactLabels, ptfxColorLabels, spoonerBoneLabels;
    for (const auto& x : data::kPtfxOneShots)           ptfxOneShotLabels.push_back(x.label);
    for (const auto& x : data::kPtfxLoopPresets)        ptfxLoopLabels.push_back(x.label);
    for (const auto& x : data::kPtfxImpactPresets)      ptfxImpactLabels.push_back(x.label);
    for (const auto& x : data::kPtfxColorPresets)       ptfxColorLabels.push_back(x.label);
    for (const auto& x : data::kSpoonerBones)           spoonerBoneLabels.push_back(x.label);

    std::vector<const char*> charSwapLabels;
    for (const auto& x : data::kCharSwapPresets)        charSwapLabels.push_back(x.label);
    std::vector<const char*> minigameLabels;
    for (const auto& x : data::kMinigameLocations)      minigameLabels.push_back(x.label);
    std::vector<const char*> ps5PlaceLabels;
    ps5PlaceLabels.reserve(data::kPs5AllPlacesCount);
    for (const auto& x : data::kPs5AllPlaces)           ps5PlaceLabels.push_back(x.label);
    std::vector<const char*> ps5SecretLabels;
    ps5SecretLabels.reserve(data::kPs5AllSecretsCount);
    for (const auto& x : data::kPs5AllSecrets)          ps5SecretLabels.push_back(x.label);
    std::vector<const char*> paintSwatchLabels;
    for (const auto& x : data::kChopshopPaintSwatches)  paintSwatchLabels.push_back(x.label);

    const std::vector<const char*> kRgbNames = { "Off","Rainbow Cycle","Neon Cyan","Vice Magenta","Sunset Gold","Crimson Red","Toxic Lime","Pure White" };
    const std::vector<const char*> kUnderglowNames = { "Rainbow Cycle","Neon Cyan","Vice Magenta","Sunset Gold","Crimson Red","Toxic Lime","Pure White" };
    const std::vector<const char*> kSpecialGunNames = {
        "Off",
        "Airstrike Gun (RPG Rain)",
        "Car Slingshot Gun",
        "Crimson Execution Gun",
        "Custom Explosion Type Gun",
        "Custom-VFX Blast Gun",
        "Demolition Shatter & Scorch Gun",
        "Disarm & Surrender Gun",
        "Explosive Gun",
        "Fire-Impact Gun (Molotov)",
        "Force-Push Gun",
        "Freeze-Target Gun",
        "Ghost / Vanish Gun",
        "Grappling Hook / Zip-Line Gun",
        "Grenade Launcher Gun",
        "Head-Pop Gun",
        "Launch-Sky Gun",
        "Lightning Strike Gun",
        "Revive & Heal Gun",
        "Rocket Cannon (RPG)",
        "Teleport Gun",
        "Tranq / Knockout Gun"
    };

    // ---- TAB 1: PLAYER ----
    {
        MenuTab tab{ "Player", "Player", nullptr, NOD_ICON_HEART, {} };
        auto& v = tab.items;
        v.push_back(makeSec("SURVIVAL & VITALS"));
        v.push_back(makeTog("Invincible (God Mode)", "PLAYER::SET_PLAYER_INVINCIBLE + ENTITY::SET_ENTITY_INVINCIBLE", &s.godMode));
        v.push_back(makeTog("Continuous Auto-Heal", "Continuously refills health without blocking hit reactions", &s.autoHeal));
        v.push_back(makeTog("All Damage Proofs", "ENTITY::SET_ENTITY_PROOFS — Bullet, fire, blast, collision & melee proof", &s.allDamageProofs));
        v.push_back(makeTog("Bulletproof Inside Vehicle", "PED::SET_PED_CONFIG_FLAG(0xD8, false) — blocks gunfire inside cars", &s.bulletproofInVeh));
        v.push_back(makeTog("Iron Jaw (No Melee Stagger)", "PED::SET_PED_CONFIG_FLAG(0x1A, true) — no melee flinch/stagger", &s.ironJaw));
        v.push_back(makeTog("Infinite Stamina", "PED::SET_PED_STAMINA_FULL_FRACTION + RESET_PED_STAMINA", &s.infStamina));
        v.push_back(makeSldF("Stamina Recharge Multiplier", "PED::SET_STAMINA_RECHARGE_MULTIPLIER", &s.staminaRechargeMult, 0.5f, 10.0f, 0.5f, "%.1fx"));
        v.push_back(makeTog("Infinite Special Ability Meter", "PLAYER::VI_CHARGE_SPECIAL_ABILITY every tick", &s.infSpecialMeter));
        v.push_back(markNew(makeTog("Health Buff", "Turns on the game's own health buff (the one food and rest give you) and keeps it active", &s.rxHealthBuff)));
        v.push_back(markNew(makeTog("Stamina Buff", "Turns on the game's own stamina buff and keeps it active", &s.rxStaminaBuff)));
        v.push_back(markNew(makeTog("Special Ability Buff", "Turns on the game's own special-ability buff and keeps it active", &s.rxAbilityBuff)));
        v.push_back(makeTog("Infinite Underwater Breath", "PLAYER::SET_PLAYER_UNDERWATER_BREATH_PERCENT(100%)", &s.infBreath));
        v.push_back(makeTog("Full No Ragdoll", "PED::SET_PED_CAN_RAGDOLL(false) + blocking flags", &s.noRagdoll));
        v.push_back(makeTog("No Critical / Headshot Hits", "PED::SET_PED_CONFIG_FLAG(0xD1) + HEADSHOT_DAMAGE_MULTIPLIER(0)", &s.noHeadshotCrit));
        v.push_back(makeTog("Fire, Fall & Drown Immunity", "PED::SET_PED_CONFIG_FLAG(0xD3/0xD5/0xCE) + auto extinguish", &s.fireFallDrownImmunity));
        v.push_back(makeTog("Anti-Grab & No Melee Knockout", "PED::SET_PED_CONFIG_FLAG(0x69/0x03/0xF2) — blocks grabs & KOs", &s.antiGrabNoKo));
        v.push_back(makeTog("Explosion & Stun Immunity", "PED::SET_PED_CONFIG_FLAG(0x3B) + explosion/stun proof", &s.explosionStunImmunity));
        v.push_back(makeTog("Mute Pain Audio", "PED::DISABLE_PED_PAIN_AUDIO", &s.mutePainAudio));
        v.push_back(makeTog("Prevent Auto Seat Shuffle", "PED::SET_PED_CONFIG_FLAG(0x33) — stops passenger->driver slide", &s.preventSeatShuffle));
        v.push_back(makeTog("Block Phone Input", "PAD::DISABLE_CONTROL_ACTION suppresses in-game phone", &s.blockPhoneInput));
        v.push_back(makeTog("Invisible Player", "ENTITY::SET_ENTITY_VISIBLE(false)", &s.invisiblePlayer));
        v.push_back(makeTog("Ghost Mode (Semi-Transparent)", "ENTITY::SET_ENTITY_ALPHA(102)", &s.ghostPlayer));
        v.push_back(makeTog("No Collision (Walk Through)", "ENTITY::SET_ENTITY_COMPLETELY_DISABLE_COLLISION", &s.noCollisionPlayer));
        v.push_back(makeTog("Everyone Ignores Player (Stealth)", "PLAYER::SET_EVERYONE_IGNORE_PLAYER", &s.everyoneIgnores));
        v.push_back(makeTog("Silent Footsteps", "PED::SET_PED_CONFIG_FLAG(0x3D, false) — stealth footsteps", &s.silentFootsteps));
        v.push_back(markNew(makeSldF("Noise You Make", "How loud you are to NPCs and cops. 0 = silent, 1 = normal, 2 = twice as loud", &s.rxNoiseMult, 0.0f, 2.0f, 0.1f, "%.1fx")));
        v.push_back(makeSldF("Health Regen Multiplier", "PLAYER::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER", &s.healthRegenMult, 0.5f, 10.0f, 0.5f, "%.1fx"));
        v.push_back(makeSldI("Max Health Boost (0 = def)", "PED::SET_PED_MAX_HEALTH up to 2000 HP", &s.maxHealthBoost, 0, 2000, 50, "%d HP"));
        v.push_back(makeSldF("Animation Move Speed", "PED::SET_PED_MOVE_RATE_OVERRIDE (0.50x - 1.15x)", &s.animMoveSpeed, 0.50f, 1.15f, 0.05f, "%.2fx"));
        v.push_back(makeSldF("AI Damage Taken Multiplier", "PED::_SET_TOTAL_PED_DAMAGE_FROM_AI", &s.aiDamageTakenMult, 0.0f, 3.0f, 0.1f, "%.1fx"));
        v.push_back(makeSldF("Personal Time Scale", "PLAYER::SET_PLAYER_TIME_SCALE_OVERRIDE", &s.personalTimeScale, 0.1f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeTog("Infinite Focus / Trail Vision", "PLAYER::_MODIFY_INFINITE_TRAIL_VISION", &s.infFocusVision));
        v.push_back(makeTog("Auto-Open Parachute", "PED::FORCE_PED_TO_OPEN_PARACHUTE when falling", &s.autoOpenParachute));
        v.push_back(makeTog("No Bullet & Blood Decals", "ENTITY::SET_ENTITY_NOWEAPONDECALS", &s.noDecalsPlayer));
        v.push_back(makeSldF("Ped Glow Emissive (<0 def)", "PED::SET_PED_EMISSIVE_SCALE", &s.pedGlowEmissive, -1.0f, 10.0f, 1.0f, "%.0f"));
        v.push_back(makeAct("Heal & Refill Vitals", "Restores full HP, stamina, breath & clears blood/dirt", ActionId::HealAndRefill, "Heal"));
        v.push_back(makeAct("Reset Stamina to Full", "PED::RESET_PED_STAMINA", ActionId::ResetStamina, "Reset"));
        v.push_back(makeAct("Trigger Special Ability", "PLAYER::SPECIAL_ABILITY_ACTIVATE", ActionId::TriggerSpecialAbility, "Activate"));
        v.push_back(makeAct("Clean Blood, Dirt & Wetness", "CLEAR_PED_BLOOD_DAMAGE + ENV_DIRT + WETNESS", ActionId::CleanPlayer, "Clean"));
        v.push_back(makeAct("Knock Off Hat, Glasses & Helmet", "PED::KNOCK_OFF_PED_PROP", ActionId::DropHeadgear, "Drop"));
        v.push_back(makeAct("Instant Vehicle Bail-Out", "PED::_WARP_PED_OUT_OF_VEHICLE", ActionId::InstantBailOut, "Eject"));
        v.push_back(makeSldF("Wetness Height", "PED::SET_PED_WETNESS_HEIGHT", &s.wetnessHeight, 0.0f, 2.0f, 0.1f, "%.1f m"));
        v.push_back(makeSldF("Sweat Intensity", "PED::SET_PED_SWEAT", &s.sweatIntensity, 0.0f, 1.0f, 0.1f, "%.1f"));
        v.push_back(markNew(makeTog("Stay Clean & Dry", "Keeps your clothes, hair and skin dry and your outfit free of dirt, even in rain or water", &s.rxStayCleanDry)));
        v.push_back(makeInf("Vitals Status", "Live HP, Armour & Stamina", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "HP %d/%d | STAM %.0f%%", h.hp, h.maxHp, h.stamina); return std::string(b);
        }));

        v.push_back(markNew(makeSec("BODY STATS & ATTRIBUTES (SAVE-PERSISTENT)")));
        v.push_back(markNew(makeInf("Live Engine Stats", "Real-time PED::GET_ATTRIBUTE_RANK read directly from GTA VI", [](const HudSnapshot& h) {
            return std::string(h.bodyStatsReadout);
        })));
        v.push_back(markNew(makeTog("Auto-Lock & Save Body/Stats", "Instantly persists & re-applies your Body & Attribute stats across loads & ped swaps", &s.bodyAutoLockSave)));
        v.push_back(markNew(makeSldI("Body Muscle (Instant & Save)", "Instantly sets slot 29 Muscle rank (0-100) and auto-saves to ShadesMenu.ini", &s.bodyMuscleSave, 0, 100, 5, "%d")));
        v.push_back(markNew(makeSldI("Body Fat / Weight (Instant & Save)", "Instantly sets slot 14 Weight rank (0-100) and auto-saves to ShadesMenu.ini", &s.bodyWeightSave, 0, 100, 5, "%d")));
        v.push_back(markNew(makeSldI("Strength Stat (Instant & Save)", "Instantly sets slot 19 Strength rank (0-100) and auto-saves to ShadesMenu.ini", &s.strengthStatSave, 0, 100, 5, "%d")));
        v.push_back(markNew(makeSldI("Health Stat (Instant & Save)", "Instantly sets slot 0 Health rank (0-100) and auto-saves to ShadesMenu.ini", &s.bodyHealthStatSave, 0, 100, 5, "%d")));
        v.push_back(markNew(makeSldI("Stamina Stat (Instant & Save)", "Instantly sets slot 1 Stamina rank (0-100) and auto-saves to ShadesMenu.ini", &s.bodyStaminaStatSave, 0, 100, 5, "%d")));
        v.push_back(markNew(makeAct("Preset: Shredded Max Muscle", "Sets Muscle=100, Fat=15, Strength=100, HP=100, Stamina=100 & saves immediately", ActionId::BodyPresetShredded, "Apply")));
        v.push_back(markNew(makeAct("Preset: Heavy / Max Weight", "Sets Weight=100, Muscle=45, Strength=80 & saves immediately", ActionId::BodyPresetHeavy, "Apply")));
        v.push_back(markNew(makeAct("Preset: Balanced Athletic", "Sets Muscle=65, Fat=35, Strength=85, HP=90, Stamina=95 & saves immediately", ActionId::BodyPresetAthletic, "Apply")));
        v.push_back(markNew(makeAct("Force Re-Apply & Save All Now", "Re-writes all Body & Attribute stats via ScriptCtxGuard and saves ShadesMenu.ini", ActionId::BodyForceApplySave, "Save")));

        v.push_back(markNew(makeSec("WARDROBE STUDIO (9,987 ITEMS & 353 OUTFITS)")));
        v.push_back(markNew(makeCyc("Gender Filter", "Auto-matches active protagonist or shows Male / Female / All items", &s.v2WardrobeGenderIdx, features::wardrobe_morphs::genderFilterLabels())));
        v.push_back(markNew(makeDynCyc("Clothing Slot / Category", "Select a MetaPed slot (Hats, Tops, Pants, Footwear, Eyewear, Accessories...)", &s.v2WardrobeSlotIdx, &features::wardrobe_morphs::g_wardrobeSlotLabels)));
        v.push_back(markNew(makeDynCyc("Wardrobe Item (9,987 — Searchable!)", "Press Enter / A to search all 9,987 GTA VI wardrobe items live", &s.v2WardrobeItemIdx, &features::wardrobe_morphs::g_wardrobeItemLabels)));
        v.push_back(markNew(makeAct("Equip Selected Wardrobe Item", "Streams MetaPed asset & equips directly on CPed*", ActionId::V2WardrobeApplyItem, "Equip")));
        v.push_back(markNew(makeAct("Remove Clothing Slot", "Clears the currently selected clothing category", ActionId::V2WardrobeRemoveSlot, "Remove")));
        v.push_back(markNew(makeAct("Randomize Full Outfit", "Equips a fresh random outfit combination across clothing slots", ActionId::V2WardrobeRandomize, "Random")));
        v.push_back(markNew(makeDynCyc("Official Story Outfits (353 — Searchable!)", "All 353 named Rockstar outfit presets — press Enter / A to search", &s.v2OutfitIdx, &features::wardrobe_morphs::g_outfitLabels)));
        v.push_back(markNew(makeAct("Apply Official Outfit", "Applies the selected full outfit preset directly via MetaPed", ActionId::V2OutfitApply, "Apply")));
        v.push_back(markNew(makeAct("Strip Base Clothing", "Removes outerwear / base clothing layer", ActionId::V2OutfitStripBase, "Strip")));
        v.push_back(markNew(makeAct("Strip Underwear Layer", "Removes underwear outfit layer", ActionId::V2OutfitStripUnderwear, "Strip")));
        v.push_back(markNew(makeAct("Restore Default Protagonist Outfit", "Restores default protagonist outfit cleanly", ActionId::V2OutfitRestoreDefault, "Reset")));
        v.push_back(markNew(makeSldI("Custom Outfit Slot (1-10)", "Persistent custom outfit slot saved in ShadesOutfits.ini", &s.v2CustomOutfitSlot, 1, 10, 1, "Slot %d")));
        v.push_back(markNew(makeAct("Save Custom Outfit Slot (INI)", "Saves all equipped wardrobe items in this session to the chosen slot", ActionId::V2OutfitSaveCustom, "Save")));
        v.push_back(markNew(makeAct("Load Custom Outfit Slot (INI)", "Re-equips saved wardrobe items from the chosen slot", ActionId::V2OutfitLoadCustom, "Load")));
        v.push_back(markNew(makeCyc("Functional 3D Carry Bag (9 Bags)", "Backpack, Duffel, Stash, Explosives, Tote, Briefcase, Cooler, Crate, Wallet", &s.v2CarryBagIdx, features::wardrobe_morphs::carryBagLabels())));
        v.push_back(markNew(makeAct("Equip Functional 3D Bag", "Grants & equips real 3D inventory carry bag via Batch Transaction", ActionId::V2EquipCarryBag, "Equip")));
        v.push_back(markNew(makeAct("Remove Carry Bag & Duffel", "Removes equipped duffel, backpack & 3D bag categories", ActionId::V2RemoveCarryBag, "Remove")));

        v.push_back(markNew(makeSec("TATTOO STUDIO (1,458 TATTOOS)")));
        v.push_back(markNew(makeDynCyc("Body Zone (13 Zones)", "Filter tattoos by torso, arms, legs, neck, face or back", &s.v2TattooZoneIdx, &features::wardrobe_morphs::g_tattooZoneLabels)));
        v.push_back(markNew(makeDynCyc("Tattoo Design (1,458 — Searchable!)", "Press Enter / A to search all 1,458 GTA VI tattoos live", &s.v2TattooItemIdx, &features::wardrobe_morphs::g_tattooItemLabels)));
        v.push_back(markNew(makeAct("Apply Selected Tattoo", "Streams & applies selected tattoo directly via MetaPed", ActionId::V2TattooApply, "Apply")));
        v.push_back(markNew(makeAct("Clear Tattoos in Zone", "Removes tattoos from the selected body zone", ActionId::V2TattooRemoveZone, "Clear")));

        v.push_back(markNew(makeSec("BODY MORPH STUDIO (27 SLIDERS & SCALE)")));
        v.push_back(markNew(makeDynCyc("Body Morph Target (27 Sliders)", "Muscle, fat, shoulders, chest, waist, limbs & frame morphs", &s.v2MorphIdx, &features::wardrobe_morphs::g_morphLabels)));
        v.push_back(markNew(makeSldF("Morph Intensity", "Target morph blend intensity (-1.00 to +1.50)", &s.v2MorphValue, -1.0f, 1.5f, 0.05f, "%.2f")));
        v.push_back(markNew(makeAct("Apply Selected Body Morph", "Applies selected morph slider directly on CPed* expression graph", ActionId::V2MorphApplyCurrent, "Apply")));
        v.push_back(markNew(makeAct("Preset: Athletic Build", "Applies lean athletic muscle & torso proportions", ActionId::V2MorphPresetAthletic, "Apply")));
        v.push_back(markNew(makeAct("Preset: Heavy Bodybuilder", "Applies max muscle & broad heavyweight frame", ActionId::V2MorphPresetHulk, "Apply")));
        v.push_back(markNew(makeAct("Preset: Curvy Build", "Applies sculpted athletic-curvy proportions", ActionId::V2MorphPresetCurvy, "Apply")));
        v.push_back(markNew(makeAct("Reset All 27 Body Morphs", "Resets every body morph expression back to 0.0", ActionId::V2MorphResetAll, "Reset")));
        v.push_back(markNew(makeSldF("Ped Metabolism Scale", "Direct character body scale multiplier (0.50x - 2.00x)", &s.v2PedScale, 0.50f, 2.00f, 0.05f, "%.2fx")));
        v.push_back(markNew(makeAct("Apply Ped Scale Now", "Writes direct metabolism scale to CPed* immediately", ActionId::V2ApplyPedScale, "Apply")));

        v.push_back(markNew(makeSec("ANIMATIONS (113), EMOTES, WALKS & VOCALS")));
        v.push_back(markNew(makeDynCyc("Animation Category", "Filter all 113 catalog animations by category", &s.v2AnimCatIdx, &features::wardrobe_morphs::g_animCatLabels)));
        v.push_back(markNew(makeDynCyc("Catalog Animation (113 — Searchable!)", "Press Enter / A to search all 113 GTA VI catalog animations", &s.v2AnimIdx, &features::wardrobe_morphs::g_animLabels)));
        v.push_back(makeTog("Loop Animation / Emote", "Repeats the played animation or dance continuously until stopped", &s.loopEmote));
        v.push_back(markNew(makeAct("Play Catalog Animation", "Streams dictionary & plays selected catalog animation cleanly", ActionId::V2PlayCatalogAnim, "Play")));
        v.push_back(markNew(makeAct("Stop Animation / Emote", "Stops active animation or emote task cleanly", ActionId::V2StopCatalogAnim, "Stop")));
        v.push_back(makeCyc("Quick Dance / Emote Preset (24)", "24 curated Leonida dance, gesture & workout emotes", &s.emoteIdx, emoteLabels));
        v.push_back(makeAct("Play Quick Emote", "Streams dict & plays selected dance/emote preset", ActionId::PlaySelectedEmote, "Play"));
        v.push_back(makeCyc("Facial Expression (15 Moods)", "11 facial moods & 4 reactions (male/female auto-matched)", &s.facialExprIdx, facialLabels));
        v.push_back(makeAct("Apply Facial Expression", "Streams facial dict & invokes PED::PLAY_FACIAL_ANIM", ActionId::ApplyFacialExpression, "Apply"));
        v.push_back(makeAct("Clear Facial Expression", "PED::CLEAR_FACIAL_IDLE_ANIM_OVERRIDE", ActionId::ClearFacialExpression, "Clear"));
        v.push_back(markNew(makeCyc("Movement / Locomotion Style", "Direct RAGE locomotion clipset override", &s.v2MoveStyleIdx, features::wardrobe_morphs::moveStyleLabels())));
        v.push_back(markNew(makeAct("Apply Movement Style", "Applies selected locomotion style directly on CPed*", ActionId::V2ApplyMoveStyle, "Apply")));
        v.push_back(markNew(makeAct("Reset Movement Style", "Restores default protagonist locomotion clipset", ActionId::V2ResetMoveStyle, "Reset")));
        v.push_back(markNew(makeCyc("Animal Vocalization (13 Calls)", "Roar, bark, hiss, howl, chirp & wildlife vocal calls", &s.v2AnimalVocalIdx, features::wardrobe_morphs::animalVocalLabels())));
        v.push_back(markNew(makeAct("Play Animal Vocalization", "Plays selected animal vocalization on your ped", ActionId::V2PlayAnimalVocal, "Call")));

        v.push_back(markNew(makeSec("STATS EDITOR (214) & RELATIONSHIP / TEMPERAMENT")));
        v.push_back(markNew(makeInf("Live Bond & Temperament", "Real-time direct engine readout of Jason/Lucia bond & temperament", [](const HudSnapshot& h) {
            return std::string(h.v2RelReadout);
        })));
        v.push_back(markNew(makeSldI("Direct Relationship Score", "Jason & Lucia relationship score (-100 to +100)", &s.v2RelScore, -100, 100, 5, "%d")));
        v.push_back(markNew(makeSldI("Direct Relationship Tier", "Relationship tier (0 - 3)", &s.v2RelTier, 0, 3, 1, "Tier %d")));
        v.push_back(markNew(makeTog("Relationship Frosty Flag", "Toggles frosty relationship state directly in engine", &s.v2RelFrosty)));
        v.push_back(markNew(makeTog("Freeze Relationship Changes", "Prevents automatic relationship drift during gameplay", &s.v2RelFrozen)));
        v.push_back(markNew(makeAct("Apply Direct Relationship State", "Writes score, tier, frosty & frozen flags directly to engine", ActionId::V2RelApply, "Apply")));
        v.push_back(markNew(makeAct("Preset: Max Jason & Lucia Bond", "Sets Relationship Tier 3 / +100 & saves immediately", ActionId::BodyPresetMaxBond, "Max")));
        v.push_back(markNew(makeSldF("Jason Temperament", "Jason temperament value (0 - 100)", &s.v2TempJason, 0.0f, 100.0f, 2.5f, "%.1f")));
        v.push_back(markNew(makeTog("Lock Jason Temperament", "Locks Jason temperament at slider value", &s.v2TempJasonLock)));
        v.push_back(markNew(makeSldF("Lucia Temperament", "Lucia temperament value (0 - 100)", &s.v2TempLucia, 0.0f, 100.0f, 2.5f, "%.1f")));
        v.push_back(markNew(makeTog("Lock Lucia Temperament", "Locks Lucia temperament at slider value", &s.v2TempLuciaLock)));
        v.push_back(markNew(makeAct("Apply Temperament Now", "Writes Jason & Lucia temperament directly to engine", ActionId::V2TempApply, "Apply")));
        v.push_back(markNew(makeInf("Selected Stat Live Value", "Real-time 12-byte StatId read directly from GTA VI stats table", [](const HudSnapshot& h) {
            return std::string(h.v2StatReadout);
        })));
        v.push_back(markNew(makeDynCyc("Stat Category", "Filter all 214 game stats by category", &s.v2StatCatIdx, &features::inventory_armory::g_statCatLabels)));
        v.push_back(markNew(makeCyc("Stat Owner Scope", "Auto-match active protagonist, Jason, Lucia, or SP Global", &s.v2StatPrefixIdx, features::inventory_armory::statPrefixLabels())));
        v.push_back(markNew(makeDynCyc("Game Stat (214 — Searchable!)", "Press Enter / A to search all 214 GTA VI stats", &s.v2StatIdx, &features::inventory_armory::g_statLabels)));
        v.push_back(markNew(makeSldI("Stat Target Value", "Exact integer value to write to selected stat", &s.v2StatValue, 0, 100000, 10, "%d")));
        v.push_back(markNew(makeAct("Apply Stat Value (Direct)", "Writes selected 12-byte StatId value directly into GTA VI", ActionId::V2StatApplyInt, "Set")));
        v.push_back(markNew(makeAct("Max Selected Stat", "Maxes out the currently selected stat", ActionId::V2StatMax, "Max")));
        v.push_back(markNew(makeAct("Increment Stat (+10)", "Adds +10 to the selected stat immediately", ActionId::V2StatInc, "+10")));

        v.push_back(makeSec("MOVEMENT POWERS & COMBAT"));
        v.push_back(makeTog("Velocity Super Run (On Foot)", "High-speed forward boost while moving on foot", &s.superRun));
        v.push_back(makeSldF("Super Run Speed", "Target horizontal speed for Velocity Super Run", &s.superRunSpeed, 6.0f, 40.0f, 2.0f, "%.0f m/s"));
        v.push_back(makeTog("Unlock Interior Sprint", "PED::SET_PED_MAX_MOVE_BLEND_RATIO(3.0f) — run inside interiors", &s.unlockInteriorSprint));
        v.push_back(makeTog("Auto-Sprint (Hands-Free Run)", "PED::SET_PED_MIN_MOVE_BLEND_RATIO(3.0f) while moving", &s.autoSprintRun));
        v.push_back(makeTog("Skydive Auto-Bail Out", "PED::SET_PED_CONFIG_FLAG(0x41) — instant skydive exit from aircraft", &s.skydiveAutoBail));
        v.push_back(makeTog("Walk on Water", "Keeps player above water height via GET_WATER_HEIGHT", &s.walkOnWater));
        v.push_back(makeSldF("Super Jump Multiplier", "Multiplies upward velocity when jumping on foot", &s.superJumpMult, 1.0f, 5.0f, 0.2f, "%.1fx"));
        v.push_back(makeTog("Super Swim Boost", "Boosts swimming velocity on surface and underwater", &s.superSwim));
        v.push_back(makeTog("Bowling Ball Crowd Knockdown", "Nearby peds ragdoll on contact with player", &s.bowlingBallCrowd));
        v.push_back(makeTog("Hostile Kill Aura (18 m)", "Neutralizes combat hostiles within 18m via worldGetAllPeds", &s.hostileKillAura));
        v.push_back(makeTog("Super Punch (Mega Launch)", "Launches melee targets via GET_MELEE_TARGET_FOR_PED", &s.superPunch));
        v.push_back(makeTog("Explosive Melee (Blast Punch)", "Triggers blast on melee target impact", &s.explosiveMelee));
        v.push_back(makeTog("Melee Auto-Block & Counter", "Auto-staggers & counters nearby melee attackers", &s.meleeAutoBlock));
        v.push_back(makeTog("No Enemy Melee Swings", "Cancels hostile melee swings & zeroes AI melee damage", &s.noEnemyMeleeSwings));
        v.push_back(makeTog("Controllable Ragdoll", "Steer your character mid-air while ragdolling", &s.controllableRagdoll));
        v.push_back(makeTog("Player Outline Glow (Mask)", "GRAPHICS::SET_ENTITY_MASK_LAYER on player", &s.playerOutlineGlow));
        v.push_back(makeAct("Super Hop", "Instant upward vertical launch (+14 m/s)", ActionId::SuperHop, "Jump"));
        v.push_back(makeAct("Super Dash (Forward Launch)", "Instant forward burst (+32 m/s)", ActionId::SuperDash, "Dash"));
        v.push_back(makeAct("Rocket Sky Launch (+45 m/s)", "Blasts player straight upward", ActionId::RocketSkyLaunch, "Launch"));
        v.push_back(makeAct("Sky-Drop (+300 m & Skydive)", "Teleports +300m up and invokes TASK_SKY_DIVE", ActionId::SkyDrop300m, "Drop"));
        v.push_back(makeAct("Deploy Parachute Now", "PED::TASK_PARACHUTE + FORCE_PED_TO_OPEN_PARACHUTE", ActionId::DeployParachute, "Open"));
        v.push_back(makeAct("Rappel From Helicopter Now", "PED::TASK_RAPPEL_FROM_HELI", ActionId::RappelFromHeli, "Rappel"));
        v.push_back(makeAct("Revive Nearby Downed NPCs", "PED::RESURRECT_PED + REVIVE_INJURED_PED", ActionId::ReviveNearbyNpcs, "Revive"));

        v.push_back(makeSec("WANTED, LAW & FACTIONS"));
        v.push_back(makeTog("Never Wanted", "PLAYER::CLEAR_PLAYER_WANTED_LEVEL every tick", &s.neverWanted));
        v.push_back(makeTog("Anti-Arrest (Never Busted)", "PLAYER::RESET_PLAYER_ARREST_STATE when arrested", &s.antiArrest));
        v.push_back(makeTog("Disable Police Dispatch", "WORLD::SET_POLICE_DISPATCH_DISABLED", &s.disablePoliceDispatch));
        v.push_back(makeTog("Disable Law Incident Escalation", "PLAYER::_SET_LAW_INCIDENT_RESPONSE_DISABLED", &s.disableLawEscalation));
        v.push_back(makeTog("No Crime Reports (Per-Frame)", "WORLD::SUPPRESS_CRIME_REPORTS_THIS_FRAME", &s.noCrimeReports));
        v.push_back(makeTog("Off-Duty Cops (Ignore Crimes)", "Makes law enforcement friendly & ignores player crimes", &s.offDutyCops));
        v.push_back(markNew(makeTog("Cops Overlook Me", "Patrolling police and the law system look past you (you can still get wanted for big crimes)", &s.rxLawIgnore)));
        v.push_back(makeTog("Polite Carjack (No Driver Fight)", "Pulled drivers flee calmly instead of fighting back", &s.politeCarjack));
        v.push_back(makeSldI("Wanted Level", "PLAYER::SET_PLAYER_WANTED_LEVEL", &s.wantedLevel, 0, 6, 1, "%d stars"));
        v.push_back(makeSldI("Max Wanted Star Cap", "PLAYER::SET_MAX_WANTED_LEVEL", &s.maxWantedCap, 0, 6, 1, "%d stars"));
        v.push_back(makeSldF("Wanted Difficulty (<0 def)", "PLAYER::SET_WANTED_LEVEL_DIFFICULTY", &s.wantedDifficulty, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeAct("Clear Wanted Level", "Wipes all active wanted stars", ActionId::ClearWanted, "Clear"));
        v.push_back(makeAct("Instant Evade & Delete Incident", "DELETE_INCIDENT + CLEAR_WANTED_WITNESS_TRACKERS", ActionId::InstantEvadeLaw, "Evade"));
        v.push_back(makeAct("Clear Face, Outfit & Weapon Heat", "PLAYER::CLEAR_APPEARANCE_AND_WEAPON_HEAT", ActionId::ClearHeat, "Clean"));
        v.push_back(makeAct("Cancel Police Scanner Audio", "AUDIO::CANCEL_ALL_POLICE_REPORTS", ActionId::CancelPoliceScanner, "Mute"));
        v.push_back(makeTog("Friendly Gangs (Calm Nearby Gangs)", "Sets friendly relationship with all 15 Leonida gang groups", &s.friendlyGangs));
        v.push_back(makeCyc("Player Faction Disguise", "PED::SET_PED_RELATIONSHIP_GROUP_HASH (17 Leonida factions)", &s.factionDisguiseIdx, factionLabels));
        v.push_back(makeTog("Gang Wars (Armed Nearby Brawl)", "Turns all 15 gang factions hostile & sparks nearby armed brawl", &s.gangWars));
        v.push_back(makeTog("Stormtrooper AI Accuracy", "PED::SET_ACCURACY_AGAINST_LOCAL_PLAYER_MODIFIER(0.05f)", &s.stormtrooperAi));
        v.push_back(makeInf("Law Status", "Live wanted score and witness check", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "Score %d | Witnesses: %s", h.wantedScore, h.witnessesActive ? "Yes" : "No"); return std::string(b);
        }));

        v.push_back(makeSec("PARTNER AI (JASON / LUCIA)"));
        v.push_back(makeTog("Partner God Mode & Fast Regen", "Invincible + fast health regen on VI_GET_SECONDARY_PLAYER_PED", &s.partnerGodMode));
        v.push_back(makeTog("Partner Infinite Ammo", "WEAPON::SET_PED_INFINITE_AMMO_ALL on secondary partner", &s.partnerInfAmmo));
        v.push_back(makeTog("Partner Combat Overdrive", "Max accuracy + no ragdoll + no headshot bonus on partner", &s.partnerOverdrive));
        v.push_back(makeAct("Bring Partner Here", "Warps secondary partner beside you or into passenger seat", ActionId::BringPartner, "Bring"));
        v.push_back(makeAct("Teleport to Partner", "Warps you directly to secondary partner", ActionId::TeleportToPartner, "Warp"));
        v.push_back(makeAct("Heal, Revive & Clean Partner", "Restores partner HP, armour & cleans dirt/blood", ActionId::HealPartner, "Heal"));
        v.push_back(makeAct("Arm Partner (Selected Loadout)", "Gives selected Tactical Loadout Kit to secondary partner", ActionId::ArmPartnerLoadout, "Arm"));
        v.push_back(makeCyc("Partner Tactical Order", "Order issued by Issue Partner Order", &s.partnerOrderIdx, {"Follow Me","Engage Hostiles","Hold Position","Stand Down","Board My Vehicle","Exit Vehicle"}));
        v.push_back(makeAct("Issue Partner Order", "Sends chosen task to secondary partner", ActionId::IssuePartnerOrder, "Send"));

        v.push_back(makeSec("ACTIONS, SCENARIOS, ARMOUR & QOL"));
        v.push_back(markNew(makeDynCyc("All World Scenarios (1,536 — Searchable!)", "All 1,536 named GTA VI ambient ped scenarios — press Enter/A to search", &s.metaScenarioIdx, &features::meta_tuning::g_scenarioLabels)));
        v.push_back(markNew(makeAct("Play Selected World Scenario (1,536)", "Starts selected GTA VI scenario in place on player", ActionId::MetaPlayWorldScenario, "Play")));
        v.push_back(makeCyc("Quick Scenario Preset (28 Poses)", "Curated sit, lean, smoke, phone, cheer & idle poses", &s.scenarioIdx, scenarioLabels));
        v.push_back(makeAct("Start Quick Scenario", "PED::TASK_START_SCENARIO_IN_PLACE", ActionId::StartSelectedScenario, "Start"));
        v.push_back(makeTog("Drunk Walk / Sway", "PED::SET_PED_DRUNKNESS", &s.drunkWalk));
        v.push_back(makeTog("Injured Limp Walk", "PED::FAKE_SET_PED_LOCO_INJURED", &s.injuredLimp));
        v.push_back(makeTog("Combat Action Stance", "PED::SET_PED_USING_ACTION_MODE", &s.combatActionStance));
        v.push_back(makeAct("Instant Ragdoll Flop", "PED::SET_PED_TO_RAGDOLL", ActionId::RagdollFlop, "Flop"));
        v.push_back(makeAct("Clear Current Tasks", "PED::CLEAR_PED_TASKS_IMMEDIATELY", ActionId::ClearTasks, "Clear"));
        v.push_back(makeCyc("Pain Voice (14 Lines)", "PED::PLAY_PAIN vocal reaction", &s.painVoiceIdx, painLabels));
        v.push_back(makeAct("Play Pain Voice", "Plays selected pain voice line on player", ActionId::PlayPainVoice, "Play"));
        v.push_back(makeTog("Infinite 6-Slot Body Armour", "Refills all 6 armour slots via SET_PED_ARMOUR_IN_SLOT", &s.inf6SlotArmour));
        v.push_back(makeAct("Refill Body Armour Now", "Fills all 6 body-armour slots to max", ActionId::RefillBodyArmour, "Fill"));
        v.push_back(makeAct("Shatter Nearby Enemy Armour", "Zeroes all 6 armour slots on nearby NPCs", ActionId::ShatterEnemyArmour, "Break"));
        v.push_back(makeCyc("Damage Defense Tier", "PLAYER::_SET_PLAYER_DEFENSE_TYPE_MODIFIER across all 19 types", &s.defenseTierIdx, {"Default (1.0x)","Kevlar (0.5x)","Juggernaut (0.15x)","Glass Cannon (2.5x)"}));
        v.push_back(makeTog("Upper-Body Damage Only", "PED::SET_PED_UPPER_BODY_DAMAGE_ONLY", &s.upperBodyOnly));
        v.push_back(makeTog("Infinite Water Endurance", "PED::SET_PED_MAX_TIME_IN_WATER(99999)", &s.infWaterEndurance));
        v.push_back(makeTog("No Downed Writhing", "DISABLE_PED_INJURED_ON_GROUND_BEHAVIOUR", &s.noDownedWrithing));
        v.push_back(makeTog("Anti-Grapple Auto-Escape", "Escapes grappler via GET_PED_IS_BEING_GRAPPLED", &s.antiGrapple));
        v.push_back(makeTog("Anti-Carjack & Counter-Jack", "Ragdolls jackers via IS_PED_BEING_JACKED", &s.antiCarjack));
        v.push_back(makeTog("Auto-Unlock Locked Vehicles", "Unlocks vehicle when pulling a locked handle", &s.autoUnlockLockedVeh));
        v.push_back(markNew(makeTog("Auto-Unlock Nearby Doors", "WORLD::DOOR_SYSTEM — automatically unlocks nearby locked doors & interiors", &s.autoUnlockDoors)));
        v.push_back(markNew(makeAct("Unlock Nearby Doors Now", "Unlocks all locked world doors within 24m immediately", ActionId::UnlockNearbyDoorsNow, "Unlock")));
        v.push_back(makeTog("Silent Break-In (Kill Alarms)", "Kills vehicle alarm on entry", &s.silentBreakIn));
        v.push_back(makeTog("Keep Engine & Lights On Exit", "Keeps your vehicle engine & headlights running when exiting", &s.keepEngineOnExit));
        v.push_back(makeTog("Agile Vehicle Entry & Quick Bail", "Boosts animation rate during vehicle entry & quick bail", &s.agileVehEntry));
        v.push_back(makeAct("Fill Special Ability (3 Bars)", "VI_FILL_PLAYER_SPECIAL_ABILITY_PART(0..2)", ActionId::FillSpecialAllBars, "Fill"));
        v.push_back(makeAct("Reset Special Ability", "VI_RESET_PLAYER_SPECIAL_ABILITY", ActionId::ResetSpecialAbility, "Reset"));
        v.push_back(makeTog("Hands-Free Auto-Walk", "PLAYER::SIMULATE_PLAYER_INPUT_GAIT", &s.handsFreeAutoWalk));
        v.push_back(makeCyc("Collision Capsule Mode", "PED::SET_PED_CAPSULE radius override", &s.capsuleModeIdx, {"Default","Slim Squeeze (0.18m)","Crowd Bulldozer (1.35m)"}));
        v.push_back(makeTog("Stiff Action-Figure Walk (No IK)", "Disables leg/body inverse kinematics", &s.stiffNoIk));
        v.push_back(makeTog("Spotless Clean Shield", "PED::SET_ENABLE_PED_ENVEFF_SCALE(false)", &s.spotlessClean));
        v.push_back(makeTog("Wildlife & Guard-Dog Truce", "Sets nearby wild animals unalerted", &s.wildlifeTruce));
        v.push_back(makeTog("Ignore Auto-Open Doors", "PED::SET_PED_IS_IGNORED_BY_AUTO_OPEN_DOORS", &s.ignoreAutoDoors));
        v.push_back(makeTog("Disable Controller Vibration", "PAD::STOP_CONTROL_SHAKE every tick", &s.disableVibration));
        v.push_back(makeAct("Retrieve Last Dropped Hat", "Warps _GET_PED_LAST_DROPPED_HAT in front of you", ActionId::RetrieveDroppedHat, "Fetch"));
        v.push_back(makeAct("Drop Held Ambient Prop", "PED::DROP_AMBIENT_PROP", ActionId::DropAmbientProp, "Drop"));

        v.push_back(markNew(makeSec("CHARACTER SWAP (STORY + ALL LIVE NPCS & ANIMALS)")));
        v.push_back(markNew(makeInf("Active Character", "Currently active player model (auto-restores on death)", [](const HudSnapshot& h) {
            return std::string(h.charSwapStatus);
        })));
        v.push_back(markNew(makeCyc("Story & Zombie Characters (28)", "Lucia, Jason, Story cast + Real TV Minigame Zombie Hunter, Walker & Brute!", &s.charSwapIdx, charSwapLabels)));
        v.push_back(markNew(makeAct("Swap to Selected Character", "Streams ped archetype & invokes CHANGE_PLAYER_PED (0x0AB768C90340657C)", ActionId::CharSwapApplySelected, "Swap")));
        v.push_back(markNew(makeAct("Quick Swap: Lucia", "Instant stream & swap to Lucia (player_story000_00)", ActionId::CharSwapQuickLucia, "Lucia")));
        v.push_back(markNew(makeAct("Quick Swap: Jason", "Instant stream & swap to Jason (player_story000_01)", ActionId::CharSwapQuickJason, "Jason")));
        v.push_back(markNew(makeAct("Restore Original Character", "Safely switches back to your original story protagonist", ActionId::CharSwapRestoreOriginal, "Restore")));
        v.push_back(markNew(makeDynCyc("All Live GTA VI NPCs (Searchable)", "Every NPC model discovered in the live Ped ModelInfo pool — press A/Enter to search", &s.charSwapLiveNpcIdx, &features::spawner::g_allNpcLabels)));
        v.push_back(markNew(makeAct("Swap to Selected NPC", "Streams the chosen live NPC model & morphs you into it", ActionId::CharSwapApplyLiveNpc, "Swap")));
        v.push_back(markNew(makeDynCyc("All Live GTA VI Animals (Searchable)", "Every animal model discovered in the live pool — dogs, gators, birds, horses...", &s.charSwapLiveAnimalIdx, &features::spawner::g_allAnimalLabels)));
        v.push_back(markNew(makeAct("Swap to Selected Animal", "Streams the chosen animal model & morphs you into it", ActionId::CharSwapApplyLiveAnimal, "Swap")));
        v.push_back(markNew(makeAct("Possess Nearest NPC", "Morphs you into the model of the closest living NPC within 35m", ActionId::CharSwapPossessNearest, "Possess")));
        v.push_back(markNew(makeAct("Clone Yourself", "Spawns a copy of your current character model beside you", ActionId::CharSwapCloneSelf, "Clone")));
        v.push_back(markNew(makeTog("Auto-Scan Voicelines on Swap", "Automatically scans which voicelines work right after every swap", &s.charSwapAutoScanVoices)));
        v.push_back(markNew(makeAct("Scan Player Voicelines", "Paced crash-safe scan of all ambient speech lines on your current character", ActionId::CharSwapScanPlayerVoices, "Scan")));
        v.push_back(markNew(makeInf("Voice Scan Status", "Live progress / result of the player voice scanner", [](const HudSnapshot& h) {
            return std::string(h.playerVoiceScanStatus[0] ? h.playerVoiceScanStatus : "Not scanned");
        })));
        v.push_back(markNew(makeDynCyc("Verified Player Voicelines", "Only the lines that actually play on your current character", &s.charSwapVoiceIdx, &features::charswap_econ::g_playerVoiceLabels)));
        v.push_back(markNew(makeAct("Speak Selected Voiceline", "Plays the selected verified voiceline on your character", ActionId::CharSwapSpeakScannedVoice, "Speak")));

        v.push_back(markNew(makeSec("ECONOMY & REAL CASH (WALLET / BANK / POCKET)")));
        v.push_back(markNew(makeInf("Live Currency Balances", "Real-time direct engine currency balances (Wallet / Bank / Pocket)", [](const HudSnapshot& h) {
            return std::string(h.v2CashReadout);
        })));
        v.push_back(markNew(makeCyc("Target Currency Slot", "Select Wallet, Bank Account, or Pocket Cash", &s.v2CashSlotIdx, features::inventory_armory::cashSlotLabels())));
        v.push_back(markNew(makeAct("Direct Cash: +$10,000", "Deposits +$10,000 via direct RAGE inventory currency transaction", ActionId::V2CashAdd10k, "+$10K")));
        v.push_back(markNew(makeAct("Direct Cash: +$100,000", "Deposits +$100,000 via direct RAGE inventory currency transaction", ActionId::V2CashAdd100k, "+$100K")));
        v.push_back(markNew(makeAct("Direct Cash: +$1,000,000", "Deposits +$1,000,000 via direct RAGE inventory currency transaction", ActionId::V2CashAdd1m, "+$1M")));
        v.push_back(markNew(makeAct("Direct Cash: +$10,000,000", "Deposits +$10,000,000 via direct RAGE inventory currency transaction", ActionId::V2CashAdd10m, "+$10M")));
        v.push_back(markNew(makeTog("Rich NPC Cash Drops (35m)", "Sets nearby NPC pocket cash so dropped loot gives huge stacks", &s.richNpcDrops)));
        v.push_back(markNew(makeSldI("NPC Drop Cash Amount", "Pocket cash assigned to nearby NPCs when Rich Drops is ON", &s.npcDropCashAmount, 1000, 250000, 5000, "$%d")));

        v.push_back(markNew(makeSec("SKILLS, UNLOCKS & MINIGAMES")));
        v.push_back(markNew(makeAct("Max All Player Skills & Stats", "Maxes HP (500), stamina, all 25 attributes, focus & 6-slot armour", ActionId::MaxAllPlayerSkills, "Max All")));
        v.push_back(markNew(makeAct("Unlock All 21 Weapon Kits & Ammo", "Equips all 21 loadout collections & refills all 33 ammo types", ActionId::UnlockAllWeaponsAndAmmo, "Unlock")));
        v.push_back(markNew(makeAct("Unlock All 155 Progression Awards", "Applies award progression defs, skills & station unlocks", ActionId::UnlockAllProgressionAwards, "Unlock")));
        v.push_back(markNew(makeTog("Instant Hold Prompts & QTE Assist", "Auto-completes hold-interact & QTE mash prompts while holding E/F/Space", &s.instantHoldPrompts)));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 2: TELEPORT ----
    {
        MenuTab tab{ "Teleport", "Teleport", nullptr, NOD_ICON_WAYPOINT, {} };
        auto& v = tab.items;
        v.push_back(makeSec("QUICK TELEPORT & SAVED SLOTS"));
        v.push_back(markNew(makeInf("You Are Here", "The area you are in right now, from the game's own map outlines", [](const HudSnapshot& h) {
            static float lastX = 1.0e9f, lastY = 1.0e9f;
            static char where[96] = "";
            if (std::fabs(h.px - lastX) + std::fabs(h.py - lastY) > 2.0f) {   // only after moving a bit
                lastX = h.px;
                lastY = h.py;
                data::describeMapPosition(h.px, h.py, where, sizeof(where));
            }
            return std::string(where);
        })));
        v.push_back(makeAct("Teleport to Map Waypoint", "Ground-snapped warp to MAP::GET_WAYPOINT_COORDS", ActionId::TpWaypoint, "Warp"));
        v.push_back(makeSldF("Forward Distance", "Meters jumped by Teleport Forward", &s.tpForwardDist, 2.0f, 100.0f, 2.0f, "%.0f m"));
        v.push_back(makeAct("Teleport Forward", "Jumps ahead along gameplay camera forward vector", ActionId::TpForward, "Warp"));
        v.push_back(makeAct("Teleport Up (+50 m)", "Lifts player or vehicle +50m vertically", ActionId::TpUp50m, "Lift"));
        v.push_back(makeAct("Nudge Up (+3 m)", "Small upward step through floors/ceilings", ActionId::TpNudgeUp3m, "+3m"));
        v.push_back(makeAct("Nudge Down (-3 m)", "Small downward step below surfaces", ActionId::TpNudgeDown3m, "-3m"));
        v.push_back(makeAct("Teleport Into Nearest Vehicle", "Warps into driver/free seat of nearest vehicle", ActionId::TpNearestVeh, "Warp"));
        v.push_back(makeAct("Teleport to Nearest NPC", "Warps beside closest NPC in world pool", ActionId::TpNearestNpc, "Warp"));
        v.push_back(makeAct("Teleport Next to Last Vehicle", "Warps beside VEHICLE::GET_LAST_DRIVEN_VEHICLE", ActionId::TpNextToLastVeh, "Warp"));
        v.push_back(makeAct("Summon Last Vehicle Ahead", "Brings last driven vehicle 5m in front of you", ActionId::SummonLastVehAhead, "Bring"));
        v.push_back(makeCyc("Saved Position Slot", "5 bookmark slots (Slot 1 persists in ShadesMenu.ini)", &s.savedSlotIdx, {"Slot 1 (INI)","Slot 2","Slot 3","Slot 4","Slot 5"}));
        v.push_back(makeAct("Save Current Position to Slot", "Bookmarks current coordinates in selected slot", ActionId::SavePosSlot, "Save"));
        v.push_back(makeAct("Return to Saved Slot", "Warps back to saved coordinates in slot", ActionId::LoadPosSlot, "Load"));

        v.push_back(markNew(makeSec("MAP PINS & ON-SCREEN MARKERS")));
        v.push_back(markNew(makeDynCyc("Pin Slot", "Pick one of 8 pins. Each shows the area it was dropped in; pins are saved between sessions", &s.rxPinIdx, &features::rage_extras::g_pinSlotLabels)));
        v.push_back(markNew(makeAct("Drop Pin Here", "Saves where you are standing into the selected pin", ActionId::RxPinDropHere, "Drop")));
        v.push_back(markNew(makeAct("Pin Current Waypoint", "Saves your map waypoint into the selected pin", ActionId::RxPinFromWaypoint, "Pin")));
        v.push_back(markNew(makeAct("Set GPS Route to Pin", "Puts a GPS route to the selected pin on your map and minimap", ActionId::RxPinRoute, "Route")));
        v.push_back(markNew(makeAct("Teleport to Pin", "Warps you (or your vehicle) to the selected pin", ActionId::RxPinTeleport, "Warp")));
        v.push_back(markNew(makeAct("Remove Selected Pin", "Empties the selected pin slot", ActionId::RxPinClear, "Remove")));
        v.push_back(markNew(makeAct("Remove All Pins", "Empties all 8 pins. Press twice to confirm", ActionId::RxPinClearAll, "Clear")));
        v.push_back(markNew(makeTog("Show Pins On Screen", "Draws a marker with the name and distance of each pin in the world, through walls", &s.rxPinBeacons)));
        v.push_back(markNew(makeInf("Selected Pin", "Where the selected pin is and how far away it is", [](const HudSnapshot& h) {
            return std::string(h.rxPinInfo);
        })));

        v.push_back(markNew(makeSec("CURATED LOCATIONS (152)")));
        v.push_back(markNew(makeDynCyc("Location Category (11 Groups)", "Filter curated landmarks, safehouses, airports, islands & interiors", &s.v2LocCatIdx, &features::world_missions::g_locCatLabels)));
        v.push_back(markNew(makeDynCyc("Curated Location (152 — Searchable!)", "Press Enter / A to search all 152 verified GTA VI coordinates", &s.v2LocIdx, &features::world_missions::g_locLabels)));
        v.push_back(markNew(makeAct("Warp to Curated Location", "Streams collision and warps you or your vehicle cleanly", ActionId::V2WarpCatalogLoc, "Warp")));
        v.push_back(markNew(makeAct("Set GPS Waypoint to Location", "Places a live map GPS route to the selected location", ActionId::V2GpsCatalogLoc, "Route")));

        v.push_back(markNew(makeSec("MLO INTERIORS (1,357) & WORLD LOCATIONS (879)")));
        v.push_back(markNew(makeDynCyc("MLO Interior (1,357 — Searchable!)", "All 1,357 positioned GTA VI interiors (unique & instanced) — press Enter/A to search", &s.metaInteriorIdx, &features::meta_tuning::g_interiorLabels)));
        v.push_back(markNew(makeAct("Warp Into Selected MLO Interior", "Streams scene & warps directly inside the chosen MLO interior", ActionId::MetaTpInteriorMlo, "Warp MLO")));
        v.push_back(markNew(makeDynCyc("World Region / Street (879 — Searchable!)", "All 879 positioned Leonida regions, districts, streets & waters", &s.metaWorldLocIdx, &features::meta_tuning::g_worldLocLabels)));
        v.push_back(markNew(makeAct("Warp to World Region / Street", "Ground-snapped warp to the selected Leonida region or street", ActionId::MetaTpWorldLocation, "Warp Loc")));

        v.push_back(markNew(makeSec("MINIGAMES, ARCADES & ACTIVITIES")));
        v.push_back(markNew(makeCyc("Minigame / Activity (36)", "Hidden 3D Zombie Arena, Street Trash 3, Rusty Anchor, mini-golf, golf, gyms, ranges, raceways, clubs, casino, mod shops...", &s.minigameLocIdx, minigameLabels)));
        v.push_back(markNew(makeAct("Teleport to Minigame / Activity", "Ground-snapped warp to the selected minigame or activity", ActionId::TeleportMinigame, "Warp")));
        v.push_back(markNew(makeCyc("All Leonida Places (1,535 — Searchable!)", "Every categorized GTA VI place from LeonidaLoader (48 categories — press Enter/A to search)", &s.ps5PlaceIdx, ps5PlaceLabels)));
        v.push_back(markNew(makeAct("Teleport to Selected Place (1,535)", "Ground-snapped warp to the chosen LeonidaLoader place", ActionId::TeleportPs5Place, "Warp")));
        v.push_back(markNew(makeCyc("Secrets & Easter Eggs (566 — Searchable!)", "Every collectible, secret & Easter Egg from LeonidaLoader (26 categories — press Enter/A to search)", &s.ps5SecretIdx, ps5SecretLabels)));
        v.push_back(markNew(makeAct("Teleport to Selected Secret (566)", "Ground-snapped warp to the chosen secret or collectible", ActionId::TeleportPs5Secret, "Warp")));

        v.push_back(makeSec("KEYPAD & SAFE CODES (21 LOCATIONS)"));
        v.push_back(makeTog("Proximity Code HUD (Within 25 m)", "Auto-displays keypad/safe code when within 25m", &s.keypadProximityHud));
        v.push_back(makeCyc("Keypad / Safe Location", "Real Leonida keypad & safe codes", &s.keypadIdx, keypadLabels));
        v.push_back(makeAct("Warp to Selected Keypad / Safe", "Fast-travels directly to chosen keypad", ActionId::TpKeypad, "Warp"));

        v.push_back(makeSec("NOCLIP, MAP & LIVE COORDS"));
        v.push_back(makeTog("Pure-Native Noclip (Free Fly)", "Camera-directed free fly (WASD/Stick + Space/Shift)", &s.noclip));
        v.push_back(makeSldF("Noclip Speed", "Base fly speed in m/s (3x with Sprint)", &s.noclipSpeed, 5.0f, 120.0f, 5.0f, "%.0f m/s"));
        v.push_back(makeTog("Smart Noclip Ground Snap", "Snaps cleanly to ground when disabling noclip", &s.noclipGroundSnap));
        v.push_back(makeTog("Freeze Position (Player / Vehicle)", "ENTITY::FREEZE_ENTITY_POSITION", &s.freezePos));
        v.push_back(makeTog("Zero Player Gravity", "PED::SET_PED_GRAVITY(false)", &s.zeroPlayerGravity));
        v.push_back(makeAct("Reveal Entire Map (Fog-of-War)", "MAP::SET_MINIMAP_FOW_REVEAL_COORDINATE grid sweep", ActionId::RevealMapFow, "Reveal"));
        v.push_back(makeAct("Reset Map Fog-of-War", "MAP::RESET_MINIMAP_FOW", ActionId::ResetMapFow, "Reset"));
        v.push_back(makeTog("Lock Current Interior Room", "INTERIOR::RETAIN_ENTITY_IN_INTERIOR", &s.lockInteriorRoom));
        v.push_back(makeAct("Clear GPS Waypoint", "MAP::SET_WAYPOINT_OFF", ActionId::ClearGpsWaypoint, "Clear"));
        v.push_back(makeAct("Snap to Nearest Roadside Curb", "WORLD::GET_POSITION_BY_SIDE_OF_ROAD", ActionId::SnapNearestCurb, "Curb"));
        v.push_back(makeAct("Reset Pause Map Focus", "MAP::_CLEAR_PAUSEMAP_COORDS", ActionId::ResetPauseMapFocus, "Reset"));
        v.push_back(makeTog("Pause Map Zoom Lock", "MAP::_SET_PAUSEMAP_ZOOM_LOCK", &s.pauseMapZoomLock));
        v.push_back(makeInf("Coordinates", "Live player X, Y, Z", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "%.1f, %.1f, %.1f", h.px, h.py, h.pz); return std::string(b);
        }));
        v.push_back(makeInf("Heading / Speed", "Live heading and speed", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "%.1f deg | %.1f m/s", h.headingDeg, h.speedMps); return std::string(b);
        }));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 3: WEAPONS ----
    {
        MenuTab tab{ "Weapons", "Weapons", nullptr, NOD_ICON_GUN, {} };
        auto& v = tab.items;
        v.push_back(markNew(makeSec("DIRECT ARMORY (142 WEAPONS) & INVENTORY ITEMS")));
        v.push_back(markNew(makeDynCyc("Catalog Weapon (142 — Searchable!)", "All 142 GTA VI weapons granted via Direct CWeaponInventory TX — press Enter / A to search", &s.v2WepCatalogIdx, &features::inventory_armory::g_wepCatalogLabels)));
        v.push_back(markNew(makeAct("Grant & Equip Weapon (Direct Batch TX)", "Grants weapon & ammo directly into Jason/Lucia inventory & equips immediately", ActionId::V2GiveCatalogWeapon, "Grant")));
        v.push_back(markNew(makeAct("Grant ALL 142 Weapons (Direct Batch TX)", "Grants every catalog weapon directly into your inventory with reserve ammo", ActionId::V2GiveAllCatalogWeapons, "Grant All")));
        v.push_back(markNew(makeAct("Remove All Weapons", "Clears all weapons from player ped cleanly", ActionId::V2RemoveAllWeapons, "Clear")));
        v.push_back(markNew(makeAct("Clean Weapon Wear (0% Soot/Dirt/Rust)", "Directly zeroes soot, dirt & degradation on held weapon", ActionId::V2CleanWeaponWear, "Clean")));
        v.push_back(markNew(makeTog("Never Degrade Weapons (Auto-Clean)", "Continuously keeps held weapon factory-clean (0% wear & soot)", &s.v2WeaponNeverDegrade)));
        v.push_back(markNew(makeDynCyc("Held Weapon Attachment (1,353 Auto-Matched)", "Auto-filters compatible GTA VI barrels, suppressors, optics, mags, stocks & grips for your held gun", &s.v2WepCompIdx, &features::inventory_armory::g_wepCompLabels)));
        v.push_back(markNew(makeAct("Attach Component to Held Weapon", "Installs selected GTA VI component directly onto held weapon", ActionId::V2AddWeaponComp, "Attach")));
        v.push_back(markNew(makeAct("Remove Component from Held Weapon", "Detaches selected component from held weapon", ActionId::V2RemoveWeaponComp, "Remove")));
        v.push_back(markNew(makeDynCyc("Consumable Category (15 Groups)", "Filter all 241 food, drinks, meds, tools, armor & loot items", &s.v2InvCatIdx, &features::inventory_armory::g_invCatLabels)));
        v.push_back(markNew(makeDynCyc("Inventory Item (241 — Searchable!)", "Press Enter / A to search all 241 GTA VI inventory items", &s.v2InvItemIdx, &features::inventory_armory::g_invItemLabels)));
        v.push_back(markNew(makeSldI("Grant Quantity", "Stack count granted by Batch Transaction (1 - 99)", &s.v2InvQty, 1, 99, 1, "x%d")));
        v.push_back(markNew(makeAct("Grant Inventory Item (Batch TX)", "Adds selected item directly into protagonist inventory", ActionId::V2GrantInventoryItem, "Grant")));
        v.push_back(markNew(makeAct("Grant ALL Items in Category", "Grants every item in the selected category via Batch Transaction", ActionId::V2GrantCategoryItems, "Grant Cat")));

        v.push_back(markNew(makeSec("LIVE WEAPON BALLISTICS STUDIO (META TUNER)")));
        v.push_back(markNew(makeInf("Live CWeapon Probe", "Direct held weapon pointer & active ballistics telemetry", [](const HudSnapshot& h) {
            return std::string(h.metaWepReadout);
        })));
        v.push_back(markNew(makeTog("Enable Live Ballistics Studio", "Activates live damage, fire rate, knockback, recoil & projectile tuning", &s.metaWepLiveEnabled)));
        v.push_back(markNew(makeSldF("Live Damage Scale", "Weapon damage multiplier (0.1x - 20.0x)", &s.metaWepDamageMult, 0.1f, 20.0f, 0.5f, "%.1fx")));
        v.push_back(markNew(makeSldF("Live Fire Rate Scale", "Projectile cadence multiplier (1.0x - 8.0x)", &s.metaWepFireRateMult, 1.0f, 8.0f, 0.5f, "%.1fx")));
        v.push_back(markNew(makeSldF("Live Accuracy Spread Floor", "0.0 = laser pinpoint, 1.0 = stock", &s.metaWepSpreadFloor, 0.0f, 2.0f, 0.1f, "%.1fx")));
        v.push_back(markNew(makeTog("Zero Recoil Camera Lock", "Cancels gameplay recoil camera shake continuously", &s.metaWepNoRecoil)));
        v.push_back(markNew(makeSldF("Hit Knockback Impulse", "Launches aimed targets on shot (0 - 60 m/s)", &s.metaWepKnockback, 0.0f, 60.0f, 2.0f, "%.0f m/s")));
        v.push_back(markNew(makeCyc("Projectile Impact Override", "Override rounds with explosive, fire, railgun, water jet, flare or shockwave", &s.metaWepProjModeIdx, features::meta_tuning::wepProjModeLabels())));
        v.push_back(markNew(makeAct("Apply Ballistics Now", "Applies current ballistics tuning immediately", ActionId::MetaWeaponApply, "Apply")));
        v.push_back(markNew(makeAct("Reset Ballistics to Stock", "Restores exact vanilla weapon ballistics", ActionId::MetaWeaponResetStock, "Stock")));
        v.push_back(markNew(makeAct("Preset: Laser Beam (Zero Recoil)", "2.5x dmg, zero spread & zero recoil", ActionId::MetaWeaponPresetLaser, "Laser")));
        v.push_back(markNew(makeAct("Preset: Explosive Minigun", "6x fire rate + explosive rounds + knockback", ActionId::MetaWeaponPresetMinigun, "Minigun")));
        v.push_back(markNew(makeAct("Preset: Railgun Sniper", "15x dmg + heavy railgun blast + 40 m/s push", ActionId::MetaWeaponPresetRailgun, "Railgun")));
        v.push_back(markNew(makeAct("Preset: Kinetic Knockback Cannon", "Non-lethal 55 m/s shockwave launcher", ActionId::MetaWeaponPresetKnockback, "Cannon")));
        v.push_back(markNew(makeSldI("Weapon JSON Preset Slot (1-10)", "Save/load slot in scripts\\ShadesPresets\\weapon_N.json", &s.metaWepPresetSlot, 1, 10, 1, "Slot %d")));
        v.push_back(markNew(makeAct("Save Weapon Tuning JSON", "Writes current ballistics config to JSON preset", ActionId::MetaWeaponSaveJson, "Save JSON")));
        v.push_back(markNew(makeAct("Load Weapon Tuning JSON", "Loads saved weapon tuning preset from JSON", ActionId::MetaWeaponLoadJson, "Load JSON")));

        v.push_back(makeSec("LOADOUTS, AMMO & EXPLOSIONS"));
        v.push_back(makeCyc("Tactical Loadout Kit (21 Kits)", "All 21 verified weapon collections via GIVE_WEAPON_COLLECTION_TO_PED", &s.loadoutKitIdx, loadoutLabels));
        v.push_back(makeAct("Equip Selected Loadout", "Gives all weapons in chosen tactical loadout kit", ActionId::EquipSelectedLoadout, "Give"));
        v.push_back(makeTog("No Reload (Bottomless Clip)", "Direct CWeaponInventory infinite clip + native sync", &s.noReload));
        v.push_back(makeTog("Infinite All Ammo & Throwables", "Direct CWeaponInventory infinite reserve ammo + native sync", &s.infAllAmmo));
        v.push_back(makeSldF("Pinpoint Accuracy Floor", "PLAYER::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER", &s.accuracyFloor, 0.0f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeTog("One-Tap Headshots (10x)", "10x headshot multiplier on nearby hostile peds", &s.oneTapHeadshots));
        v.push_back(makeTog("Auto-Headshot Lock-On Offset", "ENTITY::_SET_ENTITY_LOCKON_POINT_OFFSET upward", &s.headshotLockOffset));
        v.push_back(makeTog("Target Lock Through Cover", "ENTITY::SET_ENTITY_CAN_BE_TARGETED_WITHOUT_LOS", &s.targetLockThruCover));
        v.push_back(makeTog("Weapon Flashlight Always On", "WEAPON::SET_CUTSCENES_WEAPON_FLASHLIGHT_ON_THIS_FRAME", &s.flashlightAlwaysOn));
        v.push_back(makeTog("Enemy Guns Fire Blanks Aura", "WEAPON::SET_PED_CHANCE_OF_FIRING_BLANKS(1.0f)", &s.enemyBlanksAura));
        v.push_back(makeTog("Active Trophy System (Anti-Rocket)", "WEAPON::REMOVE_ALL_PROJECTILES_OF_TYPE", &s.trophySystem));
        v.push_back(makeTog("Return-to-Sender Projectile Shield", "Detonates & deflects incoming rockets/grenades back at attackers", &s.returnToSenderShield));
        v.push_back(makeTog("Hide Held Weapon", "WEAPON::SET_PED_CURRENT_WEAPON_VISIBLE(false)", &s.hideHeldWeapon));
        v.push_back(makeAct("Refill Active Weapon & Clip", "Instant direct clip refill + full reserve ammo on held weapon", ActionId::RefillActiveAmmo, "Fill"));
        v.push_back(makeAct("Refill All 33 Ammo & Throwables", "WEAPON::SET_PED_AMMO_BY_TYPE across all 33 verified ammo hashes", ActionId::RefillAll33Ammo, "Max"));
        v.push_back(makeAct("Empty Nearby Enemies Ammo", "WEAPON::REMOVE_ALL_PED_AMMO on nearby NPCs", ActionId::EmptyNearbyEnemyAmmo, "Strip"));
        v.push_back(makeAct("Drop Held Weapon", "WEAPON::MAKE_PED_DROP_WEAPON", ActionId::DropHeldWeapon, "Drop"));
        v.push_back(makeCyc("Special Gun Explosion Style (28)", "Explosion style used by Custom Explosion Special Gun & Trigger Ahead", &s.explosionTypeIdx, explosionLabels));
        v.push_back(makeAct("Trigger Explosion Ahead", "Raycasts from camera and invokes WORLD::ADD_EXPLOSION", ActionId::TriggerExplosionAhead, "Fire"));
        v.push_back(markNew(makeDynCyc("Explosion Tag Lab (68 GTA VI Tags)", "All 68 GTA VI explosion definitions with radius & force metadata", &s.metaExpTagIdx, &features::meta_tuning::g_explosionLabels)));
        v.push_back(markNew(makeSldF("Explosion Damage Scale", "Blast scale multiplier (0.2x - 5.0x)", &s.metaExpRadiusScale, 0.2f, 5.0f, 0.2f, "%.1fx")));
        v.push_back(markNew(makeSldF("Explosion Camera Shake", "Blast camera shake intensity (0.0 - 3.0)", &s.metaExpCamShake, 0.0f, 3.0f, 0.1f, "%.1f")));
        v.push_back(markNew(makeAct("Fire Selected Explosion Tag Ahead", "Detonates chosen GTA VI explosion tag 22m ahead of camera", ActionId::MetaExplodeAheadTag, "Detonate")));

        v.push_back(makeSec("SPECIAL GUNS & TELEKINESIS"));
        v.push_back(makeCyc("Active Special Gun Mode (21)", "All 21 NodMenu impact guns triggered when shooting", &s.specialGunIdx, kSpecialGunNames));
        v.push_back(makeCyc("Custom-VFX Blast Style (6)", "VFX style for Custom-VFX Blast Gun via ADD_EXPLOSION_WITH_USER_VFX", &s.customVfxBlastIdx, customVfxLabels));
        v.push_back(makeTog("Gravity Gun (Aim Lift / Fire Hurl)", "Free-aim levitates entity; shooting launches it forward", &s.gravityGun));
        v.push_back(markNew(makeTog("Black Hole Gun (Hold Aim / Fire)", "Shooting opens a singularity that sucks nearby peds, cars & props into the impact point", &s.blackHoleGun)));
        v.push_back(markNew(makeTog("Shoot Vehicles Gun", "Every shot launches a random vehicle out of your barrel", &s.shootVehiclesGun)));
        v.push_back(makeTog("ADS Bullet-Time (0.3x Slow-Mo)", "WORLD::SET_TIME_SCALE(0.3f) while free-aiming", &s.adsBulletTime));
        v.push_back(makeSldF("Bullet Impact VFX Scale", "GRAPHICS::SET_PARTICLE_FX_BULLET_IMPACT_SCALE", &s.bulletImpactVfxScale, 0.0f, 3.0f, 0.2f, "%.1fx"));
        v.push_back(makeTog("Enemies Always Drop Weapons", "WEAPON::SET_PED_DROPS_WEAPONS_WHEN_DEAD", &s.enemiesDropWeapons));
        v.push_back(makeTog("Auto-Extinguish Fire Sanctuary", "WORLD::STOP_FIRE_IN_RANGE(10m) every tick", &s.autoExtinguishFire));
        v.push_back(makeAct("Mass Disarm Nearby Hostiles", "WEAPON::MAKE_PED_DROP_WEAPON on nearby peds", ActionId::MassDisarmHostiles, "Disarm"));

        v.push_back(makeSec("AIM ASSIST & CROSSHAIR"));
        v.push_back(makeTog("Pure-Native Aim Assist (ADS)", "CAMERA::REQUEST_CAM_AIM toward best target in FOV cone", &s.aimAssistAds));
        v.push_back(makeCyc("Aim Target Zone", "Head or Chest world offset", &s.aimTargetZoneIdx, {"Head","Chest"}));
        v.push_back(makeCyc("Aim Target Priority", "Target ranking metric", &s.aimPriorityIdx, {"Crosshair","Nearest","Lowest HP"}));
        v.push_back(makeTog("Ignore Allies & Bodyguards", "Skips friendly/group peds", &s.aimIgnoreAllies));
        v.push_back(makeTog("Line-of-Sight Check", "Verifies target visibility via SHAPETEST before engaging aim assist", &s.aimLosCheck));
        v.push_back(makeCyc("Game Targeting Mode", "PLAYER::SET_PLAYER_TARGETING_MODE", &s.gameTargetingModeIdx, {"Assisted (Full)","Assisted (Partial)","Free Aim (Assisted)","Free Aim"}));
        v.push_back(makeSldF("Aim FOV", "Angular cone around screen center", &s.aimFovDeg, 2.0f, 45.0f, 1.0f, "%.0f deg"));
        v.push_back(makeSldF("Aim Smoothness", "Blend rate passed to REQUEST_CAM_AIM", &s.aimSmoothness, 0.05f, 1.0f, 0.05f, "%.2f"));
        v.push_back(makeSldF("Aim Max Distance", "Max target lock distance in meters", &s.aimMaxDist, 20.0f, 300.0f, 10.0f, "%.0f m"));
        v.push_back(makeTog("Show Aim FOV Circle", "Draws DX12 FOV cone ring on screen center", &s.showAimFovCircle));
        v.push_back(makeTog("Show Center Crosshair", "Draws clean tactical crosshair on screen center", &s.showCenterCrosshair));
        v.push_back(markNew(makeTog("Keep Gun Raised Near Walls", "Stops your character lowering the weapon when standing close to walls or objects", &s.rxNoWeaponBlock)));
        v.push_back(markNew(makeTog("Shoot Underwater", "Lets you use your weapons while swimming underwater", &s.rxUnderwaterGuns)));

        v.push_back(markNew(makeSec("ADVANCED COMBAT & BALLISTICS")));
        v.push_back(markNew(makeTog("One-Hit Kill Mode", "Multiplies active weapon damage (10x) for instant takedowns", &s.wpnOneHitKill)));
        v.push_back(markNew(makeTog("Non-Lethal Takedown Mode", "Reduces weapon damage (0.05x) to knock down without killing", &s.wpnNonLethal)));
        v.push_back(markNew(makeTog("Triggerbot (Auto-Fire on Target)", "Automatically fires when your crosshair locks onto a live ped", &s.wpnTriggerbot)));
        v.push_back(markNew(makeTog("DX12 Hitmarker Flash", "Renders crisp tactical X hitmarker flash when landing shots", &s.wpnHitmarkers)));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 4: VEHICLES ----
    {
        MenuTab tab{ "Vehicles", "Vehicles", nullptr, NOD_ICON_CAR, {} };
        auto& v = tab.items;
        v.push_back(makeSec("PROTECTION, SHADERS & REPAIR"));
        v.push_back(makeTog("Vehicle Invincible", "Invincible body, engine, axles, lights & tyres", &s.vehInvincible));
        v.push_back(makeTog("Bulletproof Tyres Only", "VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(false)", &s.vehBulletproofTyres));
        v.push_back(makeTog("Infinite Vehicle Fuel", "VEHICLE::SET_VEHICLE_FUEL_FRACTION(1.0f)", &s.vehInfFuel));
        v.push_back(makeTog("Disable Engine & Petrol Fires", "SET_DISABLE_VEHICLE_ENGINE_FIRES + PETROL_TANK_FIRES", &s.vehNoEngineFires));
        v.push_back(makeTog("No Contact / Blast Explosion", "SET_ALLOW_VEHICLE_EXPLODES_ON_CONTACT(false)", &s.vehNoContactExplode));
        v.push_back(makeTog("Auto-Skip Vehicle Hotwire", "SET_VEHICLE_NEEDS_HOTWIRE(false) + ENGINE_ON", &s.vehAutoSkipHotwire));
        v.push_back(makeTog("Auto-Repair & Keep Clean", "Repairs damage & resets dirt continuously", &s.vehAutoRepairClean));
        v.push_back(makeTog("Auto-Flip Upright", "SET_VEHICLE_ON_GROUND_PROPERLY when upside down", &s.vehAutoFlip));
        v.push_back(makeTog("Seatbelt (No Knock-Off)", "PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(1)", &s.vehSeatbelt));
        v.push_back(makeTog("Anti-Missile Lock-On", "SET_VEHICLE_ALLOW_HOMING_MISSLE_LOCKON(false)", &s.vehAntiMissileLock));
        v.push_back(makeTog("No Engine Wear", "SET_VEHICLE_ENGINE_CAN_DEGRADE(false)", &s.vehNoEngineWear));
        v.push_back(markNew(makeTog("Engine Shield (No Leaks or Misfires)", "Every car you drive stops leaking oil and fuel and its engine never misfires", &s.rxEngineShield)));
        v.push_back(markNew(makeTog("Rigid Wheels (No Bent Rims)", "Crashes can't bend or warp the wheels of the car you drive", &s.rxRigidWheels)));
        v.push_back(markNew(makeSldF("Damage You Take in Vehicles", "How much damage reaches you while you're in a vehicle. 1 = normal, lower = tougher", &s.rxVehDefense, 0.1f, 2.0f, 0.1f, "%.1fx")));
        v.push_back(makeTog("Boat Never Sinks", "SET_BOAT_SINKS_WHEN_WRECKED(false)", &s.boatNeverSinks));
        v.push_back(makeTog("Invisible Vehicle", "ENTITY::SET_ENTITY_VISIBLE(veh, false)", &s.vehInvisible));
        v.push_back(makeTog("Ghost Vehicle (Semi-Transparent)", "ENTITY::SET_ENTITY_ALPHA(veh, 102)", &s.vehGhost));
        v.push_back(makeAct("Repair & Clean Vehicle", "SET_VEHICLE_FIXED + ENGINE_HEALTH + DIRT(0)", ActionId::RepairAndCleanVeh, "Fix"));
        v.push_back(makeAct("Deep Repair (+Trailers & Decals)", "_SET_VEHICLE_FIXED_2 + REMOVE_DECALS", ActionId::DeepRepairVeh, "Fix"));
        v.push_back(makeAct("Factory Clean Bodywork (6 Wear Mods)", "Applies all 6 factory wear-removal recipes via ADD_VEHICLE_RECIPE", ActionId::FactoryCleanBodywork, "Clean"));
        v.push_back(makeAct("Fix Tyres & Wheels", "SET_VEHICLE_WHEELS_FIXED + TYRE_FIXED(0..7)", ActionId::FixTyresAndWheels, "Fix"));
        v.push_back(makeAct("Reset Wheels & Suspension", "VEHICLE::RESET_VEHICLE_WHEELS", ActionId::ResetWheelsAndSusp, "Reset"));
        v.push_back(makeAct("Wash Vehicle & Decals", "WASH_DECALS_FROM_VEHICLE + DIRT(0) + MUD(0)", ActionId::WashVehDecals, "Wash"));
        v.push_back(makeAct("Stealth Vehicle (Clear Stolen)", "Registers the car to you and clears its stolen and wanted flags so cops stop caring about it", ActionId::StealthVehicle, "Run"));
        v.push_back(makeAct("Install Nitro / Boost Kit", "VEHICLE::ADD_VEHICLE_RECIPE Nitro Kit A & B", ActionId::InstallNitroKit, "Install"));
        v.push_back(makeAct("Install Bulletproof Windows", "VEHICLE::ADD_VEHICLE_RECIPE Bulletproof Glazing", ActionId::InstallBulletproofWindows, "Install"));
        v.push_back(makeAct("Apply Blackout Window Tint", "VEHICLE::ADD_VEHICLE_RECIPE Window Tint: Blackout", ActionId::ApplyBlackoutTint, "Tint"));
        v.push_back(markNew(makeAct("Max Upgrade & Repair Vehicle", "Repairs body/engine, installs nitro, bulletproof glass, blackout tint & clean finish", ActionId::VehMaxUpgradeAll, "Max Out")));
        v.push_back(makeAct("Cycle Official Look Preset (199 Auto)", "Auto-matches vehicle model & cycles VEHICLE::SET_VEHICLE_PRESET", ActionId::CycleOfficialLookPreset, "Cycle"));
        v.push_back(makeAct("Randomize Nearby Traffic Presets", "Applies matching Rockstar Look Presets to nearby traffic", ActionId::RandomizeNearbyTrafficPresets, "Style"));
        v.push_back(makeSldF("Dirt Level (<0 def)", "SET_VEHICLE_DIRT_LEVEL", &s.vehDirtOverride, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Mud Level (<0 def)", "SET_VEHICLE_MUD_LEVEL", &s.vehMudOverride, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Wetness Gloss (<0 def)", "_SET_VEHICLE_WET_LEVEL", &s.vehWetOverride, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Paint Wear / Rust (<0 def)", "_SET_VEHICLE_ENVEFF_WEAR_LEVEL", &s.vehWearOverride, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Vehicle Light Intensity Boost", "ENTITY::_SET_LIGHTS_INTENSITY_FOR_ENTITY", &s.vehLightIntensity, 1.0f, 10.0f, 1.0f, "%.0fx"));
        v.push_back(makeCyc("Vehicle Light RGB Color", "ENTITY::_SET_LIGHTS_COLOR_FOR_ENTITY", &s.vehLightRgbIdx, kRgbNames));

        v.push_back(makeSec("HANDLING, BOOST, STUNTS & AUTOPILOT"));
        v.push_back(makeTog("Horn Boost (Hold Horn)", "Accelerates forward while holding horn", &s.hornBoost));
        v.push_back(makeSldF("Horn Boost Speed", "Target speed in m/s for Horn Boost", &s.hornBoostSpeed, 20.0f, 160.0f, 5.0f, "%.0f m/s"));
        v.push_back(makeTog("Vehicle Rocket Cannon (Horn)", "Fires forward explosions from bumper on horn press", &s.vehRocketHorn));
        v.push_back(makeTog("Velocity Cruise Control", "Holds target cruise speed (pauses on brake)", &s.cruiseControl));
        v.push_back(makeSldF("Cruise Speed Target", "Cruise control target in km/h", &s.cruiseSpeedKmh, 20.0f, 320.0f, 10.0f, "%.0f km/h"));
        v.push_back(makeTog("Autopilot (Drive to Waypoint)", "PED::TASK_VEHICLE_DRIVE_TO_COORD", &s.autopilotWaypoint));
        v.push_back(makeTog("Chauffeur Cruise (Wander)", "PED::TASK_VEHICLE_DRIVE_WANDER", &s.chauffeurWander));
        v.push_back(makeSldF("Autopilot Speed", "Target AI driving speed in m/s", &s.autopilotSpeed, 10.0f, 90.0f, 5.0f, "%.0f m/s"));
        v.push_back(makeSldF("Engine Power Multiplier", "VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE", &s.vehPowerMult, 0.5f, 10.0f, 0.5f, "%.1fx"));
        v.push_back(makeSldF("Boost Forward Speed", "Speed applied by Boost Forward Now", &s.vehBoostForwardSpeed, 20.0f, 160.0f, 5.0f, "%.0f m/s"));
        v.push_back(makeAct("Boost Forward Now", "SET_VEHICLE_FORWARD_SPEED surge", ActionId::BoostForwardNow, "Boost"));
        v.push_back(makeAct("Vehicle Super Dash (85 m/s)", "Instant 85 m/s forward burst", ActionId::VehSuperDash, "Dash"));
        v.push_back(makeAct("Vehicle Sky Launch", "Blasts vehicle upward (+38 m/s)", ActionId::VehSkyLaunch, "Launch"));
        v.push_back(makeAct("Stunt: 360 Spin", "Horizontal angular velocity spin impulse", ActionId::VehStunt360Spin, "Spin"));
        v.push_back(makeAct("Stunt: Barrel Roll", "Longitudinal roll angular impulse", ActionId::VehStuntBarrelRoll, "Roll"));
        v.push_back(makeAct("Instant 180 U-Turn", "Flips vehicle heading 180 degrees", ActionId::VehInstant180, "Turn"));
        v.push_back(makeAct("Flip Upright Now", "SET_VEHICLE_ON_GROUND_PROPERLY", ActionId::VehFlipUpright, "Flip"));
        v.push_back(makeAct("Vehicle Hop", "Vertical upward hop (+12 m/s)", ActionId::VehHop, "Hop"));
        v.push_back(makeAct("Instant Stop", "Zeroes vehicle velocity immediately", ActionId::VehInstantStop, "Stop"));
        v.push_back(makeSldF("Speed Limiter (0 = off)", "ENTITY::SET_ENTITY_MAX_SPEED", &s.vehSpeedLimiter, 0.0f, 120.0f, 5.0f, "%.0f m/s"));
        v.push_back(markNew(makeTog("Vehicle Fly Mode (KB + Controller)", "Camera-directed 3D flight: WASD+Space/Ctrl (Shift boost) or L-Stick + Triggers (A boost)", &s.vehFlyMode)));
        v.push_back(markNew(makeSldF("Vehicle Fly Speed", "Flight cruise speed in m/s (hold Shift / A for 2.2x boost)", &s.vehFlySpeed, 10.0f, 120.0f, 5.0f, "%.0f m/s")));
        v.push_back(makeTog("Ghost Through Traffic", "Disables collision against nearby vehicles each tick", &s.ghostThroughTraffic));
        v.push_back(makeTog("Flaming Tires (Fire Trail)", "WORLD::START_WORLD_FIRE behind moving vehicle", &s.flamingTires));
        v.push_back(makeCyc("Gearbox Lock / Drift Gear", "VEHICLE::_SET_VEHICLE_GEAR_RANGE", &s.gearboxLockIdx, {"Auto (Stock)","Lock 1st","Lock 2nd","Lock 3rd","Lock 4th","Lock 5th","Lock 6th"}));
        v.push_back(makeTog("Burnout Mode", "VEHICLE::SET_VEHICLE_BURNOUT", &s.burnoutMode));
        v.push_back(makeTog("Handbrake Lock", "VEHICLE::SET_VEHICLE_HANDBRAKE", &s.handbrakeLock));
        v.push_back(makeTog("Vehicle Brake Lock", "VEHICLE::_SET_VEHICLE_BRAKE_LOCK", &s.vehBrakeLock));
        v.push_back(makeTog("Super Brake (ABS Dead-Stop)", "Instant zero-skid stop while holding brake", &s.superBrake));
        v.push_back(makeTog("Keep Boat Anchored While Driving", "VEHICLE::SET_BOAT_ANCHOR stays engaged under throttle", &s.boatKeepAnchorDriving));
        v.push_back(makeSldF("Boat Stability Scalar (<0 def)", "VEHICLE::_SET_BOAT_STABILITY_SCALAR", &s.boatStabilityScalar, -0.1f, 3.0f, 0.1f, "%.1f"));
        v.push_back(makeTog("Traffic Plow Aura (Launch Cars)", "Blasts blocking traffic out of your path", &s.trafficPlowAura));
        v.push_back(makeTog("Traffic Parts For You (Ghost Siren)", "SET_VEHICLE_ACT_AS_IF_HAS_SIREN_ON", &s.ghostSirenTrafficPart));
        v.push_back(makeTog("Prop-Smashing Ram Mode", "SET_VEHICLE_ACT_AS_IF_HIGH_SPEED_FOR_FRAG_SMASHING", &s.propSmashingRam));
        v.push_back(makeTog("Lowered Stance (Slammed)", "_SET_VEHICLE_LOWERED_SUSPENSION", &s.loweredStance));
        v.push_back(makeTog("Muscle Wheelie Mode", "SET_WHEELIE_ENABLED", &s.muscleWheelie));
        v.push_back(makeTog("Arcade Slipstream Drafting", "SET_ENABLE_VEHICLE_SLIPSTREAMING", &s.slipstreamDraft));
        v.push_back(makeTog("Doors Never Break Off", "SET_DOOR_ALLOWED_TO_BE_BROKEN_OFF(false)", &s.doorsNeverBreak));
        v.push_back(makeTog("Anti-Climb Vehicle Hull", "ENTITY::SET_CAN_CLIMB_ON_ENTITY(false)", &s.antiClimbHull));
        v.push_back(makeTog("Drive on Water", "Keeps car buoyantly above GET_WATER_HEIGHT", &s.driveOnWater));
        v.push_back(makeTog("Hydraulics Bounce", "Rhythmic upward chassis impulse", &s.hydraulicsBounce));
        v.push_back(makeSldF("Body Friction Override (<0 def)", "SET_VEHICLE_FRICTION_OVERRIDE", &s.vehFrictionOverride, -1.0f, 3.0f, 0.2f, "%.1f"));
        v.push_back(makeTog("Helicopter Flight Assist", "_SET_HELI_FLIGHT_ASSIST", &s.heliFlightAssist));
        v.push_back(makeAct("Spin Up Heli / Prop Blades", "SET_HELI_BLADES_FULL_SPEED", ActionId::SpinUpHeliBlades, "Spin"));
        v.push_back(makeAct("Toggle Aircraft Landing Gear", "CONTROL_LANDING_GEAR", ActionId::ToggleLandingGear, "Gear"));
        v.push_back(makeTog("Mute Aircraft Stall Warning", "AUDIO::ENABLE_STALL_WARNING_SOUNDS(false)", &s.muteStallWarning));
        v.push_back(makeTog("Boat Anchor Lock", "VEHICLE::SET_BOAT_ANCHOR", &s.boatAnchorLock));
        v.push_back(makeTog("Boat Ignore Shallow Probes", "VEHICLE::SET_BOAT_IGNORE_LAND_PROBES", &s.boatIgnoreShallow));
        v.push_back(makeAct("Reset Watercraft Buoyancy", "_RESET_WATERCRAFT_BUOYANCY", ActionId::ResetWatercraftBuoyancy, "Reset"));

        v.push_back(makeSec("UTILITIES, SEATS, DOORS, ELS & TOW"));
        v.push_back(makeTog("Vehicle Hood View", "CAMERA::FORCE_HOOD_VIEW", &s.vehHoodView));
        v.push_back(makeCyc("Headlights Mode", "SET_VEHICLE_LIGHTS + FULLBEAM", &s.headlightsModeIdx, {"Default","Force Off","Force On","Full High Beams"}));
        v.push_back(makeTog("Interior Cabin Light", "SET_VEHICLE_INTERIORLIGHT", &s.cabinLight));
        v.push_back(makeTog("Hazard Lights", "SET_VEHICLE_INDICATOR_LIGHTS(0 & 1)", &s.hazardLights));
        v.push_back(makeTog("Siren Active", "SET_VEHICLE_SIREN", &s.sirenActive));
        v.push_back(makeTog("Siren Without Driver", "AUDIO::SET_SIREN_WITH_NO_DRIVER", &s.sirenNoDriver));
        v.push_back(makeTog("Mute Sirens", "SET_VEHICLE_HAS_MUTED_SIRENS", &s.muteSirens));
        v.push_back(markNew(makeAct("Siren Chirp", "Gives a short police 'whoop' on the siren of the emergency vehicle you're in", ActionId::RxSirenChirp, "Whoop")));
        v.push_back(makeTog("Dancing Doors (Lowrider Wave)", "Animates all doors via SET_VEHICLE_DOOR_CONTROL", &s.dancingDoors));
        v.push_back(makeTog("Dynamic Point-Light Underglow", "GRAPHICS::DRAW_LIGHT_WITH_RANGE beneath vehicle", &s.dynamicUnderglow));
        v.push_back(makeCyc("Underglow Color", "Color or Rainbow cycle for underglow", &s.underglowColorIdx, kUnderglowNames));
        v.push_back(makeCyc("Emergency Lightbar Stage (ELS)", "_SET_VEHICLE_EMERGENCY_LIGHT_STAGE(0..5)", &s.elsLightbarStage, {"Off (0)","Stage 1","Stage 2","Stage 3","Stage 4","Stage 5"}));
        v.push_back(makeTog("Taxi Roof Sign Light", "_SET_TAXI_LIGHTS", &s.taxiRoofLight));
        v.push_back(makeTog("Hero Vehicle Force-HD", "SET_FORCE_HD_VEHICLE", &s.forceHdVehicle));
        v.push_back(makeTog("Impact Shockwave Bumper", "Blasts nearby cars on collision", &s.impactShockwaveBumper));
        v.push_back(makeTog("Untargetable & Anti-Theft", "SET_VEHICLE_CAN_BE_TARGETTED(false) + NOT_STEALABLE", &s.untargetableAntiTheft));
        v.push_back(makeTog("Auto-Unlock Cop FM Radio", "VEHICLE::SET_VEH_HAS_NORMAL_RADIO", &s.autoUnlockCopRadio));
        v.push_back(makeAct("Unlock FM Radio on This Vehicle", "VEHICLE::SET_VEH_HAS_NORMAL_RADIO(veh, true)", ActionId::UnlockCopFmRadio, "Unlock"));
        v.push_back(makeAct("Unlock & Clear Hotwire", "Unlocks all doors & clears hotwire", ActionId::UnlockClearHotwire, "Unlock"));
        v.push_back(makeAct("Start Engine", "SET_VEHICLE_ENGINE_ON(true)", ActionId::StartVehEngine, "Start"));
        v.push_back(makeAct("Stop Engine", "SET_VEHICLE_ENGINE_ON(false)", ActionId::StopVehEngine, "Stop"));
        v.push_back(makeAct("Cycle Vehicle Seat", "Moves to next free seat", ActionId::CycleVehSeat, "Swap"));
        v.push_back(makeCyc("Target Seat", "Seat index (-1 driver, 0..2 passengers)", &s.targetSeatIdx, {"Driver (-1)","Front Pass (0)","Rear Left (1)","Rear Right (2)"}));
        v.push_back(makeAct("Move Into Selected Seat", "PED::SET_PED_INTO_VEHICLE", ActionId::MoveIntoSelectedSeat, "Enter"));
        v.push_back(makeAct("Open All Doors", "SET_VEHICLE_DOOR_OPEN(0..7)", ActionId::OpenAllDoors, "Open"));
        v.push_back(makeAct("Close All Doors", "SET_VEHICLE_DOORS_SHUT", ActionId::CloseAllDoors, "Close"));
        v.push_back(makeAct("Pop All Doors Off", "SET_VEHICLE_DOOR_BROKEN(0..7)", ActionId::PopAllDoorsOff, "Pop"));
        v.push_back(makeAct("Lower Convertible Roof", "LOWER_CONVERTIBLE_ROOF", ActionId::LowerConvertibleRoof, "Lower"));
        v.push_back(makeAct("Raise Convertible Roof", "RAISE_CONVERTIBLE_ROOF", ActionId::RaiseConvertibleRoof, "Raise"));
        v.push_back(makeAct("Detach Trailer / Tow", "DETACH_VEHICLE_FROM_TRAILER", ActionId::DetachTrailer, "Detach"));
        v.push_back(makeAct("Trigger Car Alarm", "START_VEHICLE_ALARM", ActionId::TriggerCarAlarm, "Alarm"));
        v.push_back(makeAct("Burst All Tyres", "SET_VEHICLE_TYRE_BURST(0..5)", ActionId::BurstAllTyres, "Burst"));
        v.push_back(makeAct("Roll Down Windows", "ROLL_DOWN_WINDOWS", ActionId::RollDownWindows, "Down"));
        v.push_back(makeAct("Roll Up Windows", "ROLL_UP_WINDOW(0..3)", ActionId::RollUpWindows, "Up"));
        v.push_back(makeAct("Smash All Windows", "SMASH_VEHICLE_WINDOW(0..7)", ActionId::SmashAllWindows, "Smash"));
        v.push_back(makeAct("Strip All Glass Panels", "REMOVE_VEHICLE_WINDOW(0..7)", ActionId::StripAllGlass, "Strip"));
        v.push_back(makeAct("Warp Into Last Vehicle", "Warps into GET_LAST_DRIVEN_VEHICLE", ActionId::WarpIntoLastVeh, "Warp"));
        v.push_back(makeAct("Instant Vehicle Rescue (Road+Fix)", "Fixes & snaps vehicle to nearest road node", ActionId::RescueVehToRoad, "Rescue"));
        v.push_back(makeSldF("Air-Brake / Drag Mult", "SET_AIR_DRAG_MULTIPLIER_FOR_PLAYERS_VEHICLE", &s.airBrakeDragMult, 0.5f, 10.0f, 0.5f, "%.1fx"));
        v.push_back(makeSldF("Plane VTOL Nozzle Tilt (<0 def)", "SET_VEHICLE_FLIGHT_NOZZLE_POSITION", &s.vtolNozzleTilt, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Forklift Fork Height (<0 def)", "SET_FORKLIFT_FORK_HEIGHT", &s.forkliftHeight, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeAct("Deploy/Retract Cargobob Rope", "CREATE/REMOVE_PICK_UP_ROPE_FOR_CARGOBOB", ActionId::CargobobToggleRope, "Rope"));
        v.push_back(makeAct("Drop Cargobob Slung Cargo", "DETACH_ENTITY_FROM_CARGOBOB", ActionId::CargobobDropCargo, "Drop"));
        v.push_back(makeSldF("Tow Truck Arm Height (<0 def)", "_SET_VEHICLE_TOW_TRUCK_ARM_POSITION", &s.towArmHeight, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeAct("Hook Nearest Vehicle / Trailer", "_ATTACH_VEHICLE_TO_TOW_WINCH / TRAILER", ActionId::TowHookNearest, "Hook"));
        v.push_back(makeAct("Release Towed Vehicle", "DETACH_VEHICLE_FROM_ANY_TOW_TRUCK", ActionId::TowRelease, "Release"));
        v.push_back(makeCyc("Scripted Vehicle Stunt", "PED::TASK_VEHICLE_TEMP_ACTION", &s.scriptedStuntIdx, {"Burnout Launch","Hard Brake","Left J-Turn","Reverse Spin","Right J-Turn","Swinging Swerve"}));
        v.push_back(makeAct("Trigger Vehicle Stunt", "Runs selected scripted stunt for 1.8s", ActionId::TriggerScriptedStunt, "Stunt"));
        v.push_back(makeAct("Detonate Aimed Vehicle", "VEHICLE::EXPLODE_VEHICLE on free-aimed car", ActionId::DetonateAimedVeh, "Boom"));
        v.push_back(makeSldF("Train Speed (<0 def)", "SET_TRAIN_SPEED + CRUISE_SPEED", &s.trainSpeedOverride, -5.0f, 80.0f, 5.0f, "%.0f m/s"));
        v.push_back(makeTog("Train Stops at Stations", "SET_TRAIN_STOPS_FOR_STATIONS", &s.trainStopsAtStations));
        v.push_back(makeTog("Train Destruction Enabled", "SET_TRAIN_DESTRUCTION_ENABLED", &s.trainDestruction));
        v.push_back(makeAct("Train Leave Station Now", "TRAIN_LEAVE_STATION", ActionId::TrainLeaveStation, "Go"));
        v.push_back(makeAct("Blow Train Whistle", "_TRIGGER_TRAIN_WHISTLE", ActionId::BlowTrainWhistle, "Horn"));

        v.push_back(markNew(makeSec("VEHICLE CUSTOMIZER & TUNING STUDIO")));
        v.push_back(markNew(makeInf("Chopshop Status", "Current vehicle & compatible part count", [](const HudSnapshot& h) {
            return std::string(h.chopshopStatus[0] ? h.chopshopStatus : "Enter a vehicle to scan");
        })));
        v.push_back(markNew(makeAct("Scan Current Vehicle Parts", "Lists every part/accessory compatible with this exact vehicle", ActionId::ChopshopScanVehicle, "Scan")));
        v.push_back(markNew(makeDynCyc("Compatible Mods & Accessories", "Parts that fit the current vehicle (auto-scanned on entry)", &s.chopshopCompatIdx, &features::g_chopshopCompatLabels)));
        v.push_back(markNew(makeAct("Install Selected Part", "Installs the selected part on your vehicle", ActionId::ChopshopInstallCompat, "Install")));
        v.push_back(markNew(makeAct("Remove Selected Part", "Removes the selected part from your vehicle", ActionId::ChopshopRemoveCompat, "Remove")));
        v.push_back(markNew(makeAct("Install ALL Compatible Parts + Repair", "Installs every compatible part & repairs the vehicle", ActionId::ChopshopInstallAllCompat, "All")));
        v.push_back(markNew(makeDynCyc("Official Custom Builds", "Rockstar look presets — ones matching your vehicle listed first", &s.chopshopPresetIdx, &features::g_chopshopPresetLabels)));
        v.push_back(markNew(makeAct("Apply Custom Build", "Applies the selected look preset", ActionId::ChopshopApplyLookPreset, "Apply")));
        v.push_back(markNew(makeCyc("Quick Paint Swatch (20)", "Curated custom RGB paint swatches", &s.chopshopPaintSwatchIdx, paintSwatchLabels)));
        v.push_back(markNew(makeAct("Apply Paint Swatch", "Paints primary & secondary with the selected swatch", ActionId::ChopshopApplyPaintSwatch, "Paint")));
        v.push_back(markNew(makeSldI("Primary Paint Red (Direct)", "Direct CVehicle* shader primary Red (0 - 255)", &s.v2VehPriR, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Primary Paint Green (Direct)", "Direct CVehicle* shader primary Green (0 - 255)", &s.v2VehPriG, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Primary Paint Blue (Direct)", "Direct CVehicle* shader primary Blue (0 - 255)", &s.v2VehPriB, 0, 255, 5, "%d")));
        v.push_back(markNew(makeAct("Apply Direct Primary RGB", "Writes exact primary RGB directly to vehicle shader", ActionId::V2VehApplyPriRgb, "Paint")));
        v.push_back(markNew(makeSldI("Secondary Paint Red (Direct)", "Direct CVehicle* shader secondary Red (0 - 255)", &s.v2VehSecR, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Secondary Paint Green (Direct)", "Direct CVehicle* shader secondary Green (0 - 255)", &s.v2VehSecG, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Secondary Paint Blue (Direct)", "Direct CVehicle* shader secondary Blue (0 - 255)", &s.v2VehSecB, 0, 255, 5, "%d")));
        v.push_back(markNew(makeAct("Apply Direct Secondary RGB", "Writes exact secondary RGB directly to vehicle shader", ActionId::V2VehApplySecRgb, "Paint")));
        v.push_back(markNew(makeTog("30 Hz Rainbow Primary Paint", "Smooth 30 Hz HSV rainbow cycle on primary paint shader", &s.v2VehRainbowDirect)));
        v.push_back(markNew(makeTog("30 Hz Rainbow Secondary Paint", "Smooth 30 Hz HSV rainbow cycle on secondary paint shader", &s.v2VehRainbowSec)));
        v.push_back(markNew(makeSldF("Rainbow Cycle Speed", "Speed multiplier for Rainbow Paint & Neon cycles", &s.vehRainbowSpeed, 0.1f, 5.0f, 0.1f, "%.1fx")));
        v.push_back(markNew(makeTog("Neon Underglow: Left", "Enables real left chassis neon tube", &s.v2NeonLeft)));
        v.push_back(markNew(makeTog("Neon Underglow: Right", "Enables real right chassis neon tube", &s.v2NeonRight)));
        v.push_back(markNew(makeTog("Neon Underglow: Front", "Enables real front bumper neon tube", &s.v2NeonFront)));
        v.push_back(markNew(makeTog("Neon Underglow: Back", "Enables real rear bumper neon tube", &s.v2NeonBack)));
        v.push_back(markNew(makeSldI("Neon Red", "Chassis neon RGB Red (0 - 255)", &s.v2NeonR, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Neon Green", "Chassis neon RGB Green (0 - 255)", &s.v2NeonG, 0, 255, 5, "%d")));
        v.push_back(markNew(makeSldI("Neon Blue", "Chassis neon RGB Blue (0 - 255)", &s.v2NeonB, 0, 255, 5, "%d")));
        v.push_back(markNew(makeAct("Apply Neon Channels & Color", "Writes per-channel neon state & RGB directly to vehicle", ActionId::V2VehApplyNeon, "Apply")));
        v.push_back(markNew(makeTog("30 Hz Rainbow Neon Underglow", "Smooth 30 Hz HSV rainbow cycle on real neon tubes", &s.v2VehRainbowNeon)));
        v.push_back(markNew(makeSldI("Vehicle Livery Index (-1=None)", "Select vehicle livery index (-1 to 31)", &s.v2VehLiveryIdx, -1, 31, 1, "%d")));
        v.push_back(markNew(makeAct("Apply Vehicle Livery", "Applies selected livery index directly to vehicle", ActionId::V2VehApplyLivery, "Apply")));
        v.push_back(markNew(makeSldI("Vehicle Extra Slot (1-12)", "Show/hide body extra slot 1-12", &s.chopshopExtraSlot, 1, 12, 1, "#%d")));
        v.push_back(markNew(makeAct("Toggle Selected Extra", "Shows / hides the selected vehicle extra", ActionId::ChopshopToggleExtra, "Toggle")));
        v.push_back(markNew(makeAct("Refill Fuel Tanks (Direct)", "Tops up every fuel tank cell directly on CVehicle*", ActionId::V2VehRefillFuel, "Fill")));
        v.push_back(markNew(makeAct("Disable Vehicle GPS Tracker", "Clears active police/owner GPS tracker on current vehicle", ActionId::V2VehDisableTracker, "Disable")));
        v.push_back(markNew(makeTog("Auto-Disable Vehicle Trackers", "Automatically strips GPS trackers whenever entering a vehicle", &s.v2AutoDisableTracker)));
        v.push_back(markNew(makeAct("Unlock Mission-Locked Vehicle", "Unlocks mission/exclusive doors on current vehicle", ActionId::V2VehUnlockExclusive, "Unlock")));
        v.push_back(markNew(makeTog("Auto-Unlock Mission Vehicles", "Automatically unlocks mission-exclusive vehicles on entry", &s.v2AutoUnlockExclusive)));
        v.push_back(markNew(makeCyc("Mod Category to Remove (34)", "Choose any of 34 vehicle mod slots to strip cleanly", &s.v2VehModCatIdx, features::vehicle_customs_v2::modCategoryLabels())));
        v.push_back(markNew(makeAct("Remove Selected Mod Category", "Removes the selected mod category directly from vehicle", ActionId::V2VehRemoveModCat, "Remove")));

        v.push_back(markNew(makeSec("LIVE VEHICLE HANDLING STUDIO (CHandlingData)")));
        v.push_back(markNew(makeInf("Live CHandlingData RAM", "Disassembly-verified direct physComp + transComp + handlingData values", [](const HudSnapshot& h) {
            return std::string(h.metaVehReadout);
        })));
        v.push_back(markNew(makeTog("Enable Live Handling Studio", "Writes verified CHandlingData RAM + physics tuning with auto stock snapshot", &s.metaVehLiveEnabled)));
        v.push_back(markNew(makeSldF("Current Vehicle Scale (Native)", "Resizes your current vehicle live via fwEntity::SetMatrix (+0x5C/+0x6C)", &s.liveVehScale, 0.25f, 4.00f, 0.05f, "%.2fx")));
        v.push_back(markNew(makeSldF("Live Grip Multiplier (+0x444)", "Direct physComp grip (0.2x drift ice -> 5.0x F1 glue)", &s.metaVehGripMult, 0.2f, 5.0f, 0.1f, "%.2fx")));
        v.push_back(markNew(makeSldF("Live Top Speed Mod (+0x460)", "Direct physComp top speed modifier (0.2x - 5.0x)", &s.metaVehTopSpeedMod, 0.2f, 5.0f, 0.1f, "%.2fx")));
        v.push_back(markNew(makeSldF("Live Transmission Speed (+0x8C)", "Direct transmission speed multiplier (0.2x - 4.0x)", &s.metaVehTransSpeed, 0.2f, 4.0f, 0.1f, "%.2fx")));
        v.push_back(markNew(makeSldF("Flat Max Velocity (+0x9C, 0=Stock)", "Direct CHandlingData fInitialDriveMaxFlatVel override (m/s)", &s.metaVehFlatMaxVel, 0.0f, 220.0f, 5.0f, "%.0f m/s")));
        v.push_back(markNew(makeSldF("True Vehicle Gravity (m/s^2)", "Direct set_veh_gravity (0=Zero-G, 1.6=Moon, 9.8=Earth, 22=F1)", &s.metaVehGravity, -15.0f, 30.0f, 0.5f, "%.1f")));
        v.push_back(markNew(makeSldF("Longitudinal Accel Boost", "Extra forward drive thrust while holding throttle (0 - 40)", &s.metaVehAccelBoost, 0.0f, 40.0f, 1.0f, "+%.0f")));
        v.push_back(markNew(makeSldF("Brake Force Multiplier", "High-bite carbon ceramic braking boost (1.0x - 5.0x)", &s.metaVehBrakeBoost, 1.0f, 5.0f, 0.2f, "%.1fx")));
        v.push_back(markNew(makeSldF("Aero Speed Downforce", "Speed-scaled vertical downforce gluing tires to asphalt", &s.metaVehDownforce, 0.0f, 30.0f, 1.0f, "%.0f")));
        v.push_back(markNew(makeSldF("Rear Drift Slip Assist", "Controlled lateral rear slip when steering at speed", &s.metaVehDriftSlip, 0.0f, 3.0f, 0.1f, "%.1fx")));
        v.push_back(markNew(makeAct("Apply Handling to Vehicle Now", "Immediately writes all CHandlingData sliders to current vehicle", ActionId::MetaHandlingApply, "Apply")));
        v.push_back(markNew(makeAct("Reset Vehicle Handling to Stock", "Restores exact snapshotted vanilla RAM bytes & gravity", ActionId::MetaHandlingResetStock, "Stock")));
        v.push_back(markNew(makeAct("Handling Preset: Street Drift", "0.42x grip + rear slip assist + throttle kick", ActionId::MetaHandlingPresetDrift, "Drift")));
        v.push_back(markNew(makeAct("Handling Preset: F1 Aero Downforce", "3.2x grip + 16.5 gravity + 22 downforce + instant brakes", ActionId::MetaHandlingPresetF1, "F1 Aero")));
        v.push_back(markNew(makeAct("Handling Preset: Hypercar 400 MPH", "3.8x top speed + 180 m/s flat vel + 28 accel boost", ActionId::MetaHandlingPresetHyper, "400 MPH")));
        v.push_back(markNew(makeAct("Handling Preset: Moon Buggy", "1.62 m/s^2 lunar gravity for massive low-G jumps", ActionId::MetaHandlingPresetMoon, "Moon")));
        v.push_back(markNew(makeAct("Handling Preset: Zero-G Hover", "0.0 gravity float & mid-air cruise", ActionId::MetaHandlingPresetZeroG, "Zero-G")));
        v.push_back(markNew(makeAct("Handling Preset: Heavy Tank", "3.5x grip + 22 gravity + invincible armor", ActionId::MetaHandlingPresetTank, "Tank")));
        v.push_back(markNew(makeSldI("Handling JSON Preset Slot (1-10)", "Save/load slot in scripts\\ShadesPresets\\handling_N.json", &s.metaVehPresetSlot, 1, 10, 1, "Slot %d")));
        v.push_back(markNew(makeAct("Save Handling Preset JSON", "Exports current handling build to shareable JSON", ActionId::MetaHandlingSaveJson, "Save JSON")));
        v.push_back(markNew(makeAct("Load Handling Preset JSON", "Imports saved handling preset JSON & enables live tuning", ActionId::MetaHandlingLoadJson, "Load JSON")));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 5: WORLD (With 6 Organized Chaos & Sandbox Subfolders!) ----
    {
        MenuTab tab{ "World", "World", nullptr, NOD_ICON_WORLD, {} };
        auto& v = tab.items;
        v.push_back(makeSec("PHYSICS & TIME"));
        v.push_back(makeAct("Calm World / Stop All Chaos", "Disables all chaos toggles, stops fires & clears wanted", ActionId::CalmWorldPanic, "Calm"));
        v.push_back(makeSldF("Game Time Scale", "WORLD::SET_TIME_SCALE", &s.worldTimeScale, 0.1f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeCyc("World Gravity", "WORLD::SET_GRAVITY_LEVEL", &s.worldGravityIdx, {"Normal","Low","Moon","Zero"}));
        v.push_back(makeSldF("AI Melee Damage Scale", "PED::SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER", &s.aiMeleeDamageScale, 0.0f, 3.0f, 0.1f, "%.1fx"));
        v.push_back(makeTog("City Far-Lights Blackout", "WORLD::SET_FAR_ARTIFICIAL_LIGHTS_DISABLED", &s.cityBlackout));
        v.push_back(makeCyc("Traffic Chaos Mode", "Nearby traffic speeders, swerve, out-of-control or eject", &s.trafficChaosIdx, {"Off","Reckless Speeders","All Cars Swerve","Out-of-Control","Pit-Crew Turbo","Eject Drivers"}));
        v.push_back(makeTog("Quicksand Traffic (2 m/s Cap)", "ENTITY::SET_ENTITY_MAX_SPEED(2.0f) on nearby traffic", &s.quicksandTraffic));
        v.push_back(makeTog("Foliage & Brush Clearer Aura", "WORLD::ADD_VEG_MODIFIER_SPHERE(18m)", &s.foliageClearerAura));
        v.push_back(makeTog("Calm City (Suppress Shocking)", "SUPPRESS_SHOCKING_EVENTS_NEXT_FRAME", &s.calmCity));
        v.push_back(makeTog("Make All Random NPCs Flee", "PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME", &s.allPedsFlee));

        v.push_back(markNew(makeSec("STORY MISSION LAUNCHER (145 MISSIONS)")));
        v.push_back(markNew(makeInf("Active Mission", "The story mission running right now, or what happened to the last one you started", [](const HudSnapshot& h) {
            return std::string(h.v2MissionStatus);
        })));
        v.push_back(markNew(makeDynCyc("Mission Chapter Filter", "Show missions from one chapter, or all of them", &s.v2MissionChapIdx, &features::world_missions::g_missionChapLabels)));
        v.push_back(markNew(makeDynCyc("Story Mission (145 — Searchable!)", "Pick a story mission. Missions the story hasn't reached yet usually close right away; the status line tells you", &s.v2MissionIdx, &features::world_missions::g_missionLabels)));
        v.push_back(markNew(makeAct("Launch Selected Mission", "Starts the mission. If another mission is running you have to press twice. A mission that crashed the game before is blocked", ActionId::V2MissionLaunch, "Launch")));
        v.push_back(markNew(makeAct("Skip Current Mission Stage", "Skips to the next checkpoint of the running mission", ActionId::V2MissionSkipStage, "Skip")));
        v.push_back(markNew(makeAct("Restart Current Mission Stage", "Retries the current checkpoint", ActionId::V2MissionRestartStage, "Stage")));
        v.push_back(markNew(makeAct("Restart Entire Mission", "Starts the running mission over from the beginning", ActionId::V2MissionRestart, "Restart")));
        v.push_back(markNew(makeAct("Quit Active Mission", "Leaves the running mission and returns to free roam", ActionId::V2MissionQuit, "Quit")));

        v.push_back(markNew(makeSec("ENCOUNTERS & SIDE CONTENT")));
        v.push_back(markNew(makeInf("Encounter Status", "What the last thing you started from this list is doing", [](const HudSnapshot& h) {
            return std::string(h.wsStatus);
        })));
        v.push_back(markNew(makeDynCyc("Encounter Type", "Random encounters, strangers, robberies, gang hideouts, drug stash tips, activities and side jobs", &s.wsCatIdx, &features::world_missions::g_wsCatLabels)));
        v.push_back(markNew(makeDynCyc("Encounter / Activity", "Pick one to start it near you. Many only work at their own place, time of day or story point; if so it closes right away and the status line says so", &s.wsIdx, &features::world_missions::g_wsLabels)));
        v.push_back(markNew(makeAct("Start Selected Encounter", "Starts the encounter or activity. Anything that crashed the game before is blocked automatically", ActionId::WorldScriptLaunch, "Start")));
        v.push_back(markNew(makeAct("Stop Started Encounter", "Stops the encounter or activity you started from this list", ActionId::WorldScriptStop, "Stop")));

        v.push_back(markNew(makeSec("MACRO SCRIPT RUNNER (.MS SCRIPTS)")));
        v.push_back(markNew(makeInf("Macro Runner Status", "Live execution status for scripts\\ShadesScripts\\*.ms", [](const HudSnapshot& h) {
            return std::string(h.v2MacroStatus);
        })));
        v.push_back(markNew(makeAct("Scan scripts\\ShadesScripts\\*.ms", "Rescans folder for custom .ms automation macro scripts", ActionId::V2MacroRescan, "Scan")));
        v.push_back(markNew(makeDynCyc("Select Macro Script (.ms)", "Choose a .ms macro script to execute step-by-step", &s.v2MacroIdx, &features::world_missions::g_macroLabels)));
        v.push_back(markNew(makeAct("Run Selected Macro Script", "Executes the chosen .ms macro script asynchronously (zero stall)", ActionId::V2MacroRun, "Run")));
        v.push_back(markNew(makeAct("Stop Running Macro", "Immediately halts the currently active .ms macro script", ActionId::V2MacroStop, "Stop")));

        v.push_back(makeSec("CROWD & CHAOS SANDBOX (SUBFOLDERS)"));
        v.push_back(makeFld("Gravity, Vortex & Force Fields", "Black hole vortex, magnets, orbits, time-freeze bubble & shockwaves", NOD_ICON_BOLT, {
            makeTog("Tornado Vortex (Black Hole Ahead)", "Swirls nearby peds & vehicles into a vortex 22m ahead", &s.tornadoVortex),
            makeTog("Repel Force Field (Push All Away)", "Pushes nearby peds & vehicles radially outward", &s.repelForceField),
            makeTog("Vehicle Magnet (Orbit + Launch)", "Orbits nearby cars around you; press horn to slingshot", &s.vehicleMagnet),
            makeTog("Ped Gravity Orbit (Floating Ring)", "Levitates nearby NPCs in an orbiting ring around you", &s.pedGravityOrbit),
            makeTog("Smart Loot Magnet (Pull Pickups)", "Pulls nearby named loot objects toward you", &s.smartLootMagnet),
            makeTog("Time-Freeze Bubble", "Freezes nearby peds & vehicles inside radius via world pools", &s.expTimeFreezeBubble),
            makeSldF("Freeze Bubble Radius", "Radius in meters for Time-Freeze Bubble", &s.expBubbleRadius, 6.0f, 45.0f, 2.0f, "%.0f m"),
            makeTog("World Zero-Gravity Float", "Disables gravity & lifts nearby peds/vehicles gently", &s.worldZeroGFloat),
            makeTog("Freeze Nearby World (Photo Mode)", "Freezes nearby NPCs & vehicles cleanly for photography (auto-unfreezes on OFF)", &s.freezeNearbyWorld),
            makeAct("Shockwave Blast (Hulk Slam)", "Launches all nearby NPCs & vehicles outward", ActionId::ShockwaveHulkSlam, "Slam"),
            makeTog("Navmesh Crowd-Parting Bubble", "WORLD::ADD_NAVMESH_BLOCKING_OBJECT moving bubble", &s.navmeshCrowdBubble),
            makeTog("Buoyant Floating Ragdolls", "Applies buoyancy to ragdolled peds in water", &s.buoyantRagdolls)
        }));
        v.push_back(makeFld("Explosions, EMP & Destruction", "Meteors, orbital slam, 360 ring, EMP pulse & prop shatter", NOD_ICON_STAR, {
            makeTog("Meteor Shower (Blasts Around)", "Rains periodic explosive strikes nearby", &s.meteorShower),
            makeAct("Orbital Slam Strike (Aimed)", "Launches aimed entity +40m up then slams & detonates it", ActionId::ExpOrbitalSlamStrike, "Strike"),
            makeAct("360 Explosion Ring", "Detonates a circular ring of blasts around you", ActionId::ExplosionRing360, "Fire"),
            makeAct("Explosion Barrage Ahead", "Fires a forward line of explosions", ActionId::ExplosionBarrageAhead, "Fire"),
            makeAct("Explode Nearby Vehicles", "VEHICLE::EXPLODE_VEHICLE on nearby cars", ActionId::ExplodeNearbyVehs, "Boom"),
            makeAct("EMP Blackout Pulse", "Kills nearby car engines, lights, sirens & radios", ActionId::EmpBlackoutPulse, "EMP"),
            makeAct("Sonic Glass Shatter Wave", "ENTITY::BREAK_ENTITY_GLASS on nearby vehicles", ActionId::SonicGlassWave, "Glass"),
            makeAct("Shatter Nearby Breakable Props", "ENTITY::BREAK_ALL_OBJECT_FRAGMENT_BONES", ActionId::ShatterBreakableProps, "Break"),
            makeAct("Repair Nearby Broken Props", "ENTITY::FIX_OBJECT_FRAGMENT", ActionId::RepairBrokenProps, "Fix"),
            makeAct("Unanchor Nearby Street Props", "ENTITY::SET_ENTITY_DYNAMIC + ACTIVATE_PHYSICS", ActionId::UnanchorStreetProps, "Free"),
            makeAct("Trigger All Nearby Car Alarms", "VEHICLE::START_VEHICLE_ALARM on nearby cars", ActionId::TriggerAllCarAlarms, "Alarm"),
            makeAct("Extinguish All Nearby Fires", "WORLD::STOP_FIRE_IN_RANGE(80m)", ActionId::ExtinguishNearbyFires, "Douse"),
            makeAct("Clear Blood, Scorch & Decals", "WORLD::REMOVE_DECALS_IN_RANGE(80m)", ActionId::ClearNearbyDecals, "Clean")
        }));
        v.push_back(makeFld("Crowd Chaos, Auras & Waves", "NPC Riot, Dance Party, Drunk City, Pacify, Handcuffs & Waves", NOD_ICON_HEART, {
            makeTog("NPC Riot Mode (Nearby)", "Makes nearby NPCs combat each other", &s.npcRiotMode),
            makeTog("NPC Dance Party", "Streams dance anim dicts & makes nearby NPCs dance", &s.npcDanceParty),
            makeTog("Drunk City Aura", "PED::SET_PED_DRUNKNESS on nearby NPCs", &s.drunkCityAura),
            makeTog("Pacify & Hands-Up Aura", "PED::TASK_HANDS_UP on nearby NPCs", &s.pacifyHandsUpAura),
            makeTog("Pied Piper Fan Crowd", "Nearby NPCs follow behind you via TASK_GO_TO_ENTITY", &s.piedPiperCrowd),
            makeTog("Stare-Down Aura", "Nearby NPCs stop and face you via TASK_TURN_PED_TO_FACE", &s.stareDownAura),
            makeAct("Crowd Cower Wave", "PED::TASK_COWER on nearby NPCs", ActionId::CrowdCowerWave, "Cower"),
            makeAct("Sleep / Knockout Wave", "PED::TASK_KNOCKED_OUT(15000ms)", ActionId::SleepKnockoutWave, "Sleep"),
            makeAct("Crowd Hop Wave (Jump!)", "PED::TASK_JUMP on nearby NPCs", ActionId::CrowdHopWave, "Jump"),
            makeAct("Ragdoll Wave (Nearby NPCs)", "PED::SET_PED_TO_RAGDOLL on nearby NPCs", ActionId::RagdollWaveNpcs, "Wave"),
            makeAct("Crime Boss Intimidation Wave", "PED::_TASK_INTIMIDATED_2 on nearby NPCs", ActionId::IntimidationWave, "Scare"),
            makeAct("Sky-Drop Crowd (+Parachutes)", "Warps nearby NPCs +120m up with TASK_PARACHUTE", ActionId::SkyDropCrowd, "Drop"),
            makeAct("Citizen's Arrest Chaos", "Pairs nearby NPCs with PED::TASK_ARREST_PED", ActionId::CitizensArrestChaos, "Arrest"),
            makeAct("Mass Handcuff Nearby NPCs", "PED::_CUFF_PED on nearby NPCs", ActionId::MassHandcuffNpcs, "Cuff"),
            makeAct("Uncuff All Nearby NPCs", "PED::UNCUFF_PED on nearby NPCs", ActionId::UncuffAllNpcs, "Uncuff"),
            makeCyc("Synchronized Crowd Wave", "Wave type for Trigger Crowd Wave", &s.syncedCrowdWaveIdx, {"Climb Wave","Duck Wave","Evasive Dive","Guard-Dog Bark","Wander Calmly"}),
            makeAct("Trigger Crowd Wave", "Executes chosen synchronized wave on nearby peds", ActionId::TriggerSyncedCrowdWave, "Run"),
            makeTog("Ice-Slide Corpses", "PED::SET_CORPSE_RAGDOLL_FRICTION(0.01f)", &s.iceSlideCorpses)
        }));
        v.push_back(makeFld("Traffic, Drivers & Squad Tactics", "Domino traffic, fire-drill, road-rage chase, convoy & vehicle summon", NOD_ICON_CAR, {
            makeTog("Domino Chain Traffic", "Colliding vehicles launch the next car ahead via APPLY_FORCE_TO_ENTITY", &s.expDominoTraffic),
            makeSldF("Domino Blast Impulse", "Launch velocity for Domino Chain Traffic", &s.expDominoImpulse, 15.0f, 100.0f, 5.0f, "%.0f m/s"),
            makeAct("Summon Nearest Streamed Vehicle", "Brings closest streamed vehicle right in front of you", ActionId::ExpSummonNearestStreamedVeh, "Bring"),
            makeAct("Eject Nearby Drivers & Riders", "PED::KNOCK_PED_OFF_VEHICLE on nearby drivers", ActionId::EjectNearbyDrivers, "Eject"),
            makeAct("Traffic Fire-Drill (All Bail)", "PED::TASK_EVERYONE_LEAVE_VEHICLE on nearby cars", ActionId::TrafficFireDrill, "Bail"),
            makeAct("Road-Rage Chase Squad", "PED::TASK_VEHICLE_CHASE on up to 8 nearby drivers", ActionId::RoadRageChaseSquad, "Chase"),
            makeAct("Launch Nearby Vehicles Skyward", "Flings surrounding vehicles +35 m/s upward", ActionId::LaunchNearbyVehsSky, "Launch"),
            makeTog("Police-Free Dispatch Sanctuary", "_ADD_DISPATCH_SPAWN_BLOCKING_AREA(85m)", &s.policeFreeSanctuary),
            makeTog("Public Enemy #1 Bullseye", "ENTITY::SET_ENTITY_IS_TARGET_PRIORITY(player, true)", &s.publicEnemyBullseye)
        }));
        v.push_back(makeFld("Wildlife & Hunter Tracking", "Sic animals, rare animal finder, tame wildlife & avian flock", NOD_ICON_WORLD, {
            makeAct("Summon Nearest Rare Animal", "Finds closest Legendary/Mutated/Wild animal in pool & warps it ahead", ActionId::ExpSummonNearestRareAnimal, "Bring"),
            makeAct("Warp to Nearest Rare Animal", "Teleports you to closest Legendary/Mutated/Wild animal in pool", ActionId::ExpWarpToNearestRareAnimal, "Warp"),
            makeAct("Wildlife Charge (Sic Animals)", "PED::TASK_COMBAT_ANIMAL_CHARGE_PED on nearby animals", ActionId::WildlifeChargeSic, "Charge"),
            makeTog("Tame & Peaceful Wildlife", "_SET_ANIMAL_IS_WILD(false) + TASK_ANIMAL_UNALERTED", &s.tameWildlife),
            makeCyc("Avian Flock Director", "Directs nearby birds via TASK_FLYING_CIRCLE / FLY_TO / AWAY", &s.avianFlockIdx, {"Off","Circling Bird Halo","Dive-Bomb Aimed Spot","Scatter Birds"}),
            makeTog("Glowing Hunter Tracking Trails", "ENTITY::_ADD_ENTITY_TRACKING_TRAILS on nearby peds/animals", &s.hunterTrackingTrails)
        }));
        v.push_back(makeFld("NPC, Door & Entity Manipulation", "Pull, freeze, attach entities, hide obstacles & re-loot", NOD_ICON_WRENCH, {
            makeAct("Launch Nearby NPCs Skyward", "Flings surrounding NPCs +30 m/s upward", ActionId::LaunchNearbyNpcsSky, "Launch"),
            makeAct("Eliminate Nearby NPCs", "PED::_FORCE_PED_DEATH on nearby non-player NPCs", ActionId::EliminateNearbyNpcs, "Run"),
            makeAct("Pull Nearest NPC Here", "Yanks closest NPC in front of you", ActionId::PullNearestNpc, "Pull"),
            makeAct("Launch Nearest NPC", "Flings closest NPC skyward", ActionId::LaunchNearestNpc, "Launch"),
            makeAct("Explode Nearest NPC", "Detonates explosion at closest NPC", ActionId::ExplodeNearestNpc, "Boom"),
            makeAct("Freeze / Unfreeze Nearest NPC", "Toggles FREEZE_ENTITY_POSITION on closest NPC", ActionId::ToggleFreezeNearestNpc, "Toggle"),
            makeAct("Attach Aimed Entity (Roof/Head)", "ENTITY::ATTACH_ENTITY_TO_ENTITY on free-aimed entity", ActionId::AttachAimedEntity, "Attach"),
            makeAct("Detach All Attached Entities", "Detaches all entities you attached", ActionId::DetachAllAttached, "Detach"),
            makeAct("Erase Aimed Obstacle / Door", "WORLD::CREATE_MODEL_HIDE on aimed object", ActionId::EraseAimedObstacle, "Hide"),
            makeAct("Restore All Erased Obstacles", "WORLD::REMOVE_MODEL_HIDE for all hidden obstacles", ActionId::RestoreErasedObstacles, "Show"),
            makeAct("Reset Nearby Loot Containers", "ENTITY::_SET_ENTITY_FULLY_LOOTED(false) nearby", ActionId::ResetLootContainers, "Reset"),
            makeAct("Clear Nearby Area (Traffic/Debris)", "WORLD::CLEAR_AREA(80m)", ActionId::ClearNearbyArea, "Clear"),
            makeAct("Stop All Active Screen FX", "GRAPHICS::ANIMPOSTFX_STOP_ALL + CLEAR_TIMECYCLE", ActionId::StopAllScreenFx, "Stop")
        }));

        v.push_back(markNew(makeFld("Leonida Chaos & Zombie Horde", "Real TV-Arena zombie spawner, endless open-world horde, hidden arena warp & chaos events", NOD_ICON_BOLT, {
            markNew(makeInf("Live Zombie Horde", "Tracked real GTA VI zombies currently alive & killed", [](const HudSnapshot& h) {
                return std::string(h.zombieStatus[0] ? h.zombieStatus : "0 alive | 0 killed");
            })),
            markNew(makeAct("Spawn Real Zombie (Walker)", "Spawns a real TV-Minigame Zombie Walker (0xCF33E8150110E5C8) ahead of you", ActionId::ZombieSpawnWalker, "Spawn")),
            markNew(makeAct("Spawn Real Zombie (Brute)", "Spawns a tough TV-Minigame Zombie Brute (0xFBC06C02C6060292) ahead of you", ActionId::ZombieSpawnBrute, "Spawn")),
            markNew(makeAct("Spawn Real Zombie Wave (Horde)", "Spawns a full wave of real GTA VI Walkers & Brutes surrounding you in the open world", ActionId::ZombieSpawnWave, "Wave")),
            markNew(makeTog("Endless Real Zombie Horde Mode", "Continuously spawns fresh real GTA VI zombies around you anywhere on the map", &s.zombieHordeAuto)),
            markNew(makeTog("Zombie Apocalypse (Convert Ambient NPCs)", "Turns nearby street NPCs into unarmed shambling zombies attacking you", &s.zombieApocalypse)),
            markNew(makeSldI("Zombie Wave Size", "Max live zombies in waves & Endless Horde (2-16)", &s.zombieWaveSize, 2, 16, 1, "%d")),
            markNew(makeSldF("Zombie Speed", "Movement speed multiplier (0.6x shambler -> 1.8x sprinter)", &s.zombieSpeedMult, 0.6f, 1.8f, 0.1f, "%.1fx")),
            markNew(makeSldI("Zombie Health", "Base HP for spawned Walkers (Brutes get 1.6x HP)", &s.zombieHealth, 100, 600, 50, "%d HP")),
            markNew(makeTog("Shambling Zombie Gait", "Applies creepy injured/shambling walk animation to zombies", &s.zombieShamblers)),
            markNew(makeTog("Apocalypse Fog & Blackout", "Dims city lights & applies eerie dark apocalypse screen atmosphere", &s.zombieAtmosphere)),
            markNew(makeAct("Equip Zombie Hunter Kit (Klose K17)", "Equips the TV Minigame's Klose K17 pistol + shotgun + full ammo", ActionId::ZombieEquipHunterKit, "Equip")),
            markNew(makeAct("Warp to Hidden 3D Zombie Arena", "Instant warp to the hidden sky Zombie Arena stage (2112.6, -6602.6, 151.4)", ActionId::ZombieTeleportArena, "Warp")),
            markNew(makeAct("Clear All Spawned Zombies", "Cleanly removes all spawned zombies and resets kill counter", ActionId::ZombieClearAll, "Clear")),
            markNew(makeTog("Chaos Mode (Random Timed Events)", "Fires a random chaos event every interval", &s.chaosModeEnabled)),
            markNew(makeSldF("Chaos Event Interval", "Seconds between random chaos events", &s.chaosIntervalSec, 4.0f, 120.0f, 2.0f, "%.0fs")),
            markNew(makeInf("Last Chaos Event", "Most recently triggered chaos event", [](const HudSnapshot& h) {
                return std::string(h.chaosEventLabel[0] ? h.chaosEventLabel : "None yet");
            })),
            markNew(makeAct("Kill Nearby Engines", "Shuts down every nearby vehicle engine", ActionId::TrafficKillNearbyEngines, "Kill")),
            markNew(makeAct("Burst Nearby Tyres", "Pops every tyre on nearby traffic", ActionId::TrafficBurstNearbyTyres, "Burst")),
            markNew(makeAct("Disco Vehicle Lights & Paint", "Flashes lights & random paint across nearby traffic", ActionId::TrafficDiscoLightsBurst, "Disco"))
        })));

        v.push_back(makeSec("CAMERA, FILTERS & VISUALS"));
        v.push_back(makeTog("Native Night Vision", "GRAPHICS::SET_NIGHTVISION", &s.nightVision));
        v.push_back(makeTog("Focus / Eagle-Eye Screen FX", "GRAPHICS::ANIMPOSTFX_PLAY(0xC9B1AD37)", &s.focusScreenFx));
        v.push_back(makeCyc("FPS / Visual Clarity Preset (4)", "Low Grass, Low Detail, Fullbright Clarity & Night Vision Boost", &s.fpsClarityPresetIdx, fpsPresetLabels));
        v.push_back(makeTog("Auto-Clear Game Screen Grade", "Continuously clears unwanted mission/drug screen grades", &s.autoClearScreenGrade));
        v.push_back(markNew(makeSldF("Live Camera FOV (0 = Default)", "Direct live gameplay camera FOV override (25 - 115 deg, 0 restores)", &s.v2CamFovDeg, 0.0f, 115.0f, 1.0f, "%.0f deg")));
        v.push_back(markNew(makeSldF("World LOD Scale Multiplier", "Per-frame world detail draw distance scale (0.5x - 4.0x)", &s.v2LodScale, 0.5f, 4.0f, 0.1f, "%.1fx")));
        v.push_back(makeTog("Force First-Person View", "CAMERA::SET_FIRST_PERSON_VIEW", &s.forceFirstPerson));
        v.push_back(makeCyc("Follow Cam Distance", "CAMERA::SET_FOLLOW_CAM_DISTANCE", &s.followCamDistIdx, {"Game Default","Near","Medium","Far"}));
        v.push_back(makeTog("No Camera Shake", "CAMERA::STOP_GAMEPLAY_CAM_SHAKING every tick", &s.noCameraShake));
        v.push_back(makeCyc("Gameplay Camera Rig", "Auto-orbit, front selfie, or classic top-down", &s.gameplayCamRigIdx, {"Off","360 Auto-Orbit","Front Selfie Cam","Top-Down Classic"}));
        v.push_back(makeTog("Hard-Lock Follow Distance", "CAMERA::_FORCE_FOLLOW_CAM_DISTANCE_OVERRIDE", &s.hardLockFollowDist));
        v.push_back(makeAct("Take High-Quality Photo", "CAMERA::BEGIN_TAKE_HIGH_QUALITY_PHOTO", ActionId::TakeHqPhoto, "Snap"));
        v.push_back(makeAct("Slow-Mo Kill Cam (Aimed NPC)", "_REACTIVATE_PED_HEADSHOT_EXECUTE_SLOWCAM", ActionId::SlowMoKillCam, "Cam"));
        v.push_back(makeAct("Unlock Minimap Rotation", "MAP::UNLOCK_MINIMAP_ANGLE", ActionId::UnlockMinimapRot, "Unlock"));

        v.push_back(makeSec("ESP, RARE ANIMALS & CHAMS"));
        v.push_back(makeCyc("ESP Draw Mode", "DX12 Slate Overlay, OOTB Game Sprites (DRAW_SPRITE_UV), or Both", &s.espDrawModeIdx, {"DX12 Slate Overlay","OOTB Game Sprites","Both (Overlay + Sprites)"}));
        v.push_back(makeCyc("ESP Color Theme", "Palette for DX12 ESP boxes & labels", &s.espColorThemeIdx, {"Sage Slate","Tactical Cyan","High-Vis Amber","Crimson"}));
        v.push_back(makeTog("Ped / NPC ESP (+ Armor)", "Projects nearby peds via shviGetRenderViewProj", &s.espPeds));
        v.push_back(makeTog("Vehicle ESP", "Projects nearby vehicles with resolved model names", &s.espVehicles));
        v.push_back(makeTog("Item / Object ESP (Unlooted)", "Highlights unlooted world items using entity_tables.h", &s.espItems));
        v.push_back(makeTog("Wildlife & Rare Animal ESP", "Resolves all 250 species with [LEG] & [MUT] callouts", &s.espWildlife));
        v.push_back(makeTog("ESP Entity Names", "Shows resolved vehicle/NPC/animal/loot names", &s.espShowNames));
        v.push_back(makeTog("Loot ESP: Named Pickups Only", "Filters Item ESP to the 1,211 known loot hashes", &s.espNamedLootOnly));
        v.push_back(makeTog("ESP Snaplines", "Draws tactical lines from bottom-center to ESP targets", &s.espSnaplines));
        v.push_back(makeTog("3D Multi-Layer Faction Chams", "shviSetEntityMaskLayerColor + SET_ENTITY_MASK_LAYER", &s.chams3d));
        v.push_back(makeSldI("Chams Halo Radius", "SET_ENTITY_MASK_GLOW_PARAMS intensity", &s.chamsHaloRadius, 1, 10, 1, "%d"));
        v.push_back(makeSldF("ESP Max Distance", "Max range in meters for ESP & Chams", &s.espMaxDist, 25.0f, 400.0f, 25.0f, "%.0f m"));
        v.push_back(makeSldI("ESP Sync Trim", "Fine screen projection sync trim (-5..+5 px)", &s.espSyncTrim, -5, 5, 1, "%d px"));

        v.push_back(makeSec("POPULATION"));
        v.push_back(markNew(makeTog("Ghost Town (Zero Peds & Traffic)", "Instant empty city mode via direct engine density override", &s.v2GhostTown)));
        v.push_back(makeTog("Ghost Highway (Empty Roads)", "WORLD::DISABLE_AMBIENT_ROAD_POPULATION", &s.ghostHighway));
        v.push_back(makeTog("Distant Traffic LOD Boost", "SET_VEHICLE_LOD_MULTIPLIER beyond 25m", &s.distantTrafficLod));
        v.push_back(makeSldF("Pedestrian Density", "Direct engine + native pedestrian density multiplier (0.0x - 3.0x)", &s.pedDensity, 0.0f, 3.0f, 0.1f, "%.1fx"));
        v.push_back(makeSldF("Traffic Density", "Direct engine + native vehicle density multiplier (0.0x - 3.0x)", &s.trafficDensity, 0.0f, 3.0f, 0.1f, "%.1fx"));
        v.push_back(makeSldF("Parked Vehicle Density (FPS)", "SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME", &s.parkedDensity, 0.0f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeSldF("Moving Traffic Density", "SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME", &s.movingTrafficDensity, 0.0f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeSldF("Scenario Ped Density (FPS)", "SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME", &s.scenarioPedDensity, 0.0f, 2.0f, 0.1f, "%.1fx"));
        v.push_back(makeTog("Random Cops", "WORLD::SET_CREATE_RANDOM_COPS", &s.randomCops));
        v.push_back(makeTog("Random Trains", "WORLD::SET_RANDOM_TRAINS", &s.randomTrains));
        v.push_back(makeTog("Random Boats", "WORLD::SET_RANDOM_BOATS", &s.randomBoats));
        v.push_back(markNew(makeTog("Polite Pedestrians", "People don't get angry or pick fights when you bump into them or block their way", &s.rxPolitePeds)));
        v.push_back(markNew(makeSldF("Crowd Reaction Range", "How far away people notice gunshots, crashes and explosions. 0 = nobody reacts, 1 = normal", &s.rxShockRange, 0.0f, 3.0f, 0.1f, "%.1fx")));
        v.push_back(makeAct("Instant Refill Pedestrians", "WORLD::INSTANTLY_FILL_PED_POPULATION", ActionId::RefillPedPop, "Refill"));
        v.push_back(makeAct("Instant Refill Traffic", "WORLD::INSTANTLY_FILL_VEHICLE_POPULATION", ActionId::RefillTrafficPop, "Refill"));
        v.push_back(makeAct("Delete All Active Trains", "WORLD::DELETE_ALL_TRAINS", ActionId::DeleteAllTrains, "Clear"));

        v.push_back(markNew(makeSec("PARTICLE FX & GHOST RIDER")));
        v.push_back(markNew(makeTog("Ghost Rider 2.0 Mode", "Flaming skull/hands/body/wheels + fireproof protection", &s.ptfxGhostRider)));
        v.push_back(markNew(makeCyc("Ghost Rider Style (33 FX)", "Pick any looped flame, lightning, smoke or elemental style for Ghost Rider", &s.ptfxGhostStyleIdx, ptfxLoopLabels)));
        v.push_back(markNew(makeCyc("Ghost Rider Coverage", "Choose which bones & vehicle wheels ignite in Ghost Rider mode", &s.ptfxGhostBoneModeIdx, {"Head Only","Head + Hands","Full Body","Full Body + Wheels"})));
        v.push_back(markNew(makeTog("Ghost Rider Scorch Trail", "Drops blazing bursts behind your footsteps or tires while moving", &s.ptfxGhostScorchTrail)));
        v.push_back(markNew(makeCyc("Loop Aura / Trail (33 FX)", "33 verified flames, plasma, lightning, neon smoke, snow, fireflies & leaves", &s.ptfxLoopPresetIdx, ptfxLoopLabels)));
        v.push_back(markNew(makeTog("Looped Body Aura", "Attaches selected looped PTFX preset to your character", &s.ptfxBodyAura)));
        v.push_back(markNew(makeTog("Vehicle Wheel Trails", "Attaches selected looped PTFX preset to all 4 wheels while driving", &s.ptfxWheelTrails)));
        v.push_back(markNew(makeCyc("Custom Color Tint (12)", "Live RGB tint override on all active looped auras, trails & Ghost Rider", &s.ptfxColorPresetIdx, ptfxColorLabels)));
        v.push_back(markNew(makeTog("Live Rainbow Color Cycle", "Smoothly cycles full HSV rainbow colors across active looped FX", &s.ptfxRainbowMode)));
        v.push_back(markNew(makeCyc("One-Shot / Pulse FX (32 FX)", "All 32 verified GTA VI explosion, firework, cash, electric, water & weather bursts", &s.ptfxOneShotIdx, ptfxOneShotLabels)));
        v.push_back(markNew(makeAct("Trigger One-Shot Burst", "Fires selected burst using Amount, Spread, Height & Motion Pattern", ActionId::PtfxPlayOneShot, "Fire")));
        v.push_back(markNew(makeAct("Trigger 360 Burst Ring", "Fires a full 360-degree ring of the selected burst around you", ActionId::PtfxPlayBurstRing, "Ring")));
        v.push_back(markNew(makeSldF("Particle Scale (0.1 - 25x)", "Massive scale multiplier for bursts, loops, Ghost Rider & bullet impacts", &s.ptfxScale, 0.1f, 25.0f, 0.25f, "%.2fx")));
        v.push_back(markNew(makeSldI("Particle Amount / Count", "Number of particles fired per burst or auto-pulse (1 - 20)", &s.ptfxAmount, 1, 20, 1, "%d")));
        v.push_back(markNew(makeSldF("Spread Radius", "Radial spread / ring radius around emitter (0 - 15 m)", &s.ptfxSpreadRadius, 0.0f, 15.0f, 0.5f, "%.1f m")));
        v.push_back(markNew(makeSldF("Height Offset", "Vertical emitter offset above/below player (-3 to +12 m)", &s.ptfxHeightOffset, -3.0f, 12.0f, 0.25f, "%.2f m")));
        v.push_back(markNew(makeSldF("Auto-Pulse Frequency (0=Off)", "Continuously fires selected burst every N seconds (0.05s - 3.0s)", &s.ptfxAutoPulseFreq, 0.0f, 3.0f, 0.05f, "%.2fs")));
        v.push_back(markNew(makeCyc("Emitter Motion Pattern", "Spatial pattern for bursts & auto-pulse emitters", &s.ptfxMotionModeIdx, {"Static Ahead","Orbit Ring","Behind Trail","Rain From Sky","Fountain Ring"})));
        v.push_back(markNew(makeSldF("Motion / Rainbow Speed", "Speed multiplier for Orbit Ring, Fountain & Rainbow color cycling", &s.ptfxMotionSpeed, 0.5f, 8.0f, 0.25f, "%.2fx")));
        v.push_back(markNew(makeCyc("Bullet-Impact PTFX (22 FX)", "RPG airburst, Water geyser, Firework, Cash, Lightning, Glass shatter, etc.", &s.ptfxImpactPresetIdx, ptfxImpactLabels)));
        v.push_back(markNew(makeTog("Bullet-Impact PTFX Enabled", "Async multi-frame raycast impact FX — works reliably on every shot!", &s.ptfxImpactEnabled)));
        v.push_back(markNew(makeSldI("Bullet-Impact Burst Amount", "Number of impact particles spawned per bullet hit (1 - 8)", &s.ptfxImpactAmount, 1, 8, 1, "%d")));
        v.push_back(markNew(makeInf("Active PTFX Loops", "Currently running looped particle handles", [](const HudSnapshot& h) {
            return std::to_string(h.activePtfxCount) + " active";
        })));
        v.push_back(markNew(makeAct("Stop All Active PTFX", "Cleanly stops all looped FX, Ghost Rider & auto-pulse emitters", ActionId::PtfxStopAll, "Stop All")));

        v.push_back(markNew(makeSec("FREECAM & RT GRAPHICS CONTROLS")));
        v.push_back(markNew(makeTog("True FreeCam (WASD + Space/Ctrl)", "Detached world camera with Shift fast / Alt slow & look steering", &s.freeCamEnabled)));
        v.push_back(markNew(makeSldF("FreeCam Speed", "FreeCam movement speed in m/s (Shift = 3x, Alt = 0.25x)", &s.freeCamSpeed, 5.0f, 100.0f, 5.0f, "%.0f m/s")));
        v.push_back(markNew(makeAct("Teleport Player to FreeCam", "Warps your character (or vehicle) to the current FreeCam position", ActionId::FreeCamTpPlayerHere, "TP Here")));
        v.push_back(markNew(makeTog("Thermal / Seethrough Vision", "GRAPHICS::SET_SEETHROUGH heat-signature vision toggle", &s.gfxThermalVision)));
        v.push_back(markNew(makeTog("Hide Game HUD (Cinematic)", "Hides game radar, HUD & info cards for clean screenshots/video", &s.gfxHideHud)));
        v.push_back(markNew(makeTog("Disable Ray-Traced Reflections (FPS Boost)", "Direct engine toggle on verified RT Reflections singleton (restores on OFF)", &s.gfxDisableRtRefl)));

        v.push_back(markNew(makeSec("ENGINE TWEAKS (23 GAMEPLAY MODS)")));
        v.push_back(markNew(makeInf("Active Engine Tweaks", "Live patched GTA6.exe gameplay singletons (auto-restored on OFF)", [](const HudSnapshot& h) {
            return std::to_string(h.activeEngineTweaks) + " / 23 active";
        })));
        for (size_t i = 0; i < sizeof(data::kEngineTweaks) / sizeof(data::kEngineTweaks[0]); ++i) {
            v.push_back(markNew(makeTog(data::kEngineTweaks[i].title, data::kEngineTweaks[i].desc, &s.engineTweaks[i])));
        }
        v.push_back(markNew(makeAct("Reset All Engine Tweaks", "Restores original game memory values for every engine tweak & RT toggle", ActionId::ResetAllEngineTweaks, "Reset All")));
        g_tabs.push_back(std::move(tab));
    }

    // ---- NEW TAB: SPAWNER (YELLOW HIGHLIGHTED) ----
    {
        MenuTab tab{ "Spawner & Spooner", "Spawner", "NEW", NOD_ICON_STAR, {}, true };
        auto& v = tab.items;

        v.push_back(markNew(makeSec("VEHICLES SPAWNER")));
        v.push_back(markNew(makeInf("Live Pool Status", "Auto-enumerates all loaded GTA VI vehicle, NPC, animal & prop models", [](const HudSnapshot& h) {
            return std::string(h.spawnerStatus);
        })));
        v.push_back(markNew(makeCyc("Vehicle Category (22 Classes)", "Filter by Super, Sports, Sedans, SUVs, Muscle, Helicopters, Planes, Boats, Military, etc.", &s.spawnerVehCatIdx, features::spawner::vehicleCategoryLabels())));
        v.push_back(markNew(makeDynCyc("Select Vehicle Model", "Dynamic dropdown filtered live by chosen Vehicle Category", &s.spawnerVehIdx, &features::spawner::g_vehLabels)));
        v.push_back(markNew(makeTog("Spawn Inside Driver Seat", "Automatically warps player into spawned vehicle driver seat", &s.spawnerVehInside)));
        v.push_back(markNew(makeTog("Spawn Unlocked", "Unlocks spawned vehicle doors immediately on spawn", &s.spawnerVehUnlocked)));
        v.push_back(markNew(makeAct("Spawn Selected Vehicle", "Streams model & invokes verified GTA6.exe vehicle spawner", ActionId::SpawnerSpawnVehicle, "Spawn")));
        v.push_back(markNew(makeAct("Rescan Live Model Pools", "Re-enumerates all Vehicles, NPCs, Animals & Props from game pools", ActionId::SpawnerRescanPools, "Rescan")));

        v.push_back(markNew(makeSec("NPCS & SPAWNED BODYGUARDS")));
        v.push_back(markNew(makeCyc("NPC Category", "11 categories: Story, Police/Military, Security, Gangs, Beach, Club, Workers, Civilians", &s.spawnerNpcCatIdx, features::spawner::npcCategoryLabels())));
        v.push_back(markNew(makeDynCyc("Select NPC / Story Ped", "Dynamic dropdown populated live from GTA6.exe Ped ModelInfo pool & codenames", &s.spawnerNpcIdx, &features::spawner::g_npcLabels)));
        v.push_back(markNew(makeAct("Spawn Selected NPC", "Streams ped model & queues verified GTA6.exe ped creation", ActionId::SpawnerSpawnNpc, "Spawn")));
        v.push_back(markNew(makeSldI("Bodyguard Spawn Count", "Number of armed loyal bodyguards to spawn (1-7)", &s.spawnerBgCount, 1, 7, 1, "%d")));
        v.push_back(markNew(makeCyc("Spawned Bodyguard Weapon Kit", "Loadout kit equipped on newly spawned bodyguards", &s.spawnerBgKitIdx, loadoutLabels)));
        v.push_back(markNew(makeTog("Spawned Bodyguards Invincible", "Grants god mode to all bodyguards created by Spawner", &s.spawnerBgInvincible)));
        v.push_back(markNew(makeAct("Spawn Armed Bodyguard(s)", "Spawns selected NPC model(s) into your protective squad", ActionId::SpawnerSpawnBodyguards, "Spawn BG")));
        v.push_back(markNew(makeAct("Call Spawned Bodyguards", "Teleports spawned bodyguards cleanly around your position", ActionId::SpawnerCallBodyguards, "Call")));
        v.push_back(markNew(makeAct("Dismiss Spawned Bodyguards", "Removes all spawner-created bodyguards", ActionId::SpawnerDismissBodyguards, "Dismiss")));

        v.push_back(markNew(makeSec("ANIMALS SPAWNER")));
        v.push_back(markNew(makeCyc("Animal Category", "9 categories: Legendary/Mutated, Reptiles, Predators, Marine, Fish, Dogs, Mammals, Birds", &s.spawnerAnimalCatIdx, features::spawner::animalCategoryLabels())));
        v.push_back(markNew(makeDynCyc("Select Animal Species", "Dynamic dropdown with 509 species names, [LEG] & [MUT] tags", &s.spawnerAnimalIdx, &features::spawner::g_animalLabels)));
        v.push_back(markNew(makeAct("Spawn Selected Animal", "Streams animal archetype & spawns ahead of player", ActionId::SpawnerSpawnAnimal, "Spawn")));

        v.push_back(markNew(makeSec("OBJECTS & PROPS SPAWNER")));
        v.push_back(markNew(makeCyc("Prop Category", "10 categories incl. Interactable & Pickups, Cash/Valuables, Explosives, Doors/Safes, Stunts", &s.spawnerPropCatIdx, features::spawner::propCategoryLabels())));
        v.push_back(markNew(makeDynCyc("Select Prop / Object", "Props tagged [PICKUP] [LOOT] [EXPLOSIVE] [DOOR/SAFE] [INTERACT] when interactive", &s.spawnerPropIdx, &features::spawner::g_propLabels)));
        v.push_back(markNew(makeAct("Spawn Selected Prop", "Streams object model & queues verified GTA6.exe object creation", ActionId::SpawnerSpawnProp, "Spawn")));

        v.push_back(markNew(makeSec("SHADESDATA OBJECT STUDIO (26,531 PROPS)")));
        v.push_back(markNew(makeDynCyc("Object Set / Group (204 Sets)", "Filter all 26,531 GTA VI objects by archive/level set", &s.metaObjGroupIdx, &features::meta_tuning::g_objGroupLabels)));
        v.push_back(markNew(makeDynCyc("GTA VI Object (26,531 — Searchable!)", "Real bounding-box dimensions included — press Enter/A to search", &s.metaObjIdx, &features::meta_tuning::g_objLabels)));
        v.push_back(markNew(makeAct("Spawn BBox-Snapped Prop Ahead", "Streams object & snaps bottom of bounding box cleanly onto ground", ActionId::MetaSpawnShadesObject, "Spawn Prop")));

        v.push_back(markNew(makeSec("WEAPONS, PICKUPS & CLEANUP")));
        v.push_back(markNew(makeCyc("Weapon Drop Kit (21 Kits)", "Select weapon kit to drop as real pickable ground pickups", &s.spawnerDropKitIdx, loadoutLabels)));
        v.push_back(markNew(makeAct("Drop Selected Weapon Kit", "Spawns 3 real pickable ground weapon drops ahead of player via CPickupManager", ActionId::SpawnerDropWeaponKit, "Drop")));
        v.push_back(markNew(makeAct("Delete Last Spawned", "Removes the most recently spawned vehicle/NPC/animal/prop", ActionId::SpawnerDeleteLast, "Del Last")));
        v.push_back(markNew(makeAct("Delete All Spawned", "Removes every entity spawned during this session", ActionId::SpawnerDeleteAll, "Del All")));

        v.push_back(markNew(makeSec("OBJECT SPOONER & ATTACHMENT")));
        v.push_back(markNew(makeInf("Selected Entity", "Currently selected entity for Spooner attach/move/freeze", [](const HudSnapshot& h) {
            return std::string(h.spoonerSummary);
        })));
        v.push_back(markNew(makeAct("Select Aimed / Nearest Entity", "Raycasts aimed object/veh/ped or nearest prop within 20m", ActionId::SpoonerSelectAimed, "Select")));
        v.push_back(markNew(makeCyc("Attach Bone (7 Bones)", "Head, Right/Left Hand, Pelvis, Spine, Feet, or Vehicle Roof", &s.spoonerBoneIdx, spoonerBoneLabels)));
        v.push_back(markNew(makeAct("Attach Selected to Bone", "ENTITY::ATTACH_ENTITY_TO_ENTITY with verified bone hashes", ActionId::SpoonerAttachToBone, "Attach")));
        v.push_back(markNew(makeSldF("Spooner Z-Offset", "Live vertical offset for attached/brought entity (-3m..+5m)", &s.spoonerOffsetZ, -3.0f, 5.0f, 0.1f, "%.1f m")));
        v.push_back(markNew(makeSldF("Spooner Yaw Rotation", "Live yaw angle for attached or placed entity (0-360 deg)", &s.spoonerRotYaw, 0.0f, 360.0f, 15.0f, "%.0f deg")));
        v.push_back(markNew(makeAct("Freeze / Unfreeze Selected", "Toggles ENTITY::FREEZE_ENTITY_POSITION on selected entity", ActionId::SpoonerToggleFreeze, "Freeze")));
        v.push_back(markNew(makeAct("Bring Selected Here (3m)", "Moves selected entity 3m in front of player", ActionId::SpoonerBringHere, "Bring")));
        v.push_back(markNew(makeAct("Detach Selected", "Detaches selected entity back to world physics", ActionId::SpoonerDetachSelected, "Detach")));
        v.push_back(markNew(makeAct("Detach All Spooner Entities", "Detaches every entity attached via Spooner", ActionId::SpoonerDetachAll, "Detach All")));
        v.push_back(markNew(makeAct("Remove Selected Entity", "Hides, disables collision & banishes selected entity", ActionId::SpoonerDeleteSelected, "Remove")));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 6: WEATHER ----
    {
        MenuTab tab{ "Weather", "Weather", nullptr, NOD_ICON_WEATHER, {} };
        auto& v = tab.items;
        v.push_back(makeSec("CLOCK & CALENDAR"));
        v.push_back(makeCyc("Quick Time Preset", "Dawn, Morning, Noon, Golden Hour, Sunset, Midnight", &s.timePresetIdx, {"Dawn (06:00)","Morning (09:00)","Noon (12:00)","Golden Hour (17:30)","Sunset (19:30)","Midnight (00:00)"}));
        v.push_back(makeAct("Apply Selected Time Preset", "CLOCK::SET_CLOCK_TIME to chosen preset", ActionId::ApplyTimePreset, "Apply"));
        v.push_back(makeSldI("Hour", "Target clock hour (0-23)", &s.clockHour, 0, 23, 1, "%02dh"));
        v.push_back(makeSldI("Minute", "Target clock minute (0-59)", &s.clockMinute, 0, 59, 5, "%02dm"));
        v.push_back(makeAct("Apply Clock Time", "CLOCK::SET_CLOCK_TIME(hour, min, 0)", ActionId::ApplyClockTime, "Set"));
        v.push_back(makeTog("Freeze Clock", "CLOCK::PAUSE_CLOCK", &s.freezeClock));
        v.push_back(makeTog("Sync to System Clock", "Syncs in-game clock to Windows local time", &s.syncSystemClock));
        v.push_back(makeCyc("Clock Speed", "CLOCK::SET_MILLISECONDS_PER_GAME_MINUTE", &s.clockSpeedIdx, {"Real-Time (60s)","Slow (15s)","Default (5s)","Fast (1s)","Timelapse (0.2s)","Ultra-Fast (33ms)"}));
        v.push_back(makeAct("Hour Forward (+1h)", "CLOCK::ADD_TO_CLOCK_TIME(1, 0, 0)", ActionId::ClockHourFwd, "+1h"));
        v.push_back(makeAct("Hour Backward (-1h)", "CLOCK::ADD_TO_CLOCK_TIME(-1, 0, 0)", ActionId::ClockHourBack, "-1h"));
        v.push_back(makeCyc("Calendar Date / Season", "CLOCK::SET_CLOCK_DATE seasonal preset", &s.datePresetIdx, {"Spring (Apr 10)","Summer (Jul 15)","Autumn (Oct 20)","Winter (Dec 24)"}));
        v.push_back(makeAct("Apply Date Preset", "Applies selected seasonal calendar date", ActionId::ApplyDatePreset, "Apply"));

        v.push_back(markNew(makeSec("WEATHER, ATMOSPHERE & TIMECYCLES (168 / 4,564)")));
        v.push_back(markNew(makeInf("Active Studio Atmosphere", "Current extended weather & timecycle modifier", [](const HudSnapshot& h) {
            return std::string(h.metaAtmoReadout);
        })));
        v.push_back(makeInf("Live Atmosphere", "Wind, rain, and city ambient telemetry", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "Wind %.1f | Rain %.0f%%", h.windSpeed, h.rainLevel * 100.f); return std::string(b);
        }));
        v.push_back(markNew(makeDynCyc("Weather Category (6 Groups)", "Filter 168 GTA VI weathers: base, americas, summer, autumn, spring, mission", &s.metaWeatherCatIdx, &features::meta_tuning::g_weatherCatLabels)));
        v.push_back(markNew(makeDynCyc("Extended GTA VI Weather (168 — Searchable!)", "All 168 weathers from weather.xml — press Enter/A to search", &s.metaWeatherIdx, &features::meta_tuning::g_weatherLabels)));
        v.push_back(markNew(makeSldF("Weather / TC Transition (sec)", "0.0 = instant snap, >0 = smooth blend", &s.metaTimecycleTransSec, 0.0f, 10.0f, 0.5f, "%.1fs")));
        v.push_back(markNew(makeAct("Apply Extended Weather (168)", "Applies chosen GTA VI weather hash with blend", ActionId::MetaAtmoApplyWeather, "Apply W")));
        v.push_back(makeTog("Lock Weather Cycle", "WEATHER::SET_WEATHER_LOCK", &s.lockWeather));
        v.push_back(makeAct("Clear Weather Override", "CLEAR_OVERRIDE_WEATHER + CLEAR_PERSIST", ActionId::ClearWeatherOverride, "Reset"));
        v.push_back(makeTog("Zeus Storm Aura (Smite Hostiles)", "FORCE_LIGHTNING_FLASH_AT_COORDS + blast on nearby hostiles", &s.zeusStormAura));
        v.push_back(makeSldF("Wind Speed (<0 def)", "WEATHER::SET_WIND_SPEED", &s.windSpeed, -1.0f, 30.0f, 1.0f, "%.0f m/s"));
        v.push_back(makeSldF("Rain Intensity (<0 def)", "WEATHER::SET_RAIN", &s.rainIntensity, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Road Wetness (<0 def)", "WEATHER::SET_ROAD_WETNESS", &s.roadWetness, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeSldF("Puddle Level (<0 def)", "WEATHER::SET_PUDDLES", &s.puddleLevel, -0.1f, 1.0f, 0.1f, "%.1f"));
        v.push_back(makeAct("Dry Roads & Puddles Now", "WEATHER::DRY_ROADS_AND_PUDDLES_NOW", ActionId::DryRoadsNow, "Dry"));
        v.push_back(makeAct("Force Lightning Flash", "WEATHER::FORCE_LIGHTNING_FLASH", ActionId::ForceLightningFlash, "Flash"));
        {   // Experimental: Leonida has no snow by default, so this lives in Advanced mode
            MenuItem snowTog = markNew(makeTog("Snow Cover (Experimental)", "Covers the ground in snow. Turn off to melt it away again", &s.rxSnowCover));
            snowTog.advanced = true;
            v.push_back(std::move(snowTog));
            MenuItem snowAmt = markNew(makeSldF("Snow Amount", "How thick the snow cover is while Snow Cover is on", &s.rxSnowAmount, 0.0f, 1.0f, 0.05f, "%.2f"));
            snowAmt.advanced = true;
            v.push_back(std::move(snowAmt));
        }
        v.push_back(markNew(makeDynCyc("Timecycle Modifier (4,564 — Searchable!)", "All 4,564 GTA VI timecycles across 49 XML files — press Enter/A to search", &s.metaTimecycleIdx, &features::meta_tuning::g_timecycleLabels)));
        v.push_back(markNew(makeSldF("Timecycle Intensity", "Modifier blend strength (0.0 - 2.0)", &s.metaTimecycleStrength, 0.0f, 2.0f, 0.05f, "%.2f")));
        v.push_back(markNew(makeAct("Apply Timecycle Modifier", "Applies selected GTA VI timecycle modifier & intensity", ActionId::MetaAtmoApplyTimecycle, "Apply TC")));
        v.push_back(markNew(makeAct("Clear Timecycle Modifier", "Resets screen grading back to vanilla", ActionId::MetaAtmoClearTimecycle, "Clear TC")));
        v.push_back(markNew(makeSldI("Atmosphere JSON Slot (1-10)", "Save/load slot in scripts\\ShadesPresets\\atmo_N.json", &s.metaAtmoPresetSlot, 1, 10, 1, "Slot %d")));
        v.push_back(markNew(makeAct("Save Atmosphere Preset JSON", "Saves current weather, timecycle & sea level to JSON", ActionId::MetaAtmoSaveJson, "Save JSON")));
        v.push_back(markNew(makeAct("Load Atmosphere Preset JSON", "Loads saved atmosphere JSON preset immediately", ActionId::MetaAtmoLoadJson, "Load JSON")));

        v.push_back(markNew(makeSec("OCEAN & FLOOD STUDIO")));
        v.push_back(markNew(makeSldF("Water Sea Level Offset (Direct)", "Raises or drains global Leonida water height (-100m to +120m)", &s.v2WaterOffset, -100.0f, 120.0f, 1.0f, "%+.0f m")));
        v.push_back(markNew(makeAct("Water Preset: Normal (0 m)", "Restores normal Leonida sea level (0 m)", ActionId::V2WaterPresetNormal, "0 m")));
        v.push_back(markNew(makeAct("Water Preset: Ankle Deep (+3 m)", "Floods streets ankle-deep (+3 m)", ActionId::V2WaterPresetAnkle, "+3 m")));
        v.push_back(markNew(makeAct("Water Preset: Flooded Vice City (+12 m)", "Submerges boulevards & beachfront (+12 m)", ActionId::V2WaterPresetFlood, "+12 m")));
        v.push_back(markNew(makeAct("Water Preset: Atlantis (+45 m)", "Turns Vice City into a sunken city (+45 m)", ActionId::V2WaterPresetAtlantis, "+45 m")));
        v.push_back(markNew(makeAct("Water Preset: Sky Ocean (+110 m)", "High-altitude skyscraper ocean (+110 m)", ActionId::V2WaterPresetSky, "+110 m")));
        v.push_back(markNew(makeAct("Water Preset: Dry Ocean (-100 m)", "Drains the entire ocean floor (-100 m)", ActionId::V2WaterPresetDry, "-100 m")));
        v.push_back(markNew(makeSldI("Ocean Storm Sea State (-1 def)", "Direct Beaufort sea wave state (0 calm -> 12 hurricane)", &s.v2SeaState, -1, 12, 1, "%d")));
        v.push_back(makeTog("Calm Ocean Around Player", "WEATHER::SET_WATER_CALM_ZONE_ENTITY(player)", &s.calmOcean));
        v.push_back(makeSldF("Wave Calm Decay Rate", "WEATHER::SET_OCEAN_WAVE_CALM_SCALER", &s.waveCalmDecay, 0.2f, 5.0f, 0.2f, "%.1fx"));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 7: RADIO ----
    {
        MenuTab tab{ "Radio", "Radio", nullptr, NOD_ICON_RADIO, {} };
        auto& v = tab.items;
        v.push_back(makeSec("RADIO STUDIO (143 STATIONS)"));
        v.push_back(markNew(makeDynCyc("All GTA VI Radio Stations (143 — Incl. Hidden!)", "24 wheel + 119 hidden stations from radio.json — press Enter/A to search", &s.metaRadioIdx, &features::meta_tuning::g_radioLabels)));
        v.push_back(markNew(makeAct("Unlock & Tune Selected Station (143)", "Unlocks & tunes chosen station (even hidden/mission stations!)", ActionId::MetaTuneRadioStation, "Tune")));
        v.push_back(makeTog("Mobile Radio (On Foot)", "AUDIO::SET_PED_MOBILE_RADIO", &s.mobileRadio));
        v.push_back(makeTog("Mute Police Scanner Audio", "AUDIO::SET_POLICE_SCANNER_ENABLED(false)", &s.mutePoliceScanner));
        v.push_back(makeTog("Mute Nearby NPC Chatter (Aura)", "AUDIO::STOP_PED_SPEAKING on nearby NPCs", &s.muteNpcChatterAura));
        v.push_back(makeSldF("Vehicle Stereo Volume Gain", "AUDIO::SET_ENTITY_RADIO_GAIN", &s.stereoGain, 0.0f, 1.0f, 0.05f, "%.2fx"));
        v.push_back(makeAct("Skip to Next Track", "AUDIO::SKIP_RADIO_FORWARD", ActionId::SkipNextTrack, "Next"));
        v.push_back(makeAct("Fast-Forward Track (+30s)", "AUDIO::ADVANCE_STATION(+30s)", ActionId::SeekTrackFwd30, "+30s"));
        v.push_back(makeAct("Rewind Track (-30s)", "AUDIO::SEEK_RADIO_STATION_TRACK(-30s)", ActionId::SeekTrackBack30, "-30s"));
        v.push_back(makeAct("Restart Current Track (0:00)", "AUDIO::SEEK_RADIO_STATION_TRACK(0.0f)", ActionId::RestartTrack0, "0:00"));
        v.push_back(makeAct("Broadcast to Nearby Cars", "AUDIO::TUNE_ENTITY_RADIO on nearby vehicles", ActionId::BroadcastStationNearby, "Sync"));
        v.push_back(makeAct("Mute Nearby Traffic Radios", "AUDIO::TURN_ENTITY_RADIO_OFF on nearby cars", ActionId::MuteNearbyTrafficRadios, "Mute"));
        v.push_back(makeAct("Unlock All Radio Stations", "AUDIO::UNLOCK_RADIO_STATION for all 26 stations", ActionId::UnlockAllRadios, "Unlock"));
        v.push_back(makeAct("Silence Nearby NPC Chatter", "Stops active speech on nearby NPCs", ActionId::SilenceNearbyNpcs, "Quiet"));
        v.push_back(makeAct("Skip Scripted Dialogue", "AUDIO::_STOP_ALL_SCRIPTED_CONVERSATIONS", ActionId::SkipScriptedDialogue, "Skip"));
        v.push_back(makeAct("Freeze Current Station", "AUDIO::FREEZE_RADIO_STATION", ActionId::FreezeStation, "Freeze"));
        v.push_back(makeAct("Unfreeze Current Station", "AUDIO::UNFREEZE_STATION", ActionId::UnfreezeStation, "Resume"));
        v.push_back(makeAct("Force Radio On", "AUDIO::SET_RADIO_ON", ActionId::ForceRadioOn, "On"));
        v.push_back(makeAct("Force Radio Off", "AUDIO::SET_RADIO_OFF", ActionId::ForceRadioOff, "Off"));
        v.push_back(makeAct("Turn Vehicle Radio On", "AUDIO::TURN_ENTITY_RADIO_ON", ActionId::VehRadioOn, "On"));
        v.push_back(makeAct("Turn Vehicle Radio Off", "AUDIO::TURN_ENTITY_RADIO_OFF", ActionId::VehRadioOff, "Off"));
        v.push_back(makeCyc("Dynamic Music Cue (15 Cues)", "All 15 verified Leonida score & activity music event hashes", &s.musicCueIdx, musicCueLabels));
        v.push_back(makeAct("Trigger Selected Music Cue", "AUDIO::PREPARE_MUSIC_EVENT + TRIGGER_MUSIC_EVENT_WITH_HASH", ActionId::TriggerMusicCue, "Play"));
        v.push_back(makeAct("Stop Dynamic Music", "AUDIO::CANCEL_MUSIC_EVENT on active music cue", ActionId::StopDynamicMusic, "Stop"));

        v.push_back(makeSec("SCANNER, SPEECH & HORNS"));
        v.push_back(makeAct("Scanner: Player APB Report", "AUDIO::PLAY_POLICE_SCANNER_PLAYER_REPORT", ActionId::ScannerPlayerApb, "Send"));
        v.push_back(makeAct("Scanner: Vehicle APB Report", "AUDIO::PLAY_POLICE_SCANNER_VEHICLE_REPORT", ActionId::ScannerVehicleApb, "Send"));
        v.push_back(makeAct("Scanner: Coord Dispatch", "AUDIO::PLAY_POLICE_SCANNER_COORD_REPORT", ActionId::ScannerCoordDispatch, "Send"));
        v.push_back(makeAct("Scanner: Dispatch Chirp", "AUDIO::PLAY_SCANNER_DISPATCH_CHIRP", ActionId::ScannerDispatchChirp, "Chirp"));
        v.push_back(makeCyc("Ambient Voice Line (Expanded Bank)", "Expanded Leonida protagonist & NPC speech context bank (spam-clickable)", &s.ambientSpeechIdx, speechLabels));
        v.push_back(makeAct("Speak Ambient Line Now", "AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE on player", ActionId::SpeakAmbientLine, "Speak"));
        v.push_back(makeAct("Stop Active Speech", "AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH", ActionId::StopActiveSpeech, "Stop"));
        v.push_back(makeTog("Persistent Car Conversations", "AUDIO::SET_VEHICLE_CONVERSATIONS_PERSIST", &s.persistentCarConv));
        v.push_back(makeTog("Mute Scripted NPC Chatter", "AUDIO::SET_IS_SCRIPTED_SPEECH_DISABLED", &s.muteScriptedNpcChatter));
        v.push_back(markNew(makeTog("Mute My Character", "Your character stops making comments, shouts and small talk", &s.rxMuteSpeech)));
        v.push_back(markNew(makeTog("Slurred Drunk Voice", "Your character talks like they've had a few too many", &s.rxDrunkVoice)));
        v.push_back(markNew(makeTog("Distant Police Sirens", "Adds far-off police sirens to the city soundscape", &s.rxDistantSirens)));
        v.push_back(makeTog("Vehicle Horn Enabled", "AUDIO::SET_HORN_ENABLED", &s.vehHornEnabled));

        v.push_back(makeSec("NOW PLAYING"));
        v.push_back(makeInf("Station", "Active tuned radio station", [](const HudSnapshot& h) { return std::string(h.radioStationName); }));
        v.push_back(makeInf("Track Progress", "Elapsed / duration", [](const HudSnapshot& h) {
            int e = (int)h.trackElapsed, d = (int)h.trackDuration;
            char b[48]; std::snprintf(b, sizeof(b), "%d:%02d / %d:%02d", e/60, e%60, d/60, d%60); return std::string(b);
        }));
        v.push_back(makeInf("Radio Status", "Active playback state", [](const HudSnapshot& h) { return std::string(h.radioActive ? "Playing" : "Off / Tuning"); }));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 8: SCENE CREATOR STUDIO (DEDICATED 4-ZONE WORKSPACE LAUNCHER) ----
    {
        MenuTab tab{ "Scene Creator Studio", "Scene Studio", "STUDIO", NOD_ICON_STAR, {}, true };
        auto& v = tab.items;
        v.push_back(markNew(makeAct("Open Director Studio Workspace", "Launches the bespoke 4-Zone Scene Creator UI (Top Transport, Asset/12-Set Deck, Outliner & 3D Gizmo Inspector)", ActionId::SceneOpenWorkspace, "OPEN STUDIO")));
        v.push_back(markNew(makeTog("Studio FreeCam (CAM FLY)", "Fly freely around your set (L-Stick/WASD, RT/LT, X/E place, Y/F freeze, R3/G pick)", &s.sceneStudioCam)));
        v.push_back(markNew(makeDynCyc("Scene Look Preset", "Weather + time of day for your shot (the clock is frozen so it holds). Saved inside .shades.json projects", &s.sceneEnvPresetIdx, const_cast<std::vector<std::string>*>(&shades::features::scene_creator::envPresetLabels()))));
        v.push_back(markNew(makeAct("Apply Scene Look", "Applies the Scene Look Preset above", ActionId::SceneApplyEnvPreset, "APPLY")));
        v.push_back(markNew(makeTog("Scene Asset Pictures", "Shows a picture of the selected vehicle / NPC / animal in Scene Studio (renders from rage.tools, baked into ShadesData/previews.spack)", &s.sceneShowPreview)));
        v.push_back(markNew(makeTog("Scene Auto-Save (Crash Backup)", "Backs up your scene to ShadesScenes/_autosave on a timer (only when something changed), instantly when Crash Recovery blocks a crash, and right before voice/scenario scans. Keeps the 8 newest. Restore via File > Load Last Autosave", &s.sceneAutosave)));
        v.push_back(markNew(makeSldI("Auto-Save Interval", "Minutes between timed scene backups", &s.sceneAutosaveMin, 1, 30, 1, "%d min")));
        v.push_back(markNew(makeAct("Load Last Autosave", "Restores the newest scene backup from ShadesScenes/_autosave (replaces the current scene)", ActionId::SceneLoadLastAutosave, "RESTORE")));
        v.push_back(markNew(makeTog("Scene Safe Mode (Stability)", "ON = Scene Editor uses only game natives; blocks direct engine writes (RGB/neon/livery, outfits, morphs, walk styles, vocals). Turn OFF to test those. Logged to ShadesScene.log", &s.sceneSafeMode)));
        v.push_back(markNew(makeTog("Disable Idle Cinematic Cam", "Prevents GTA VI from auto-entering AFK/idle protagonist cinematic camera while Scene Studio is active", &s.sceneDisableIdleCam)));
        v.push_back(markNew(makeTog("Show 3D Reticle & XYZ Gizmo", "Draws projected 3D ground ring, facing arrow, XYZ axis gizmo & FX beacons", &s.sceneShowReticle)));
        v.push_back(markNew(makeTog("Show Director Flight HUD", "Shows compact top bar with scene status & flight controls when Studio UI is hidden", &s.sceneShowDirectorHud)));
        v.push_back(markNew(makeInf("Active Scene", "Current studio scene name & staging mode", [](const HudSnapshot& h) {
            char b[96];
            std::snprintf(b, sizeof(b), "%s [%s]", h.sceneName, h.sceneFrozen ? "STAGING" : "LIVE");
            return std::string(b);
        })));
        v.push_back(markNew(makeInf("Scene Cast & Props", "Live count of placed vehicles, actors, props & FX", [](const HudSnapshot& h) {
            char b[80];
            std::snprintf(b, sizeof(b), "VEH:%d  NPC:%d  PRP:%d  FX:%d", h.sceneVehCount, h.sceneActorCount, h.scenePropCount, h.sceneFxCount);
            return std::string(b);
        })));
        g_tabs.push_back(std::move(tab));
    }

    // ---- TAB 9: SETTINGS ----
    {
        MenuTab tab{ "Settings", "Settings", nullptr, NOD_ICON_SETTINGS, {} };
        auto& v = tab.items;
        v.push_back(makeTog("Advanced Mode (Show All Options)", "Off = Simple mode: hides expert tuning tools so the menu is easier to use. On = every option.", &s.menuAdvancedMode));
        v.push_back(makeSec("SHADES UI & APPEARANCE"));
        v.push_back(makeCyc("Color Theme", "Live Shades v1 color palette (GTA VI Vice Sunset default!)", &s.themeIdx, {"GTA VI Vice Sunset","Shades Midnight","Carbon Ember","Cyber Emerald","Stealth Mono","Original Nod Slate"}));
        v.push_back(makeCyc("Menu Layout", "Switch between Sidebar Rail, Top Tabs, or Compact Trainer", &s.layoutIdx, {"Sidebar Rail","Top Tabs","Compact Trainer"}));
        v.push_back(makeCyc("Header Banner Style", "Live top header presentation style", &s.bannerStyleIdx, {"Shades Neon Pulse","Cyber Scanline","Minimal Glass","Carbon Sharp"}));
        v.push_back(makeSldF("Corner Rounding", "Window & card corner radius in px", &s.cornerRadius, 0.0f, 14.0f, 1.0f, "%.0f px"));
        v.push_back(makeSldF("Panel Opacity", "Overlay glass opacity", &s.panelAlpha, 0.70f, 0.98f, 0.02f, "%.0f%%"));
        v.push_back(makeTog("Animated Accent Shimmer", "Scans a live neon shimmer across the top hairline", &s.expShimmer));
        v.push_back(makeTog("Floating Active-Mods HUD", "Displays live toggled-on mods in a right-edge stack", &s.expActiveHud));
        v.push_back(makeTog("Spring Physics UI Motion", "Smooth dt-eased selection glide, tab slides & switches", &s.expSpring));
        v.push_back(makeTog("Compact Row Density", "Tightens row heights to fit more options per view", &s.expCompact));

        v.push_back(makeSec("INPUT, HUD & CONFIG"));
        v.push_back(makeTog("Lock Game Controls While Open", "shviDisableAllControls while menu is open", &s.lockControlsOpen));
        v.push_back(markNew(makeTog("Controller Menu Navigation", "Full XInput nav: D-Pad, A select, B back, LB/RB tabs, LT/RT fast scrub", &s.controllerMenuNav)));
        v.push_back(markNew(makeTog("Controller Open Combo (RB + Left)", "Press RB + D-Pad Left anytime to open or close Shades Menu on controller", &s.controllerOpenCombo)));
        v.push_back(makeTog("Live Mini-HUD (HP/Speed/FPS)", "Compact bottom-right telemetry HUD", &s.showMiniHud));
        v.push_back(makeTog("Auto-Match Units & 12h/24h", "Uses HUD::SHOULD_USE_METRIC / 24_HOUR_CLOCK", &s.autoMatchUnits));
        v.push_back(makeTog("2D Tactical Proximity Radar", "Real-time ped/vehicle proximity radar from world pools", &s.showTacticalRadar));
        v.push_back(makeTog("Top Compass Bearing Tape", "Live heading compass tape at top-center", &s.showTopCompass));
        v.push_back(makeTog("Live Aimed Entity Inspector HUD", "Shows model hash, resolved name, HP & distance of aimed entity", &s.showAimInspector));
        v.push_back(makeTog("Minimap Zoom Mode Override", "MAP::_SET_MINIMAP_ZOOM_OVERRIDE", &s.minimapZoomOverride));
        v.push_back(makeTog("Hide Aircraft Radar Altimeter", "MAP::_SET_MINIMAP_ALTIMETER_HIDE", &s.hideAltimeter));
        v.push_back(makeTog("Hide Target Info Cards", "HUD::_SET_SHOW_INFO_CARD(false)", &s.hideInfoCards));
        v.push_back(makeTog("Movie Subtitles Enabled", "HUD::ENABLE_MOVIE_SUBTITLES", &s.movieSubtitles));
        v.push_back(makeTog("Auto-Clear Loading Spinner", "GRAPHICS::BUSYSPINNER_OFF when busy", &s.autoClearSpinner));
        v.push_back(makeAct("Close Stuck UI / Phone Apps", "HUD::_CLOSE_ALL_UIAPPS", ActionId::CloseStuckUiApps, "Close"));
        v.push_back(makeAct("Clear Objective Banner", "HUD::_UILOG_CLEAR_CACHED_OBJECTIVE", ActionId::ClearObjectiveBanner, "Clear"));
        v.push_back(makeAct("Replay Objective Banner", "HUD::_UILOG_PRINT_CACHED_OBJECTIVE", ActionId::ReplayObjectiveBanner, "Replay"));
        v.push_back(makeAct("Force Dismiss Loading Screen", "HUD::SHUTDOWN_LOADING_SCREEN", ActionId::ForceDismissLoadingScreen, "Force"));
        v.push_back(makeTog("Show Live Game Blip Sprite (HUD)", "Draws live OOTB TXD::kTxdBlip texture sprite in top-right", &s.showLiveBlipSprite));
        v.push_back(makeCyc("Extra Toggle Key", "NodHostBridge::setToggleKeyVk shortcut", &s.extraToggleKeyIdx, {"Default (F4/Ins)","F5","F6","F7","F8","F9","F10"}));
        v.push_back(makeSldF("Menu UI Scale", "Scales Shades menu dimensions (0.80x - 1.35x)", &s.uiScale, 0.80f, 1.35f, 0.05f, "%.2fx"));
        v.push_back(makeSldF("Menu Position X", "Horizontal screen placement (0-100%)", &s.menuPosX, 0.0f, 100.0f, 5.0f, "%.0f%%"));
        v.push_back(makeSldF("Menu Position Y", "Vertical screen placement (0-100%)", &s.menuPosY, 0.0f, 100.0f, 5.0f, "%.0f%%"));
        v.push_back(makeAct("Reset Menu Position (Top-Right)", "Snaps menu to top-right corner", ActionId::ResetMenuPosTopRight, "Reset"));
        v.push_back(makeAct("Save Settings (ShadesMenu.ini)", "Writes theme, layout, HUD & toggles to ShadesMenu.ini", ActionId::SaveSettingsIni, "Save"));
        v.push_back(makeAct("Reset All Settings to Defaults", "Restores all toggles and UI layout to defaults", ActionId::ResetAllDefaults, "Reset"));

        v.push_back(makeSec("SAFETY & RECOVERY"));
        v.push_back(makeInf("Crash Protection", "Crashes the menu caught this session (the game kept running) and options it switched off", [](const HudSnapshot& h) {
            char b[96];
            std::snprintf(b, sizeof(b), "%u blocked | %u options off", static_cast<unsigned>(h.crashShieldSaved),
                          static_cast<unsigned>(shades::engine::feature_guard::optionsTurnedOff()));
            return std::string(b);
        }));
        v.push_back(makeInf("Switched Off After a Crash", "When an option crashes, only that option is turned off and everything else keeps working", [](const HudSnapshot&) {
            return crashedOptionsSummary();
        }));
        v.push_back(makeAct("Allow Crashed Options Again", "Lets options that were switched off after a crash run again and resumes any paused part of the menu", ActionId::ResetCrashShield, "Allow"));
        v.push_back(makeAct("PANIC RESET (Disable All Mods)", "Turns off every active option and restores your character, camera and filters (Ctrl+Backspace)", ActionId::PanicResetAll, "PANIC"));
        v.push_back(makeAct("Auto-Resolve Mod Conflicts", "Turns off one option of each pair that fights each other (e.g. Noclip + Free Cam)", ActionId::ResolveConflictsNow, "Fix"));
        v.push_back(markNew(makeTog("Native Firewall (Anti-Crash)", "Every risky game call (NPC/player tasks, scenarios, animations, speech) goes through one safety gate: blocks calls on deleted entities, delays task starts that come too soon after a hard clear, blocks speech replays in the same frame as a stop, and refuses anything in ShadesFreezeBlacklist.txt. Logged as FIREWALL in ShadesScene.log", &s.nativeFirewall)));
        v.push_back(markNew(makeInf("Firewall Activity", "Calls passed / delayed until safe / blocked / blacklisted this session", [](const HudSnapshot&) {
            const auto st = shades::engine::fw::stats();
            char b[96];
            std::snprintf(b, sizeof(b), "%u ok | %u delayed | %u blocked | %u blacklisted", st.passed, st.deferred, st.blocked, st.blacklisted);
            return std::string(b);
        })));
        v.push_back(markNew(makeTog("Crash Recovery (Anti-Crash)", "When the game is about to crash on a NULL or invalid pointer, abort just that game function and keep running (max 4x per spot, 24x per session). Every save is logged as CRASH-BLOCKED in ShadesScene.log. Save your scene after a block.", &s.crashRecovery)));
        v.push_back(makeSec("SCRIPTHOOK VI RUNTIME"));
        v.push_back(makeInf("Version / Build", "Shades Menu release version & SDK target", [](const HudSnapshot&) { return std::string("Shades ") + kShadesVersion + " (x64)"; }));
        v.push_back(markNew(makeInf("External Catalog", "Lazy background-loaded ShadesCatalog.json (zero startup stall)", [](const HudSnapshot& h) {
            return std::string(h.v2CatalogStatus);
        })));
        v.push_back(markNew(makeInf("ShadesData Packs", "External modular vi-data packs in scripts\\ShadesData\\", [](const HudSnapshot& h) {
            return std::string(h.sdataStatus);
        })));
        v.push_back(makeInf("Native Table", "shviGetNativeCount()", [](const HudSnapshot& h) {
            char b[48]; std::snprintf(b, sizeof(b), "%u handlers", h.nativeCount); return std::string(b);
        }));
        v.push_back(makeInf("Live Pools", "shviGetPoolLiveCount(0..2)", [](const HudSnapshot& h) {
            char b[64]; std::snprintf(b, sizeof(b), "P:%d V:%d O:%d S:%d", h.poolPeds, h.poolVehs, h.poolObjs, h.streamReqs); return std::string(b);
        }));
        v.push_back(makeInf("Script Loop", "shviGetTickCount()", [](const HudSnapshot& h) {
            char b[48]; std::snprintf(b, sizeof(b), "%llu (%.2fms)", (unsigned long long)h.scriptTicks, h.scriptTickMs); return std::string(b);
        }));
        v.push_back(makeInf("Controller", "Live XInput gamepad detection", [](const HudSnapshot& h) {
            return std::string(h.controllerConnected ? "Connected (RB + D-Pad Left)" : "Not detected");
        }));
        v.push_back(markNew(makeInf("Crash Shield (SEH + VEH)", "Intercepts mod faults & verified engine NULL-derefs so GTA VI keeps running", [](const HudSnapshot& h) {
            return std::to_string(h.crashShieldSaved) + " blocked | " + std::string(h.crashShieldLast);
        })));
        v.push_back(markNew(makeTog("Session Telemetry & Script Log", "Zero-lag log of actions, toasts, mission scripts (1Hz) & perf to ShadesSession.log", &s.sessionTelemetryLog)));
        v.push_back(markNew(makeAct("Mark Bug Snapshot (F10)", "Saves coords, active scripts, aimed & nearby entities to ShadesSession.log", ActionId::MarkBugSnapshot, "Mark")));
        v.push_back(markNew(makeAct("Dump Active Game Scripts", "Writes all running GtaThread script hashes to ShadesSession.log", ActionId::DumpActiveScripts, "Dump")));
        v.push_back(makeAct("Reload *.asi Plugins", "shviReloadPlugins()", ActionId::ReloadAsiPlugins, "Reload"));
        v.push_back(makeAct("Unload ScriptHookVI", "shviRequestUnload()", ActionId::UnloadScriptHook, "Unload"));
        g_tabs.push_back(std::move(tab));
    }

    // Convert every tab's top-level sections into clean drill-down subfolder cards.
    // adv = folder only shows in Advanced mode (Simple mode hides it).
    struct FolderMeta { const char* secKey; const char* title; const char* sub; bool adv; uint32_t icon; };
    static constexpr FolderMeta kFolderMeta[] = {
        { "SURVIVAL & VITALS", "Health & Protection", "God mode, immunity, buffs, stamina, stealth", false, NOD_ICON_HEART },
        { "BODY STATS & ATTRIBUTES (SAVE-PERSISTENT)", "Body Stats", "Muscle, weight, strength - kept between sessions", false, NOD_ICON_STAR },
        { "WARDROBE STUDIO (9,987 ITEMS & 353 OUTFITS)", "Clothing & Outfits", "Every clothing item, story outfits, bags", false, NOD_ICON_STAR },
        { "TATTOO STUDIO (1,458 TATTOOS)", "Tattoos", "Add or remove tattoos by body zone", false, NOD_ICON_STAR },
        { "BODY MORPH STUDIO (27 SLIDERS & SCALE)", "Body Shape", "Muscle, fat and frame sliders, body size", false, NOD_ICON_HEART },
        { "ANIMATIONS (113), EMOTES, WALKS & VOCALS", "Animations & Emotes", "Dances, emotes, facial moods, walk styles", false, NOD_ICON_BOLT },
        { "STATS EDITOR (214) & RELATIONSHIP / TEMPERAMENT", "Relationship & Stats", "Jason & Lucia bond, temperament, game stats", true, NOD_ICON_WRENCH },
        { "CURATED LOCATIONS (152)", "Popular Locations", "Hand-picked landmarks, safehouses and hangouts", false, NOD_ICON_HOUSE },
        { "MLO INTERIORS (1,357) & WORLD LOCATIONS (879)", "Interiors & Streets", "Go inside buildings or to any street or region", false, NOD_ICON_HOUSE },
        { "DIRECT ARMORY (142 WEAPONS) & INVENTORY ITEMS", "Get Weapons & Items", "Every weapon, attachments and inventory items", false, NOD_ICON_GUN },
        { "LIVE WEAPON BALLISTICS STUDIO (META TUNER)", "Weapon Tuning", "Damage, fire rate, recoil and projectile editor", true, NOD_ICON_GUN },
        { "VEHICLE CUSTOMIZER & TUNING STUDIO", "Customize Vehicle", "Parts, paint, neon, liveries and custom builds", false, NOD_ICON_WRENCH },
        { "LIVE VEHICLE HANDLING STUDIO (CHandlingData)", "Handling Editor", "Fine-tune grip, gravity, downforce and drift", true, NOD_ICON_CAR },
        { "SHADESDATA OBJECT STUDIO (26,531 PROPS)", "All Props Library", "Every prop in the game, snapped to the ground", false, NOD_ICON_STAR },
        { "WEATHER, ATMOSPHERE & TIMECYCLES (168 / 4,564)", "Weather & Sky", "Weather types, storms, wind, rain and visual filters", false, NOD_ICON_WEATHER },
        { "OCEAN & FLOOD STUDIO", "Ocean & Flooding", "Raise or drain the sea, waves and floods", false, NOD_ICON_WORLD },
        { "STORY MISSION LAUNCHER (145 MISSIONS)", "Story Missions", "Start, skip, restart or quit story missions", false, NOD_ICON_STAR },
        { "ENCOUNTERS & SIDE CONTENT", "Encounters & Side Content", "352 random encounters, strangers, robberies, hideouts, activities", false, NOD_ICON_WORLD },
        { "MACRO SCRIPT RUNNER (.MS SCRIPTS)", "Macro Scripts", "Run your own .ms automation scripts", true, NOD_ICON_WRENCH },
        { "MOVEMENT POWERS & COMBAT", "Movement & Powers", "Super run, super jump, melee powers", false, NOD_ICON_BOLT },
        { "WANTED, LAW & FACTIONS", "Wanted Level & Gangs", "Never wanted, police, gang relations", false, NOD_ICON_GUN },
        { "PARTNER AI (JASON / LUCIA)", "Partner (Jason / Lucia)", "Make your partner invincible, armed, give orders", false, NOD_ICON_HEART },
        { "ACTIONS, SCENARIOS, ARMOUR & QOL", "Actions & Poses", "Ragdoll, world poses, armour and handy extras", false, NOD_ICON_WRENCH },
        { "CHARACTER SWAP (STORY + ALL LIVE NPCS & ANIMALS)", "Change Character", "Play as story characters, any NPC or animal", false, NOD_ICON_STAR },
        { "MINIGAMES, ARCADES & ACTIVITIES", "Activities & Secrets", "Minigames, every named place and hidden secrets", false, NOD_ICON_WAYPOINT },
        { "ECONOMY & REAL CASH (WALLET / BANK / POCKET)", "Money", "Add cash to your wallet, bank or pocket", false, NOD_ICON_BOLT },
        { "SKILLS, UNLOCKS & MINIGAMES", "Skills & Unlocks", "Max skills, unlock awards, minigame helpers", false, NOD_ICON_WRENCH },
        { "QUICK TELEPORT & SAVED SLOTS", "Quick Teleport", "Waypoint, nearest car and your saved spots", false, NOD_ICON_WAYPOINT },
        { "MAP PINS & ON-SCREEN MARKERS", "Map Pins", "Drop up to 8 pins, GPS route or warp to them, see them on screen", false, NOD_ICON_WAYPOINT },
        { "KEYPAD & SAFE CODES (21 LOCATIONS)", "Keypad & Safe Codes", "Show codes nearby, warp to locked doors and safes", false, NOD_ICON_STAR },
        { "NOCLIP, MAP & LIVE COORDS", "Noclip & Map", "Fly through walls, reveal the map, coordinates", false, NOD_ICON_BOLT },
        { "LOADOUTS, AMMO & EXPLOSIONS", "Loadouts & Ammo", "Weapon kits, infinite ammo, explosive rounds", false, NOD_ICON_GUN },
        { "SPECIAL GUNS & TELEKINESIS", "Special Guns", "Gravity gun, telekinesis and fun guns", false, NOD_ICON_BOLT },
        { "AIM ASSIST & CROSSHAIR", "Aim & Gun Handling", "Aim assist, crosshair, gun handling", false, NOD_ICON_WAYPOINT },
        { "ADVANCED COMBAT & BALLISTICS", "Advanced Combat", "One-hit kills, triggerbot, hit markers", true, NOD_ICON_GUN },
        { "PROTECTION, SHADERS & REPAIR", "Protection & Repair", "Invincible, fuel, upgrades, repair and cleaning", false, NOD_ICON_WRENCH },
        { "HANDLING, BOOST, STUNTS & AUTOPILOT", "Driving, Boost & Stunts", "Boost, fly mode, stunts, cruise and autopilot", false, NOD_ICON_BOLT },
        { "UTILITIES, SEATS, DOORS, ELS & TOW", "Doors, Seats & Lights", "Doors, windows, sirens, seats and towing", false, NOD_ICON_CAR },
        { "PHYSICS & TIME", "Calm, Slow-Mo & Gravity", "Calm the city, slow motion, gravity", false, NOD_ICON_BOLT },
        { "CROWD & CHAOS SANDBOX (SUBFOLDERS)", "Chaos & Crowds", "Vortexes, explosions, crowd waves and more", false, NOD_ICON_STAR },
        { "CAMERA, FILTERS & VISUALS", "Camera & Filters", "Field of view, night vision, detail and camera", false, NOD_ICON_STAR },
        { "ESP, RARE ANIMALS & CHAMS", "ESP & Wallhack", "See people, vehicles and rare animals through walls", false, NOD_ICON_WAYPOINT },
        { "POPULATION", "Traffic & Pedestrians", "Ghost town, empty roads, crowd density and mood", false, NOD_ICON_WORLD },
        { "PARTICLE FX & GHOST RIDER", "Particle Effects", "Ghost Rider, looping and burst effects", false, NOD_ICON_BOLT },
        { "FREECAM & RT GRAPHICS CONTROLS", "Free Camera & Graphics", "Free camera, thermal vision, hide HUD", false, NOD_ICON_STAR },
        { "ENGINE TWEAKS (23 GAMEPLAY MODS)", "Engine Tweaks", "Low-level gameplay and AI tweaks", true, NOD_ICON_WRENCH },
        { "VEHICLES SPAWNER", "Spawn Vehicles", "Spawn any vehicle and get in", false, NOD_ICON_CAR },
        { "NPCS & SPAWNED BODYGUARDS", "Spawn People & Bodyguards", "Spawn NPCs or armed bodyguards", false, NOD_ICON_HEART },
        { "ANIMALS SPAWNER", "Spawn Animals", "Spawn any animal species", false, NOD_ICON_WORLD },
        { "OBJECTS & PROPS SPAWNER", "Spawn Props", "Spawn props and loot objects", false, NOD_ICON_STAR },
        { "WEAPONS, PICKUPS & CLEANUP", "Pickups & Cleanup", "Drop weapon kits, delete what you spawned", false, NOD_ICON_GUN },
        { "OBJECT SPOONER & ATTACHMENT", "Edit & Attach Objects", "Move, freeze or attach spawned objects", true, NOD_ICON_WRENCH },
        { "CLOCK & CALENDAR", "Time of Day", "Set the time, freeze the clock, seasons", false, NOD_ICON_STAR },
        { "RADIO STUDIO (143 STATIONS)", "Radio Stations", "Every station including hidden ones, music cues", false, NOD_ICON_RADIO },
        { "SCANNER, SPEECH & HORNS", "Police Scanner & Voices", "Scanner reports, voice lines and horns", false, NOD_ICON_BOLT },
        { "NOW PLAYING", "Now Playing", "Current station and track", false, NOD_ICON_STAR },
        { "SHADES UI & APPEARANCE", "Look & Layout", "Themes, layout and animations", false, NOD_ICON_STAR },
        { "INPUT, HUD & CONFIG", "Controls & HUD", "Controller, HUD extras, menu size and position", false, NOD_ICON_SETTINGS },
        { "SAFETY & RECOVERY", "Safety & Recovery", "Crash protection, panic reset, conflict fixer", false, NOD_ICON_HEART },
        { "SCRIPTHOOK VI RUNTIME", "Developer & Diagnostics", "Logs, live counters, script tools, unload", true, NOD_ICON_WRENCH }
    };

    for (auto& tab : g_tabs) {
        if (tab.items.empty()) continue;
        std::vector<MenuItem> folded;
        MenuItem* curFolder = nullptr;
        for (auto& it : tab.items) {
            if (it.type == ItemType::Section) {
                const char* title = it.label;
                const char* sub = "";
                uint32_t icon = tab.iconId;
                bool adv = false;
                for (const auto& m : kFolderMeta) {
                    if (std::strcmp(m.secKey, it.label) == 0) { title = m.title; sub = m.sub; icon = m.icon; adv = m.adv; break; }
                }
                folded.push_back(makeFld(title, sub, icon, {}));
                curFolder = &folded.back();
                curFolder->isNew = it.isNew;
                curFolder->advanced = adv;
            } else if (curFolder) {
                curFolder->children.push_back(std::move(it));
            } else {
                folded.push_back(std::move(it));
            }
        }
        tab.items = std::move(folded);
    }

    // Dedicated Bookmarks, Recents & Keybinds Tab (inserted right after Player for 1-click access!)
    {
        MenuTab bmTab{ "Bookmarked Options, Recents & Keybinds", "Bookmarks", "SAVED", NOD_ICON_STAR, {}, true };
        if (g_tabs.size() >= 1) g_tabs.insert(g_tabs.begin() + 1, std::move(bmTab));
        else g_tabs.push_back(std::move(bmTab));
    }

    organizeMenuTree();
    rebuildGlobalIndex();
    g_treeBuilt = true;
    selectFirstNonSection();
}

// ============================================================================
// SEH CrashShield Wrappers for Bespoke Scene Studio DX12 UI
// ============================================================================
// Proxy draw API that counts pushClip/popClip, so if a fault interrupts the Studio UI mid-frame we can
// pop the clip rects it left behind instead of handing the host renderer an unbalanced clip stack.
static const NodDrawApi* g_clipRealApi = nullptr;
static int               g_clipDepth = 0;
static void countingPushClip(void* u, float x, float y, float w, float h) {
    ++g_clipDepth;
    g_clipRealApi->pushClip(u, x, y, w, h);
}
static void countingPopClip(void* u) {
    if (g_clipDepth <= 0) return;   // never pop more than we pushed
    --g_clipDepth;
    g_clipRealApi->popClip(u);
}
static NodDrawApi makeClipCountingApi(const NodDrawApi* d) {
    NodDrawApi p = *d;
    g_clipRealApi = d;
    g_clipDepth = 0;
    p.pushClip = &countingPushClip;
    p.popClip  = &countingPopClip;
    return p;
}
static void rebalanceClips(const NodDrawApi* d) {
    while (g_clipDepth > 0) { --g_clipDepth; d->popClip(d->user); }
}

static bool sehRenderStudioOverlaysRaw(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                                       unsigned long* outCode, uintptr_t* outAddr) {
    __try {
        studio::renderViewportOverlays(d, in, hud, dt, animTime);
        return true;
    } __except (*outCode = GetExceptionCode(),
                *outAddr = reinterpret_cast<uintptr_t>((GetExceptionInformation())->ExceptionRecord->ExceptionAddress),
                EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehRenderStudioOverlays(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime) {
    shades::engine::scene_log::PhaseScope ph(shades::engine::scene_log::Role::Render, "ui.studioOverlays");
    NodDrawApi proxy = makeClipCountingApi(d);
    unsigned long code = 0; uintptr_t addr = 0;
    const bool ok = sehRenderStudioOverlaysRaw(&proxy, in, hud, dt, animTime, &code, &addr);
    rebalanceClips(d);
    if (!ok) {
        static int s_logged = 0;
        if (s_logged++ < 3) {
            char b[128]{};
            std::snprintf(b, sizeof(b), "[ShadesMenu] CrashShield UI: caught exception 0x%08lX in StudioOverlays", code);
            shviLog(b);
            shades::engine::scene_log::reportCaughtFault("UI:StudioOverlays", code, addr);
        }
    }
    return ok;
}

static bool sehRenderStudioWorkspaceRaw(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                                        bool padConn, bool padX, bool padY, bool& outExit,
                                        unsigned long* outCode, uintptr_t* outAddr) {
    __try {
        outExit = studio::renderStudioWorkspace(d, in, hud, dt, animTime, padConn, padX, padY);
        return true;
    } __except (*outCode = GetExceptionCode(),
                *outAddr = reinterpret_cast<uintptr_t>((GetExceptionInformation())->ExceptionRecord->ExceptionAddress),
                EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehRenderStudioWorkspace(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                                     bool padConn, bool padX, bool padY, bool& outExit) {
    outExit = false;
    shades::engine::scene_log::PhaseScope ph(shades::engine::scene_log::Role::Render, "ui.studioWorkspace");
    NodDrawApi proxy = makeClipCountingApi(d);
    unsigned long code = 0; uintptr_t addr = 0;
    const bool ok = sehRenderStudioWorkspaceRaw(&proxy, in, hud, dt, animTime, padConn, padX, padY, outExit, &code, &addr);
    rebalanceClips(d);
    if (!ok) {
        char b[160]{};
        std::snprintf(b, sizeof(b), "[ShadesMenu] CrashShield UI: caught exception 0x%08lX in StudioWorkspace — closing workspace safely", code);
        shviLog(b);
        shades::engine::scene_log::reportCaughtFault("UI:StudioWorkspace", code, addr);
        outExit = true;
    }
    return ok;
}

// ============================================================================
// Live DX12 HUD Overlays (Rendered via NodDrawApi)
// ============================================================================
static void renderHudOverlays(const NodDrawApi* d, const NodInput* in, const Theme& th, const HudSnapshot& hud, float dt) {
    const float W = in->screenW;
    const float H = in->screenH;
    const float sc = std::clamp(in->dpiScale, 0.75f, 2.0f);

    // 1. DX12 ESP Overlay (projected by Script Fiber via shviGetRenderViewProj)
    if (!hud.espItems.empty() && g_state.espDrawModeIdx != 1) {
        static constexpr float kEspCols[4][3] = {
            {0.48f,0.73f,0.64f}, {0.22f,0.74f,0.97f}, {0.96f,0.62f,0.04f}, {0.94f,0.27f,0.27f}
        };
        const float* baseC = kEspCols[std::clamp(g_state.espColorThemeIdx, 0, 3)];
        const float trimX = (float)g_state.espSyncTrim;
        for (const auto& e : hud.espItems) {
            NodColor c = col(baseC, 0.92f);
            if (e.kind == 3) c = colRgb(1.0f, 0.82f, 0.15f, 0.98f); // Legendary/Mutated gold!
            else if (e.kind == 2) c = col(th.success, 0.92f);
            else if (e.kind == 4) c = col(th.accent2, 0.90f);

            const float ex = e.sx * W + trimX;
            const float ey = e.sy * H;
            const float bw = std::clamp(1800.0f / std::max(8.0f, e.dist), 14.0f, 84.0f) * sc;
            const float bh = (e.kind == 1 ? bw * 0.72f : bw * 1.45f);
            d->strokeRect(d->user, ex - bw * 0.5f, ey - bh * 0.5f, bw, bh, c, 1.3f, 2.0f);

            if (g_state.espSnaplines) {
                d->drawLine(d->user, W * 0.5f, H - 10.0f, ex, ey + bh * 0.5f, 1.0f, colRgb(c.r, c.g, c.b, 0.35f));
            }
            if (g_state.espShowNames && e.label[0] != '\0') {
                char tag[96];
                std::snprintf(tag, sizeof(tag), "%s %.0fm", e.label, e.dist);
                float tw = d->measureText(d->user, 11.0f * sc, tag) + 8.0f;
                d->fillRect(d->user, ex - tw * 0.5f, ey - bh * 0.5f - 17.0f * sc, tw, 15.0f * sc, col(th.bg, 0.78f), 3.0f);
                drawTextCenter(d, ex, ey - bh * 0.5f - 15.0f * sc, 11.0f * sc, c, tag);
            }
        }
    }

    // 1b. Map Pin beacons (projected on the script thread; kind = slot, hp = 1 for the selected pin)
    if (!hud.rxPinBeacons.empty() && g_state.rxPinBeacons) {
        for (const auto& e : hud.rxPinBeacons) {
            if (!std::isfinite(e.sx) || !std::isfinite(e.sy) || !std::isfinite(e.dist)) continue;
            const bool sel = (e.hp == 1);
            const NodColor c = sel ? col(th.accent, 0.98f) : colRgb(0.96f, 0.96f, 0.98f, 0.90f);
            const float px = e.sx * W, py = e.sy * H;
            const float r = (sel ? 9.0f : 7.0f) * sc;
            // Diamond marker with a short stem pointing at the spot
            d->drawLine(d->user, px, py - r, px + r, py, 2.0f * sc, c);
            d->drawLine(d->user, px + r, py, px, py + r, 2.0f * sc, c);
            d->drawLine(d->user, px, py + r, px - r, py, 2.0f * sc, c);
            d->drawLine(d->user, px - r, py, px, py - r, 2.0f * sc, c);
            d->fillRect(d->user, px - 2.0f * sc, py - 2.0f * sc, 4.0f * sc, 4.0f * sc, c, 1.0f);
            char tag[96];
            if (e.dist >= 1000.0f) std::snprintf(tag, sizeof(tag), "%s  %.1f km", e.label, e.dist / 1000.0f);
            else                   std::snprintf(tag, sizeof(tag), "%s  %.0f m", e.label, e.dist);
            const float fs = 11.0f * sc;
            const float tw = d->measureText(d->user, fs, tag) + 10.0f * sc;
            const float ty = py - r - 19.0f * sc;
            d->fillRect(d->user, px - tw * 0.5f, ty, tw, 15.0f * sc, col(th.bg, sel ? 0.88f : 0.72f), 3.0f);
            if (sel) d->fillRect(d->user, px - tw * 0.5f, ty + 13.0f * sc, tw, 2.0f * sc, c, 1.0f);
            drawTextCenter(d, px, ty + 2.0f * sc, fs, c, tag);
        }
    }

    // 2. Center Crosshair & Aim FOV Circle
    if (g_state.showAimFovCircle) {
        const float rad = g_state.aimFovDeg * (H / 90.0f);
        const int segs = 40;
        const NodColor cc = col(th.accent, 0.55f);
        for (int i = 0; i < segs; ++i) {
            float a0 = (i / (float)segs) * 6.2831853f;
            float a1 = ((i + 1) / (float)segs) * 6.2831853f;
            d->drawLine(d->user, W * 0.5f + std::cos(a0) * rad, H * 0.5f + std::sin(a0) * rad,
                                 W * 0.5f + std::cos(a1) * rad, H * 0.5f + std::sin(a1) * rad, 1.2f, cc);
        }
    }
    if (g_state.showCenterCrosshair) {
        const float cx = W * 0.5f, cy = H * 0.5f, g = 4.0f * sc, l = 10.0f * sc;
        const NodColor cc = col(th.accent2, 0.92f);
        d->drawLine(d->user, cx - l, cy, cx - g, cy, 1.5f, cc);
        d->drawLine(d->user, cx + g, cy, cx + l, cy, 1.5f, cc);
        d->drawLine(d->user, cx, cy - l, cx, cy - g, 1.5f, cc);
        d->drawLine(d->user, cx, cy + g, cx, cy + l, 1.5f, cc);
    }
    if (g_state.wpnHitmarkers && hud.hitmarkerAlpha > 0.01f) {
        const float cx = W * 0.5f, cy = H * 0.5f;
        const float g = 5.0f * sc, l = 13.0f * sc;
        const NodColor hc = colRgb(1.0f, 0.92f, 0.28f, std::clamp(hud.hitmarkerAlpha, 0.0f, 1.0f));
        d->drawLine(d->user, cx - l, cy - l, cx - g, cy - g, 2.0f * sc, hc);
        d->drawLine(d->user, cx + g, cy - g, cx + l, cy - l, 2.0f * sc, hc);
        d->drawLine(d->user, cx - l, cy + l, cx - g, cy + g, 2.0f * sc, hc);
        d->drawLine(d->user, cx + g, cy + g, cx + l, cy + l, 2.0f * sc, hc);
    }

    // 3. Top Compass Bearing Tape (yields cleanly to Top Studio Transport Bar when Studio Workspace is open)
    const bool studioWorkspaceVis = g_menuOpen.load() && g_state.sceneWorkspaceOpen;
    if (g_state.showTopCompass && !studioWorkspaceVis) {
        static constexpr const char* kDirs[8] = {"N","NE","E","SE","S","SW","W","NW"};
        int dIdx = ((int)std::round(hud.headingDeg / 45.0f)) & 7;
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s  •  %s  [%.0f deg]  •  %s",
            kDirs[(dIdx + 7) & 7], kDirs[dIdx], hud.headingDeg, kDirs[(dIdx + 1) & 7]);
        float cw = 210.0f * sc, ch = 24.0f * sc, cx = (W - cw) * 0.5f, cy = 12.0f * sc;
        d->fillRect(d->user, cx, cy, cw, ch, col(th.bg, 0.78f), 12.0f * sc);
        d->strokeRect(d->user, cx, cy, cw, ch, col(th.border, 0.55f), 1.0f, 12.0f * sc);
        d->fillRect(d->user, W * 0.5f - 1.5f, cy, 3.0f, 5.0f * sc, col(th.accent, 1.0f), 1.5f);
        drawTextCenter(d, W * 0.5f, cy + 5.0f * sc, 11.5f * sc, col(th.text, 0.94f), buf);
    }

    // 3B. Bespoke 3D Viewport Studio Overlays (SEH-guarded: Ground Ring + Facing Arrow, 3D XYZ Axis Gizmo, 3D FX Beacons, Flight Bar)
    sehRenderStudioOverlays(d, in, hud, dt, g_time);

    // 4. Right-Edge Stack: Floating Active-Mods HUD (hidden while Studio Right Dock is visible!)
    float rightY = 16.0f * sc;
    if (g_state.expActiveHud && !studioWorkspaceVis) {
        static std::vector<const char*> s_cachedActive;
        static float s_activeCacheTimer = 10.0f;
        s_activeCacheTimer += dt;
        // Walking the whole menu tree is the costly part: 10 Hz while the menu is open (toggles show up
        // within a blink), ~3 Hz otherwise, instead of every frame.
        if (s_activeCacheTimer >= (g_menuOpen.load() ? 0.10f : 0.35f)) {
            s_activeCacheTimer = 0.0f;
            s_cachedActive.clear();
            for (size_t i = 0; i < g_tabs.size(); ++i) {
                if (i + 1 == g_tabs.size()) continue; // skip Settings toggles
                collectActiveLabels(g_tabs[i].items, s_cachedActive, 8);
            }
        }
        if (!s_cachedActive.empty()) {
            char hdr[32];
            std::snprintf(hdr, sizeof(hdr), "SHADES ACTIVE (%zu)", s_cachedActive.size());
            float hw = d->measureText(d->user, 10.5f * sc, hdr) + 16.0f * sc;
            d->fillRect(d->user, W - hw - 14.0f * sc, rightY, hw, 19.0f * sc, col(th.accent, 0.22f), 5.0f);
            drawTextRight(d, W - 22.0f * sc, rightY + 3.5f * sc, 10.5f * sc, col(th.accent2, 1.0f), hdr);
            rightY += 23.0f * sc;

            for (const char* lbl : s_cachedActive) {
                float pw = d->measureText(d->user, 11.0f * sc, lbl) + 20.0f * sc;
                d->fillRect(d->user, W - pw - 14.0f * sc, rightY, pw, 20.0f * sc, col(th.bg, 0.80f), 5.0f);
                d->fillRect(d->user, W - 17.0f * sc, rightY + 3.0f * sc, 3.0f * sc, 14.0f * sc, col(th.accent, 0.95f), 1.5f);
                drawTextRight(d, W - 23.0f * sc, rightY + 4.0f * sc, 11.0f * sc, col(th.text, 0.93f), lbl);
                rightY += 23.0f * sc;
            }
            rightY += 6.0f * sc;
        }
    }

    if (g_state.showTacticalRadar) {
        const float rs = 110.0f * sc, rx = W - rs - 14.0f * sc, ry = rightY;
        d->fillRect(d->user, rx, ry, rs, rs, col(th.bg, 0.82f), 8.0f);
        d->strokeRect(d->user, rx, ry, rs, rs, col(th.accent, 0.6f), 1.0f, 8.0f);
        d->drawLine(d->user, rx + rs * 0.5f, ry + 5.0f, rx + rs * 0.5f, ry + rs - 5.0f, 1.0f, col(th.border, 0.35f));
        d->drawLine(d->user, rx + 5.0f, ry + rs * 0.5f, rx + rs - 5.0f, ry + rs * 0.5f, 1.0f, col(th.border, 0.35f));
        float ang = g_time * 2.2f;
        d->drawLine(d->user, rx + rs * 0.5f, ry + rs * 0.5f,
                    rx + rs * 0.5f + std::cos(ang) * rs * 0.44f, ry + rs * 0.5f + std::sin(ang) * rs * 0.44f,
                    1.2f, col(th.accent2, 0.55f));
        d->fillRect(d->user, rx + rs * 0.5f - 3.0f, ry + rs * 0.5f - 3.0f, 6.0f, 6.0f, col(th.success, 1.0f), 3.0f);
        for (const auto& dot : hud.radarDots) {
            float px = rx + rs * 0.5f + std::clamp(dot.dx, -0.92f, 0.92f) * (rs * 0.46f);
            float py = ry + rs * 0.5f - std::clamp(dot.dy, -0.92f, 0.92f) * (rs * 0.46f);
            NodColor dc = dot.kind == 1 ? col(th.accent2, 0.95f) : (dot.kind == 2 ? col(th.warn, 0.95f) : col(th.accent, 0.95f));
            d->fillRect(d->user, px - 2.0f, py - 2.0f, 4.0f, 4.0f, dc, 2.0f);
        }
        rightY += rs + 10.0f * sc;
    }

    if (g_state.showAimInspector && hud.hasAimedEntity) {
        const float iw = 230.0f * sc, ih = 46.0f * sc, ix = W - iw - 14.0f * sc, iy = rightY;
        const char* tStr = hud.aimedType == 2 ? "VEHICLE" : (hud.aimedType == 1 ? "PED" : "OBJECT");
        char l1[96], l2[96];
        std::snprintf(l1, sizeof(l1), "%s | 0x%llX | %.1fm", tStr, (unsigned long long)hud.aimedModelHash, hud.aimedDist);
        std::snprintf(l2, sizeof(l2), "%s  •  HP %d/%d", hud.aimedName[0] ? hud.aimedName : "Unknown", hud.aimedHp, hud.aimedMaxHp);
        d->fillRect(d->user, ix, iy, iw, ih, col(th.bg, 0.85f), 8.0f);
        d->strokeRect(d->user, ix, iy, iw, ih, col(th.accent2, 0.65f), 1.0f, 8.0f);
        d->drawText(d->user, ix + 10.0f * sc, iy + 7.0f * sc, 11.0f * sc, col(th.accent2, 1.0f), l1);
        d->drawText(d->user, ix + 10.0f * sc, iy + 24.0f * sc, 11.0f * sc, col(th.text, 0.92f), l2);
    }

    // 5. Proximity Keypad HUD
    if (g_state.keypadProximityHud && hud.hasNearKeypad) {
        const float kw = 225.0f * sc, kh = 44.0f * sc, kx = W - kw - 14.0f * sc, ky = H - 110.0f * sc;
        char l2[64];
        std::snprintf(l2, sizeof(l2), "CODE: %s  (%.0fm)", hud.nearKeypadCode, hud.nearKeypadDist);
        d->fillRect(d->user, kx, ky, kw, kh, col(th.bg, 0.88f), 8.0f);
        d->strokeRect(d->user, kx, ky, kw, kh, col(th.accent, 0.75f), 1.0f, 8.0f);
        d->drawText(d->user, kx + 10.0f * sc, ky + 6.0f * sc, 10.5f * sc, col(th.muted, 0.95f), hud.nearKeypadLabel);
        d->drawText(d->user, kx + 10.0f * sc, ky + 22.0f * sc, 12.5f * sc, col(th.success, 1.0f), l2);
    }

    // 6. Ultra-Minimalistic Car-Only Speedometer (Bottom-Right — hidden on foot!)
    if (g_state.showMiniHud && hud.inVehicle) {
        float spd = hud.useMetric ? (hud.speedMps * 3.6f) : (hud.speedMps * 2.23694f);
        char numBuf[16];
        std::snprintf(numBuf, sizeof(numBuf), "%.0f", std::max(0.0f, spd));
        const char* unitStr = hud.useMetric ? "KM/H" : "MPH";

        const float numSz  = 34.0f * sc;
        const float unitSz = 10.5f * sc;
        const float rightEdge = W - 24.0f * sc;
        const float baseY     = H - 56.0f * sc;

        // Crisp subtle drop shadow + bold white numerals (zero bulky box!)
        drawTextRight(d, rightEdge + 1.5f, baseY + 1.5f, numSz, colRgb(0, 0, 0, 0.72f), numBuf);
        drawTextRight(d, rightEdge,        baseY,        numSz, colRgb(1.0f, 1.0f, 1.0f, 0.98f), numBuf);

        // Minimal uppercase unit + razor-thin translucent speed hairline underneath
        const float lineW = 78.0f * sc;
        const float lineX = rightEdge - lineW;
        const float lineY = baseY + 35.0f * sc;
        float pct = std::clamp(hud.speedMps / 75.0f, 0.0f, 1.0f);
        d->fillRect(d->user, lineX, lineY, lineW, 2.0f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.20f), 1.0f);
        if (pct > 0.01f) {
            d->fillRect(d->user, lineX + lineW * (1.0f - pct), lineY, lineW * pct, 2.0f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.92f), 1.0f);
        }
        drawTextRight(d, rightEdge + 1.0f, lineY + 4.0f * sc + 1.0f, unitSz, colRgb(0, 0, 0, 0.65f), unitStr);
        drawTextRight(d, rightEdge,        lineY + 4.0f * sc,        unitSz, colRgb(1.0f, 1.0f, 1.0f, 0.76f), unitStr);
    }

    // 7. Overhauled GTA VI Minimalist Notification Toasts (Sharp 2px glass, crisp white left bar, hairline timer)
    float toastY = H - ((g_state.showMiniHud && hud.inVehicle) ? 104.0f : 48.0f) * sc;
    for (int i = (int)g_toasts.size() - 1; i >= 0; --i) {
        g_toasts[i].timer -= dt;
        g_toasts[i].slide = g_state.expSpring ? g_toasts[i].slide * std::pow(0.0005f, dt) : 0.0f;
        if (g_toasts[i].timer <= 0.0f) g_toasts.erase(g_toasts.begin() + i);
    }
    for (size_t i = 0; i < g_toasts.size(); ++i) {
        const auto& ts = g_toasts[i];
        float ta = std::clamp(ts.timer * 3.0f, 0.0f, 1.0f);
        float tw = std::min(360.0f * sc, std::max(170.0f * sc, d->measureText(d->user, 11.8f * sc, ts.text.c_str()) + 34.0f * sc));
        float thh = 34.0f * sc;
        float tx = W - tw - 20.0f * sc + ts.slide;
        float ty = toastY - (float)i * (thh + 6.0f * sc);
        // Clean GTA VI dark-plum translucent slab (2px sharp corners) + crisp pure white left bar
        d->fillRect(d->user, tx + 2.0f, ty + 3.0f, tw, thh, colRgb(0, 0, 0, 0.36f * ta), 2.0f);
        d->fillRect(d->user, tx, ty, tw, thh, colRgb(26/255.f, 11/255.f, 38/255.f, 0.90f * ta), 2.0f);
        d->strokeRect(d->user, tx, ty, tw, thh, colRgb(1.0f, 1.0f, 1.0f, 0.16f * ta), 1.0f, 2.0f);
        d->fillRect(d->user, tx, ty, 3.0f * sc, thh, colRgb(1.0f, 1.0f, 1.0f, 0.96f * ta), 0.0f);
        d->pushClip(d->user, tx + 12.0f * sc, ty + 3.0f, tw - 20.0f * sc, thh - 7.0f);
        d->drawText(d->user, tx + 12.0f * sc + 1.0f, ty + 10.0f * sc + 1.0f, 11.8f * sc, colRgb(0, 0, 0, 0.65f * ta), ts.text.c_str());
        d->drawText(d->user, tx + 12.0f * sc,        ty + 10.0f * sc,        11.8f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.98f * ta), ts.text.c_str());
        d->popClip(d->user);
        float pct = std::clamp(ts.timer / ts.maxTime, 0.0f, 1.0f);
        d->fillRect(d->user, tx + 3.0f * sc, ty + thh - 1.5f, (tw - 3.0f * sc) * pct, 1.5f, colRgb(1.0f, 1.0f, 1.0f, 0.72f * ta), 0.0f);
    }
}

// Outlined GTA VI-style wordmark helper (heavy dark-plum outline + crisp drop shadow!)
static void drawGtaOutlinedText(const NodDrawApi* d, float x, float y, float sz, NodColor fill, float alpha, const char* txt) {
    if (!txt || !txt[0]) return;
    const NodColor out = colRgb(20/255.f, 5/255.f, 30/255.f, 0.94f * alpha);
    const float o = std::max(1.0f, sz * 0.08f);
    d->drawText(d->user, x - o, y, sz, out, txt);
    d->drawText(d->user, x + o, y, sz, out, txt);
    d->drawText(d->user, x, y - o, sz, out, txt);
    d->drawText(d->user, x, y + o, sz, out, txt);
    d->drawText(d->user, x + o * 1.4f, y + o * 1.4f, sz, colRgb(0, 0, 0, 0.65f * alpha), txt);
    d->drawText(d->user, x, y, sz, fill, txt);
}

// Ultra-safe Procedural DX12 Vice City Sunset Palms Backdrop (ZERO huge-radius circles, ZERO extra pushClip, < 28 primitives!)
static void drawVicePalmTree(const NodDrawApi* d, float baseX, float baseY, float height, float leanX, float crownScale, NodColor palmCol) {
    float mx = baseX + leanX * 0.35f, my = baseY - height * 0.55f;
    float tx = baseX + leanX,         ty = baseY - height;
    d->drawLine(d->user, baseX, baseY, mx, my, std::max(2.0f, height * 0.028f), palmCol);
    d->drawLine(d->user, mx, my, tx, ty,       std::max(1.5f, height * 0.018f), palmCol);
    static constexpr float kAngles[6] = { -2.75f, -2.05f, -1.25f, -0.45f, 0.30f, 1.05f };
    for (int f = 0; f < 6; ++f) {
        float ang = kAngles[f];
        float len = height * 0.27f * crownScale;
        float ex = tx + std::cos(ang) * len;
        float ey = ty + std::sin(ang) * len + len * 0.35f;
        d->drawLine(d->user, tx, ty, ex, ey, 2.2f * crownScale, palmCol);
    }
}

static void drawViceSunsetPalmsBg(const NodDrawApi* d, float x, float y, float w, float h, float alpha, float r) {
    // 1. 8 crisp orchid-purple -> hot-magenta -> flamingo-pink sunset bands (rounding=0, zero extra pushClip!)
    const int bands = 8;
    const float stepH = h / (float)bands;
    for (int i = 0; i < bands; ++i) {
        float t = (float)i / (float)(bands - 1);
        float cr, cg, cb;
        if (t < 0.5f) {
            float u = t * 2.0f;
            cr = (155.f + (222.f - 155.f) * u) / 255.f;
            cg = ( 34.f + ( 56.f -  34.f) * u) / 255.f;
            cb = (176.f + (162.f - 176.f) * u) / 255.f;
        } else {
            float u = (t - 0.5f) * 2.0f;
            cr = (222.f + (255.f - 222.f) * u) / 255.f;
            cg = ( 56.f + (104.f -  56.f) * u) / 255.f;
            cb = (162.f + (162.f - 162.f) * u) / 255.f;
        }
        d->fillRect(d->user, x + 1.0f, y + 1.0f + i * stepH, w - 2.0f, stepH + 1.0f, colRgb(cr, cg, cb, alpha), 0.0f);
    }
    // 2. Two clean Vice City palm silhouettes (left & right, strictly inside [x..x+w, y..y+h], <16 lines total!)
    const NodColor palmFg = colRgb(112/255.f, 24/255.f, 134/255.f, 0.85f * alpha);
    const float botY = y + h - 2.0f;
    drawVicePalmTree(d, x + w * 0.09f, botY, h * 0.72f,  w * 0.025f, 1.05f, palmFg);
    drawVicePalmTree(d, x + w * 0.87f, botY, h * 0.74f, -w * 0.025f, 1.08f, palmFg);

    // 3. Dusk plum translucent wash matching the real GTA VI settings backdrop
    d->fillRect(d->user, x, y, w, h, colRgb(38/255.f, 14/255.f, 54/255.f, 0.46f * alpha), std::min(r, 8.0f));
}

// Single-line clip-free truncated text (zero heap allocations, O(log N) binary search)
static void drawTextFit(const NodDrawApi* d, float x, float y, float maxW, float sz, NodColor c, const char* txt) {
    if (!txt || !txt[0] || maxW <= 6.0f) return;
    if (d->measureText(d->user, sz, txt) <= maxW) {
        d->drawText(d->user, x, y, sz, c, txt);
        return;
    }
    char buf[256];
    size_t len = std::strlen(txt);
    if (len > sizeof(buf) - 4) len = sizeof(buf) - 4;
    size_t lo = 0, hi = len;
    while (lo < hi) {
        size_t mid = (lo + hi + 1) >> 1;
        std::memcpy(buf, txt, mid);
        buf[mid] = '.'; buf[mid + 1] = '.'; buf[mid + 2] = '\0';
        if (d->measureText(d->user, sz, buf) <= maxW) lo = mid;
        else hi = mid - 1;
    }
    std::memcpy(buf, txt, lo);
    buf[lo] = '.'; buf[lo + 1] = '.'; buf[lo + 2] = '\0';
    d->drawText(d->user, x, y, sz, c, buf);
}

static bool isBookmarksTab() {
    return g_tabIdx >= 0 && g_tabIdx < (int)g_tabs.size() &&
           g_tabs[g_tabIdx].badge && std::strcmp(g_tabs[g_tabIdx].badge, "SAVED") == 0;
}

static bool rowIsSection(const DisplayRow& r);
static MenuItem& advancedModeItem() {
    static MenuItem m = makeTog("Advanced Mode", "Shows every option, including expert tuning tools. Turn off for a simpler menu.", &g_state.menuAdvancedMode);
    return m;
}

static void buildDisplayRows() {
    g_viewRows.clear();
    if (!g_searchQuery.empty()) {
        g_viewRows.push_back(DisplayRow{ nullptr, "SEARCH RESULTS", "", ActionId::None, nullptr, nullptr });
        // Hits are recomputed only when the query changes (this runs every frame under g_mutex).
        static std::string s_lastQuery;
        static std::vector<int> s_hits;
        static size_t s_indexSize = 0;
        if (s_lastQuery != g_searchQuery || s_indexSize != g_allIndexedItems.size()) {
            s_lastQuery = g_searchQuery;
            s_indexSize = g_allIndexedItems.size();
            s_hits.clear();
            std::string q = g_searchQuery;
            for (char& c : q) c = (char)std::tolower((unsigned char)c);
            for (int k = 0; k < (int)g_allIndexedItems.size() && s_hits.size() < 60; ++k) {
                const auto& idx = g_allIndexedItems[k];
                if (idx.item && !idx.item->mergedHidden && idx.hay.find(q) != std::string::npos) s_hits.push_back(k);
            }
        }
        for (int k : s_hits) {
            const auto& idx = g_allIndexedItems[k];
            g_viewRows.push_back(DisplayRow{ idx.item, nullptr, idx.path, ActionId::None, nullptr, nullptr });
        }
        return;
    }

    if (isBookmarksTab()) {
        g_viewRows.push_back(DisplayRow{ nullptr, "BOOKMARKED OPTIONS (STAR ANY OPTION WITH F2 OR CLICK STAR)", "", ActionId::None, nullptr, nullptr });
        size_t bmShown = 0;
        for (const auto& bm : g_bookmarks) {
            std::string path;
            if (MenuItem* it = findIndexedItemByLabel(bm, &path)) {
                g_viewRows.push_back(DisplayRow{ it, nullptr, path, ActionId::None, nullptr, nullptr });
                ++bmShown;
            }
        }
        if (bmShown == 0) {   // empty state: tell the user how to fill this page
            g_viewRows.push_back(DisplayRow{ nullptr, "NOTHING STARRED YET - HIGHLIGHT ANY OPTION AND PRESS F2", "", ActionId::None, nullptr, nullptr });
        }
        if (!g_recents.empty()) {
            g_viewRows.push_back(DisplayRow{ nullptr, "RECENTLY USED", "", ActionId::None, nullptr, nullptr });
            for (const auto& rc : g_recents) {
                std::string path;
                if (MenuItem* it = findIndexedItemByLabel(rc, &path)) {
                    g_viewRows.push_back(DisplayRow{ it, nullptr, path, ActionId::None, nullptr, nullptr });
                }
            }
        }
        if (!g_keybinds.empty()) {
            g_viewRows.push_back(DisplayRow{ nullptr, "CUSTOM KEYBINDS (SAVED TO SHADESMENU.INI)", "", ActionId::None, nullptr, nullptr });
            for (const auto& kb : g_keybinds) {
                std::string path;
                if (MenuItem* it = findIndexedItemByLabel(kb.itemLabel, &path)) {
                    g_viewRows.push_back(DisplayRow{ it, nullptr, "[" + vkToShortName(kb.vk) + "] " + path, ActionId::None, nullptr, nullptr });
                }
            }
        }
        g_viewRows.push_back(DisplayRow{ nullptr, "QUICK UTILITIES", "", ActionId::None, nullptr, nullptr });
        g_viewRows.push_back(DisplayRow{ nullptr, nullptr, "Save Bookmarks, Keybinds & Settings", ActionId::SaveSettingsIni, "Save", "Writes all bookmarks, keybinds, body stats & UI prefs to ShadesMenu.ini" });
        g_viewRows.push_back(DisplayRow{ nullptr, nullptr, "Auto-Resolve Active Mod Conflicts", ActionId::ResolveConflictsNow, "Fix", "Cleanly disables conflicting toggle pairs (e.g. Noclip + FreeCam)" });
        g_viewRows.push_back(DisplayRow{ nullptr, nullptr, "Clear All Bookmarks", ActionId::ClearBookmarks, "Clear", "Removes all starred bookmarks from ShadesMenu.ini" });
        g_viewRows.push_back(DisplayRow{ nullptr, nullptr, "Clear All Custom Keybinds", ActionId::ClearAllKeybinds, "Clear", "Unbinds all custom hotkeys from ShadesMenu.ini" });
        g_viewRows.push_back(DisplayRow{ nullptr, nullptr, "PANIC RESET (Disable All Active Mods)", ActionId::PanicResetAll, "PANIC", "Emergency reset: disables all gameplay toggles & restores player cleanly" });
        return;
    }

    auto& items = currentItems();
    g_viewRows.reserve(items.size() + 1);
    int hidden = 0;
    for (auto& it : items) {
        if (it.type != ItemType::Section && !itemVisible(it)) {
            if (!it.mergedHidden) ++hidden;
            continue;
        }
        // Drop a section header that ended up with nothing under it
        if (it.type == ItemType::Section && !g_viewRows.empty() && rowIsSection(g_viewRows.back())) g_viewRows.pop_back();
        g_viewRows.push_back(DisplayRow{ &it, nullptr, "", ActionId::None, nullptr, nullptr });
    }
    if (!g_viewRows.empty() && rowIsSection(g_viewRows.back())) g_viewRows.pop_back();
    // Simple mode: one row at the bottom that reveals the hidden expert options
    if (hidden > 0 || (g_state.menuAdvancedMode && g_folderStack.empty())) {
        g_viewRows.push_back(DisplayRow{ &advancedModeItem(), nullptr, "", ActionId::None, nullptr, nullptr });
    }
}

static bool rowIsSection(const DisplayRow& r) {
    return (r.secLabel != nullptr) || (r.item && r.item->type == ItemType::Section);
}

static uint32_t pollBindCaptureKey(bool& outCancelled, bool& outCleared) {
    outCancelled = false;
    outCleared = false;
    auto hit = [](int vk) -> bool {
        bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool fired = down && !s_prevBindCap[vk];
        s_prevBindCap[vk] = down;
        return fired;
    };
    if (hit(VK_ESCAPE)) { outCancelled = true; return 0; }
    if (hit(VK_DELETE) || hit(VK_BACK)) { outCleared = true; return 0; }
    static constexpr int kAllowed[] = {
        VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
        VK_NUMPAD0, VK_NUMPAD1, VK_NUMPAD2, VK_NUMPAD3, VK_NUMPAD4,
        VK_NUMPAD5, VK_NUMPAD6, VK_NUMPAD7, VK_NUMPAD8, VK_NUMPAD9,
        '0','1','2','3','4','5','6','7','8','9',
        'B','C','E','G','H','I','J','K','L','M','N','O','P','Q','R','T','U','V','X','Y','Z',
        VK_HOME, VK_PRIOR, VK_NEXT, VK_OEM_MINUS, VK_OEM_PLUS, VK_OEM_4, VK_OEM_6
    };
    for (int vk : kAllowed) {
        if (hit(vk)) return static_cast<uint32_t>(vk);
    }
    return 0;
}

} // anonymous namespace

const char* labelForStateFlag(const bool* flag) {
    if (flag) {
        for (const auto& ix : g_allIndexedItems) {
            if (ix.item && ix.item->type == ItemType::Toggle && ix.item->bPtr == flag) return ix.item->label;
        }
    }
    return "a menu option";
}

const char* labelForAction(ActionId id) {
    if (id != ActionId::None) {
        for (const auto& ix : g_allIndexedItems) {
            if (ix.item && ix.item->type == ItemType::Action && ix.item->action == id) return ix.item->label;
        }
    }
    return "a menu action";
}

void initMenuTree() {
    std::lock_guard<std::mutex> lk(g_mutex);
    if (!g_treeBuilt) buildMenuTreeLocked();
}

// ============================================================================
// Main NodFrameCallback (DX12 Overlay Render + Input)
// ============================================================================
void onRenderFrame(const NodDrawApi* d, const NodInput* inRaw, void*) {
    if (!d || !inRaw) return;

    const float dt = std::clamp(inRaw->dt > 0.0f ? inRaw->dt : 0.016f, 0.001f, 0.05f);

    // Poll shared cached XInput OUTSIDE g_mutex so the DX12 render thread NEVER stalls the game script fiber!
    static shades::engine::gamepad::PadTracker g_uiPad;
    static bool g_rbHeld = false;
    static bool g_rbUsedForCombo = false;
    const auto& pad = g_uiPad.poll(dt);

    std::lock_guard<std::mutex> lk(g_mutex);
    if (!g_treeBuilt) buildMenuTreeLocked();

    g_time += dt;
    g_hud.controllerConnected = pad.connected;

    NodInput effIn = *inRaw;
    if (pad.connected) {
        using namespace shades::engine::gamepad;
        const bool rbNow = pad.held(kRightShoulder);
        const bool comboFired = g_state.controllerOpenCombo &&
            ((rbNow && pad.pressed(kDpadLeft)) || (pad.held(kDpadLeft) && pad.pressed(kRightShoulder)));
        if (comboFired) {
            effIn.toggleMenu = 1;
            g_rbUsedForCombo = true;
        }
        if (g_state.controllerMenuNav && g_menuOpen.load() && !comboFired) {
            if (!rbNow) {
                if (g_uiPad.navUp())    effIn.navUp = 1;
                if (g_uiPad.navDown())  effIn.navDown = 1;
                if (g_uiPad.navLeft())  effIn.navLeft = 1;
                if (g_uiPad.navRight()) effIn.navRight = 1;
            }
            if (pad.pressed(kBtnA))         effIn.navAccept = 1;
            if (pad.pressed(kBtnB))         effIn.navBack = 1;
            if (pad.pressed(kLeftShoulder)) effIn.tabPrev = 1;
            // Switch tab on RB release ONLY if RB wasn't used for the RB + D-Pad Left close combo!
            if (g_rbHeld && !rbNow && !g_rbUsedForCombo) effIn.tabNext = 1;
            if (pad.lt > 0.30f || pad.rt > 0.30f) effIn.navFast = 1;
        }
        if (!rbNow) g_rbUsedForCombo = false;
        g_rbHeld = rbNow;
    } else {
        g_rbHeld = false;
        g_rbUsedForCombo = false;
    }
    const NodInput* in = &effIn;

    // Handle host or controller toggle input
    if (in->toggleMenu) {
        bool nowOpen = !g_menuOpen.load();
        g_menuOpen.store(nowOpen);
        if (g_bridge && g_bridge->setMenuOpen) g_bridge->setMenuOpen(nowOpen ? 1 : 0);
        if (!nowOpen && g_state.lockControlsOpen) shviClearAllControlLocks();
    }

    // Poll user's saved custom keybinds globally (even when menu is closed — suppressed while typing/binding!)
    const bool suppressBinds = g_searchActive || (g_bindingItem != nullptr) || (g_ddItem != nullptr) || g_state.sceneWorkspaceOpen;
    pollGlobalCustomKeybinds(suppressBinds);

    const Theme& th = kThemes[std::clamp(g_state.themeIdx, 0, (int)(sizeof(kThemes) / sizeof(kThemes[0])) - 1)];

    // Always render active HUD overlays (ESP, Compass, Radar, Mini-HUD, Toasts)
    renderHudOverlays(d, in, th, g_hud, dt);

    const bool menuOpen = g_menuOpen.load();
    const bool spring = g_state.expSpring;
    const float tgtOpen = menuOpen ? 1.0f : 0.0f;
    g_openAnim = spring ? (g_openAnim + (tgtOpen - g_openAnim) * std::min(1.0f, dt * 16.0f)) : tgtOpen;
    g_slideX = spring ? g_slideX * std::pow(0.0005f, dt) : 0.0f;
    g_contentAlpha = spring ? std::min(1.0f, g_contentAlpha + dt * 6.5f) : 1.0f;

    if (g_openAnim < 0.02f) {
        g_dragSlider = nullptr;
        g_searchActive = false;
        g_bindingItem = nullptr;
        closeDropdown();
        studio::onClose();
        return;
    }

    // Lock game controls while menu is open if enabled
    if (menuOpen && g_state.lockControlsOpen) {
        shviDisableAllControls(120);
    }

    // ---- DEDICATED BESPOKE 4-ZONE DIRECTOR STUDIO WORKSPACE ----
    if (g_state.sceneWorkspaceOpen) {
        if (!menuOpen) {
            studio::onClose();
            return;
        }
        const bool padX = pad.connected && pad.pressed(shades::engine::gamepad::kBtnX);
        const bool padY = pad.connected && pad.pressed(shades::engine::gamepad::kBtnY);
        bool exitStudio = false;
        if (!sehRenderStudioWorkspace(d, in, g_hud, dt, g_time, pad.connected, padX, padY, exitStudio) || exitStudio) {
            g_state.sceneWorkspaceOpen = false;
            studio::onClose();
        }
        return;
    }

    const float sc = std::clamp(in->dpiScale * g_state.uiScale, 0.70f, 2.2f);
    const float W = in->screenW;
    const float H = in->screenH;
    const float r = g_state.cornerRadius * sc;
    const float a = g_state.panelAlpha * g_openAnim;
    const bool isRail    = (g_state.layoutIdx == 0);
    const bool isTop     = (g_state.layoutIdx == 1);
    const bool isClassic = (g_state.layoutIdx == 2);

    const float menuW = std::min(W - 32.0f, (isClassic ? 430.0f : 656.0f) * sc);
    const float menuH = std::min(H - 32.0f, 566.0f * sc);
    const float maxMX = std::max(14.0f, W - menuW - 14.0f);
    const float maxMY = std::max(14.0f, H - menuH - 14.0f);
    const float menuX = 14.0f + (g_state.menuPosX / 100.0f) * (maxMX - 14.0f) + (1.0f - g_openAnim) * -26.0f;
    const float menuY = 14.0f + (g_state.menuPosY / 100.0f) * (maxMY - 14.0f);

    // Live Conflict Check
    static std::vector<const char*> activeConflicts;
    const int conflictCnt = collectActiveConflicts(activeConflicts);

    // Simple / Advanced switch: persist it and keep the selection on a real row
    {
        static bool s_prevAdv = g_state.menuAdvancedMode;
        if (s_prevAdv != g_state.menuAdvancedMode) {
            s_prevAdv = g_state.menuAdvancedMode;
            requestConfigSave();
        }
    }

    // Build unified display rows (Normal / Global Search / Bookmarks Tab)
    buildDisplayRows();
    if (g_selIdx < 0 || g_selIdx >= (int)g_viewRows.size() || rowIsSection(g_viewRows[g_selIdx])) {
        g_selIdx = 0;
        for (int k = 0; k < (int)g_viewRows.size(); ++k) {
            if (!rowIsSection(g_viewRows[k])) { g_selIdx = k; break; }
        }
    }

    bool ddKeyboardOpenReq = false;
    const bool ddOpen = (g_ddItem != nullptr && g_ddItem->iPtr != nullptr && cyclerCount(*g_ddItem) > 0);
    if (g_ddItem && !ddOpen) closeDropdown();
    if (ddOpen) {
        int curCnt = cyclerCount(*g_ddItem);
        bool stale = false;
        for (int idx : g_ddFilteredIdx) {
            if (idx < 0 || idx >= curCnt) { stale = true; break; }
        }
        if (stale) rebuildDropdownFilter();
    }
    g_ddJustOpened = false;

    // Hotkey edge polling inside menu: F2 (Bookmark), F3 (Bind Key), / or Ctrl+F (Global Search)
    const bool f2Down = (GetAsyncKeyState(VK_F2) & 0x8000) != 0;
    const bool f3Down = (GetAsyncKeyState(VK_F3) & 0x8000) != 0;
    const bool slashDown = (GetAsyncKeyState(VK_OEM_2) & 0x8000) != 0;
    const bool ctrlFDown = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0) && ((GetAsyncKeyState('F') & 0x8000) != 0);
    const bool f2Pressed = f2Down && !g_prevF2;
    const bool f3Pressed = f3Down && !g_prevF3;
    const bool searchShortcut = (slashDown && !g_prevSlash) || (ctrlFDown && !g_prevCtrlF);
    g_prevF2 = f2Down; g_prevF3 = f3Down; g_prevSlash = slashDown; g_prevCtrlF = ctrlFDown;

    if (menuOpen) {
        if (g_bindingItem != nullptr) {
            // Keybind capture modal owns keyboard until a key, Del, or Esc is pressed
            bool cancelled = false, cleared = false;
            uint32_t boundVk = pollBindCaptureKey(cancelled, cleared);
            if (cancelled) {
                g_bindingItem = nullptr;
            } else if (cleared) {
                setKeybind(g_bindingItem->label, 0);
                g_bindingItem = nullptr;
            } else if (boundVk != 0) {
                setKeybind(g_bindingItem->label, boundVk);
                g_bindingItem = nullptr;
            }
        } else if (ddOpen) {
            // Live typing filter right inside ANY open dropdown!
            bool ddEsc = false;
            if (pollTypingIntoString(g_ddFilterQuery, 24, ddEsc)) {
                rebuildDropdownFilter();
            }
            const int fCnt = (int)g_ddFilteredIdx.size();
            const int step = in->navFast ? 5 : 1;
            const bool bsDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
            if (ddEsc || (in->navBack && !bsDown)) {
                if (!g_ddFilterQuery.empty() && ddEsc) {
                    g_ddFilterQuery.clear();
                    rebuildDropdownFilter();
                } else {
                    closeDropdown();
                }
            } else if (fCnt > 0) {
                if (in->navDown)  g_ddHoverIdx = (g_ddHoverIdx + step) % fCnt;
                if (in->navUp)    g_ddHoverIdx = (g_ddHoverIdx - step + fCnt * 8) % fCnt;
                if (in->navRight) g_ddHoverIdx = std::min(fCnt - 1, g_ddHoverIdx + 7);
                if (in->navLeft)  g_ddHoverIdx = std::max(0, g_ddHoverIdx - 7);
                if (in->navDown || in->navUp || in->navLeft || in->navRight) {
                    const int visRows = std::min(8, fCnt);
                    if ((float)g_ddHoverIdx < g_ddTargetScroll) g_ddTargetScroll = (float)g_ddHoverIdx;
                    else if ((float)g_ddHoverIdx >= g_ddTargetScroll + visRows) g_ddTargetScroll = (float)(g_ddHoverIdx - visRows + 1);
                }
                if (in->navAccept) {
                    int realIdx = g_ddFilteredIdx[std::clamp(g_ddHoverIdx, 0, fCnt - 1)];
                    *g_ddItem->iPtr = realIdx;
                    g_ddItem->pulse = 1.0f;
                    recordRecent(g_ddItem->label);
                    MenuItem* linked = g_ddItem->linkedAct;
                    closeDropdown();
                    if (linked) fireMenuAction(*linked);   // picking = applying
                }
            }
        } else {
            // Global Search keyboard capture when focused
            if (searchShortcut) {
                g_searchActive = !g_searchActive;
                if (g_searchActive) syncTypingKeyStates();
            }
            if (g_searchActive) {
                bool esc = false;
                if (pollTypingIntoString(g_searchQuery, 28, esc)) {
                    g_scrollY = g_targetScrollY = 0.0f;
                    buildDisplayRows();
                    g_selIdx = (g_viewRows.size() > 1) ? 1 : 0;
                }
                if (esc) {
                    if (!g_searchQuery.empty()) { g_searchQuery.clear(); buildDisplayRows(); }
                    g_searchActive = false;
                }
            }

            if (!g_searchActive) {
                if (in->tabNext) { g_searchQuery.clear(); switchTab(g_tabIdx + 1); }
                if (in->tabPrev) { g_searchQuery.clear(); switchTab(g_tabIdx - 1); }
                if (in->navBack) {
                    if (!g_searchQuery.empty()) { g_searchQuery.clear(); buildDisplayRows(); }
                    else if (!g_folderStack.empty()) closeFolder();
                    else {
                        g_menuOpen.store(false);
                        if (g_bridge && g_bridge->setMenuOpen) g_bridge->setMenuOpen(0);
                        if (g_state.lockControlsOpen) shviClearAllControlLocks();
                    }
                }
            }

            if (!g_viewRows.empty()) {
                if (in->navDown) {
                    int n = g_selIdx;
                    for (size_t k = 0; k < g_viewRows.size(); ++k) {
                        n = (n + 1) % (int)g_viewRows.size();
                        if (!rowIsSection(g_viewRows[n])) break;
                    }
                    g_selIdx = n;
                }
                if (in->navUp) {
                    int p = g_selIdx;
                    for (size_t k = 0; k < g_viewRows.size(); ++k) {
                        p = (p - 1 + (int)g_viewRows.size()) % (int)g_viewRows.size();
                        if (!rowIsSection(g_viewRows[p])) break;
                    }
                    g_selIdx = p;
                }
                if (g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size()) {
                    DisplayRow& dr = g_viewRows[g_selIdx];
                    if (dr.item) {
                        MenuItem& cur = *dr.item;
                        if (f2Pressed && cur.type != ItemType::Folder && cur.type != ItemType::Info) {
                            toggleBookmark(cur.label);
                        }
                        if (f3Pressed && (cur.type == ItemType::Toggle || cur.type == ItemType::Action || cur.linkedAct)) {
                            g_bindingItem = cur.linkedAct ? cur.linkedAct : &cur;
                            syncBindCaptureKeys();
                        }
                        float mult = in->navFast ? 4.0f : 1.0f;
                        const int cycCnt = (cur.type == ItemType::Cycler) ? cyclerCount(cur) : 0;
                        if (in->navRight) {
                            if (cur.type == ItemType::SliderFloat && cur.fPtr) { *cur.fPtr = std::min(cur.fMax, *cur.fPtr + cur.fStep * mult); recordRecent(cur.label); }
                            else if (cur.type == ItemType::SliderInt && cur.iPtr) { *cur.iPtr = std::min(cur.iMax, *cur.iPtr + (int)(cur.iStep * mult)); recordRecent(cur.label); }
                            else if (cur.type == ItemType::Cycler && cur.iPtr && cycCnt > 0) { *cur.iPtr = (*cur.iPtr + 1) % cycCnt; cur.pulse = 1.0f; recordRecent(cur.label); }
                            else if (cur.type == ItemType::Folder) openFolder(&cur);
                        }
                        if (in->navLeft) {
                            if (cur.type == ItemType::SliderFloat && cur.fPtr) { *cur.fPtr = std::max(cur.fMin, *cur.fPtr - cur.fStep * mult); recordRecent(cur.label); }
                            else if (cur.type == ItemType::SliderInt && cur.iPtr) { *cur.iPtr = std::max(cur.iMin, *cur.iPtr - (int)(cur.iStep * mult)); recordRecent(cur.label); }
                            else if (cur.type == ItemType::Cycler && cur.iPtr && cycCnt > 0) { *cur.iPtr = (*cur.iPtr - 1 + cycCnt) % cycCnt; cur.pulse = 1.0f; recordRecent(cur.label); }
                        }
                        if (in->navAccept) {
                            if (cur.type == ItemType::Folder) openFolder(&cur);
                            else if (cur.type == ItemType::Toggle && cur.bPtr) {
                                *cur.bPtr = !(*cur.bPtr); cur.pulse = 1.0f;
                                recordRecent(cur.label);
                                std::string tMsg = std::string(cur.label) + (*cur.bPtr ? ": ON" : ": OFF");
                                g_toasts.insert(g_toasts.begin(), ToastEntry{ tMsg, 2.2f, 2.2f, 26.0f });
                                if (g_toasts.size() > 3) g_toasts.pop_back();
                                features::telemetry::logToast("[TOGGLE] " + tMsg);
                            } else if (cur.type == ItemType::Action && cur.action != ActionId::None) {
                                cur.pulse = 1.0f;
                                recordRecent(cur.label);
                                if (cur.action == ActionId::SceneOpenWorkspace) g_state.sceneWorkspaceOpen = true;
                                else g_pendingActions.push_back(cur.action);
                            } else if (cur.type == ItemType::Cycler && cur.iPtr && cycCnt > 0) {
                                ddKeyboardOpenReq = true;
                            }
                        }
                    } else if (dr.quickAction != ActionId::None && in->navAccept) {
                        g_pendingActions.push_back(dr.quickAction);
                    }
                }
            }
        }
    }

    // ---- Draw Outer AAA+ Glass Frame + Vice City Sunset Palms Backdrop + Dual Depth Shadow ----
    d->fillRect(d->user, menuX + 6.0f, menuY + 12.0f, menuW, menuH, colRgb(0,0,0, 0.46f * g_openAnim), r);
    d->fillRect(d->user, menuX + 2.0f, menuY + 5.0f,  menuW, menuH, colRgb(0,0,0, 0.30f * g_openAnim), r);
    if (g_state.themeIdx == 0) {
        drawViceSunsetPalmsBg(d, menuX, menuY, menuW, menuH, a, r);
    } else {
        d->fillRect(d->user, menuX, menuY, menuW, menuH, col(th.bg, a), r);
    }
    // Subtle inner bevel glow + crisp outer neon rim
    d->strokeRect(d->user, menuX + 1.0f, menuY + 1.0f, menuW - 2.0f, menuH - 2.0f, col(th.accent2, 0.22f * g_openAnim), 1.0f, std::max(0.0f, r - 1.0f));
    d->strokeRect(d->user, menuX, menuY, menuW, menuH, col(th.border, 0.86f * g_openAnim), 1.2f, r);

    const float barH = (g_state.bannerStyleIdx == 3) ? 3.5f : 2.5f;
    d->pushClip(d->user, menuX, menuY, menuW, 12.0f);
    d->fillRect(d->user, menuX + r * 0.5f, menuY, menuW - r, barH, col(th.accent, 0.48f * g_openAnim), 1.0f);
    if (g_state.expShimmer && g_state.bannerStyleIdx != 2) {
        float shimW = menuW * 0.36f;
        float shimX = menuX - shimW + std::fmod(g_time * 0.42f, 1.4f) * (menuW + shimW);
        d->fillRect(d->user, shimX, menuY, shimW, barH, col(th.accent2, 0.96f * g_openAnim), 1.0f);
        d->fillRect(d->user, shimX + shimW * 0.25f, menuY, shimW * 0.5f, barH, col(th.text, 0.88f * g_openAnim), 1.0f);
    } else {
        d->fillRect(d->user, menuX + r * 0.5f, menuY, menuW - r, barH, col(th.accent, 0.94f * g_openAnim), 1.0f);
    }
    d->popClip(d->user);

    float contentX = menuX, contentY = menuY, contentW = menuW;
    const bool hasPtr = (in->hasPointer != 0);
    const float mx = in->mouseX, my = in->mouseY;
    const bool rawClicked = menuOpen && hasPtr && (in->mousePressed != 0);
    const bool modalOpen = ddOpen || (g_bindingItem != nullptr);
    const bool clicked = rawClicked && !modalOpen; // background clicks suppressed while dropdown/bind modal is open
    if (!menuOpen || !in->mouseDown || modalOpen) g_dragSlider = nullptr;

    // Total active toggles across all tabs (used in sidebar dock & headers)
    // One tree walk per tab per frame; the rail badges below reuse these counts.
    static std::vector<int> s_tabActiveCnt;
    s_tabActiveCnt.resize(g_tabs.size());
    int totalActiveMods = 0;
    for (size_t ti = 0; ti < g_tabs.size(); ++ti) {
        s_tabActiveCnt[ti] = countActiveInList(g_tabs[ti].items);
        totalActiveMods += s_tabActiveCnt[ti];
    }

    // ---- LAYOUT A: EXECUTIVE SIDEBAR RAIL ----
    if (isRail) {
        const float railW = 158.0f * sc;
        const float railAlpha = (g_state.themeIdx == 0) ? (0.58f * g_openAnim) : std::min(1.0f, a + 0.05f);
        d->fillRect(d->user, menuX + 1.0f, menuY + barH, railW, menuH - barH - 1.0f, col(th.sidebar, railAlpha), std::max(0.0f, r - 1.0f));
        d->drawLine(d->user, menuX + railW, menuY + barH, menuX + railW, menuY + menuH - 2.0f, 1.0f, col(th.border, 0.55f));

        // Brand header: Shades VI logo (Contentfolder/UI/shadeslogo.png) + small version tag
        drawShadesLogo(d, menuX + 9.0f * sc, menuY + 6.0f * sc, 42.0f * sc, g_openAnim);
        drawTextRight(d, menuX + railW - 7.0f * sc, menuY + 38.0f * sc, 7.6f * sc, col(th.accent2, 0.9f * g_openAnim), kShadesVersion);

        if (g_state.bannerStyleIdx == 1) {
            float sy = menuY + 10.0f * sc + std::fmod(g_time * 26.0f, 36.0f * sc);
            d->drawLine(d->user, menuX + 8.0f, sy, menuX + railW - 8.0f, sy, 1.0f, col(th.accent2, 0.24f));
        }

        const float navY0 = menuY + 52.0f * sc;
        const float dockH = 44.0f * sc;
        const float availNavH = std::max(120.0f * sc, (menuH - 58.0f * sc - dockH));
        const float navH = std::min(34.0f * sc, availNavH / std::max(1.0f, (float)g_tabs.size()));
        g_animTabIdx = spring ? (g_animTabIdx + ((float)g_tabIdx - g_animTabIdx) * std::min(1.0f, dt * 18.0f)) : (float)g_tabIdx;

        float pillY = navY0 + g_animTabIdx * navH;
        const bool isViceUi = (g_state.themeIdx == 0);
        const bool curTabNew = kHighlightNewItems && g_tabs[g_tabIdx].isNew;
        if (isViceUi) {
            // Authentic GTA VI solid crisp white active tab bar (2px corners)
            d->fillRect(d->user, menuX + 8.0f * sc, pillY + 2.0f, railW - 16.0f * sc, navH - 4.0f, colRgb(1.0f, 1.0f, 1.0f, 0.96f * g_openAnim), 2.0f);
        } else {
            d->fillRect(d->user, menuX + 8.0f * sc, pillY + 2.0f, railW - 16.0f * sc, navH - 4.0f, col(curTabNew ? kNewAccentRgb : th.accent, 0.22f), std::min(8.0f * sc, r));
            d->strokeRect(d->user, menuX + 8.0f * sc, pillY + 2.0f, railW - 16.0f * sc, navH - 4.0f, col(curTabNew ? kNewAccentRgb : th.accent, 0.60f), 1.0f, std::min(8.0f * sc, r));
            d->fillRect(d->user, menuX + 8.0f * sc, pillY + 6.0f * sc, 3.5f * sc, navH - 12.0f * sc, col(curTabNew ? kNewAccentRgb : th.accent2, 1.0f), 1.5f);
        }

        const NodColor kGtaInk = colRgb(24/255.f, 12/255.f, 36/255.f, 1.0f);
        for (int i = 0; i < (int)g_tabs.size(); ++i) {
            const auto& t = g_tabs[i];
            float ty = navY0 + i * navH;
            bool active = (i == g_tabIdx) && g_searchQuery.empty();
            bool tabNew = kHighlightNewItems && t.isNew;
            bool isBmTab = t.badge && std::strcmp(t.badge, "SAVED") == 0;
            bool hov = !modalOpen && hasPtr && mx >= menuX + 8.0f * sc && mx <= menuX + railW - 8.0f * sc && my >= ty && my <= ty + navH;
            if (!active && hov) {
                d->fillRect(d->user, menuX + 8.0f * sc, ty + 2.0f, railW - 16.0f * sc, navH - 4.0f, isViceUi ? colRgb(1.0f, 1.0f, 1.0f, 0.14f) : col(th.surface, 0.68f), isViceUi ? 2.0f : std::min(8.0f * sc, r));
            } else if (!active && isViceUi) {
                d->fillRect(d->user, menuX + 8.0f * sc, ty + 2.0f, railW - 16.0f * sc, navH - 4.0f, colRgb(1.0f, 1.0f, 1.0f, 0.05f), 2.0f);
            } else if (!active && tabNew) {
                d->fillRect(d->user, menuX + 8.0f * sc, ty + 2.0f, railW - 16.0f * sc, navH - 4.0f, col(kNewPillBgRgb, 0.08f), std::min(8.0f * sc, r));
                d->strokeRect(d->user, menuX + 8.0f * sc, ty + 2.0f, railW - 16.0f * sc, navH - 4.0f, col(kNewAccentRgb, 0.30f), 1.0f, std::min(8.0f * sc, r));
            }
            if (clicked && hov) {
                g_searchQuery.clear();
                g_searchActive = false;
                switchTab(i);
            }

            NodColor tc = (isViceUi && active) ? kGtaInk
                        : (tabNew ? col(kNewTextRgb, active ? 1.0f : 0.94f)
                                  : (active ? col(th.text, 1.0f) : (hov ? col(th.text, 0.96f) : col(th.text, isViceUi ? 0.86f : 0.78f))));
            NodColor ic = (isViceUi && active) ? kGtaInk
                        : (isBmTab ? colRgb(250/255.f, 204/255.f, 21/255.f, active ? 1.0f : 0.85f)
                                   : (tabNew ? col(kNewAccentRgb, 1.0f) : (active ? col(th.accent2, 1.0f) : tc)));
            d->drawIcon(d->user, makeIcon(t.iconId), menuX + 17.0f * sc, ty + (navH - 13.5f * sc) * 0.5f, 13.5f * sc, ic);
            drawTextFit(d, menuX + 36.0f * sc, ty + (navH - 12.0f * sc) * 0.5f, railW - 76.0f * sc, 11.6f * sc, tc, t.shortLabel);

            int actCnt = (i < (int)s_tabActiveCnt.size()) ? s_tabActiveCnt[i] : 0;
            if (isBmTab) {
                char bmCnt[16];
                std::snprintf(bmCnt, sizeof(bmCnt), "%zu", g_bookmarks.size());
                float bw = std::max(20.0f * sc, d->measureText(d->user, 9.0f * sc, bmCnt) + 10.0f * sc);
                d->fillRect(d->user, menuX + railW - bw - 11.0f * sc, ty + (navH - 14.5f * sc) * 0.5f, bw, 14.5f * sc, colRgb(250/255.f, 204/255.f, 21/255.f, active ? 0.28f : 0.16f), 7.0f);
                drawTextCenter(d, menuX + railW - bw * 0.5f - 11.0f * sc, ty + (navH - 9.5f * sc) * 0.5f, 9.0f * sc, colRgb(250/255.f, 204/255.f, 21/255.f, 1.0f), bmCnt);
            } else if (tabNew) {
                const char* bLabel = t.badge ? t.badge : "NEW";
                float bw = std::max(28.0f * sc, d->measureText(d->user, 8.0f * sc, bLabel) + 8.0f * sc);
                d->fillRect(d->user, menuX + railW - bw - 11.0f * sc, ty + (navH - 14.0f * sc) * 0.5f, bw, 14.0f * sc, col(kNewPillBgRgb, active ? 0.35f : 0.22f), 4.0f);
                d->strokeRect(d->user, menuX + railW - bw - 11.0f * sc, ty + (navH - 14.0f * sc) * 0.5f, bw, 14.0f * sc, col(kNewAccentRgb, 0.85f), 1.0f, 4.0f);
                drawTextCenter(d, menuX + railW - bw * 0.5f - 11.0f * sc, ty + (navH - 9.0f * sc) * 0.5f, 8.0f * sc, col(kNewTextRgb, 1.0f), bLabel);
            } else if (t.badge) {
                float bw = std::max(28.0f * sc, d->measureText(d->user, 8.5f * sc, t.badge) + 8.0f * sc);
                d->fillRect(d->user, menuX + railW - bw - 11.0f * sc, ty + (navH - 14.5f * sc) * 0.5f, bw, 14.5f * sc, col(th.accent, active ? 0.92f : 0.28f), 4.0f);
                drawTextCenter(d, menuX + railW - bw * 0.5f - 11.0f * sc, ty + (navH - 9.5f * sc) * 0.5f, 8.5f * sc, col(th.text, 1.0f), t.badge);
            } else if (actCnt > 0) {
                char cs[12]; std::snprintf(cs, sizeof(cs), "%d", actCnt);
                float bw = std::max(18.0f * sc, d->measureText(d->user, 9.2f * sc, cs) + 8.0f * sc);
                d->fillRect(d->user, menuX + railW - bw - 11.0f * sc, ty + (navH - 14.5f * sc) * 0.5f, bw, 14.5f * sc, col(th.success, 0.22f), 7.0f);
                drawTextCenter(d, menuX + railW - bw * 0.5f - 11.0f * sc, ty + (navH - 9.5f * sc) * 0.5f, 9.2f * sc, col(th.success, 1.0f), cs);
            }
        }

        // Bottom Executive System Dock (Active Mods + Crash Shield Telemetry)
        const float dockY = menuY + menuH - dockH - 6.0f * sc;
        d->fillRect(d->user, menuX + 9.0f * sc, dockY, railW - 18.0f * sc, dockH, col(th.surface, 0.88f), 7.0f * sc);
        d->strokeRect(d->user, menuX + 9.0f * sc, dockY, railW - 18.0f * sc, dockH, col(th.border, 0.42f), 1.0f, 7.0f * sc);

        char bTxt[32]; std::snprintf(bTxt, sizeof(bTxt), "%d ACTIVE", totalActiveMods);
        d->fillRect(d->user, menuX + 16.0f * sc, dockY + 9.5f * sc, 6.5f * sc, 6.5f * sc, col(totalActiveMods > 0 ? th.success : th.muted, 1.0f), 3.2f * sc);
        d->drawText(d->user, menuX + 27.0f * sc, dockY + 6.5f * sc, 10.0f * sc, col(th.text, 0.94f), bTxt);
        drawTextRight(d, menuX + railW - 15.0f * sc, dockY + 6.8f * sc, 8.8f * sc, col(th.success, 0.95f), "SHIELD");

        char kTxt[40];
        std::snprintf(kTxt, sizeof(kTxt), "%zu Binds  |  %zu Star", g_keybinds.size(), g_bookmarks.size());
        d->drawText(d->user, menuX + 16.0f * sc, dockY + 24.0f * sc, 8.8f * sc, col(th.muted, 0.88f), kTxt);

        contentX = menuX + railW;
        contentW = menuW - railW;
    }
    // ---- LAYOUT B: TOP TABS ----
    else if (isTop) {
        drawShadesLogo(d, menuX + 12.0f * sc, menuY + 5.0f * sc, 30.0f * sc, g_openAnim);
        float vPillW = std::max(58.0f * sc, d->measureText(d->user, 8.5f * sc, kShadesVersion) + 12.0f * sc);
        d->fillRect(d->user, menuX + 92.0f * sc, menuY + 12.0f * sc, vPillW, 14.0f * sc, col(th.accent, 0.22f), 4.0f);
        d->strokeRect(d->user, menuX + 92.0f * sc, menuY + 12.0f * sc, vPillW, 14.0f * sc, col(th.accent2, 0.65f), 1.0f, 4.0f);
        drawTextCenter(d, menuX + 92.0f * sc + vPillW * 0.5f, menuY + 14.5f * sc, 8.5f * sc, col(th.accent2, 1.0f), kShadesVersion);

        char tAct[32]; std::snprintf(tAct, sizeof(tAct), "%d ACTIVE  •  SHIELD OK", totalActiveMods);
        drawTextRight(d, menuX + menuW - 14.0f * sc, menuY + 13.0f * sc, 9.8f * sc, col(th.success, 0.92f), tAct);

        float barY = menuY + 36.0f * sc;
        float tabW = (menuW - 24.0f * sc) / (float)g_tabs.size();
        const bool isViceUiTop = (g_state.themeIdx == 0);
        const NodColor kGtaInkTop = colRgb(24/255.f, 12/255.f, 36/255.f, 1.0f);
        for (int i = 0; i < (int)g_tabs.size(); ++i) {
            float tx = menuX + 12.0f * sc + i * tabW;
            bool active = (i == g_tabIdx) && g_searchQuery.empty();
            bool tabNew = kHighlightNewItems && g_tabs[i].isNew;
            bool hov = !modalOpen && hasPtr && mx >= tx && mx <= tx + tabW - 3.0f && my >= barY && my <= barY + 24.0f * sc;
            if (active) {
                if (isViceUiTop) {
                    d->fillRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.97f), 2.0f);
                } else {
                    d->fillRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, col(tabNew ? kNewAccentRgb : th.accent, 0.24f), 6.0f);
                    d->strokeRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, col(tabNew ? kNewAccentRgb : th.accent, 0.72f), 1.0f, 6.0f);
                }
            } else if (hov) {
                d->fillRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, isViceUiTop ? colRgb(1.0f, 1.0f, 1.0f, 0.16f) : col(th.surface, 0.72f), isViceUiTop ? 2.0f : 6.0f);
            } else if (isViceUiTop) {
                d->fillRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.08f), 2.0f);
            } else if (tabNew) {
                d->fillRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, col(kNewPillBgRgb, 0.12f), 6.0f);
                d->strokeRect(d->user, tx, barY, tabW - 3.0f, 24.0f * sc, col(kNewAccentRgb, 0.45f), 1.0f, 6.0f);
            }
            if (clicked && hov) {
                g_searchQuery.clear();
                g_searchActive = false;
                switchTab(i);
            }
            NodColor tabCol = (isViceUiTop && active) ? kGtaInkTop
                            : (tabNew ? col(kNewTextRgb, active ? 1.0f : 0.92f) : (active ? col(th.text, 1.0f) : col(th.text, isViceUiTop ? 0.88f : 0.78f)));
            const float maxTabTxtW = std::max(20.0f * sc, tabW - 9.0f * sc);
            const float measuredTabW = std::min(maxTabTxtW, d->measureText(d->user, 9.0f * sc, g_tabs[i].shortLabel));
            drawTextFit(d, tx + ((tabW - 3.0f) - measuredTabW) * 0.5f, barY + 6.5f * sc, maxTabTxtW, 9.0f * sc, tabCol, g_tabs[i].shortLabel);
        }
        d->drawLine(d->user, menuX + 12.0f * sc, barY + 29.0f * sc, menuX + menuW - 12.0f * sc, barY + 29.0f * sc, 1.0f, col(th.border, 0.35f));
        contentY = barY + 31.0f * sc;
    }
    // ---- LAYOUT C: COMPACT TRAINER ----
    else {
        d->fillRect(d->user, menuX + 1.0f, menuY + barH, menuW - 2.0f, 44.0f * sc, col(th.sidebar, std::min(1.0f, a + 0.05f)), std::max(0.0f, r - 1.0f));
        drawShadesLogo(d, menuX + 12.0f * sc, menuY + 5.0f * sc, 22.0f * sc, g_openAnim);
        float vPillW = std::max(54.0f * sc, d->measureText(d->user, 8.2f * sc, kShadesVersion) + 10.0f * sc);
        d->fillRect(d->user, menuX + 82.0f * sc, menuY + 11.0f * sc, vPillW, 13.5f * sc, col(th.accent, 0.22f), 4.0f);
        drawTextCenter(d, menuX + 82.0f * sc + vPillW * 0.5f, menuY + 13.2f * sc, 8.2f * sc, col(th.accent2, 1.0f), kShadesVersion);
        d->drawText(d->user, menuX + 14.0f * sc, menuY + 28.0f * sc, 9.5f * sc, col(th.muted, 0.92f), "Click header or press TAB to switch tabs");
        char idxBuf[32]; std::snprintf(idxBuf, sizeof(idxBuf), "%s (%d/%zu)", g_tabs[g_tabIdx].shortLabel, g_tabIdx + 1, g_tabs.size());
        drawTextRight(d, menuX + menuW - 14.0f * sc, menuY + 12.0f * sc, 10.5f * sc, col(th.accent2, 0.96f), idxBuf);
        if (clicked && mx >= menuX && mx <= menuX + menuW && my >= menuY && my <= menuY + 44.0f * sc) {
            g_searchQuery.clear();
            g_searchActive = false;
            switchTab(g_tabIdx + 1);
        }
        d->drawLine(d->user, menuX + 1.0f, menuY + 46.0f * sc, menuX + menuW - 1.0f, menuY + 46.0f * sc, 1.0f, col(th.border, 0.45f));
        contentY = menuY + 47.0f * sc;
    }

    // ---- Executive Content Header + Global Search + Conflict Pill + PANIC Button ----
    const float hdrH = 44.0f * sc;
    const float utilY = contentY + 9.0f * sc;
    const float utilH = 24.0f * sc;
    float utilRightX = contentX + contentW - 12.0f * sc;

    // 1) Crimson PANIC Button (always 1-click accessible)
    const float panicW = 50.0f * sc;
    const float panicX = utilRightX - panicW;
    const bool panicHov = !modalOpen && hasPtr && mx >= panicX && mx <= panicX + panicW && my >= utilY && my <= utilY + utilH;
    d->fillRect(d->user, panicX, utilY, panicW, utilH, colRgb(220/255.f, 38/255.f, 38/255.f, panicHov ? 0.38f : 0.20f), 6.0f * sc);
    d->strokeRect(d->user, panicX, utilY, panicW, utilH, colRgb(248/255.f, 113/255.f, 113/255.f, panicHov ? 1.0f : 0.72f), 1.1f, 6.0f * sc);
    drawTextCenter(d, panicX + panicW * 0.5f, utilY + 6.0f * sc, 9.5f * sc, colRgb(254/255.f, 202/255.f, 202/255.f, 1.0f), "PANIC");
    if (clicked && panicHov) {
        g_pendingActions.push_back(ActionId::PanicResetAll);
    }
    utilRightX = panicX - 6.0f * sc;

    // 2) Live Conflict Detection Pill (pulsing amber auto-resolve when conflicts exist)
    if (conflictCnt > 0) {
        char cfBuf[24];
        std::snprintf(cfBuf, sizeof(cfBuf), "! %d FIX", conflictCnt);
        const float cfW = std::max(54.0f * sc, d->measureText(d->user, 9.2f * sc, cfBuf) + 14.0f * sc);
        const float cfX = utilRightX - cfW;
        const bool cfHov = !modalOpen && hasPtr && mx >= cfX && mx <= cfX + cfW && my >= utilY && my <= utilY + utilH;
        const float cfPulse = 0.75f + 0.25f * std::sin(g_time * 6.0f);
        d->fillRect(d->user, cfX, utilY, cfW, utilH, colRgb(245/255.f, 158/255.f, 11/255.f, cfHov ? 0.36f : 0.22f), 6.0f * sc);
        d->strokeRect(d->user, cfX, utilY, cfW, utilH, colRgb(251/255.f, 191/255.f, 36/255.f, cfPulse), 1.1f, 6.0f * sc);
        drawTextCenter(d, cfX + cfW * 0.5f, utilY + 6.0f * sc, 9.2f * sc, colRgb(254/255.f, 243/255.f, 199/255.f, 1.0f), cfBuf);
        if (clicked && cfHov) {
            g_pendingActions.push_back(ActionId::ResolveConflictsNow);
        }
        utilRightX = cfX - 6.0f * sc;
    }

    // 3) Global Search Input Box (click or press / or Ctrl+F)
    const float searchW = isClassic ? 116.0f * sc : 156.0f * sc;
    const float searchX = utilRightX - searchW;
    const bool searchHov = !modalOpen && hasPtr && mx >= searchX && mx <= searchX + searchW && my >= utilY && my <= utilY + utilH;
    const bool hasClearBtn = !g_searchQuery.empty();
    const float clearX = searchX + searchW - 18.0f * sc;
    const bool clearHov = hasClearBtn && !modalOpen && hasPtr && mx >= clearX && mx <= searchX + searchW && my >= utilY && my <= utilY + utilH;

    d->fillRect(d->user, searchX, utilY, searchW, utilH, col(g_searchActive ? th.surfaceHi : th.surface, 0.94f), 6.0f * sc);
    d->strokeRect(d->user, searchX, utilY, searchW, utilH,
        g_searchActive ? col(th.accent2, 0.95f) : (searchHov ? col(th.accent, 0.75f) : col(th.border, 0.55f)), 1.0f, 6.0f * sc);

    std::string searchDisp;
    NodColor searchCol = col(th.muted, 0.85f);
    if (g_searchActive) {
        bool caretOn = std::fmod(g_time, 0.9f) < 0.5f;
        searchDisp = g_searchQuery + (caretOn ? "_" : "");
        searchCol = col(th.text, 1.0f);
    } else if (!g_searchQuery.empty()) {
        searchDisp = g_searchQuery;
        searchCol = col(th.accent2, 0.98f);
    } else {
        searchDisp = "Search [/]";
    }
    drawTextFit(d, searchX + 8.0f * sc, utilY + 5.8f * sc, searchW - (hasClearBtn ? 24.0f : 14.0f) * sc, 10.2f * sc, searchCol, searchDisp.c_str());
    if (hasClearBtn) {
        drawTextCenter(d, clearX + 9.0f * sc, utilY + 5.5f * sc, 10.5f * sc, clearHov ? colRgb(248/255.f, 113/255.f, 113/255.f, 1.0f) : col(th.muted, 0.92f), "x");
    }
    if (clicked) {
        if (clearHov) {
            g_searchQuery.clear();
            g_searchActive = false;
            buildDisplayRows();
        } else if (searchHov) {
            g_searchActive = true;
            syncTypingKeyStates();
        } else if (g_searchActive) {
            g_searchActive = false;
        }
    }
    utilRightX = searchX - 8.0f * sc;

    // Left Side of Content Header: Back + Folder Breadcrumb OR Search Title OR Tab Title
    const float leftTitleMaxW = std::max(60.0f * sc, utilRightX - (contentX + 14.0f * sc));
    if (!g_searchQuery.empty()) {
        int resCnt = std::max(0, (int)g_viewRows.size() - 1);
        char sHdr[96];
        std::snprintf(sHdr, sizeof(sHdr), "Search (%d)", resCnt);
        drawTextFit(d, contentX + 14.0f * sc, contentY + 9.0f * sc, leftTitleMaxW, 13.5f * sc, col(th.text, 1.0f), sHdr);
        std::string sub = "Matching \"" + g_searchQuery + "\" across all tabs";
        drawTextFit(d, contentX + 14.0f * sc, contentY + 26.0f * sc, leftTitleMaxW, 9.4f * sc, col(th.accent2, 0.90f), sub.c_str());
    } else if (!g_folderStack.empty()) {
        const auto* fld = g_folderStack.back().folder;
        float bx = contentX + 12.0f * sc, by = utilY, bw = 54.0f * sc, bh = utilH;
        bool bHov = !modalOpen && hasPtr && mx >= bx && mx <= bx + bw && my >= by && my <= by + bh;
        d->fillRect(d->user, bx, by, bw, bh, bHov ? col(th.accent, 0.30f) : col(th.surface, 0.90f), 6.0f * sc);
        d->strokeRect(d->user, bx, by, bw, bh, col(th.accent, bHov ? 0.95f : 0.55f), 1.0f, 6.0f * sc);
        drawTextCenter(d, bx + bw * 0.5f, by + 5.5f * sc, 10.5f * sc, col(th.text, 1.0f), "< Back");
        if (clicked && bHov) closeFolder();

        const float fTxtX = bx + bw + 9.0f * sc;
        const float fMaxW = std::max(40.0f * sc, utilRightX - fTxtX);
        drawTextFit(d, fTxtX, contentY + 8.0f * sc, fMaxW, 12.8f * sc, col(th.text, 1.0f), fld->label);
        std::string bcPath = g_tabs[g_tabIdx].shortLabel;
        for (size_t k = 0; k + 1 < g_folderStack.size(); ++k) {
            bcPath += " > ";
            bcPath += g_folderStack[k].folder->label;
        }
        drawTextFit(d, fTxtX, contentY + 25.0f * sc, fMaxW, 9.2f * sc, col(th.accent2, 0.90f), bcPath.c_str());
    } else {
        drawTextFit(d, contentX + 14.0f * sc, contentY + 13.0f * sc, leftTitleMaxW, 14.5f * sc, col(th.text, 1.0f), g_tabs[g_tabIdx].label);
    }

    d->drawLine(d->user, contentX + 12.0f * sc, contentY + hdrH - 2.0f, contentX + contentW - 12.0f * sc, contentY + hdrH - 2.0f, 1.0f, col(th.border, 0.38f));
    float listTop = contentY + hdrH + 2.0f * sc;

    // Optional live conflict summary ribbon right below header when active conflicts exist
    if (conflictCnt > 0 && !activeConflicts.empty()) {
        const float ribH = 22.0f * sc;
        d->fillRect(d->user, contentX + 12.0f * sc, listTop, contentW - 24.0f * sc, ribH, colRgb(245/255.f, 158/255.f, 11/255.f, 0.14f), 5.0f * sc);
        d->strokeRect(d->user, contentX + 12.0f * sc, listTop, contentW - 24.0f * sc, ribH, colRgb(251/255.f, 191/255.f, 36/255.f, 0.55f), 1.0f, 5.0f * sc);
        char cMsg[128];
        if (conflictCnt > 1) std::snprintf(cMsg, sizeof(cMsg), "Conflict: %s (+%d more)", activeConflicts[0], conflictCnt - 1);
        else                 std::snprintf(cMsg, sizeof(cMsg), "Conflict: %s", activeConflicts[0]);
        drawTextFit(d, contentX + 20.0f * sc, listTop + 5.0f * sc, contentW - 96.0f * sc, 9.6f * sc, colRgb(254/255.f, 243/255.f, 199/255.f, 0.98f), cMsg);
        drawTextRight(d, contentX + contentW - 20.0f * sc, listTop + 5.0f * sc, 9.2f * sc, colRgb(251/255.f, 191/255.f, 36/255.f, 1.0f), "Click FIX");
        if (clicked && mx >= contentX + 12.0f * sc && mx <= contentX + contentW - 12.0f * sc && my >= listTop && my <= listTop + ribH) {
            g_pendingActions.push_back(ActionId::ResolveConflictsNow);
        }
        listTop += ribH + 4.0f * sc;
    }

    // ---- Unified Scrollable Option List (Normal / Global Search / Bookmarks) ----
    const float footerH = 48.0f * sc;
    const float listH = std::max(60.0f, (menuY + menuH - footerH) - listTop);
    const float secH = 24.0f * sc;
    const float fldH = (g_state.expCompact ? 38.0f : 46.0f) * sc;
    const float rowH = (g_state.expCompact ? 30.0f : 35.0f) * sc;
    const float subRowH = (g_state.expCompact ? 36.0f : 42.0f) * sc;
    const float rowPadX = 12.0f * sc;
    const float rowW = contentW - rowPadX * 2.0f - 10.0f * sc;

    auto calcRowH = [&](const DisplayRow& dr) -> float {
        if (rowIsSection(dr)) return secH;
        if (dr.item && dr.item->type == ItemType::Folder) return fldH;
        if (dr.item && !dr.subTag.empty()) return subRowH;
        return rowH;
    };

    static std::vector<float> yOff;
    yOff.assign(g_viewRows.size(), 0.0f);
    float totalH = 0.0f;
    for (size_t i = 0; i < g_viewRows.size(); ++i) {
        yOff[i] = totalH;
        totalH += calcRowH(g_viewRows[i]);
    }

    // Mouse wheel scroll (only when modal overlays are closed)
    if (!modalOpen && hasPtr && in->mouseWheel != 0.0f && mx >= contentX && mx <= contentX + contentW && my >= listTop && my <= listTop + listH) {
        g_targetScrollY -= in->mouseWheel * 38.0f * sc;
    }

    // Keep selected item visible when navigating with keyboard/gamepad
    if ((in->navUp || in->navDown) && g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size()) {
        float sy = yOff[g_selIdx];
        float sh = calcRowH(g_viewRows[g_selIdx]);
        if (sy < g_targetScrollY) g_targetScrollY = std::max(0.0f, sy - secH);
        else if (sy + sh > g_targetScrollY + listH) g_targetScrollY = sy + sh - listH + 8.0f * sc;
    }

    const float maxScroll = std::max(0.0f, totalH - listH + 8.0f * sc);
    g_targetScrollY = std::clamp(g_targetScrollY, 0.0f, maxScroll);
    g_scrollY = spring ? (g_scrollY + (g_targetScrollY - g_scrollY) * std::min(1.0f, dt * 18.0f)) : g_targetScrollY;

    // Gliding selection highlight Y
    float selTgtY = (g_selIdx >= 0 && g_selIdx < (int)yOff.size()) ? yOff[g_selIdx] : 0.0f;
    float selH = (g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size()) ? calcRowH(g_viewRows[g_selIdx]) : rowH;
    g_animSelY = spring ? (g_animSelY + (selTgtY - g_animSelY) * std::min(1.0f, dt * 20.0f)) : selTgtY;
    // The bar's height glides too, so moving between a folder card and a regular row morphs smoothly.
    static float s_animSelH = 0.0f;
    if (!spring || s_animSelH <= 0.0f || !std::isfinite(s_animSelH)) s_animSelH = selH;
    else s_animSelH += (selH - s_animSelH) * std::min(1.0f, dt * 20.0f);
    selH = s_animSelH;

    const float ca = g_contentAlpha * g_openAnim;
    const float ox = g_slideX;

    d->pushClip(d->user, contentX + 4.0f, listTop, contentW - 8.0f, listH);

    if (!g_searchQuery.empty() && g_viewRows.size() <= 1) {
        char emptyMsg[96];
        std::snprintf(emptyMsg, sizeof(emptyMsg), "No options match \"%.48s\"", g_searchQuery.c_str());
        drawTextCenter(d, contentX + contentW * 0.5f, listTop + listH * 0.38f, 13.0f * sc, col(th.text, 0.90f * ca), emptyMsg);
        drawTextCenter(d, contentX + contentW * 0.5f, listTop + listH * 0.38f + 22.0f * sc, 10.5f * sc, col(th.muted, 0.85f * ca),
            "Try a shorter word, e.g. god, pin, spawn, teleport, weather, money");
        drawTextCenter(d, contentX + contentW * 0.5f, listTop + listH * 0.38f + 40.0f * sc, 10.0f * sc, col(th.muted, 0.70f * ca),
            "Backspace edits  |  Esc clears the search");
    } else if (g_viewRows.empty()) {
        drawTextCenter(d, contentX + contentW * 0.5f, listTop + listH * 0.42f, 13.0f * sc, col(th.muted, 0.90f * ca),
            "No options in this category.");
    }

    // Authentic GTA VI Settings Style: solid crisp white selection bar with dark plum ink text!
    const bool gtaStyle = (g_state.themeIdx == 0);
    const NodColor gtaInk      = colRgb(24/255.f, 12/255.f, 36/255.f, ca);
    const NodColor gtaInkMuted = colRgb(76/255.f, 52/255.f, 94/255.f, ca);

    // Draw gliding selection highlight behind selected row
    if (g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size() && !rowIsSection(g_viewRows[g_selIdx])) {
        float hy = listTop + g_animSelY - g_scrollY;
        float rx = contentX + rowPadX + ox;
        if (gtaStyle) {
            // Exact Rockstar GTA VI solid crisp white bar (smooth, zero hard vertical seam!)
            d->fillRect(d->user, rx, hy + 1.5f, rowW, selH - 3.0f, colRgb(1.0f, 1.0f, 1.0f, 0.96f * ca), 2.0f);
        } else {
            d->fillRect(d->user, rx, hy + 2.0f, rowW, selH - 4.0f, col(th.surfaceHi, 0.94f * ca), std::min(8.0f * sc, r));
            d->strokeRect(d->user, rx, hy + 2.0f, rowW, selH - 4.0f, col(th.accent, 0.78f * ca), 1.0f, std::min(8.0f * sc, r));
            float barP = 0.75f + std::sin(g_time * 5.0f) * 0.25f;
            d->fillRect(d->user, rx, hy + 6.0f * sc, 3.5f * sc, selH - 12.0f * sc, col(th.accent2, barP * ca), 1.5f);
        }
    }

    // Dragging slider update
    if (g_dragSlider && hasPtr && in->mouseDown) {
        float pct = std::clamp((mx - g_dragBarX) / std::max(1.0f, g_dragBarW), 0.0f, 1.0f);
        if (g_dragSlider->type == ItemType::SliderFloat && g_dragSlider->fPtr) {
            float raw = g_dragSlider->fMin + pct * (g_dragSlider->fMax - g_dragSlider->fMin);
            *g_dragSlider->fPtr = std::clamp(std::round(raw / g_dragSlider->fStep) * g_dragSlider->fStep, g_dragSlider->fMin, g_dragSlider->fMax);
        } else if (g_dragSlider->type == ItemType::SliderInt && g_dragSlider->iPtr) {
            float raw = g_dragSlider->iMin + pct * (float)(g_dragSlider->iMax - g_dragSlider->iMin);
            *g_dragSlider->iPtr = std::clamp((int)std::round(raw / (float)g_dragSlider->iStep) * g_dragSlider->iStep, g_dragSlider->iMin, g_dragSlider->iMax);
        }
    }

    MenuItem* folderToOpen = nullptr;

    for (int i = 0; i < (int)g_viewRows.size(); ++i) {
        DisplayRow& dr = g_viewRows[i];
        float ih = calcRowH(dr);
        float ry = listTop + yOff[i] - g_scrollY;
        if (ry + ih < listTop - 6.0f || ry > listTop + listH + 6.0f) continue;

        float rx = contentX + rowPadX + ox;

        // ---- SECTION HEADER (GTA VI bold crisp white uppercase heading + hairline rule) ----
        if (rowIsSection(dr)) {
            const char* sTxt = dr.secLabel ? dr.secLabel : (dr.item ? dr.item->label : "");
            if (gtaStyle) {
                drawTextFit(d, rx + 2.0f, ry + 5.0f * sc, rowW - 8.0f, 11.2f * sc, colRgb(1.0f, 1.0f, 1.0f, 0.98f * ca), sTxt);
                d->drawLine(d->user, rx, ry + ih - 1.5f, rx + rowW, ry + ih - 1.5f, 1.0f, colRgb(1.0f, 1.0f, 1.0f, 0.22f * ca));
            } else {
                drawTextFit(d, rx + 4.0f, ry + 6.0f * sc, rowW - 8.0f, 10.0f * sc, col(th.accent2, 0.96f * ca), sTxt);
                float tw = std::min(rowW - 18.0f * sc, d->measureText(d->user, 10.0f * sc, sTxt));
                if (tw + 16.0f * sc < rowW) {
                    d->drawLine(d->user, rx + tw + 12.0f * sc, ry + 12.0f * sc, rx + rowW, ry + 12.0f * sc, 1.0f, col(th.border, 0.36f * ca));
                }
            }
            continue;
        }

        bool selected = (i == g_selIdx);
        bool hov = !modalOpen && hasPtr && mx >= contentX + rowPadX && mx <= contentX + rowPadX + rowW &&
                   my >= std::max(listTop, ry) && my <= std::min(listTop + listH, ry + ih);
        float rightX = rx + rowW - 10.0f * sc;

        // ---- QUICK UTILITY ACTION ROW (Bookmarks Tab) ----
        if (!dr.item && dr.quickAction != ActionId::None) {
            if (!selected && hov) {
                d->fillRect(d->user, rx, ry + 2.0f, rowW, ih - 4.0f, col(th.surface, 0.65f * ca), std::min(8.0f * sc, r));
            }
            const bool isPanic = (dr.quickAction == ActionId::PanicResetAll);
            const bool isFix   = (dr.quickAction == ActionId::ResolveConflictsNow);
            const char* bLbl   = dr.quickBtn ? dr.quickBtn : "Run";
            float pw = std::max(54.0f * sc, d->measureText(d->user, 10.2f * sc, bLbl) + 18.0f * sc);
            float ph = 20.0f * sc, px = rightX - pw, py = ry + (ih - ph) * 0.5f;

            drawTextFit(d, rx + 12.0f * sc, ry + (ih - 12.5f * sc) * 0.5f, rowW - pw - 28.0f * sc, 11.8f * sc,
                isPanic ? colRgb(254/255.f, 202/255.f, 202/255.f, ca) : col(th.text, selected ? ca : 0.88f * ca), dr.subTag.c_str());

            NodColor btnBg = isPanic ? colRgb(220/255.f, 38/255.f, 38/255.f, selected ? 0.42f * ca : 0.24f * ca)
                                     : (isFix ? colRgb(245/255.f, 158/255.f, 11/255.f, selected ? 0.38f * ca : 0.20f * ca)
                                              : (selected ? col(th.accent, 0.32f * ca) : col(th.surface, 0.90f * ca)));
            NodColor btnSt = isPanic ? colRgb(248/255.f, 113/255.f, 113/255.f, 0.90f * ca)
                                     : (isFix ? colRgb(251/255.f, 191/255.f, 36/255.f, 0.90f * ca)
                                              : (selected ? col(th.accent2, 0.90f * ca) : col(th.border, 0.65f * ca)));
            d->fillRect(d->user, px, py, pw, ph, btnBg, 5.0f * sc);
            d->strokeRect(d->user, px, py, pw, ph, btnSt, 1.0f, 5.0f * sc);
            drawTextCenter(d, px + pw * 0.5f, py + 4.0f * sc, 10.0f * sc, col(th.text, ca), bLbl);

            if (clicked && hov) {
                g_selIdx = i;
                g_pendingActions.push_back(dr.quickAction);
            }
            continue;
        }

        if (!dr.item) continue;
        MenuItem& it = *dr.item;
        bool itemNew = kHighlightNewItems && it.isNew;

        if (gtaStyle) {
            // Crisp GTA VI horizontal hairline divider between rows (no cluttered boxes!)
            if (!selected) {
                if (hov) d->fillRect(d->user, rx, ry + 1.5f, rowW, ih - 3.0f, colRgb(1.0f, 1.0f, 1.0f, 0.11f * ca), 2.0f);
                d->drawLine(d->user, rx, ry + ih - 0.5f, rx + rowW, ry + ih - 0.5f, 1.0f, colRgb(1.0f, 1.0f, 1.0f, 0.14f * ca));
            }
        } else {
            if (!selected && hov) {
                d->fillRect(d->user, rx, ry + 2.0f, rowW, ih - 4.0f, col(itemNew ? kNewPillBgRgb : th.surface, itemNew ? 0.14f * ca : 0.65f * ca), std::min(8.0f * sc, r));
            } else if (!selected && it.type == ItemType::Folder) {
                d->fillRect(d->user, rx, ry + 2.5f, rowW, ih - 5.0f, col(itemNew ? kNewPillBgRgb : th.surface, itemNew ? 0.10f * ca : 0.44f * ca), std::min(8.0f * sc, r));
                d->strokeRect(d->user, rx, ry + 2.5f, rowW, ih - 5.0f, col(itemNew ? kNewAccentRgb : th.border, itemNew ? 0.52f * ca : 0.35f * ca), 1.0f, std::min(8.0f * sc, r));
            } else if (!selected && itemNew) {
                d->fillRect(d->user, rx, ry + 2.0f, rowW, ih - 4.0f, col(kNewPillBgRgb, 0.07f * ca), std::min(8.0f * sc, r));
                d->strokeRect(d->user, rx, ry + 2.0f, rowW, ih - 4.0f, col(kNewAccentRgb, 0.28f * ca), 1.0f, std::min(8.0f * sc, r));
            }
        }

        if (it.pulse > 0.0f) {
            it.pulse = std::max(0.0f, it.pulse - dt * 3.2f);
            d->fillRect(d->user, rx, ry + 2.0f, rowW, ih - 4.0f, col(itemNew ? kNewAccentRgb : th.accent2, it.pulse * 0.22f), gtaStyle ? 2.0f : std::min(8.0f * sc, r));
        }

        // ---- FOLDER CARD (Clip-free drawTextFit!) ----
        if (it.type == ItemType::Folder) {
            const bool darkOnWhite = gtaStyle && selected;
            float icBox = ih - 14.0f * sc;
            if (!gtaStyle) {
                d->fillRect(d->user, rx + 8.0f * sc, ry + 7.0f * sc, icBox, icBox, col(itemNew ? kNewAccentRgb : th.accent, (selected ? 0.30f : 0.17f) * ca), 6.0f * sc);
            }
            d->drawIcon(d->user, makeIcon(it.iconId), rx + 8.0f * sc + (icBox - 14.0f * sc) * 0.5f, ry + 7.0f * sc + (icBox - 14.0f * sc) * 0.5f, 14.0f * sc,
                darkOnWhite ? gtaInk : col(itemNew ? kNewTextRgb : (gtaStyle ? th.text : th.accent2), ca));

            float tx = rx + 14.0f * sc + icBox;
            int actIn = countActiveInList(it.children);
            float rightReserve = (actIn > 0 ? 115.0f : 75.0f) * sc + (itemNew ? 34.0f * sc : 0.0f);
            float textMaxW = std::max(40.0f, rowW - (tx - rx) - rightReserve);
            drawTextFit(d, tx, ry + (g_state.expCompact ? 6.0f : 8.0f) * sc, textMaxW, 12.4f * sc,
                darkOnWhite ? gtaInk : col(itemNew ? kNewTextRgb : th.text, ca), it.label);
            if (!g_state.expCompact && it.subtitle && it.subtitle[0]) {
                drawTextFit(d, tx, ry + 24.5f * sc, textMaxW, 9.8f * sc,
                    darkOnWhite ? gtaInkMuted : col(itemNew ? kNewAccentRgb : th.muted, (itemNew ? 0.86f : 0.90f) * ca), it.subtitle);
            }

            float tChev = (selected || hov) ? 4.0f * sc : 0.0f;
            it.animChev = spring ? (it.animChev + (tChev - it.animChev) * std::min(1.0f, dt * 16.0f)) : tChev;
            drawTextRight(d, rightX - 3.0f * sc + it.animChev, ry + (ih - 14.0f * sc) * 0.5f, 14.0f * sc,
                darkOnWhite ? gtaInk : col(itemNew ? kNewTextRgb : (selected ? th.accent2 : th.text), 0.92f * ca), ">");

            char cTxt[16]; std::snprintf(cTxt, sizeof(cTxt), "%d", visibleChildCount(it));
            float cw = std::max(24.0f * sc, d->measureText(d->user, 10.0f * sc, cTxt) + 12.0f * sc);
            float pillCurX = rightX - cw - 16.0f * sc;
            if (!gtaStyle) {
                d->fillRect(d->user, pillCurX, ry + (ih - 18.0f * sc) * 0.5f, cw, 18.0f * sc, col(th.bg, 0.72f * ca), 9.0f * sc);
            }
            drawTextCenter(d, pillCurX + cw * 0.5f, ry + (ih - 11.0f * sc) * 0.5f, 10.0f * sc,
                darkOnWhite ? gtaInkMuted : col(th.muted, 0.95f * ca), cTxt);

            if (itemNew) {
                float nw = 30.0f * sc;
                pillCurX -= (nw + 6.0f * sc);
                d->fillRect(d->user, pillCurX, ry + (ih - 16.0f * sc) * 0.5f, nw, 16.0f * sc, darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.14f * ca) : col(kNewPillBgRgb, 0.24f * ca), gtaStyle ? 2.0f : 8.0f * sc);
                d->strokeRect(d->user, pillCurX, ry + (ih - 16.0f * sc) * 0.5f, nw, 16.0f * sc, darkOnWhite ? gtaInk : col(kNewAccentRgb, 0.85f * ca), 1.0f, gtaStyle ? 2.0f : 8.0f * sc);
                drawTextCenter(d, pillCurX + nw * 0.5f, ry + (ih - 9.5f * sc) * 0.5f, 8.5f * sc, darkOnWhite ? gtaInk : col(kNewTextRgb, ca), "NEW");
            }

            if (actIn > 0) {
                char aTxt[16]; std::snprintf(aTxt, sizeof(aTxt), "%d ON", actIn);
                float aw = d->measureText(d->user, 9.5f * sc, aTxt) + 12.0f * sc;
                pillCurX -= (aw + 6.0f * sc);
                d->fillRect(d->user, pillCurX, ry + (ih - 18.0f * sc) * 0.5f, aw, 18.0f * sc, darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.14f * ca) : col(th.success, 0.22f * ca), gtaStyle ? 2.0f : 9.0f * sc);
                drawTextCenter(d, pillCurX + aw * 0.5f, ry + (ih - 10.5f * sc) * 0.5f, 9.5f * sc, darkOnWhite ? gtaInk : col(th.success, ca), aTxt);
            }

            if (clicked && hov) { g_selIdx = i; folderToOpen = &it; }
            continue;
        }

        // ---- REGULAR ITEM (with inline Bookmark Star + Keybind Chip + Clip-free drawTextFit!) ----
        const bool canStar = (it.type != ItemType::Info);
        MenuItem* bindTarget = it.linkedAct ? it.linkedAct : &it;   // a linked dropdown binds its Apply action
        const bool canBind = (it.type == ItemType::Toggle || it.type == ItemType::Action || it.linkedAct != nullptr);
        const bool starred = canStar && isBookmarked(it.label);
        const uint32_t boundVk = canBind ? getKeybindVk(bindTarget->label) : 0;

        bool starConsumedClick = false;
        bool bindConsumedClick = false;

        float labelX = rx + 9.0f * sc;
        if (canStar) {
            const float stW = 16.0f * sc;
            const float stX = labelX;
            const bool stHov = hov && mx >= stX - 2.0f && mx <= stX + stW + 2.0f;
            if (starred || selected || hov) {
                NodColor stCol = starred ? colRgb(250/255.f, 204/255.f, 21/255.f, ca) : (stHov ? col(th.accent2, ca) : col(th.muted, 0.48f * ca));
                d->drawIcon(d->user, makeIcon(NOD_ICON_STAR), stX, ry + (ih - 11.5f * sc) * 0.5f, 11.5f * sc, stCol);
            }
            if (clicked && stHov) {
                g_selIdx = i;
                toggleBookmark(it.label);
                starConsumedClick = true;
            }
            labelX += stW + 3.0f * sc;
        }

        if (itemNew) {
            float nw = 28.0f * sc, nh = 14.0f * sc;
            float ny = ry + (ih - nh) * 0.5f;
            d->fillRect(d->user, labelX, ny, nw, nh, col(kNewPillBgRgb, 0.24f * ca), 4.0f);
            d->strokeRect(d->user, labelX, ny, nw, nh, col(kNewAccentRgb, 0.85f * ca), 1.0f, 4.0f);
            drawTextCenter(d, labelX + nw * 0.5f, ny + 2.5f * sc, 8.0f * sc, col(kNewTextRgb, ca), "NEW");
            labelX += nw + 6.0f * sc;
        }

        // Compute right control reserve & optional inline [KEY] chip
        float ctrlReserve = 140.0f * sc;
        if (it.type == ItemType::Toggle)      ctrlReserve = 50.0f * sc;
        else if (it.type == ItemType::Action) ctrlReserve = std::max(64.0f * sc, d->measureText(d->user, 10.2f * sc, it.btnText) + 28.0f * sc);
        else if (it.type == ItemType::Cycler) ctrlReserve = it.linkedAct ? 252.0f * sc : 192.0f * sc;
        else if (it.type == ItemType::Info)   ctrlReserve = 195.0f * sc;

        float bindExtraReserve = 0.0f;
        if (canBind && (boundVk != 0 || selected || hov)) {
            std::string kStr = (boundVk != 0) ? ("[" + vkToShortName(boundVk) + "]") : "[KEY]";
            float kw = std::max(30.0f * sc, d->measureText(d->user, 8.6f * sc, kStr.c_str()) + 10.0f * sc);
            float kh = 16.0f * sc;
            float kx = rightX - ctrlReserve - kw - 4.0f * sc;
            float ky = ry + (ih - kh) * 0.5f;
            bool kHov = hov && mx >= kx && mx <= kx + kw && my >= ky - 2.0f && my <= ky + kh + 2.0f;

            d->fillRect(d->user, kx, ky, kw, kh,
                (boundVk != 0) ? col(th.accent, (kHov ? 0.34f : 0.20f) * ca) : col(th.surface, (kHov ? 0.90f : 0.55f) * ca), 4.0f * sc);
            d->strokeRect(d->user, kx, ky, kw, kh,
                (boundVk != 0 || kHov) ? col(th.accent2, 0.85f * ca) : col(th.border, 0.45f * ca), 1.0f, 4.0f * sc);
            drawTextCenter(d, kx + kw * 0.5f, ky + 3.0f * sc, 8.6f * sc,
                (boundVk != 0) ? col(th.accent2, ca) : col(th.muted, (kHov ? 0.98f : 0.72f) * ca), kStr.c_str());

            if (clicked && kHov) {
                g_selIdx = i;
                g_bindingItem = bindTarget;
                syncBindCaptureKeys();
                bindConsumedClick = true;
            }
            bindExtraReserve = kw + 10.0f * sc;
        }

        const bool darkOnWhite = gtaStyle && selected;
        const float labelMaxW = std::max(44.0f * sc, (rightX - ctrlReserve - bindExtraReserve) - labelX - 6.0f * sc);
        NodColor lblCol = darkOnWhite ? gtaInk
                        : (itemNew ? col(kNewTextRgb, selected ? ca : 0.94f * ca)
                                   : (selected ? col(th.text, ca) : col(th.text, 0.92f * ca)));
        if (!dr.subTag.empty()) {
            drawTextFit(d, labelX, ry + 5.5f * sc, labelMaxW, 11.8f * sc, lblCol, it.label);
            drawTextFit(d, labelX, ry + 21.5f * sc, labelMaxW, 8.8f * sc, darkOnWhite ? gtaInkMuted : col(th.accent2, 0.78f * ca), dr.subTag.c_str());
        } else {
            drawTextFit(d, labelX, ry + (ih - 12.8f * sc) * 0.5f, labelMaxW, 12.0f * sc, lblCol, it.label);
        }

        const bool rowClick = clicked && hov && !starConsumedClick && !bindConsumedClick;

        if (it.type == ItemType::Toggle && it.bPtr) {
            bool on = *it.bPtr;
            float tgt = on ? 1.0f : 0.0f;
            it.animToggle = spring ? (it.animToggle + (tgt - it.animToggle) * std::min(1.0f, dt * 18.0f)) : tgt;
            if (gtaStyle) {
                // Authentic GTA VI Settings inline toggle: crisp "ON" / "OFF" + "<  >" arrows!
                const char* vStr = on ? "ON" : "OFF";
                NodColor vCol = darkOnWhite ? gtaInk : (on ? colRgb(1.0f, 1.0f, 1.0f, ca) : colRgb(1.0f, 1.0f, 1.0f, 0.62f * ca));
                NodColor cCol = darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, 0.65f * ca);
                drawTextRight(d, rightX - 2.0f * sc,  ry + (ih - 11.5f * sc) * 0.5f, 11.0f * sc, cCol, ">");
                drawTextRight(d, rightX - 18.0f * sc, ry + (ih - 11.5f * sc) * 0.5f, 11.0f * sc, cCol, "<");
                drawTextRight(d, rightX - 32.0f * sc, ry + (ih - 12.0f * sc) * 0.5f, 11.4f * sc, vCol, vStr);
                if (on) {
                    float vw = d->measureText(d->user, 11.4f * sc, vStr);
                    d->fillRect(d->user, rightX - 32.0f * sc - vw - 10.0f * sc, ry + (ih - 5.0f * sc) * 0.5f, 5.0f * sc, 5.0f * sc,
                        darkOnWhite ? colRgb(255/255.f, 45/255.f, 149/255.f, ca) : col(th.success, ca), 2.5f * sc);
                }
            } else {
                float swW = 36.0f * sc, swH = 18.0f * sc, swX = rightX - swW, swY = ry + (ih - swH) * 0.5f;
                if (on) d->fillRect(d->user, swX - 2.5f, swY - 2.5f, swW + 5.0f, swH + 5.0f, col(th.accent, 0.20f * ca), 10.5f * sc);
                d->fillRect(d->user, swX, swY, swW, swH, on ? col(th.accent, 0.92f * ca) : col(th.surface, ca), 9.0f * sc);
                d->strokeRect(d->user, swX, swY, swW, swH, on ? col(th.accent2, 0.92f * ca) : col(th.border, 0.70f * ca), 1.0f, 9.0f * sc);
                float knobD = swH - 5.0f * sc;
                d->fillRect(d->user, swX + 2.5f * sc + it.animToggle * (swW - swH), swY + 2.5f * sc, knobD, knobD, col(th.text, ca), knobD * 0.5f);
            }
            if (rowClick) {
                g_selIdx = i; *it.bPtr = !on; it.pulse = 1.0f;
                recordRecent(it.label);
                std::string tMsg = std::string(it.label) + (*it.bPtr ? ": ON" : ": OFF");
                g_toasts.insert(g_toasts.begin(), ToastEntry{ tMsg, 2.2f, 2.2f, 26.0f });
                if (g_toasts.size() > 3) g_toasts.pop_back();
                features::telemetry::logToast("[TOGGLE] " + tMsg);
            }
        } else if (it.type == ItemType::SliderFloat || it.type == ItemType::SliderInt) {
            float barW = 86.0f * sc, sBarH = gtaStyle ? 3.5f * sc : 6.0f * sc, barX = rightX - barW, barY = ry + (ih - sBarH) * 0.5f;
            float pct = 0.0f;
            char vBuf[32]{};
            if (it.type == ItemType::SliderFloat && it.fPtr) {
                pct = std::clamp((*it.fPtr - it.fMin) / std::max(0.0001f, it.fMax - it.fMin), 0.0f, 1.0f);
                if (std::strcmp(it.fmt, "%.0f%%") == 0 && it.fMax <= 1.01f) std::snprintf(vBuf, sizeof(vBuf), it.fmt, (*it.fPtr) * 100.0f);
                else std::snprintf(vBuf, sizeof(vBuf), it.fmt, *it.fPtr);
            } else if (it.type == ItemType::SliderInt && it.iPtr) {
                pct = std::clamp((float)(*it.iPtr - it.iMin) / std::max(1.0f, (float)(it.iMax - it.iMin)), 0.0f, 1.0f);
                std::snprintf(vBuf, sizeof(vBuf), it.fmt, *it.iPtr);
            }
            drawTextRight(d, barX - 8.0f * sc, ry + (ih - 11.5f * sc) * 0.5f, 10.8f * sc,
                darkOnWhite ? gtaInk : (gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.94f * ca) : col(th.accent2, 0.96f * ca)), vBuf);
            if (gtaStyle) {
                d->fillRect(d->user, barX, barY, barW, sBarH, darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.22f * ca) : colRgb(1.0f, 1.0f, 1.0f, 0.24f * ca), 1.5f);
                d->fillRect(d->user, barX, barY, std::max(3.0f, barW * pct), sBarH, darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, 0.96f * ca), 1.5f);
                d->fillRect(d->user, barX + barW * pct - 2.0f * sc, barY - 4.0f * sc, 4.0f * sc, 11.5f * sc, darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, ca), 1.0f);
            } else {
                d->fillRect(d->user, barX, barY, barW, sBarH, col(th.surface, ca), 3.0f);
                d->fillRect(d->user, barX, barY, std::max(4.0f, barW * pct), sBarH, col(th.accent, 0.96f * ca), 3.0f);
                d->fillRect(d->user, barX + barW * pct - 5.0f * sc, barY - 3.5f * sc, 10.0f * sc, 13.0f * sc, col(th.text, ca), 3.5f);
            }
            if (rowClick) {
                g_selIdx = i;
                recordRecent(it.label);
                if (mx >= barX - 8.0f && mx <= barX + barW + 8.0f) {
                    g_dragSlider = &it; g_dragBarX = barX; g_dragBarW = barW;
                }
            }
        } else if (it.type == ItemType::Cycler && it.iPtr) {
            const int cnt = cyclerCount(it);
            // Linked "Apply" button (the old separate Apply row), drawn right of the value
            float cRight = rightX;
            bool linkBtnClicked = false;
            if (it.linkedAct) {
                const char* bt = it.linkedAct->btnText ? it.linkedAct->btnText : "Go";
                const float abw = std::max(44.0f * sc, d->measureText(d->user, 10.2f * sc, bt) + 16.0f * sc);
                const float abh = 20.0f * sc, abx = rightX - abw, aby = ry + (ih - abh) * 0.5f;
                const bool abHov = hov && mx >= abx && mx <= abx + abw;
                if (gtaStyle) {
                    d->fillRect(d->user, abx, aby, abw, abh, darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, (abHov ? 0.24f : 0.14f) * ca) : colRgb(1.0f, 1.0f, 1.0f, (abHov ? 0.20f : 0.10f) * ca), 2.0f);
                    d->strokeRect(d->user, abx, aby, abw, abh, darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.72f * ca) : colRgb(1.0f, 1.0f, 1.0f, 0.42f * ca), 1.0f, 2.0f);
                    drawTextCenter(d, abx + abw * 0.5f, aby + 4.0f * sc, 10.2f * sc, darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, 0.94f * ca), bt);
                } else {
                    d->fillRect(d->user, abx, aby, abw, abh, (selected || abHov) ? col(th.accent, 0.32f * ca) : col(th.surface, 0.90f * ca), 5.0f * sc);
                    d->strokeRect(d->user, abx, aby, abw, abh, (selected || abHov) ? col(th.accent2, 0.90f * ca) : col(th.border, 0.65f * ca), 1.0f, 5.0f * sc);
                    drawTextCenter(d, abx + abw * 0.5f, aby + 4.0f * sc, 10.2f * sc, (selected || abHov) ? col(th.text, ca) : col(th.muted, ca), bt);
                }
                cRight = abx - 8.0f * sc;
                if (rowClick && abHov) { g_selIdx = i; fireMenuAction(*it.linkedAct); linkBtnClicked = true; }
            }
            int idx = (cnt > 0) ? std::clamp(*it.iPtr, 0, cnt - 1) : 0;
            if (cnt > 0) *it.iPtr = idx;
            const char* curLbl = cyclerLabel(it, idx);
            const bool isThisDd = (g_ddItem == &it);
            float cw = 200.0f * sc, ch = 22.0f * sc, cx = cRight - cw, cy = ry + (ih - ch) * 0.5f;
            if (gtaStyle) {
                // Exact GTA VI Settings Cycler: "Value   2 / 4   <  >" with zero dark box!
                char cntBuf[24]; std::snprintf(cntBuf, sizeof(cntBuf), "%d / %d", idx + 1, std::max(1, cnt));
                NodColor vCol = darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, 0.94f * ca);
                NodColor cCol = darkOnWhite ? gtaInkMuted : colRgb(1.0f, 1.0f, 1.0f, 0.68f * ca);
                drawTextRight(d, cRight - 2.0f * sc,  cy + 4.0f * sc, 11.2f * sc, vCol, ">");
                drawTextRight(d, cRight - 18.0f * sc, cy + 4.0f * sc, 11.2f * sc, vCol, "<");
                drawTextRight(d, cRight - 32.0f * sc, cy + 4.5f * sc, 10.0f * sc, cCol, cntBuf);
                float cntW = d->measureText(d->user, 10.0f * sc, cntBuf);
                float lblMax = std::max(44.0f * sc, cw - cntW - 42.0f * sc);
                float lblW = std::min(lblMax, d->measureText(d->user, 11.0f * sc, curLbl));
                drawTextFit(d, cRight - 38.0f * sc - cntW - lblW, cy + 4.2f * sc, lblMax, 11.0f * sc, vCol, curLbl);
            } else {
                d->fillRect(d->user, cx, cy, cw, ch, col(isThisDd ? th.surfaceHi : th.surface, 0.94f * ca), 5.0f * sc);
                d->strokeRect(d->user, cx, cy, cw, ch, (isThisDd || selected) ? col(itemNew ? kNewAccentRgb : th.accent, 0.88f * ca) : col(th.border, 0.52f * ca), 1.0f, 5.0f * sc);
                d->drawText(d->user, cx + 6.0f * sc, cy + 4.0f * sc, 11.0f * sc, col(th.accent2, 0.95f * ca), "<");
                drawTextRight(d, cx + cw - 6.0f * sc, cy + 4.0f * sc, 11.0f * sc, col(th.accent2, 0.95f * ca), ">");
                drawTextRight(d, cx + cw - 17.0f * sc, cy + 4.5f * sc, 9.5f * sc, col(itemNew ? kNewTextRgb : th.muted, 0.90f * ca), isThisDd ? "^" : "v");
                drawTextFit(d, cx + 19.0f * sc, cy + 4.5f * sc, cw - 46.0f * sc, 10.6f * sc, col(itemNew ? kNewTextRgb : th.text, 0.96f * ca), curLbl);
            }

            if (selected && ddKeyboardOpenReq && cnt > 0) {
                openDropdown(&it, cx, cy, cw, ch);
            }
            if (rowClick && cnt > 0 && !linkBtnClicked) {
                g_selIdx = i; it.pulse = 1.0f;
                recordRecent(it.label);
                if (gtaStyle) {
                    if (mx >= cRight - 28.0f * sc && mx <= cRight - 13.0f * sc) {
                        *it.iPtr = (idx - 1 + cnt) % cnt;
                    } else if (mx >= cRight - 13.0f * sc && mx <= cRight + 4.0f * sc) {
                        *it.iPtr = (idx + 1) % cnt;
                    } else {
                        openDropdown(&it, cx, cy, cw, ch);
                    }
                } else {
                    if (mx >= cx && mx <= cx + 22.0f * sc) {
                        *it.iPtr = (idx - 1 + cnt) % cnt;
                    } else if (mx >= cx + cw - 22.0f * sc && mx <= cx + cw) {
                        *it.iPtr = (idx + 1) % cnt;
                    } else {
                        openDropdown(&it, cx, cy, cw, ch);
                    }
                }
            }
        } else if (it.type == ItemType::Action) {
            const bool isPanic = (it.action == ActionId::PanicResetAll);
            const bool isFix   = (it.action == ActionId::ResolveConflictsNow);
            float pw = std::max(54.0f * sc, d->measureText(d->user, 10.2f * sc, it.btnText) + 18.0f * sc);
            float ph = 20.0f * sc, px = rightX - pw, py = ry + (ih - ph) * 0.5f;
            if (gtaStyle) {
                NodColor aBg = isPanic ? colRgb(220/255.f, 38/255.f, 38/255.f, 0.85f * ca)
                                       : (darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.14f * ca) : colRgb(1.0f, 1.0f, 1.0f, 0.10f * ca));
                NodColor aSt = isPanic ? colRgb(255/255.f, 120/255.f, 120/255.f, ca)
                                       : (darkOnWhite ? colRgb(24/255.f, 12/255.f, 36/255.f, 0.72f * ca) : colRgb(1.0f, 1.0f, 1.0f, 0.42f * ca));
                NodColor aTx = isPanic ? colRgb(1.0f, 1.0f, 1.0f, ca) : (darkOnWhite ? gtaInk : colRgb(1.0f, 1.0f, 1.0f, 0.94f * ca));
                d->fillRect(d->user, px, py, pw, ph, aBg, 2.0f);
                d->strokeRect(d->user, px, py, pw, ph, aSt, 1.0f, 2.0f);
                drawTextCenter(d, px + pw * 0.5f, py + 4.0f * sc, 10.2f * sc, aTx, it.btnText);
            } else {
                NodColor aBg = isPanic ? colRgb(220/255.f, 38/255.f, 38/255.f, selected ? 0.42f * ca : 0.22f * ca)
                                       : (isFix ? colRgb(245/255.f, 158/255.f, 11/255.f, selected ? 0.36f * ca : 0.18f * ca)
                                                : (selected ? col(th.accent, 0.32f * ca) : col(th.surface, 0.90f * ca)));
                NodColor aSt = isPanic ? colRgb(248/255.f, 113/255.f, 113/255.f, 0.90f * ca)
                                       : (isFix ? colRgb(251/255.f, 191/255.f, 36/255.f, 0.88f * ca)
                                                : (selected ? col(th.accent2, 0.90f * ca) : col(th.border, 0.65f * ca)));
                d->fillRect(d->user, px, py, pw, ph, aBg, 5.0f * sc);
                d->strokeRect(d->user, px, py, pw, ph, aSt, 1.0f, 5.0f * sc);
                drawTextCenter(d, px + pw * 0.5f, py + 4.0f * sc, 10.2f * sc, (selected || isPanic) ? col(th.text, ca) : col(th.muted, ca), it.btnText);
            }
            if (rowClick) {
                g_selIdx = i; it.pulse = 1.0f;
                recordRecent(it.label);
                if (it.action == ActionId::SceneOpenWorkspace) g_state.sceneWorkspaceOpen = true;
                else g_pendingActions.push_back(it.action);
            }
        } else if (it.type == ItemType::Info && it.infoFn) {
            std::string val = it.infoFn(g_hud);
            float valW = std::min(190.0f * sc, d->measureText(d->user, 10.6f * sc, val.c_str()));
            drawTextFit(d, rightX - valW, ry + (ih - 11.5f * sc) * 0.5f, 190.0f * sc, 10.6f * sc,
                darkOnWhite ? gtaInk : (gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.90f * ca) : col(th.accent2, 0.94f * ca)), val.c_str());
        }
    }

    d->popClip(d->user);

    if (folderToOpen) openFolder(folderToOpen);

    // Scrollbar (GTA VI ultra-slim crisp translucent white bar!)
    if (maxScroll > 0.0f) {
        float sbX = contentX + contentW - 10.0f * sc, sbY = listTop + 2.0f, sbH = listH - 4.0f, sbW = gtaStyle ? 3.5f * sc : 5.0f * sc;
        d->fillRect(d->user, sbX, sbY, sbW, sbH, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.14f) : col(th.surface, 0.55f), 2.0f);
        float thumbH = std::max(26.0f * sc, (listH / std::max(1.0f, totalH)) * sbH);
        float thumbY = sbY + (g_scrollY / maxScroll) * (sbH - thumbH);
        d->fillRect(d->user, sbX, thumbY, sbW, thumbH, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.72f) : col(th.accent, 0.88f), 2.0f);
    }

    // ---- Footer Tooltip, Live Counter (7 / 70) & GTA VI Prompt Bar ----
    const float footY = menuY + menuH - footerH;
    d->drawLine(d->user, contentX + 12.0f * sc, footY, contentX + contentW - 12.0f * sc, footY, 1.0f, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.18f) : col(th.border, 0.38f));
    const char* descTxt = "Highlight any option to inspect controls. Press F2 to bookmark, F3 to bind a hotkey, or / to search.";
    if (g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size()) {
        const DisplayRow& selR = g_viewRows[g_selIdx];
        const char* plain = (selR.item && !g_state.menuAdvancedMode) ? selR.item->simpleDesc : nullptr;
        if (plain && plain[0]) descTxt = plain;
        else if (selR.item && selR.item->desc && selR.item->desc[0]) descTxt = selR.item->desc;
        else if (selR.quickDesc && selR.quickDesc[0]) descTxt = selR.quickDesc;
    }
    drawTextFit(d, contentX + 14.0f * sc, footY + 7.5f * sc, contentW - 28.0f * sc, 10.8f * sc, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.90f) : col(th.muted, 0.96f), descTxt);
    char cntFoot[24];
    std::snprintf(cntFoot, sizeof(cntFoot), "%d / %zu", std::max(1, g_selIdx + 1), std::max<size_t>(1, g_viewRows.size()));
    d->drawText(d->user, contentX + 14.0f * sc, footY + 25.0f * sc, 9.8f * sc, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.88f) : col(th.muted, 0.92f), cntFoot);
    const bool padUi = g_hud.controllerConnected;
    const char* footRightHint = padUi
        ? "SELECT (A)   BACK (B)   TABS (LB/RB)   MENU (RB+LEFT)"
        : "STAR (F2)   BIND (F3)   SEARCH (/)   PANIC (CTRL+BKSP)";
    drawTextRight(d, contentX + contentW - 14.0f * sc, footY + 25.0f * sc, 9.5f * sc, gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.92f) : col(th.accent2, 0.86f), footRightHint);
    // Context hint for the highlighted row ("what does pressing a key do here?"), between counter and key legend
    if (g_selIdx >= 0 && g_selIdx < (int)g_viewRows.size()) {
        const DisplayRow& hr = g_viewRows[g_selIdx];
        const char* ctxHint = nullptr;
        if (hr.item) {
            switch (hr.item->type) {
                case ItemType::Toggle:      ctxHint = padUi ? "A: TURN ON / OFF" : "ENTER: TURN ON / OFF"; break;
                case ItemType::SliderFloat:
                case ItemType::SliderInt:   ctxHint = padUi ? "D-PAD LEFT / RIGHT: ADJUST" : "LEFT / RIGHT: ADJUST"; break;
                case ItemType::Cycler:      ctxHint = padUi ? "D-PAD: CHANGE   A: FULL LIST" : "LEFT / RIGHT: CHANGE   ENTER: FULL LIST"; break;
                case ItemType::Action:      ctxHint = padUi ? "A: RUN" : "ENTER: RUN"; break;
                case ItemType::Folder:      ctxHint = padUi ? "A: OPEN" : "ENTER: OPEN"; break;
                case ItemType::Info:        ctxHint = "LIVE READOUT"; break;
                default: break;
            }
        } else if (hr.quickAction != ActionId::None) {
            ctxHint = padUi ? "A: RUN" : "ENTER: RUN";
        }
        if (ctxHint) {
            const float hx = contentX + 14.0f * sc + d->measureText(d->user, 9.8f * sc, cntFoot) + 14.0f * sc;
            const float hMaxW = (contentX + contentW - 14.0f * sc - d->measureText(d->user, 9.5f * sc, footRightHint) - 14.0f * sc) - hx;
            if (hMaxW > 48.0f * sc) {
                drawTextFit(d, hx, footY + 25.0f * sc, hMaxW, 9.5f * sc,
                    gtaStyle ? colRgb(1.0f, 1.0f, 1.0f, 0.62f) : col(th.muted, 0.80f), ctxHint);
            }
        }
    }

    // ---- Universal Searchable Floating Dropdown Overlay (Clip-Free!) ----
    if (g_ddItem && g_ddItem->iPtr && cyclerCount(*g_ddItem) > 0) {
        const int totalCnt = cyclerCount(*g_ddItem);
        const int fCnt = (int)g_ddFilteredIdx.size();
        const int curVal = std::clamp(*g_ddItem->iPtr, 0, totalCnt - 1);
        const bool ddNew = kHighlightNewItems && g_ddItem->isNew;
        g_ddAnim = spring ? std::min(1.0f, g_ddAnim + dt * 11.0f) : 1.0f;

        const int maxVis = std::max(1, std::min(8, fCnt > 0 ? fCnt : 1));
        const float ddRowH = 25.0f * sc;
        const float ddHdrH = 22.0f * sc;
        const float ddSearchH = 24.0f * sc;
        const float ddW = std::clamp(std::max(g_ddAnchorW + 64.0f * sc, 244.0f * sc), 220.0f * sc, std::min(340.0f * sc, menuW - 24.0f));
        const float ddFullH = ddHdrH + ddSearchH + maxVis * ddRowH + 10.0f * sc;
        const float ddH = ddFullH * (0.25f + 0.75f * g_ddAnim);

        float ddX = std::clamp(g_ddAnchorX + g_ddAnchorW - ddW, 10.0f, W - ddW - 10.0f);
        float ddY = g_ddAnchorY + g_ddAnchorH + 4.0f * sc;
        if (ddY + ddFullH > H - 14.0f) {
            ddY = std::max(10.0f, g_ddAnchorY - ddFullH - 4.0f * sc);
        }

        const float maxDdScroll = std::max(0.0f, (float)(fCnt - maxVis));
        if (hasPtr && in->mouseWheel != 0.0f && mx >= ddX && mx <= ddX + ddW && my >= ddY && my <= ddY + ddFullH) {
            g_ddTargetScroll -= in->mouseWheel * 2.5f;
        }
        g_ddTargetScroll = std::clamp(g_ddTargetScroll, 0.0f, maxDdScroll);
        g_ddScroll = spring ? (g_ddScroll + (g_ddTargetScroll - g_ddScroll) * std::min(1.0f, dt * 20.0f)) : g_ddTargetScroll;

        // Shadow & container
        d->fillRect(d->user, ddX + 4.0f, ddY + 8.0f, ddW, ddH, colRgb(0, 0, 0, 0.52f * g_ddAnim), 8.0f * sc);
        d->fillRect(d->user, ddX, ddY, ddW, ddH, col(th.bg, 0.98f * g_ddAnim), 8.0f * sc);
        d->strokeRect(d->user, ddX, ddY, ddW, ddH, col(ddNew ? kNewAccentRgb : th.accent, 0.94f * g_ddAnim), 1.2f, 8.0f * sc);

        // Header bar (title + filtered/total counter)
        d->fillRect(d->user, ddX + 1.0f, ddY + 1.0f, ddW - 2.0f, ddHdrH, col(th.sidebar, 0.98f * g_ddAnim), 7.0f * sc);
        char ddCntBuf[32];
        if (!g_ddFilterQuery.empty()) std::snprintf(ddCntBuf, sizeof(ddCntBuf), "%d / %d", fCnt, totalCnt);
        else std::snprintf(ddCntBuf, sizeof(ddCntBuf), "%d / %d", curVal + 1, totalCnt);
        drawTextRight(d, ddX + ddW - 10.0f * sc, ddY + 5.0f * sc, 9.6f * sc, col(ddNew ? kNewTextRgb : th.accent2, g_ddAnim), ddCntBuf);
        drawTextFit(d, ddX + 10.0f * sc, ddY + 5.0f * sc, ddW - 76.0f * sc, 9.8f * sc, col(ddNew ? kNewTextRgb : th.muted, g_ddAnim), g_ddItem->label);

        // Live Filter Search Input Bar inside Dropdown!
        const float dsX = ddX + 6.0f * sc;
        const float dsY = ddY + ddHdrH + 3.0f * sc;
        const float dsW = ddW - 12.0f * sc;
        const float dsH = ddSearchH - 4.0f * sc;
        d->fillRect(d->user, dsX, dsY, dsW, dsH, col(th.surfaceHi, 0.96f * g_ddAnim), 5.0f * sc);
        d->strokeRect(d->user, dsX, dsY, dsW, dsH, col(th.accent2, (g_ddFilterQuery.empty() ? 0.50f : 0.92f) * g_ddAnim), 1.0f, 5.0f * sc);
        const bool caret = std::fmod(g_time, 0.9f) < 0.5f;
        std::string ddSearchTxt = g_ddFilterQuery.empty()
            ? (caret ? "Type to filter..._" : "Type to filter...")
            : ("Filter: " + g_ddFilterQuery + (caret ? "_" : ""));
        drawTextFit(d, dsX + 7.0f * sc, dsY + 4.0f * sc, dsW - 24.0f * sc, 9.8f * sc,
            g_ddFilterQuery.empty() ? col(th.muted, 0.85f * g_ddAnim) : col(th.text, g_ddAnim), ddSearchTxt.c_str());
        if (!g_ddFilterQuery.empty()) {
            const float dClrX = dsX + dsW - 16.0f * sc;
            const bool dClrHov = hasPtr && mx >= dClrX && mx <= dsX + dsW && my >= dsY && my <= dsY + dsH;
            drawTextCenter(d, dClrX + 8.0f * sc, dsY + 3.5f * sc, 10.0f * sc, dClrHov ? colRgb(248/255.f, 113/255.f, 113/255.f, g_ddAnim) : col(th.muted, g_ddAnim), "x");
            if (rawClicked && !g_ddJustOpened && dClrHov) {
                g_ddFilterQuery.clear();
                rebuildDropdownFilter();
            }
        }

        // Filtered Options list
        const float listY0 = dsY + dsH + 4.0f * sc;
        const float listAreaH = std::max(4.0f, ddH - (listY0 - ddY) - 4.0f * sc);
        const float optW = ddW - (maxDdScroll > 0.0f ? 18.0f : 10.0f) * sc;
        d->pushClip(d->user, ddX + 4.0f * sc, listY0, ddW - 8.0f * sc, listAreaH);

        bool clickedOption = false;
        if (fCnt == 0) {
            drawTextCenter(d, ddX + ddW * 0.5f, listY0 + 6.0f * sc, 10.2f * sc, col(th.muted, 0.90f * g_ddAnim), "No matching entries");
        } else {
            const int firstIdx = std::max(0, (int)std::floor(g_ddScroll) - 1);
            const int lastIdx  = std::min(fCnt - 1, firstIdx + maxVis + 2);
            for (int k = firstIdx; k <= lastIdx; ++k) {
                int realIdx = g_ddFilteredIdx[k];
                float oy = listY0 + ((float)k - g_ddScroll) * ddRowH;
                if (oy + ddRowH < listY0 - 2.0f || oy > listY0 + listAreaH + 2.0f) continue;

                bool isCur = (realIdx == curVal);
                bool isHov = hasPtr && mx >= ddX + 5.0f * sc && mx <= ddX + 5.0f * sc + optW &&
                             my >= std::max(listY0, oy) && my <= std::min(listY0 + listAreaH, oy + ddRowH);
                if (isHov) g_ddHoverIdx = k;
                bool isHi = (k == g_ddHoverIdx);

                if (isHi) {
                    d->fillRect(d->user, ddX + 5.0f * sc, oy + 1.5f, optW, ddRowH - 3.0f, col(ddNew ? kNewPillBgRgb : th.accent, (ddNew ? 0.24f : 0.28f) * g_ddAnim), 5.0f);
                    d->strokeRect(d->user, ddX + 5.0f * sc, oy + 1.5f, optW, ddRowH - 3.0f, col(ddNew ? kNewAccentRgb : th.accent2, 0.72f * g_ddAnim), 1.0f, 5.0f);
                } else if (isCur) {
                    d->fillRect(d->user, ddX + 5.0f * sc, oy + 1.5f, optW, ddRowH - 3.0f, col(th.surfaceHi, 0.78f * g_ddAnim), 5.0f);
                }

                if (isCur) {
                    d->fillRect(d->user, ddX + 10.0f * sc, oy + (ddRowH - 6.0f * sc) * 0.5f, 6.0f * sc, 6.0f * sc, col(ddNew ? kNewTextRgb : th.success, g_ddAnim), 3.0f * sc);
                }

                const char* optLbl = cyclerLabel(*g_ddItem, realIdx);
                drawTextFit(d, ddX + 21.0f * sc, oy + (ddRowH - 11.5f * sc) * 0.5f, optW - 24.0f * sc, 10.8f * sc,
                    (isHi || isCur) ? col(ddNew ? kNewTextRgb : th.text, g_ddAnim) : col(th.text, 0.84f * g_ddAnim), optLbl);

                if (rawClicked && !g_ddJustOpened && isHov) {
                    *g_ddItem->iPtr = realIdx;
                    g_ddItem->pulse = 1.0f;
                    recordRecent(g_ddItem->label);
                    clickedOption = true;
                }
            }
        }
        d->popClip(d->user);

        // Dropdown scrollbar
        if (maxDdScroll > 0.0f && fCnt > 0) {
            float dsbX = ddX + ddW - 9.0f * sc, dsbY = listY0 + 2.0f, dsbH = listAreaH - 4.0f, dsbW = 4.0f * sc;
            d->fillRect(d->user, dsbX, dsbY, dsbW, dsbH, col(th.surface, 0.60f * g_ddAnim), 2.0f);
            float dThumbH = std::max(18.0f * sc, ((float)maxVis / (float)fCnt) * dsbH);
            float dThumbY = dsbY + (g_ddScroll / maxDdScroll) * (dsbH - dThumbH);
            d->fillRect(d->user, dsbX, dThumbY, dsbW, dThumbH, col(ddNew ? kNewAccentRgb : th.accent2, 0.90f * g_ddAnim), 2.0f);
        }

        // Click outside closes dropdown cleanly
        const bool insideDd = hasPtr && mx >= ddX && mx <= ddX + ddW && my >= ddY && my <= ddY + ddFullH;
        if (clickedOption || (rawClicked && !g_ddJustOpened && !insideDd)) {
            MenuItem* linked = clickedOption ? g_ddItem->linkedAct : nullptr;
            closeDropdown();
            if (linked) fireMenuAction(*linked);   // picking = applying
        }
    }

    // ---- Custom Keybind Capture Modal Overlay ----
    if (g_bindingItem != nullptr) {
        // Dim menu surface behind modal
        d->fillRect(d->user, menuX, menuY, menuW, menuH, colRgb(0, 0, 0, 0.56f * g_openAnim), r);

        const float mw = std::min(350.0f * sc, menuW - 36.0f * sc);
        const float mh = 142.0f * sc;
        const float mx0 = menuX + (menuW - mw) * 0.5f;
        const float my0 = menuY + (menuH - mh) * 0.5f;
        const float bpulse = 0.72f + 0.28f * std::sin(g_time * 5.0f);

        d->fillRect(d->user, mx0 + 4.0f, my0 + 8.0f, mw, mh, colRgb(0, 0, 0, 0.55f), 10.0f * sc);
        d->fillRect(d->user, mx0, my0, mw, mh, col(th.bg, 0.98f), 10.0f * sc);
        d->strokeRect(d->user, mx0, my0, mw, mh, col(th.accent2, bpulse), 1.4f, 10.0f * sc);
        d->fillRect(d->user, mx0 + 14.0f * sc, my0, mw - 28.0f * sc, 3.0f * sc, col(th.accent2, 1.0f), 1.5f);

        drawTextCenter(d, mx0 + mw * 0.5f, my0 + 16.0f * sc, 12.5f * sc, col(th.accent2, 1.0f), "ASSIGN CUSTOM KEYBIND");
        drawTextFit(d, mx0 + 18.0f * sc, my0 + 42.0f * sc, mw - 36.0f * sc, 13.0f * sc, col(th.text, 1.0f), g_bindingItem->label);

        uint32_t curVk = getKeybindVk(g_bindingItem->label);
        std::string curInfo = (curVk != 0)
            ? ("Current: [" + vkToShortName(curVk) + "]  —  Press a new key to replace")
            : "Press F5-F12, Numpad, 0-9, or a Letter key";
        drawTextCenter(d, mx0 + mw * 0.5f, my0 + 68.0f * sc, 9.8f * sc, col(th.muted, 0.95f), curInfo.c_str());

        // Clickable Cancel & Unbind buttons
        const float bW = 112.0f * sc, bH = 26.0f * sc, bY = my0 + mh - bH - 14.0f * sc;
        const float cBtnX = mx0 + mw * 0.5f - bW - 8.0f * sc;
        const float uBtnX = mx0 + mw * 0.5f + 8.0f * sc;
        const bool cHov = hasPtr && mx >= cBtnX && mx <= cBtnX + bW && my >= bY && my <= bY + bH;
        const bool uHov = hasPtr && mx >= uBtnX && mx <= uBtnX + bW && my >= bY && my <= bY + bH;

        d->fillRect(d->user, cBtnX, bY, bW, bH, col(th.surface, cHov ? 1.0f : 0.88f), 6.0f * sc);
        d->strokeRect(d->user, cBtnX, bY, bW, bH, col(th.border, cHov ? 0.95f : 0.60f), 1.0f, 6.0f * sc);
        drawTextCenter(d, cBtnX + bW * 0.5f, bY + 6.5f * sc, 10.0f * sc, col(th.text, 0.95f), "Esc: Cancel");

        d->fillRect(d->user, uBtnX, bY, bW, bH, colRgb(220/255.f, 38/255.f, 38/255.f, uHov ? 0.36f : 0.20f), 6.0f * sc);
        d->strokeRect(d->user, uBtnX, bY, bW, bH, colRgb(248/255.f, 113/255.f, 113/255.f, uHov ? 1.0f : 0.72f), 1.0f, 6.0f * sc);
        drawTextCenter(d, uBtnX + bW * 0.5f, bY + 6.5f * sc, 10.0f * sc, colRgb(254/255.f, 202/255.f, 202/255.f, 1.0f), "Del: Unbind");

        if (rawClicked) {
            if (cHov) g_bindingItem = nullptr;
            else if (uHov) { setKeybind(g_bindingItem->label, 0); g_bindingItem = nullptr; }
        }
    }
}

} // namespace shades::ui
