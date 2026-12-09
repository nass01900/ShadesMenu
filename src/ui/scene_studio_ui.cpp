#include "ui/scene_studio_ui.h"
#include "features/spawner_fx.h"
#include "features/scene_creator_fx.h"
#include "features/meta_tuning_fx.h"
#include "features/wardrobe_morphs_fx.h"
#include "data/gta6_tables.h"
#include "data/leonida_extracted.h"
#include "ui/shades_logo.h"
#include "data/nod_presets_extra.h"
#include "data/anim_library.h"
#include "ui/asset_preview.h"
#include "ui/sequencer_ui.h"
#include "features/scene_water.h"
#include "engine/scene_log.h"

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
#include <cstring>
#include <exception>
#include <string>
#include <vector>

namespace shades::ui::studio {

namespace {

// ============================================================================
// Authentic Unreal Engine 5.4 / 5.5 Dark Slate Palette
// ============================================================================
inline NodColor rgba(float r, float g, float b, float a) { return NodColor{ r, g, b, a }; }
inline NodColor withA(NodColor c, float a) { return NodColor{ c.r, c.g, c.b, c.a * a }; }

const NodColor kUeChrome   = rgba(0.082f, 0.082f, 0.086f, 0.96f); // #151515 Menu/Tab Well/Status Bar
const NodColor kUePanel    = rgba(0.122f, 0.122f, 0.126f, 0.93f); // #1F1F1F Primary Panel Surface
const NodColor kUePanelLo  = rgba(0.102f, 0.102f, 0.106f, 0.94f); // #1A1A1A Tree / Zebra Alt
const NodColor kUePanelAlt = rgba(0.138f, 0.138f, 0.142f, 0.94f); // #232323 Outliner Zebra Row
const NodColor kUeRaised   = rgba(0.168f, 0.168f, 0.174f, 0.96f); // #2B2B2B Buttons / Category Headers
const NodColor kUeRaisedHi = rgba(0.220f, 0.220f, 0.230f, 0.97f); // #383838 Hover Surface
const NodColor kUeInput    = rgba(0.062f, 0.062f, 0.066f, 0.97f); // #101010 Inset Dropdown / Track
const NodColor kUeSeam     = rgba(0.055f, 0.055f, 0.058f, 1.00f); // #0E0E0E Dark Docking Seam
const NodColor kUeBorder   = rgba(0.220f, 0.220f, 0.230f, 0.90f); // #383838 Hairline Border

const NodColor kUeBlue     = rgba(0.000f, 0.439f, 0.878f, 1.00f); // #0070E0 UE5 Signature Cobalt Blue
const NodColor kUeBlueSel  = rgba(0.000f, 0.384f, 0.769f, 0.96f); // #0062C4 UE5 Active Row Highlight
const NodColor kUeBlueHi   = rgba(0.240f, 0.620f, 1.000f, 1.00f); // #3D9EFF Light Cobalt Text/Icons
const NodColor kUeGreen    = rgba(0.180f, 0.627f, 0.263f, 1.00f); // #2EA043 PIE Play Green
const NodColor kUeGreenHi  = rgba(0.320f, 0.860f, 0.440f, 1.00f); // #52DB70 PIE Play Icon
const NodColor kUeOrange   = rgba(0.941f, 0.604f, 0.141f, 1.00f); // #F09A24 UE5 Selected Actor Outline
const NodColor kUeRed      = rgba(0.851f, 0.220f, 0.220f, 1.00f); // #D93838 Axis X / Danger
const NodColor kUeAxisX    = rgba(0.851f, 0.220f, 0.220f, 1.00f); // #D93838 Red X
const NodColor kUeAxisY    = rgba(0.306f, 0.659f, 0.196f, 1.00f); // #4EA832 Green Y
const NodColor kUeAxisZ    = rgba(0.165f, 0.478f, 0.886f, 1.00f); // #2A7AE2 Blue Z
const NodColor kUeViolet   = rgba(0.670f, 0.520f, 0.980f, 1.00f); // NPC Badge
const NodColor kUePink     = rgba(0.960f, 0.420f, 0.690f, 1.00f); // FX / Voice Accent
const NodColor kUeText     = rgba(0.920f, 0.925f, 0.940f, 1.00f); // #EBECEF Primary Text
const NodColor kUeMuted    = rgba(0.680f, 0.690f, 0.715f, 1.00f); // #ADB0B6 Muted Labels (raised for readability on #1F1F1F)
const NodColor kUeWater    = rgba(0.300f, 0.760f, 0.960f, 1.00f); // Water FX accent

inline NodColor kindColor(int kind) {
    switch (kind) {
        case 0: return kUeBlueHi; // VEH
        case 1: return kUeViolet; // NPC
        case 2: return kUeGreenHi;// ANM
        case 3: return kUeOrange; // PRP
        default: return kUePink;  // FX
    }
}

inline const char* kindTag(int kind) {
    switch (kind) {
        case 0: return "VEH";
        case 1: return "NPC";
        case 2: return "ANM";
        case 3: return "PRP";
        default: return "FX";
    }
}

inline const char* kindClassName(int kind) {
    switch (kind) {
        case 0: return "VehicleActor";
        case 1: return "ActorPed";
        case 2: return "AnimalPed";
        case 3: return "StaticProp";
        default: return "PyroNiagaraFX";
    }
}

inline void drawTextCenter(const NodDrawApi* d, float cx, float y, float sz, NodColor c, const char* txt) {
    float w = d->measureText(d->user, sz, txt);
    d->drawText(d->user, cx - w * 0.5f, y, sz, c, txt);
}

inline void drawTextRight(const NodDrawApi* d, float rx, float y, float sz, NodColor c, const char* txt) {
    float w = d->measureText(d->user, sz, txt);
    d->drawText(d->user, rx - w, y, sz, c, txt);
}

// Fast text fit without nested DX12 scissor pushClip/popClip batches!
static void drawTextFit(const NodDrawApi* d, float x, float y, float maxW, float sz, NodColor c, const char* txt) {
    if (!txt || !txt[0] || maxW <= 4.0f) return;
    if (d->measureText(d->user, sz, txt) <= maxW) {
        d->drawText(d->user, x, y, sz, c, txt);
        return;
    }
    // Binary search for the longest prefix that fits with "..", cut on a UTF-8 character boundary
    // (was one measureText per removed character, every frame, and could split multi-byte characters).
    char buf[100];
    const size_t srcLen = std::min<size_t>(std::strlen(txt), sizeof(buf) - 4);
    auto boundary = [&](size_t n) -> size_t {
        while (n > 0 && n < srcLen && (static_cast<unsigned char>(txt[n]) & 0xC0) == 0x80) --n;
        return n;
    };
    auto fits = [&](size_t n) -> bool {
        std::memcpy(buf, txt, n);
        buf[n] = '.'; buf[n + 1] = '.'; buf[n + 2] = '\0';
        return d->measureText(d->user, sz, buf) <= maxW;
    };
    size_t lo = 0, hi = srcLen;
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (fits(boundary(mid))) lo = mid; else hi = mid - 1;
    }
    const size_t n = boundary(lo);
    std::memcpy(buf, txt, n);
    buf[n] = '.'; buf[n + 1] = '.'; buf[n + 2] = '\0';
    d->drawText(d->user, x, y, sz, c, buf);
}

static void drawTextCenterFit(const NodDrawApi* d, float cx, float y, float maxW, float sz, NodColor c, const char* txt) {
    if (!txt || !txt[0] || maxW <= 4.0f) return;
    float w = d->measureText(d->user, sz, txt);
    if (w <= maxW) {
        d->drawText(d->user, cx - w * 0.5f, y, sz, c, txt);
        return;
    }
    drawTextFit(d, cx - maxW * 0.5f, y, maxW, sz, c, txt);
}

inline bool hitRect(float mx, float my, float x, float y, float w, float h) {
    return mx >= x && mx <= x + w && my >= y && my <= y + h;
}

// ============================================================================
// Exception shield for panels: a clip-counting draw proxy + try/catch. If a panel throws
// (e.g. a nested g_mutex lock -> std::system_error), its pushed clips are popped, the fault is
// logged once, and the rest of the Studio keeps drawing instead of the whole workspace closing.
// ============================================================================
struct ClipGuardDraw { const NodDrawApi* inner = nullptr; int depth = 0; };
static void cgFill(void* u, float x, float y, float w, float h, NodColor c, float r) {
    auto* g = static_cast<ClipGuardDraw*>(u); g->inner->fillRect(g->inner->user, x, y, w, h, c, r);
}
static void cgStroke(void* u, float x, float y, float w, float h, NodColor c, float t, float r) {
    auto* g = static_cast<ClipGuardDraw*>(u); g->inner->strokeRect(g->inner->user, x, y, w, h, c, t, r);
}
static void cgText(void* u, float x, float y, float sz, NodColor c, const char* t) {
    auto* g = static_cast<ClipGuardDraw*>(u); g->inner->drawText(g->inner->user, x, y, sz, c, t ? t : "");
}
static float cgMeasure(void* u, float sz, const char* t) {
    auto* g = static_cast<ClipGuardDraw*>(u); return g->inner->measureText(g->inner->user, sz, t ? t : "");
}
static void cgPush(void* u, float x, float y, float w, float h) {
    auto* g = static_cast<ClipGuardDraw*>(u); ++g->depth; g->inner->pushClip(g->inner->user, x, y, w, h);
}
static void cgPop(void* u) {
    auto* g = static_cast<ClipGuardDraw*>(u);
    if (g->depth <= 0) return;   // an unbalanced pop must never eat the caller's clip
    --g->depth; g->inner->popClip(g->inner->user);
}
static void cgIcon(void* u, NodSprite s, float x, float y, float sz, NodColor c) {
    auto* g = static_cast<ClipGuardDraw*>(u); g->inner->drawIcon(g->inner->user, s, x, y, sz, c);
}
static void cgLine(void* u, float x0, float y0, float x1, float y1, float t, NodColor c) {
    auto* g = static_cast<ClipGuardDraw*>(u); g->inner->drawLine(g->inner->user, x0, y0, x1, y1, t, c);
}
static NodDrawApi makeGuardApi(ClipGuardDraw& g) {
    NodDrawApi a{};
    a.user = &g; a.fillRect = cgFill; a.strokeRect = cgStroke; a.drawText = cgText; a.measureText = cgMeasure;
    a.pushClip = cgPush; a.popClip = cgPop; a.drawIcon = cgIcon; a.drawLine = cgLine;
    return a;
}
static void unwindGuard(ClipGuardDraw& g) {
    while (g.depth > 0) { --g.depth; g.inner->popClip(g.inner->user); }
}

static int g_uiFaultCount = 0;
static void logUiFault(const char* where, const char* what) {
    static char s_lastWhere[40]{}, s_lastWhat[96]{};
    static int  s_repeat = 0;
    ++g_uiFaultCount;
    if (std::strncmp(s_lastWhere, where ? where : "", sizeof(s_lastWhere) - 1) == 0 &&
        std::strncmp(s_lastWhat, what ? what : "", sizeof(s_lastWhat) - 1) == 0) {
        if ((++s_repeat % 300) != 0) return;   // same fault every frame: log every 300th only
    } else {
        s_repeat = 0;
    }
    std::snprintf(s_lastWhere, sizeof(s_lastWhere), "%s", where ? where : "");
    std::snprintf(s_lastWhat, sizeof(s_lastWhat), "%s", what ? what : "");
    shades::engine::scene_log::event("STUDIO-UI", "%s threw: %s (panel skipped, workspace kept open, x%d)",
        s_lastWhere, s_lastWhat, s_repeat + 1);
}

// Runs fn(guardedDraw) and swallows anything it throws (the build uses /EHa, so catch(...) also stops SEH).
template <class Fn>
static bool guardPanel(const NodDrawApi* d, const char* where, Fn&& fn) {
    ClipGuardDraw g; g.inner = d;
    const NodDrawApi api = makeGuardApi(g);
    bool ok = true;
    try {
        fn(&api);
    } catch (const std::exception& e) {
        ok = false; logUiFault(where, e.what());
    } catch (...) {
        ok = false; logUiFault(where, "non-C++ exception");
    }
    unwindGuard(g);
    return ok;
}

// ============================================================================
// Hover tooltips (one per frame, drawn last) + confirmation modal for destructive actions
// ============================================================================
static const char* g_tipText = nullptr;
static float g_tipX = 0.0f, g_tipY = 0.0f;
static void tipIf(bool enabled, float mx, float my, float x, float y, float w, float h, const char* text) {
    if (enabled && text && hitRect(mx, my, x, y, w, h)) { g_tipText = text; g_tipX = mx; g_tipY = y + h; }
}

struct UeConfirm {
    bool     active = false;
    bool     justOpened = false;
    ActionId act = ActionId::None;
    int      focus = 0;            // 0 = Cancel (default, safe), 1 = Confirm
    char     title[64]{};
    char     body[200]{};
    char     okLabel[24]{};
};
static UeConfirm g_confirm;

static void openConfirm(ActionId act, const char* title, const char* body, const char* okLabel) {
    g_confirm.active = true;
    g_confirm.justOpened = true;
    g_confirm.act = act;
    g_confirm.focus = 0;
    std::snprintf(g_confirm.title, sizeof(g_confirm.title), "%s", title ? title : "Are you sure?");
    std::snprintf(g_confirm.body, sizeof(g_confirm.body), "%s", body ? body : "");
    std::snprintf(g_confirm.okLabel, sizeof(g_confirm.okLabel), "%s", okLabel ? okLabel : "OK");
}

// Every Studio button / menu pick goes through here so destructive actions ask first.
static void queueUiAction(ActionId a) {
    if (a == ActionId::None) return;
    if (a == ActionId::SceneClearAll) {
        openConfirm(a, "Clear the entire scene?",
            "Removes every placed vehicle, actor, prop and effect, the camera keys and the scene sea level / waves. "
            "Save first if you want to keep it.", "Clear Scene");
        return;
    }
    if (a == ActionId::SceneDeleteSelected) {
        openConfirm(a, "Delete the selected item?",
            "Removes the selected item (and detaches anything attached to it). Ctrl+Z does not bring deleted items back.",
            "Delete");
        return;
    }
    if (g_pendingActions.size() < 256) g_pendingActions.push_back(a);
}

static void renderConfirm(const NodDrawApi* d, const NodInput* in, float W, float H, float sc) {
    if (!g_confirm.active) return;
    const bool hasPtr = (in->hasPointer != 0);
    const float mx = in->mouseX, my = in->mouseY;
    const bool live = !g_confirm.justOpened;
    const bool click = live && hasPtr && (in->mousePressed != 0);

    d->fillRect(d->user, 0.0f, 0.0f, W, H, rgba(0.0f, 0.0f, 0.0f, 0.45f), 0.0f);
    const float bw = std::min(W - 24.0f * sc, 380.0f * sc), bh = 128.0f * sc;
    const float bx = (W - bw) * 0.5f, by = (H - bh) * 0.42f;
    d->fillRect(d->user, bx + 3.0f, by + 5.0f, bw, bh, rgba(0.0f, 0.0f, 0.0f, 0.55f), 5.0f * sc);
    d->fillRect(d->user, bx, by, bw, bh, rgba(0.105f, 0.105f, 0.112f, 0.99f), 5.0f * sc);
    d->strokeRect(d->user, bx, by, bw, bh, kUeRed, 1.4f, 5.0f * sc);
    d->drawText(d->user, bx + 12.0f * sc, by + 10.0f * sc, 11.0f * sc, kUeText, g_confirm.title);

    // body: simple greedy word wrap into at most 4 lines (fixed buffers, no allocation)
    {
        const char* p = g_confirm.body;
        float ly = by + 32.0f * sc;
        const float maxW = bw - 24.0f * sc;
        for (int line = 0; line < 4 && *p; ++line) {
            char lb[120];
            size_t n = 0, lastSpace = 0;
            while (p[n] && n < sizeof(lb) - 1) {
                lb[n] = p[n]; lb[n + 1] = '\0';
                if (p[n] == ' ') lastSpace = n;
                if (d->measureText(d->user, 9.0f * sc, lb) > maxW && n > 0) break;
                ++n;
            }
            size_t take = n;
            if (p[n] && lastSpace > 0) take = lastSpace;   // break on the last space that fit
            lb[take] = '\0';
            d->drawText(d->user, bx + 12.0f * sc, ly, 9.0f * sc, kUeMuted, lb);
            p += take;
            while (*p == ' ') ++p;
            ly += 13.0f * sc;
        }
    }

    const float btnW = 110.0f * sc, btnH = 26.0f * sc;
    const float btnY = by + bh - btnH - 10.0f * sc;
    const float cancelX = bx + bw - btnW * 2.0f - 18.0f * sc;
    const float okX = bx + bw - btnW - 10.0f * sc;
    if (live) {
        if (in->navLeft || in->navRight || in->navUp || in->navDown) g_confirm.focus ^= 1;
    }
    bool doCancel = live && in->navBack;
    bool doOk = false;
    const bool hovC = hasPtr && hitRect(mx, my, cancelX, btnY, btnW, btnH);
    const bool hovO = hasPtr && hitRect(mx, my, okX, btnY, btnW, btnH);
    if (hovC) g_confirm.focus = 0;
    if (hovO) g_confirm.focus = 1;
    for (int b = 0; b < 2; ++b) {
        const float x = (b == 0) ? cancelX : okX;
        const bool foc = (g_confirm.focus == b);
        const NodColor acc = (b == 0) ? kUeBlue : kUeRed;
        d->fillRect(d->user, x, btnY, btnW, btnH, foc ? withA(acc, 0.55f) : kUeRaised, 3.0f * sc);
        d->strokeRect(d->user, x, btnY, btnW, btnH, foc ? kUeText : kUeBorder, foc ? 1.6f : 1.0f, 3.0f * sc);
        drawTextCenter(d, x + btnW * 0.5f, btnY + (btnH - 10.0f * sc) * 0.5f, 10.0f * sc, kUeText, b == 0 ? "Cancel" : g_confirm.okLabel);
    }
    if (click) {
        if (hovC) doCancel = true;
        else if (hovO) doOk = true;
    }
    if (live && in->navAccept) { if (g_confirm.focus == 1) doOk = true; else doCancel = true; }
    drawTextCenter(d, bx + bw * 0.5f, by + bh + 6.0f * sc, 8.4f * sc, kUeMuted, "Enter / A = choose   Esc / B = cancel   Arrows = switch");

    if (doOk) {
        if (g_pendingActions.size() < 256) g_pendingActions.push_back(g_confirm.act);
        shades::engine::scene_log::event("STUDIO-UI", "confirmed %s", g_confirm.title);
        g_confirm = UeConfirm{};
        return;
    }
    if (doCancel) { g_confirm = UeConfirm{}; return; }
    g_confirm.justOpened = false;
}

static void renderTooltip(const NodDrawApi* d, float W, float H, float sc) {
    if (!g_tipText) return;
    const float tw = std::min(W * 0.5f, d->measureText(d->user, 9.0f * sc, g_tipText) + 14.0f * sc);
    const float th = 18.0f * sc;
    const float tx = std::clamp(g_tipX + 10.0f * sc, 4.0f, std::max(4.0f, W - tw - 4.0f));
    float ty = g_tipY + 6.0f * sc;
    if (ty + th > H - 4.0f) ty = std::max(4.0f, g_tipY - th - 30.0f * sc);
    d->fillRect(d->user, tx, ty, tw, th, rgba(0.04f, 0.04f, 0.05f, 0.97f), 3.0f * sc);
    d->strokeRect(d->user, tx, ty, tw, th, kUeBlueHi, 1.0f, 3.0f * sc);
    drawTextFit(d, tx + 7.0f * sc, ty + 4.0f * sc, tw - 12.0f * sc, 9.0f * sc, kUeText, g_tipText);
    g_tipText = nullptr;
}

// ============================================================================
// Persistent UE5 Editor State
// ============================================================================
// Focus Zones (cycled with LB / RB):
//   0 = Top Main Toolbar
//   1 = Bottom Content Drawer (auto-opens if focused!)
//   2 = Right World Outliner
//   3 = Right Details Inspector
static int   g_zone = 2;
static int   g_topFocus = 3;         // 0=File, 1=Edit, 2=Actor, 3=Save, 4=Place, 5=Play, 6=Frozen, 7=Reset, 8=SlowMo, 9=PilotCam, 10=CamSlot, 11=SetCam, 12=Exit
static bool  g_drawerOpen = true;
static int   g_bottomTab = 0;          // bottom dock: 0 = Content Drawer, 1 = Sequencer (BETA)
static int   g_drawerTab = 5;        // 5=12 Scenarios, 0=VEH, 1=NPC, 2=ANM, 3=PRP, 4=FX
static int   g_drawerFocus = 0;      // 0=Folder Tree, 1=Category/File Dropdown, 2=Asset Tile Grid
static float g_drawerScroll = 0.0f;
static float g_outlinerScroll = 0.0f;
static float g_detailsScroll = 0.0f;
static int   g_detailsRow = 0;
static int   g_detailsCol = 0;
static bool  g_secTransformOpen = true;
static bool  g_secAssetOpen = true;
static bool  g_secContextOpen = true;
static bool  g_scenSearchFocused = false;   // a search box has keyboard focus (see g_searchTarget)
static int   g_searchTarget = 0;                   // 0 = scenario search, 1 = Animation Library search, 2 = Content Drawer filter
static int   g_envPrevIdx = 0;                     // last Scene Look index seen (apply on change)
static bool  g_lookPicking = false;                // the Look dropdown (9004) is open: a change came from it
static char  g_drawerFilter[40]{};                 // Content Drawer tile filter text
static std::vector<int> g_drawerFiltered;          // real indices matching g_drawerFilter (cached)
static int   g_drawerFilterTab = -1, g_drawerFilterCount = -1, g_drawerFilterFx = -1;
static char  g_drawerFilterSeen[40]{};
static float g_detMeasuredH = 0.0f;                // Details content height measured last frame (0 = unknown)
static int   g_detSelKind = -99, g_detSelIdx = -1;  // selection the Details panel state belongs to
static uint32_t g_detSelHash = 0;
static int   g_prevDrawerTab = -1, g_prevBottomTab = -1;
static bool  g_prevDrawerOpen = true;
static int   g_waterEmitPick = 0, g_waterEmitPrev = 0;   // Details: water emitter picker (maps to fog preset slot)
static std::vector<std::string> g_animLibLabels;
static uint32_t g_animLibGen = 0xFFFFFFFFu;
static uint32_t g_animLibTotal = 0;
static bool  g_prevSearchKeys[256]{};

static bool pollTypingInput(char* buf, size_t cap) {
    bool changed = false;
    auto edge = [&](int vk) -> bool {
        bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
        bool trig = down && !g_prevSearchKeys[vk & 0xFF];
        g_prevSearchKeys[vk & 0xFF] = down;
        return trig;
    };
    size_t len = std::strlen(buf);
    if (edge(VK_BACK)) {
        if (len > 0) { buf[len - 1] = '\0'; changed = true; }
    }
    if (edge(VK_SPACE)) {
        if (len + 1 < cap) { buf[len++] = ' '; buf[len] = '\0'; changed = true; }
    }
    if (edge(VK_OEM_MINUS)) {
        bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        if (len + 1 < cap) { buf[len++] = shift ? '_' : '-'; buf[len] = '\0'; changed = true; }
    }
    for (int vk = 'A'; vk <= 'Z'; ++vk) {
        if (edge(vk) && len + 1 < cap) {
            buf[len++] = static_cast<char>('a' + (vk - 'A'));
            buf[len] = '\0';
            changed = true;
        }
    }
    for (int vk = '0'; vk <= '9'; ++vk) {
        if (edge(vk) && len + 1 < cap) {
            buf[len++] = static_cast<char>(vk);
            buf[len] = '\0';
            changed = true;
        }
    }
    return changed;
}

static bool ddContainsCI(const std::string& hay, const char* needle) {
    if (!needle || !needle[0]) return true;
    size_t nl = std::strlen(needle);
    if (nl > hay.size()) return false;
    for (size_t i = 0; i + nl <= hay.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < nl; ++j) {
            char a = hay[i + j]; if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            char b = needle[j];  if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) { ok = false; break; }
        }
        if (ok) return true;
    }
    return false;
}
static int   g_gizmoMode = 0;        // 0=Translate, 1=Rotate
static int   g_posSnapIdx = 4;       // 0=0.005m, 1=0.01m, 2=0.025m, 3=0.05m, 4=0.10m, 5=0.25m, 6=0.50m, 7=1.00m
static int   g_rotSnapIdx = 3;       // 0=0.25d, 1=0.5d, 2=1d, 3=2d, 4=5d, 5=15d, 6=45d
static int   g_camSpdIdx = 1;        // 0=8, 1=18, 2=35, 3=60 m/s
static int   g_slowMoIdx = 0;        // 0=1.0x, 1=0.5x, 2=0.25x, 3=0.1x

static constexpr int kNumPosSnaps = 8;
static constexpr int kNumRotSnaps = 7;
static const float kPosSnaps[kNumPosSnaps] = { 0.005f, 0.01f, 0.025f, 0.05f, 0.10f, 0.25f, 0.50f, 1.00f };
static const float kRotSnaps[kNumRotSnaps] = { 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 15.0f, 45.0f };
static const float kCamSpeeds[4]           = { 8.0f, 18.0f, 35.0f, 60.0f };
static const float kSlowMoPresets[4]       = { 1.0f, 0.5f, 0.25f, 0.1f };

static const char* kPosSnapChipLabels[kNumPosSnaps] = {
    "5mm", "1cm", "2.5cm", "5cm", "0.1m", "0.25m", "0.5m", "1.0m"
};
static const char* kBpBoneShort[7] = {
    "Root", "Head", "RHand", "LHand", "Pelvis", "Spine", "Feet"
};

// Experimental Blueprint Mode: Outliner Drag-and-Drop Attach State
static bool  g_outDragArmed   = false;
static bool  g_outDragging    = false;
static int   g_outDragSrcUid  = 0;
static char  g_outDragSrcLbl[48]{};
static float g_outDragStartX  = 0.0f;
static float g_outDragStartY  = 0.0f;
static int   g_outDropDstUid  = -1; // -1=none, 0=Detach header, >0=target parent UID
static char  g_outDropDstLbl[48]{};

static const char* kScenarioMeta[12] = {
    "3 VEH | 8 NPC | 2 PRP | 1 FX",
    "3 VEH | 7 NPC | 2 FX",
    "6 DANCERS | 3 PRP | 2 FX",
    "1 VEH | 1 GUIDE | 5 GATORS",
    "3 VEH | 9 NPC (3-WAY WAR)",
    "1 SUPER | RAMPS | 6 FLAMES",
    "2 VEH | 8 RIOTERS | 2 FX",
    "3 LUXURY | 5 BODYGUARDS",
    "6 DERBY | 6 DRIVERS | 4 BRL",
    "1 BIKE | 4 GUARDS | 7 FX",
    "4 CHASE CARS | SPARKS",
    "1 BALL CAR | 10 PINS | FX"
};

static const NodColor kScenarioColors[12] = {
    rgba(0.16f, 0.48f, 0.89f, 1.0f), rgba(0.85f, 0.47f, 0.02f, 1.0f), rgba(0.06f, 0.65f, 0.91f, 1.0f),
    rgba(0.18f, 0.63f, 0.26f, 1.0f), rgba(0.85f, 0.22f, 0.22f, 1.0f), rgba(0.96f, 0.62f, 0.04f, 1.0f),
    rgba(0.86f, 0.15f, 0.15f, 1.0f), rgba(0.49f, 0.23f, 0.93f, 1.0f), rgba(0.92f, 0.35f, 0.05f, 1.0f),
    rgba(0.88f, 0.11f, 0.28f, 1.0f), rgba(0.01f, 0.52f, 0.78f, 1.0f), rgba(0.09f, 0.64f, 0.29f, 1.0f)
};

// Active Mouse Slider Drag State
static float* g_dragSlider = nullptr;
static float  g_dragBarX = 0.0f, g_dragBarW = 100.0f;
static float  g_dragMinV = 0.0f, g_dragMaxV = 1.0f, g_dragStep = 0.1f;

// Scene Studio 2.0: Interactive 3D Viewport Gizmo Drag & Hotkey Edge State
static int    g_gizmoDragAxis = -1; // -1=none, 0=X, 1=Y, 2=Z
static int    g_gizmoHoverAxis = -1;
static float  g_gizmoPrevMx = 0.0f, g_gizmoPrevMy = 0.0f;
static bool   g_prevKeyCtrlZ = false, g_prevKeyCtrlY = false, g_prevKeyCtrlD = false;

// ============================================================================
// Floating Scrollable UE5 Dropdown System (Mouse + Controller)
// ============================================================================
enum class UeDdMode : int { None = 0, IntPicker = 1, ActionMenu = 2 };

struct UeDropdown {
    UeDdMode                 mode = UeDdMode::None;
    int                      id = 0;           // unique ID to detect re-click toggle
    float                    ax = 0, ay = 0, aw = 140, ah = 20;
    int*                     targetPtr = nullptr;
    std::vector<std::string> items;
    std::vector<int>         filtered;         // real indices matching searchBuf
    std::vector<ActionId>    actions;          // used when mode == ActionMenu
    bool                     searchable = false;
    char                     searchBuf[48]{};
    int                      hoverIdx = 0;     // index within `filtered`
    float                    scroll = 0.0f;
    bool                     justOpened = false;
};
static UeDropdown g_dd;

static void rebuildDropdownFilter() {
    g_dd.filtered.clear();
    g_dd.filtered.reserve(g_dd.items.size());
    for (int i = 0; i < (int)g_dd.items.size(); ++i) {
        if (!g_dd.searchable || g_dd.searchBuf[0] == '\0' || ddContainsCI(g_dd.items[i], g_dd.searchBuf)) {
            g_dd.filtered.push_back(i);
        }
    }
    g_dd.hoverIdx = g_dd.filtered.empty() ? 0 : std::clamp(g_dd.hoverIdx, 0, (int)g_dd.filtered.size() - 1);
    g_dd.scroll = 0.0f;
}

static void closeDropdown() {
    g_dd.mode = UeDdMode::None;
    g_dd.id = 0;
    g_dd.targetPtr = nullptr;
    g_dd.items.clear();
    g_dd.filtered.clear();
    g_dd.actions.clear();
    g_dd.searchable = false;
    g_dd.searchBuf[0] = '\0';
}

static void openIntDropdown(int id, float ax, float ay, float aw, float ah, int* ptr,
                            const std::vector<std::string>& opts)
{
    if (!ptr || opts.empty()) return;
    if (g_dd.mode == UeDdMode::IntPicker && g_dd.id == id) { closeDropdown(); return; }
    g_scenSearchFocused = false;
    g_dd.mode = UeDdMode::IntPicker;
    g_dd.id = id;
    g_dd.ax = ax; g_dd.ay = ay; g_dd.aw = aw; g_dd.ah = ah;
    g_dd.targetPtr = ptr;
    g_dd.items = opts;
    g_dd.actions.clear();
    g_dd.searchable = (opts.size() > 18);
    g_dd.searchBuf[0] = '\0';
    std::memset(g_prevSearchKeys, 0, sizeof(g_prevSearchKeys));
    rebuildDropdownFilter();
    g_dd.hoverIdx = std::clamp(*ptr, 0, (int)opts.size() - 1);
    g_dd.scroll = std::max(0.0f, (float)(g_dd.hoverIdx - 3));
    g_dd.justOpened = true;
}

static void openIntDropdownC(int id, float ax, float ay, float aw, float ah, int* ptr,
                             const std::vector<const char*>& opts)
{
    std::vector<std::string> tmp;
    tmp.reserve(opts.size());
    for (const char* s : opts) tmp.emplace_back(s ? s : "");
    openIntDropdown(id, ax, ay, aw, ah, ptr, tmp);
}

static void openActionDropdown(int id, float ax, float ay, float aw, float ah,
                               const std::vector<std::string>& labels,
                               const std::vector<ActionId>& acts)
{
    if (labels.empty()) return;
    if (g_dd.mode == UeDdMode::ActionMenu && g_dd.id == id) { closeDropdown(); return; }
    g_scenSearchFocused = false;
    g_dd.mode = UeDdMode::ActionMenu;
    g_dd.id = id;
    g_dd.ax = ax; g_dd.ay = ay; g_dd.aw = aw; g_dd.ah = ah;
    g_dd.targetPtr = nullptr;
    g_dd.items = labels;
    g_dd.actions = acts;
    g_dd.searchable = false;
    g_dd.searchBuf[0] = '\0';
    rebuildDropdownFilter();
    g_dd.hoverIdx = 0;
    g_dd.scroll = 0.0f;
    g_dd.justOpened = true;
}

// ============================================================================
// UE5 Reusable Widgets (Button, Dropdown Box, Color-Coded Axis Slider Bar)
// ============================================================================
static bool ueButton(const NodDrawApi* d, float x, float y, float w, float h, float sc,
                     const char* label, NodColor accent, bool focused, bool active,
                     bool hasPtr, float mx, float my, bool clicked, bool acceptFocused)
{
    bool hov = hasPtr && hitRect(mx, my, x, y, w, h);
    NodColor bg = active  ? withA(accent, 0.34f)
                : focused ? withA(accent, 0.24f)
                : hov     ? kUeRaisedHi
                          : kUeRaised;
    NodColor bd = focused ? kUeBlueHi : (active ? withA(accent, 0.90f) : (hov ? withA(kUeText, 0.35f) : kUeBorder));
    NodColor tc = (active || focused || hov) ? kUeText : withA(kUeText, 0.88f);
    d->fillRect(d->user, x, y, w, h, bg, 3.0f * sc);
    d->strokeRect(d->user, x, y, w, h, bd, focused ? 1.5f : 1.0f, 3.0f * sc);
    drawTextCenterFit(d, x + w * 0.5f, y + (h - 9.8f * sc) * 0.5f, std::max(6.0f, w - 6.0f * sc), 9.6f * sc, tc, label);
    return (clicked && hov) || (focused && acceptFocused);
}

// UE5 Dropdown Box: Click or press A to open floating scrollable menu; D-Pad Left/Right also quick-cycles!
static bool ueDropdownBox(const NodDrawApi* d, float x, float y, float w, float h, float sc,
                          const char* curValue, int ddId, bool focused,
                          bool hasPtr, float mx, float my, bool clicked,
                          bool navAccept, int* quickCyclePtr, int quickCycleCount,
                          bool navLeft, bool navRight)
{
    const bool isOpen = (g_dd.mode != UeDdMode::None && g_dd.id == ddId);
    const bool hov = hasPtr && hitRect(mx, my, x, y, w, h);
    d->fillRect(d->user, x, y, w, h, isOpen ? kUeRaisedHi : (hov ? kUeRaised : kUeInput), 3.0f * sc);
    d->strokeRect(d->user, x, y, w, h, (focused || isOpen) ? kUeBlueHi : (hov ? withA(kUeBlue, 0.65f) : kUeBorder), (focused || isOpen) ? 1.4f : 1.0f, 3.0f * sc);

    drawTextFit(d, x + 6.0f * sc, y + (h - 9.5f * sc) * 0.5f, std::max(10.0f, w - 20.0f * sc), 9.3f * sc, kUeText, curValue ? curValue : "");
    drawTextRight(d, x + w - 5.0f * sc, y + (h - 9.0f * sc) * 0.5f, 8.8f * sc, (focused || isOpen) ? kUeBlueHi : kUeMuted, isOpen ? "^" : "v");

    if (focused && quickCyclePtr && quickCycleCount > 0 && !isOpen) {
        if (navLeft)  *quickCyclePtr = (*quickCyclePtr - 1 + quickCycleCount) % quickCycleCount;
        if (navRight) *quickCyclePtr = (*quickCyclePtr + 1) % quickCycleCount;
    }
    return (clicked && hov) || (focused && navAccept);
}

// UE5 Color-Coded Axis Scrub Slider Bar (Red X / Green Y / Blue Z + micro [-] [+] precision steppers!)
static void ueAxisSlider(const NodDrawApi* d, float x, float y, float w, float h, float sc,
                         const char* axisChar, NodColor axisCol, float* valPtr,
                         float minV, float maxV, float step, float fastStep, const char* fmt,
                         bool focused, bool hasPtr, float mx, float my, bool clicked, bool inClip,
                         bool navLeft, bool navRight, bool navFast, bool showMicroSteppers = false)
{
    if (!valPtr) return;
    bool hov = inClip && hasPtr && hitRect(mx, my, x, y, w, h);
    bool dragging = (g_dragSlider == valPtr);

    const float tagW  = 16.0f * sc;
    const float stpW  = showMicroSteppers ? (14.0f * sc) : 0.0f;
    const float stpGap = showMicroSteppers ? (2.0f * sc) : 0.0f;
    const float valW  = showMicroSteppers ? (50.0f * sc) : (46.0f * sc);
    const float barH  = h - 4.0f * sc;
    const float barY  = y + 2.0f * sc;
    const float minusX = x + tagW + 2.0f * sc;
    const float barX  = showMicroSteppers ? (minusX + stpW + stpGap) : (x + tagW + 3.0f * sc);
    const float plusX = x + w - valW - stpW - 2.0f * sc;
    const float barW  = std::max(28.0f * sc, (showMicroSteppers ? (plusX - stpGap - barX) : (w - tagW - valW - 8.0f * sc)));

    // Row focus backdrop
    if (focused || dragging) {
        d->fillRect(d->user, x - 2.0f * sc, y, w + 4.0f * sc, h, withA(kUeBlue, 0.14f), 3.0f * sc);
    }

    // Left UE5 colored axis block ([X] / [Y] / [Z])
    d->fillRect(d->user, x, barY, tagW, barH, axisCol, 2.5f * sc);
    drawTextCenter(d, x + tagW * 0.5f, barY + (barH - 9.0f * sc) * 0.5f, 8.8f * sc, kUeText, axisChar);

    // Optional micro [-] and [+] exact-step precision buttons (steps by exact grid snap, e.g. 5mm / 0.25 deg!)
    bool hitStepper = false;
    if (showMicroSteppers) {
        bool hovM = inClip && hasPtr && hitRect(mx, my, minusX, barY, stpW, barH);
        bool hovP = inClip && hasPtr && hitRect(mx, my, plusX,  barY, stpW, barH);
        d->fillRect(d->user, minusX, barY, stpW, barH, hovM ? kUeRaisedHi : kUeRaised, 2.0f * sc);
        d->strokeRect(d->user, minusX, barY, stpW, barH, hovM ? kUeBlueHi : kUeBorder, 1.0f, 2.0f * sc);
        drawTextCenter(d, minusX + stpW * 0.5f, barY + (barH - 9.2f * sc) * 0.5f, 9.2f * sc, hovM ? kUeText : kUeMuted, "-");
        d->fillRect(d->user, plusX, barY, stpW, barH, hovP ? kUeRaisedHi : kUeRaised, 2.0f * sc);
        d->strokeRect(d->user, plusX, barY, stpW, barH, hovP ? kUeBlueHi : kUeBorder, 1.0f, 2.0f * sc);
        drawTextCenter(d, plusX + stpW * 0.5f, barY + (barH - 9.2f * sc) * 0.5f, 9.2f * sc, hovP ? kUeText : kUeMuted, "+");
        if (clicked && hovM) {
            float dlt = navFast ? fastStep : step;
            *valPtr = std::clamp(std::round((*valPtr - dlt) / step) * step, minV, maxV);
            hitStepper = true;
        } else if (clicked && hovP) {
            float dlt = navFast ? fastStep : step;
            *valPtr = std::clamp(std::round((*valPtr + dlt) / step) * step, minV, maxV);
            hitStepper = true;
        }
    }

    // Inset dark slider track
    d->fillRect(d->user, barX, barY, barW, barH, kUeInput, 2.5f * sc);
    d->strokeRect(d->user, barX, barY, barW, barH, (focused || dragging) ? kUeBlueHi : (hov ? withA(axisCol, 0.70f) : kUeBorder), (focused || dragging) ? 1.3f : 1.0f, 2.5f * sc);

    float pct = std::clamp((*valPtr - minV) / std::max(0.0001f, maxV - minV), 0.0f, 1.0f);
    if (minV < 0.0f && maxV > 0.0f) {
        float zeroPct = std::clamp((0.0f - minV) / (maxV - minV), 0.0f, 1.0f);
        float zx = barX + barW * zeroPct;
        float vx = barX + barW * pct;
        float fx = std::min(zx, vx);
        float fw = std::max(2.0f, std::fabs(vx - zx));
        d->fillRect(d->user, fx, barY + 1.0f, fw, barH - 2.0f, withA(axisCol, 0.72f), 1.5f * sc);
        d->drawLine(d->user, zx, barY, zx, barY + barH, 1.0f, withA(kUeMuted, 0.75f));
    } else {
        d->fillRect(d->user, barX + 1.0f, barY + 1.0f, std::max(2.0f, (barW - 2.0f) * pct), barH - 2.0f, withA(axisCol, 0.72f), 1.5f * sc);
    }

    // Crisp vertical UE5 scrub cursor bar
    float kx = std::clamp(barX + barW * pct - 2.0f * sc, barX + 1.0f, barX + barW - 4.0f * sc);
    d->fillRect(d->user, kx, barY + 1.0f, 4.0f * sc, barH - 2.0f, kUeText, 1.0f);

    // Right exact value readout
    char vBuf[28]{};
    std::snprintf(vBuf, sizeof(vBuf), fmt, *valPtr);
    drawTextRight(d, x + w - 2.0f * sc, barY + (barH - 9.0f * sc) * 0.5f, 8.6f * sc, (focused || dragging) ? kUeBlueHi : kUeText, vBuf);

    // Controller / Keyboard scrub
    if (focused) {
        float dlt = navFast ? fastStep : step;
        if (navLeft)  *valPtr = std::clamp(*valPtr - dlt, minV, maxV);
        if (navRight) *valPtr = std::clamp(*valPtr + dlt, minV, maxV);
    }
    // Mouse click / start continuous drag on slider bar
    if (!hitStepper && clicked && hov && mx >= barX - 2.0f * sc && mx <= barX + barW + 2.0f * sc) {
        g_dragSlider = valPtr;
        g_dragBarX   = barX;
        g_dragBarW   = barW;
        g_dragMinV   = minV;
        g_dragMaxV   = maxV;
        g_dragStep   = step;
        float t = std::clamp((mx - barX) / std::max(1.0f, barW), 0.0f, 1.0f);
        float raw = minV + t * (maxV - minV);
        *valPtr = std::clamp(std::round(raw / step) * step, minV, maxV);
    }
}

// Render Floating Scrollable + Live-Searchable UE5 Dropdown Menu (on top of everything!)
static void renderFloatingDropdown(const NodDrawApi* d, const NodInput* in, float W, float H, float sc) {
    if (g_dd.mode == UeDdMode::None || g_dd.items.empty()) return;

    // Live keyboard search filter whenever searchable dropdown (>18 items) is open!
    if (g_dd.searchable && !g_dd.justOpened) {
        if (pollTypingInput(g_dd.searchBuf, sizeof(g_dd.searchBuf))) {
            rebuildDropdownFilter();
        }
    }

    if (!g_dd.justOpened) {
        const bool bsDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
        if (in->navBack && !(g_dd.searchable && bsDown)) {
            if (g_dd.searchable && g_dd.searchBuf[0] != '\0') {
                g_dd.searchBuf[0] = '\0';
                rebuildDropdownFilter();
            } else {
                closeDropdown();
                return;
            }
        }
    }

    const int cnt = (int)g_dd.filtered.size();
    const float itemH = 22.0f * sc;   // a little taller: easier to hit
    const float srchH = g_dd.searchable ? (24.0f * sc) : 0.0f;
    const float boxW = std::clamp(std::max(g_dd.aw, g_dd.searchable ? 236.0f * sc : 168.0f * sc), 140.0f * sc,
                                  std::max(140.0f * sc, std::min(310.0f * sc, W - 12.0f * sc)));

    // Open below the anchor when it fits, else above, else on whichever side has more room; the row count
    // shrinks to the room available so the box never runs off the top / bottom of the screen.
    const float margin = 6.0f * sc;
    const float below = H - margin - (g_dd.ay + g_dd.ah + 2.0f * sc);
    const float above = (g_dd.ay - 2.0f * sc) - margin;
    const float chrome = srchH + 8.0f * sc;
    const int wantVis = std::max(1, std::min(10, cnt));
    const int fitBelow = std::max(0, (int)((below - chrome) / itemH));
    const int fitAbove = std::max(0, (int)((above - chrome) / itemH));
    const bool openBelow = (fitBelow >= wantVis) || (fitBelow >= fitAbove);
    const int maxVis = std::max(1, std::min(wantVis, openBelow ? fitBelow : fitAbove));
    const float boxH = chrome + maxVis * itemH;

    float boxX = std::clamp(g_dd.ax, margin, std::max(margin, W - boxW - margin));
    float boxY = openBelow ? (g_dd.ay + g_dd.ah + 2.0f * sc) : (g_dd.ay - boxH - 2.0f * sc);
    boxY = std::clamp(boxY, margin, std::max(margin, H - boxH - margin));

    const bool hasPtr = (in->hasPointer != 0);
    const float mx = in->mouseX, my = in->mouseY;
    const bool rawClick = hasPtr && (in->mousePressed != 0) && !g_dd.justOpened;
    const float maxSc = (float)std::max(0, cnt - maxVis);

    // Controller / Keyboard Dropdown Navigation (D-Pad / arrows, LB-RB style paging, PgUp/PgDn, Home/End)
    static bool s_prevPg[4]{};
    bool pgKey[4]{};
    {
        const int vks[4] = { VK_PRIOR, VK_NEXT, VK_HOME, VK_END };
        for (int k = 0; k < 4; ++k) {
            const bool down = (GetAsyncKeyState(vks[k]) & 0x8000) != 0;
            pgKey[k] = down && !s_prevPg[k];
            s_prevPg[k] = down;
        }
    }
    if (!g_dd.justOpened) {
        if (cnt > 0) {
            g_dd.hoverIdx = std::clamp(g_dd.hoverIdx, 0, cnt - 1);
            int step = in->navFast ? 6 : 1;
            const bool moved = in->navDown || in->navUp || in->navLeft || in->navRight || pgKey[0] || pgKey[1] || pgKey[2] || pgKey[3];
            if (in->navDown)  g_dd.hoverIdx = (g_dd.hoverIdx + step) % cnt;
            if (in->navUp)    g_dd.hoverIdx = (g_dd.hoverIdx - step + cnt * 8) % cnt;
            if (in->navRight || pgKey[1]) g_dd.hoverIdx = std::min(cnt - 1, g_dd.hoverIdx + std::max(1, maxVis - 1));
            if (in->navLeft  || pgKey[0]) g_dd.hoverIdx = std::max(0, g_dd.hoverIdx - std::max(1, maxVis - 1));
            if (pgKey[2]) g_dd.hoverIdx = 0;
            if (pgKey[3]) g_dd.hoverIdx = cnt - 1;
            if (moved) {
                if ((float)g_dd.hoverIdx < g_dd.scroll) g_dd.scroll = (float)g_dd.hoverIdx;
                else if ((float)g_dd.hoverIdx >= g_dd.scroll + maxVis) g_dd.scroll = (float)(g_dd.hoverIdx - maxVis + 1);
            }
            if (in->navAccept) {
                int chosenReal = g_dd.filtered[std::clamp(g_dd.hoverIdx, 0, cnt - 1)];
                if (g_dd.mode == UeDdMode::IntPicker && g_dd.targetPtr) {
                    *g_dd.targetPtr = chosenReal;
                } else if (g_dd.mode == UeDdMode::ActionMenu && chosenReal >= 0 && chosenReal < (int)g_dd.actions.size()) {
                    const ActionId a = g_dd.actions[chosenReal];
                    closeDropdown();
                    queueUiAction(a);
                    return;
                }
                closeDropdown();
                return;
            }
        }
    }

    // Mouse Wheel Scroll inside Dropdown
    if (hasPtr && in->mouseWheel != 0.0f && hitRect(mx, my, boxX, boxY, boxW, boxH)) {
        g_dd.scroll -= in->mouseWheel * 2.5f;
    }
    g_dd.scroll = std::clamp(g_dd.scroll, 0.0f, maxSc);

    // Drop Shadow + UE5 Crisp Dark Menu Frame
    d->fillRect(d->user, boxX + 3.0f, boxY + 5.0f, boxW, boxH, rgba(0.0f, 0.0f, 0.0f, 0.52f), 4.0f * sc);
    d->fillRect(d->user, boxX, boxY, boxW, boxH, rgba(0.085f, 0.085f, 0.092f, 0.98f), 4.0f * sc);
    d->strokeRect(d->user, boxX, boxY, boxW, boxH, kUeBlue, 1.2f, 4.0f * sc);

    // Live Search Header Bar (auto-enabled on large lists like 1,536 Scenarios / 106 Weapons!)
    if (g_dd.searchable) {
        const float sbX = boxX + 4.0f * sc;
        const float sbY = boxY + 4.0f * sc;
        const float clrW = 24.0f * sc;
        const float sbW = boxW - clrW - 10.0f * sc;
        const float sbH = srchH - 5.0f * sc;
        d->fillRect(d->user, sbX, sbY, sbW, sbH, kUeInput, 2.5f * sc);
        d->strokeRect(d->user, sbX, sbY, sbW, sbH, kUeBlueHi, 1.0f, 2.5f * sc);
        char sDisp[80];
        if (g_dd.searchBuf[0]) {
            std::snprintf(sDisp, sizeof(sDisp), "%s_ (%d/%zu)", g_dd.searchBuf, cnt, g_dd.items.size());
        } else {
            std::snprintf(sDisp, sizeof(sDisp), "Type to search %zu items...", g_dd.items.size());
        }
        drawTextFit(d, sbX + 5.0f * sc, sbY + (sbH - 9.0f * sc) * 0.5f, sbW - 8.0f * sc, 8.8f * sc,
            g_dd.searchBuf[0] ? kUeText : kUeMuted, sDisp);
        if (ueButton(d, sbX + sbW + 3.0f * sc, sbY, clrW, sbH, sc, "X", kUeRed, false, g_dd.searchBuf[0] != '\0',
                     hasPtr, mx, my, rawClick, false)) {
            g_dd.searchBuf[0] = '\0';
            rebuildDropdownFilter();   // keep drawing this frame (an early return made the list flicker)
        }
    }

    const float listTop = boxY + srchH + 4.0f * sc;
    const float listH   = boxH - srchH - 8.0f * sc;
    const float listW   = (maxSc > 0.01f) ? (boxW - 12.0f * sc) : (boxW - 6.0f * sc);
    d->pushClip(d->user, boxX + 3.0f * sc, listTop, listW, listH);

    if (cnt == 0) {
        drawTextCenter(d, boxX + listW * 0.5f, listTop + 4.0f * sc, 9.0f * sc, kUeMuted, "No matches (Backspace/X)");
    } else {
        const int firstI = std::max(0, (int)std::floor(g_dd.scroll));
        const int lastI  = std::min(cnt - 1, firstI + maxVis);
        int curVal = (g_dd.mode == UeDdMode::IntPicker && g_dd.targetPtr) ? *g_dd.targetPtr : -1;

        for (int i = firstI; i <= lastI && i < (int)g_dd.filtered.size(); ++i) {
            int realIdx = g_dd.filtered[i];
            if (realIdx < 0 || realIdx >= (int)g_dd.items.size()) continue;
            float iy = listTop + ((float)i - g_dd.scroll) * itemH;
            if (iy + itemH < listTop - 2.0f || iy > listTop + listH + 2.0f) continue;
            bool isCur = (realIdx == curVal);
            bool isHov = hasPtr && hitRect(mx, my, boxX + 3.0f * sc, std::max(listTop, iy), listW, itemH);
            if (isHov) g_dd.hoverIdx = i;
            bool hi = (i == g_dd.hoverIdx);

            if (hi) {
                d->fillRect(d->user, boxX + 3.0f * sc, iy + 1.0f, listW, itemH - 2.0f, kUeBlueSel, 2.5f * sc);
            } else if (isCur) {
                d->fillRect(d->user, boxX + 3.0f * sc, iy + 1.0f, listW, itemH - 2.0f, withA(kUeBlue, 0.22f), 2.5f * sc);
            }

            if (isCur) {
                d->fillRect(d->user, boxX + 6.0f * sc, iy + 6.0f * sc, 3.0f * sc, itemH - 12.0f * sc, kUeBlueHi, 1.5f);
            }
            drawTextFit(d, boxX + 13.0f * sc, iy + (itemH - 9.5f * sc) * 0.5f, listW - 16.0f * sc, 9.3f * sc,
                hi ? kUeText : (isCur ? kUeBlueHi : withA(kUeText, 0.88f)), g_dd.items[realIdx].c_str());

            if (rawClick && isHov) {
                ActionId picked = ActionId::None;
                if (g_dd.mode == UeDdMode::IntPicker && g_dd.targetPtr) {
                    *g_dd.targetPtr = realIdx;
                } else if (g_dd.mode == UeDdMode::ActionMenu && realIdx >= 0 && realIdx < (int)g_dd.actions.size()) {
                    picked = g_dd.actions[realIdx];
                }
                closeDropdown();
                d->popClip(d->user);
                queueUiAction(picked);
                return;
            }
        }
    }
    d->popClip(d->user);

    // Scrollbar inside dropdown
    if (maxSc > 0.01f) {
        const float sbX = boxX + boxW - 6.0f * sc;
        const float sbH = listH - 2.0f * sc;
        const float thH = std::max(18.0f * sc, ((float)maxVis / (float)cnt) * sbH);
        const float thY = listTop + 1.0f * sc + (g_dd.scroll / maxSc) * (sbH - thH);
        d->fillRect(d->user, sbX, listTop + 1.0f * sc, 3.5f * sc, sbH, kUeChrome, 2.0f);
        d->fillRect(d->user, sbX, thY, 3.5f * sc, thH, kUeBlue, 2.0f);
    }

    // Click outside closes dropdown cleanly
    if (rawClick && !hitRect(mx, my, boxX, boxY, boxW, boxH)) {
        closeDropdown();
    }
    g_dd.justOpened = false;
}

} // anonymous namespace

// ============================================================================
// 1. Live 3D Viewport Overlays (UE5 3D XYZ Gizmo, Orange Bounds, Ground Ring, FX)
// ============================================================================
void renderViewportOverlays(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime) {
    (void)dt;
    if (!d || !in) return;
    // Sequencer camera: fade-to-black / letterbox over the game view (also while the menu is closed)
    const bool studioVisible = g_menuOpen.load() && g_state.sceneWorkspaceOpen;
    guardPanel(d, "Seq:ViewOverlay", [&](const NodDrawApi* gd) { shades::ui::seqpanel::renderViewOverlay(gd, in, studioVisible); });
    bool cinema = false;
    guardPanel(d, "Seq:CinemaState", [&](const NodDrawApi*) { cinema = shades::ui::seqpanel::cinemaActive(); });
    if (cinema) {
        // Fullscreen preview keeps running (and stays exitable with Esc) even if the menu was closed
        if (!studioVisible)
            guardPanel(d, "Seq:Cinema", [&](const NodDrawApi* gd) { shades::ui::seqpanel::renderCinema(gd, in, std::clamp(in->dpiScale, 0.75f, 2.0f)); });
        return;
    }
    if (!hud.sceneActive) return;

    const float W = in->screenW;
    const float H = in->screenH;
    const float sc = std::clamp(in->dpiScale, 0.75f, 2.0f);

    // A. 3D Placement Ground Ring + Facing Arrow (UE5 Cobalt Blue Ring + Green Heading Arrow)
    if (g_state.sceneShowReticle && hud.sceneReticleValid) {
        const float rx = hud.sceneReticleSX * W;
        const float ry = hud.sceneReticleSY * H;
        const float pulse = 0.80f + 0.20f * std::sin(animTime * 4.2f);

        if (hud.sceneReticleRingValid) {
            NodColor ringCol = withA(kUeBlueHi, 0.90f * pulse);
            for (int k = 0; k < 8; ++k) {
                int kn = (k + 1) & 7;
                d->drawLine(d->user,
                    hud.sceneReticleRingX[k] * W, hud.sceneReticleRingY[k] * H,
                    hud.sceneReticleRingX[kn] * W, hud.sceneReticleRingY[kn] * H,
                    2.0f * sc, ringCol);
            }
            const float ax = hud.sceneReticleArrowX * W;
            const float ay = hud.sceneReticleArrowY * H;
            d->drawLine(d->user, rx, ry, ax, ay, 2.4f * sc, kUeGreenHi);
            d->fillRect(d->user, ax - 3.5f * sc, ay - 3.5f * sc, 7.0f * sc, 7.0f * sc, kUeGreenHi, 3.5f * sc);
        }

        const float rSz = 8.0f * sc;
        d->drawLine(d->user, rx - rSz, ry, rx - 3.0f * sc, ry, 1.6f, kUeBlueHi);
        d->drawLine(d->user, rx + 3.0f * sc, ry, rx + rSz, ry, 1.6f, kUeBlueHi);
        d->drawLine(d->user, rx, ry - rSz, rx, ry - 3.0f * sc, 1.6f, kUeBlueHi);
        d->drawLine(d->user, rx, ry + 3.0f * sc, rx, ry + rSz, 1.6f, kUeBlueHi);

        static const char* kKindShort[5] = { "VEH", "NPC", "ANM", "PRP", "FX" };
        char rTag[72];
        std::snprintf(rTag, sizeof(rTag), "PLACE %s | %.1fm | YAW %.0f deg",
            kKindShort[std::clamp(g_state.scenePlaceKindIdx, 0, 4)], hud.sceneReticleDist, g_state.scenePlaceHeading);
        float tw = d->measureText(d->user, 9.2f * sc, rTag) + 12.0f * sc;
        d->fillRect(d->user, rx - tw * 0.5f, ry + rSz + 6.0f * sc, tw, 15.0f * sc, kUeChrome, 2.5f);
        d->strokeRect(d->user, rx - tw * 0.5f, ry + rSz + 6.0f * sc, tw, 15.0f * sc, kUeBorder, 1.0f, 2.5f);
        drawTextCenter(d, rx, ry + rSz + 8.5f * sc, 9.2f * sc, kUeText, rTag);
    }

    // B. 3D Niagara-Style FX Emitter Beacons
    if (g_state.sceneShowReticle && !hud.sceneFxMarkers.empty()) {
        const float pulse = 0.72f + 0.28f * std::sin(animTime * 5.5f);
        for (const auto& fm : hud.sceneFxMarkers) {
            const float fx = fm.sx * W;
            const float fy = fm.sy * H;
            const float sz = (fm.selected ? 10.0f : 7.0f) * sc;
            static const char* kFxTag[5] = { "[FX]", "[LIGHT]", "[FOG]", "[PP]", "[WATER]" };
            const int ft4 = std::clamp(fm.fxType, 0, 4);   // 4 = looped water emitter (fog runtime)
            NodColor baseCol = (ft4 == 4) ? kUeWater : kUeBlueHi;
            if (ft4 == 1) baseCol = rgba(0.35f + 0.65f * std::clamp(fm.col[0], 0.0f, 1.0f), 0.35f + 0.65f * std::clamp(fm.col[1], 0.0f, 1.0f),
                                         0.35f + 0.65f * std::clamp(fm.col[2], 0.0f, 1.0f), 1.0f);
            else if (ft4 == 2) baseCol = rgba(0.82f, 0.86f, 0.90f, 1.0f);
            else if (ft4 == 3) baseCol = rgba(0.72f, 0.45f, 0.98f, 1.0f);
            const NodColor fc = fm.selected ? kUeOrange : withA(baseCol, pulse);
            if (fm.boxValid) {   // PP zone wire box (12 edges)
                static const int kE[12][2] = { {0,1},{2,3},{4,5},{6,7},{0,2},{1,3},{4,6},{5,7},{0,4},{1,5},{2,6},{3,7} };
                const NodColor bc = withA(fc, fm.selected ? 0.85f : 0.40f);
                for (const auto& e : kE)
                    d->drawLine(d->user, fm.bx[e[0]] * W, fm.by[e[0]] * H, fm.bx[e[1]] * W, fm.by[e[1]] * H, fm.selected ? 1.6f : 1.0f, bc);
            }
            d->drawLine(d->user, fx, fy - sz, fx + sz, fy, 1.8f, fc);
            d->drawLine(d->user, fx + sz, fy, fx, fy + sz, 1.8f, fc);
            d->drawLine(d->user, fx, fy + sz, fx - sz, fy, 1.8f, fc);
            d->drawLine(d->user, fx - sz, fy, fx, fy - sz, 1.8f, fc);
            char ft[48];
            std::snprintf(ft, sizeof(ft), "%s %s %.0fm", kFxTag[ft4], fm.label, fm.dist);
            float tw = d->measureText(d->user, 9.0f * sc, ft) + 10.0f * sc;
            d->fillRect(d->user, fx - tw * 0.5f, fy - sz - 17.0f * sc, tw, 15.0f * sc, kUeChrome, 2.5f);
            d->strokeRect(d->user, fx - tw * 0.5f, fy - sz - 17.0f * sc, tw, 15.0f * sc, withA(fc, 0.75f), 1.0f, 2.5f);
            drawTextCenter(d, fx, fy - sz - 14.5f * sc, 9.0f * sc, fc, ft);
        }
    }

    // C. Selected Actor: Authentic UE5 Orange Selection Bounds + 3D World-Space XYZ Axis Gizmo!
    if (g_state.sceneShowReticle && hud.sceneSelBoxValid) {
        const float bx = hud.sceneSelBoxSX * W;
        const float by = hud.sceneSelBoxSY * H;
        const float bw = hud.sceneSelBoxW * sc;
        const float bh = hud.sceneSelBoxH * sc;
        const float x0 = bx - bw * 0.5f, y0 = by - bh * 0.5f;
        const float cLen = std::min(15.0f * sc, bw * 0.34f);

        // UE5 Orange selection brackets
        d->drawLine(d->user, x0, y0, x0 + cLen, y0, 2.0f, kUeOrange);
        d->drawLine(d->user, x0, y0, x0, y0 + cLen, 2.0f, kUeOrange);
        d->drawLine(d->user, x0 + bw - cLen, y0, x0 + bw, y0, 2.0f, kUeOrange);
        d->drawLine(d->user, x0 + bw, y0, x0 + bw, y0 + cLen, 2.0f, kUeOrange);
        d->drawLine(d->user, x0, y0 + bh, x0 + cLen, y0 + bh, 2.0f, kUeOrange);
        d->drawLine(d->user, x0, y0 + bh - cLen, x0, y0 + bh, 2.0f, kUeOrange);
        d->drawLine(d->user, x0 + bw - cLen, y0 + bh, x0 + bw, y0 + bh, 2.0f, kUeOrange);
        d->drawLine(d->user, x0 + bw, y0 + bh - cLen, x0 + bw, y0 + bh, 2.0f, kUeOrange);

        // UE5 Interactive 3D Transform Gizmo (Red X, Green Y, Blue Z — Hover/Drag Highlights Gold!)
        if (hud.sceneGizmoValid) {
            const float ox = hud.sceneGizmoOX * W, oy = hud.sceneGizmoOY * H;
            const float xx = hud.sceneGizmoXX * W, xy = hud.sceneGizmoXY * H;
            const float yx = hud.sceneGizmoYX * W, yy = hud.sceneGizmoYY * H;
            const float zx = hud.sceneGizmoZX * W, zy = hud.sceneGizmoZY * H;
            const bool hiX = (g_gizmoDragAxis == 0 || g_gizmoHoverAxis == 0);
            const bool hiY = (g_gizmoDragAxis == 1 || g_gizmoHoverAxis == 1);
            const bool hiZ = (g_gizmoDragAxis == 2 || g_gizmoHoverAxis == 2);
            const NodColor cx = hiX ? kUeOrange : kUeAxisX;
            const NodColor cy = hiY ? kUeOrange : kUeAxisY;
            const NodColor cz = hiZ ? kUeOrange : kUeAxisZ;
            d->drawLine(d->user, ox, oy, xx, xy, (hiX ? 4.2f : 2.6f) * sc, cx);
            d->drawLine(d->user, ox, oy, yx, yy, (hiY ? 4.2f : 2.6f) * sc, cy);
            d->drawLine(d->user, ox, oy, zx, zy, (hiZ ? 4.2f : 2.6f) * sc, cz);
            d->fillRect(d->user, xx - 5.0f * sc, xy - 5.0f * sc, 10.0f * sc, 10.0f * sc, cx, 5.0f * sc);
            d->fillRect(d->user, yx - 5.0f * sc, yy - 5.0f * sc, 10.0f * sc, 10.0f * sc, cy, 5.0f * sc);
            d->fillRect(d->user, zx - 5.0f * sc, zy - 5.0f * sc, 10.0f * sc, 10.0f * sc, cz, 5.0f * sc);
            d->fillRect(d->user, ox - 3.5f * sc, oy - 3.5f * sc, 7.0f * sc, 7.0f * sc, kUeText, 3.5f * sc);
            d->drawText(d->user, xx + 7.0f * sc, xy - 5.0f * sc, 10.0f * sc, cx, "X");
            d->drawText(d->user, yx + 7.0f * sc, yy - 5.0f * sc, 10.0f * sc, cy, "Y");
            d->drawText(d->user, zx + 7.0f * sc, zy - 5.0f * sc, 10.0f * sc, cz, "Z");
        }

        if (hud.sceneSelBoxLabel[0]) {
            float tw = d->measureText(d->user, 9.5f * sc, hud.sceneSelBoxLabel) + 14.0f * sc;
            d->fillRect(d->user, bx - tw * 0.5f, y0 - 18.0f * sc, tw, 16.0f * sc, kUeChrome, 2.5f);
            d->strokeRect(d->user, bx - tw * 0.5f, y0 - 18.0f * sc, tw, 16.0f * sc, kUeOrange, 1.0f, 2.5f);
            drawTextCenter(d, bx, y0 - 15.5f * sc, 9.5f * sc, kUeOrange, hud.sceneSelBoxLabel);
        }
    }

    // D. Compact UE5 Viewport Flight Bar (ONLY when the full Editor Chrome is hidden during FreeCam Flight!)
    const bool workspaceVisible = g_menuOpen.load() && g_state.sceneWorkspaceOpen;
    if (!workspaceVisible && g_state.sceneShowDirectorHud) {
        const float dhW = 520.0f * sc;
        const float dhH = (hud.sceneStudioCam ? 40.0f : 24.0f) * sc;
        const float dhX = (W - dhW) * 0.5f;
        const float dhY = (g_state.showTopCompass ? 42.0f : 10.0f) * sc;
        d->fillRect(d->user, dhX, dhY, dhW, dhH, kUeChrome, 4.0f * sc);
        d->strokeRect(d->user, dhX, dhY, dhW, dhH, hud.sceneFrozen ? kUeBlue : kUeGreen, 1.2f, 4.0f * sc);
        char l1[160];
        std::snprintf(l1, sizeof(l1), "UE5 STUDIO: %s  |  %s  |  V:%d A:%d P:%d FX:%d%s",
            hud.sceneName, hud.sceneFrozen ? "STATIC (FROZEN)" : "PLAYING (LIVE)",
            hud.sceneVehCount, hud.sceneActorCount, hud.scenePropCount, hud.sceneFxCount,
            hud.scenePendingSpawns > 0 ? " [STREAMING...]" : "");
        drawTextCenter(d, W * 0.5f, dhY + 5.5f * sc, 10.0f * sc, hud.sceneFrozen ? kUeBlueHi : kUeGreenHi, l1);
        if (hud.sceneStudioCam) {
            const char* hint = hud.controllerConnected
                ? "L-Stick Fly | RT/LT Up/Dn | X Place | Y Freeze | R3 Pick | D-Pad Yaw/Dist | RB+Left Editor"
                : "WASD Fly | Space/Ctrl Up/Dn | E Place | F Freeze | G Pick | F4/Ins Editor";
            drawTextCenter(d, W * 0.5f, dhY + 22.0f * sc, 9.0f * sc, kUeMuted, hint);
        }
    }
}

// ============================================================================
// 2. Full 1:1 Unreal Engine 5 Level Editor Workspace
// ============================================================================
static bool renderStudioWorkspaceImpl(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                                      bool padConnected, bool padXPressed, bool padYPressed)
{
    (void)dt; (void)animTime;
    auto& s = g_state;
    const float W = in->screenW;
    const float H = in->screenH;
    const float sc = std::clamp(in->dpiScale * s.uiScale, 0.72f, 1.85f);

    // Sequencer fullscreen cinematic preview: nothing else is drawn or handled
    {
        bool cinema = false;
        guardPanel(d, "Seq:Cinema", [&](const NodDrawApi* gd) { cinema = shades::ui::seqpanel::renderCinema(gd, in, sc); });
        if (cinema) return false;
    }

    // ---- Stale popup state: a dropdown that belongs to a panel that just changed is closed, never re-targeted ----
    {
        const bool drawerChanged = (g_drawerTab != g_prevDrawerTab) || (g_bottomTab != g_prevBottomTab) || (g_drawerOpen != g_prevDrawerOpen);
        if (drawerChanged && g_dd.mode != UeDdMode::None && g_dd.id >= 100 && g_dd.id < 200) closeDropdown();
        if (drawerChanged && g_scenSearchFocused && g_searchTarget == 2) g_scenSearchFocused = false;
        g_prevDrawerTab = g_drawerTab; g_prevBottomTab = g_bottomTab; g_prevDrawerOpen = g_drawerOpen;

        const int selIdx = hud.sceneSelKind >= 0 ? s.sceneSelectedIdx : -1;
        if (hud.sceneSelKind != g_detSelKind || selIdx != g_detSelIdx || hud.sceneSelHash != g_detSelHash) {
            g_detSelKind = hud.sceneSelKind; g_detSelIdx = selIdx; g_detSelHash = hud.sceneSelHash;
            g_detailsScroll = 0.0f;
            g_detailsRow = 0;
            g_detailsCol = 0;
            g_detMeasuredH = 0.0f;
            g_dragSlider = nullptr;   // a drag must never continue into another item's fields
            if (g_dd.mode != UeDdMode::None && g_dd.id >= 200 && g_dd.id < 300) closeDropdown();
            if (g_scenSearchFocused && g_searchTarget != 2) g_scenSearchFocused = false;
        }
        // Look menu: forget the "picking" flag once its dropdown is gone (else a later load / script change of the
        // look index would be treated as a pick and re-applied)
        if (g_lookPicking && !(g_dd.mode != UeDdMode::None && g_dd.id == 9004) && s.sceneEnvPresetIdx == g_envPrevIdx) g_lookPicking = false;
    }

    const bool hasPtr   = (in->hasPointer != 0);
    const float mx      = in->mouseX;
    const float my      = in->mouseY;
    const bool ddOpen   = (g_dd.mode != UeDdMode::None) || g_confirm.active;   // any popup owns the input
    const bool clicked  = hasPtr && (in->mousePressed != 0) && !ddOpen;
    const bool tipOk    = !ddOpen && hasPtr && !in->mouseDown;

    // Continuous drag for active UE5 XYZ / Rotation / FX Slider bar
    if (!in->mouseDown || ddOpen) {
        g_dragSlider = nullptr;
        g_gizmoDragAxis = -1;
    } else if (g_dragSlider && hasPtr) {
        float t = std::clamp((mx - g_dragBarX) / std::max(1.0f, g_dragBarW), 0.0f, 1.0f);
        float raw = g_dragMinV + t * (g_dragMaxV - g_dragMinV);
        *g_dragSlider = std::clamp(std::round(raw / g_dragStep) * g_dragStep, g_dragMinV, g_dragMaxV);
    }

    // The Sequencer panel owns the keyboard while a text card / search box there is being typed in
    const bool seqTyping = shades::ui::seqpanel::wantsKeyboard();

    // Scene Studio 2.0: Keyboard shortcuts (Ctrl+Z Undo, Ctrl+Y Redo, Ctrl+D Duplicate)
    if (!ddOpen && !g_scenSearchFocused && !seqTyping) {
        bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        bool kz = ctrl && ((GetAsyncKeyState('Z') & 0x8000) != 0);
        bool ky = ctrl && ((GetAsyncKeyState('Y') & 0x8000) != 0);
        bool kd = ctrl && ((GetAsyncKeyState('D') & 0x8000) != 0);
        if (kz && !g_prevKeyCtrlZ) g_pendingActions.push_back(ActionId::SceneUndo);
        if (ky && !g_prevKeyCtrlY) g_pendingActions.push_back(ActionId::SceneRedo);
        if (kd && !g_prevKeyCtrlD) g_pendingActions.push_back(ActionId::SceneCloneSelected);
        g_prevKeyCtrlZ = kz; g_prevKeyCtrlY = ky; g_prevKeyCtrlD = kd;
    }

    // Live keyboard capture for inline Scenario Search Box!
    if (!ddOpen && g_scenSearchFocused) {
        if (g_searchTarget == 2) {
            if (pollTypingInput(g_drawerFilter, sizeof(g_drawerFilter))) g_drawerScroll = 0.0f;
        } else if (g_searchTarget == 1) {
            if (pollTypingInput(s.sceneAnimSearch, sizeof(s.sceneAnimSearch))) {
                s.sceneAnimLibIdx = 0;
                shades::animlib::requestSearch(s.sceneAnimSearch);
            }
        } else if (pollTypingInput(s.sceneScenSearch, sizeof(s.sceneScenSearch))) {
            s.sceneActorScenIdx = 0;
        }
        const bool bsDown = (GetAsyncKeyState(VK_BACK) & 0x8000) != 0;
        const bool escDown = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
        if ((in->navBack && !bsDown) || escDown || (GetAsyncKeyState(VK_RETURN) & 0x8000) != 0) {
            g_scenSearchFocused = false;
        }
    }

    bool exitToMenu = false;

    // Effective background navigation (suppressed while a floating UE5 dropdown or search box is active!)
    const bool kbdFree   = !ddOpen && !g_scenSearchFocused && !seqTyping;
    const bool navUp     = kbdFree && (in->navUp != 0);
    const bool navDown   = kbdFree && (in->navDown != 0);
    const bool navLeft   = kbdFree && (in->navLeft != 0);
    const bool navRight  = kbdFree && (in->navRight != 0);
    const bool navAccept = kbdFree && (in->navAccept != 0);
    const bool navFast   = (in->navFast != 0);

    // Keep dropdown-driven snap/speed/slow-mo state synced with g_state
    g_posSnapIdx = std::clamp(g_posSnapIdx, 0, kNumPosSnaps - 1);
    g_rotSnapIdx = std::clamp(g_rotSnapIdx, 0, kNumRotSnaps - 1);
    g_camSpdIdx  = std::clamp(g_camSpdIdx,  0, 3);
    g_slowMoIdx  = std::clamp(g_slowMoIdx,  0, 3);
    s.sceneEditPosStep    = kPosSnaps[g_posSnapIdx];
    s.sceneStudioCamSpeed = kCamSpeeds[g_camSpdIdx];
    s.sceneSlowMo         = kSlowMoPresets[g_slowMoIdx];

    if (kbdFree) {
        if (in->tabNext) {
            g_zone = (g_zone + 1) % 4;
            if (g_zone == 1) g_drawerOpen = true;
        }
        if (in->tabPrev) {
            g_zone = (g_zone + 3) % 4;
            if (g_zone == 1) g_drawerOpen = true;
        }
        if (in->navBack) exitToMenu = true;
        if (padXPressed) g_pendingActions.push_back((g_drawerOpen && g_bottomTab == 0 && g_drawerTab == 8) ? ActionId::SceneWaterPlace : ActionId::SceneQuickPlace);
        if (padYPressed) g_pendingActions.push_back(ActionId::SceneToggleFreeze);
    }

    const bool zTop  = (g_zone == 0);
    const bool zDraw = (g_zone == 1);
    const bool zOut  = (g_zone == 2);
    const bool zDet  = (g_zone == 3);

    if (zTop) {
        if (navLeft)  g_topFocus = (g_topFocus + 12) % 13;
        if (navRight) g_topFocus = (g_topFocus + 1) % 13;
        if (navDown && g_topFocus != 10)  { g_zone = g_drawerOpen ? 1 : 2; }
    }

    // ---- UE5 Exact Frame Geometry ----
    const float menuBarH  = 22.0f * sc;
    const float toolBarH  = 34.0f * sc;
    const float statusH   = 24.0f * sc;
    const float bodyY     = menuBarH + toolBarH;
    const float bodyH     = std::max(220.0f * sc, H - bodyY - statusH);
    const float rightW    = std::min(W * 0.30f, 326.0f * sc);
    const float vpW       = std::max(260.0f * sc, W - rightW);
    const float drawerH   = !g_drawerOpen ? 0.0f
                          : (g_bottomTab == 1 ? std::min(bodyH * 0.56f, 340.0f * sc) : std::min(bodyH * 0.42f, 196.0f * sc));
    const float vpH       = std::max(120.0f * sc, bodyH - drawerH);

    // ========================================================================
    // 1. UE5 TOP MENU BAR (22px — File v | Edit v | Actor v | Scenarios | Drawer | < SHADES)
    // ========================================================================
    {
        d->fillRect(d->user, 0.0f, 0.0f, W, menuBarH, kUeChrome, 0.0f);
        d->drawLine(d->user, 0.0f, menuBarH - 1.0f, W, menuBarH - 1.0f, 1.0f, kUeSeam);

        // Shades VI logo emblem
        float mx0 = 6.0f * sc;
        mx0 += drawShadesLogo(d, mx0, 1.0f * sc, std::max(8.0f, menuBarH - 2.0f * sc), 1.0f) + 6.0f * sc;

        auto menuBarBtn = [&](const char* lbl, float bw, bool focused, int ddId) -> bool {
            bool isOpen = (ddId != 0 && g_dd.mode != UeDdMode::None && g_dd.id == ddId);
            bool hov = !ddOpen && hasPtr && hitRect(mx, my, mx0, 1.0f, bw, menuBarH - 2.0f);
            if (isOpen || focused) {
                d->fillRect(d->user, mx0, 2.0f, bw, menuBarH - 4.0f, kUeBlueSel, 2.0f);
                d->strokeRect(d->user, mx0, 2.0f, bw, menuBarH - 4.0f, kUeBlueHi, 1.0f, 2.0f);
            } else if (hov) {
                d->fillRect(d->user, mx0, 2.0f, bw, menuBarH - 4.0f, kUeRaised, 2.0f);
            }
            drawTextCenter(d, mx0 + bw * 0.5f, 5.5f * sc, 9.2f * sc, (hov || focused || isOpen) ? kUeText : withA(kUeText, 0.85f), lbl);
            mx0 += bw + 2.0f * sc;
            return (clicked && hov) || (focused && navAccept);
        };

        float fileX = mx0;
        if (menuBarBtn("File v", 42.0f * sc, zTop && g_topFocus == 0, 9001)) {
            openActionDropdown(9001, fileX, menuBarH, 196.0f * sc, 0.0f,
                { "Save Project (.shades.json)", "Load Project (.shades.json)", "Load Last Autosave", "Backup Now (Autosave)", "Go to Suggested Interior", "Save Legacy (.scene)", "Load Legacy (.scene)", "Clear Entire Scene", "Clear Ambient Area (85m)" },
                { ActionId::SceneSaveJsonProject, ActionId::SceneLoadJsonProject, ActionId::SceneLoadLastAutosave, ActionId::SceneAutosaveNow, ActionId::SceneGoToSuggestedInterior, ActionId::SceneSaveToDisk, ActionId::SceneLoadFromDisk, ActionId::SceneClearAll, ActionId::SceneClearAreaNow });
        }
        float editX = mx0;
        if (menuBarBtn("Edit v", 42.0f * sc, zTop && g_topFocus == 1, 9002)) {
            openActionDropdown(9002, editX, menuBarH, 210.0f * sc, 0.0f,
                { "Undo Transform (Ctrl+Z)", "Redo Transform (Ctrl+Y)", "Duplicate Selected (Ctrl+D)", "Lower / Snap to Ground", "Set Blueprint Head (EXP)", "Attach to Blueprint Head", "Duplicate Entire Blueprint", "Detach From Parent", "Focus Camera on Selected", "Zero XYZ Anchor", "Reset Rotation (0 deg)", "Delete Selected" },
                { ActionId::SceneUndo, ActionId::SceneRedo, ActionId::SceneCloneSelected, ActionId::SceneSnapSelectedGround, ActionId::SceneSetBlueprintRoot, ActionId::SceneAttachToBlueprintRoot, ActionId::SceneCloneBlueprint, ActionId::SceneDetachParent, ActionId::SceneTpToSelected, ActionId::SceneRecenterAnchor, ActionId::SceneResetRotation, ActionId::SceneDeleteSelected });
        }
        float actX = mx0;
        if (menuBarBtn("Actor v", 48.0f * sc, zTop && g_topFocus == 2, 9003)) {
            openActionDropdown(9003, actX, menuBarH, 182.0f * sc, 0.0f,
                { "Pick / Adopt Aimed World NPC or Car", "Play Scene (ACTION!)", "Toggle Static / Movable", "Reset All Cast to Marks", "Trigger All Pyro FX Cues" },
                { ActionId::SceneSelectAimed, ActionId::SceneActionTrigger, ActionId::SceneToggleFreeze, ActionId::SceneResetPositions, ActionId::SceneTriggerPyroCues });
        }
        float lookX = mx0;
        if (menuBarBtn("Look v", 44.0f * sc, false, 9004)) {
            g_envPrevIdx = s.sceneEnvPresetIdx;
            openIntDropdown(9004, lookX, menuBarH, 190.0f * sc, 0.0f, &s.sceneEnvPresetIdx, features::scene_creator::envPresetLabels());
            g_lookPicking = (g_dd.mode != UeDdMode::None && g_dd.id == 9004);
        }
        if (s.sceneEnvPresetIdx != g_envPrevIdx) {   // picked a look from the dropdown
            g_envPrevIdx = s.sceneEnvPresetIdx;
            const bool fromLookMenu = g_lookPicking;
            g_lookPicking = false;
            if (fromLookMenu && s.sceneEnvPresetIdx > 0) g_pendingActions.push_back(ActionId::SceneApplyEnvPreset);
        }
        if (menuBarBtn("Scenarios", 56.0f * sc, false, 0)) { g_drawerTab = 5; g_drawerOpen = true; g_zone = 1; }
        if (menuBarBtn("Drawer", 44.0f * sc, false, 0))    { if (g_drawerOpen && g_bottomTab == 0) g_drawerOpen = false; else { g_drawerOpen = true; g_bottomTab = 0; } }
        if (menuBarBtn("Sequencer", 62.0f * sc, g_drawerOpen && g_bottomTab == 1, 0)) {
            if (g_drawerOpen && g_bottomTab == 1) g_drawerOpen = false; else { g_drawerOpen = true; g_bottomTab = 1; }
        }

        // Scene File Tab Badge
        char lvlBuf[88];
        std::snprintf(lvlBuf, sizeof(lvlBuf), "%s.scene*", hud.sceneName);
        float lw = std::min(210.0f * sc, d->measureText(d->user, 8.8f * sc, lvlBuf) + 14.0f * sc);
        mx0 += 6.0f * sc;
        d->fillRect(d->user, mx0, 3.0f * sc, lw, menuBarH - 6.0f * sc, kUePanel, 2.5f * sc);
        d->strokeRect(d->user, mx0, 3.0f * sc, lw, menuBarH - 6.0f * sc, kUeBorder, 1.0f, 2.5f * sc);
        drawTextFit(d, mx0 + 6.0f * sc, 5.5f * sc, lw - 10.0f * sc, 8.8f * sc, kUeMuted, lvlBuf);

        // Right: Exit to Shades button
        float exW = 74.0f * sc;
        if (ueButton(d, W - exW - 6.0f * sc, 2.5f * sc, exW, menuBarH - 5.0f * sc, sc, "< SHADES", kUeBlue, zTop && g_topFocus == 12, false, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            exitToMenu = true;
        }
    }

    // ========================================================================
    // 2. ZONE 0 — UE5 MAIN TOOLBAR (34px — Save, Place, PIE Play/Pause/Stop, SlowMo v, Pilot Cam, C1..C6)
    // ========================================================================
    {
        const float ty = menuBarH;
        d->fillRect(d->user, 0.0f, ty, W, toolBarH, kUePanel, 0.0f);
        d->drawLine(d->user, 0.0f, ty + toolBarH - 1.0f, W, ty + toolBarH - 1.0f, 1.0f, kUeSeam);
        if (zTop) d->strokeRect(d->user, 1.0f, ty + 1.0f, W - 2.0f, toolBarH - 2.0f, kUeBlue, 1.2f, 0.0f);

        const float by = ty + 5.0f * sc, bh = 24.0f * sc;
        float cx = 8.0f * sc;

        // Hover help for the toolbar (positions mirror the buttons below)
        tipIf(tipOk, mx, my, cx, by, 54.0f * sc, bh, "Save the scene to the selected disk slot");
        tipIf(tipOk, mx, my, cx + 60.0f * sc, by, 76.0f * sc, bh, "Place the picked Content Drawer asset at the blue ring (pad X / E)");
        tipIf(tipOk, mx, my, cx + 152.0f * sc, by, 68.0f * sc, bh, "Play the scene: actors start their AI, emotes and lines");
        tipIf(tipOk, mx, my, cx + 224.0f * sc, by, 72.0f * sc, bh, "Static freezes everything in place; Live lets physics and AI run");
        tipIf(tipOk, mx, my, cx + 300.0f * sc, by, 66.0f * sc, bh, "Put every actor and vehicle back on its starting mark");
        tipIf(tipOk, mx, my, cx + 376.0f * sc, by, 58.0f * sc, bh, "Slow motion for the whole game while the Studio is open");

        // 3: Save .scene
        if (ueButton(d, cx, by, 54.0f * sc, bh, sc, "Save", kUeBlue, zTop && g_topFocus == 3, false, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            g_pendingActions.push_back(ActionId::SceneSaveToDisk);
        }
        cx += 60.0f * sc;

        // 4: Quick-Place (+)
        if (ueButton(d, cx, by, 76.0f * sc, bh, sc, "+ Place (X)", kUeGreen, zTop && g_topFocus == 4, false, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            g_pendingActions.push_back(ActionId::SceneQuickPlace);
        }
        cx += 84.0f * sc;

        // Vertical Divider
        d->drawLine(d->user, cx, by + 3.0f * sc, cx, by + bh - 3.0f * sc, 1.0f, kUeBorder);
        cx += 8.0f * sc;

        // ICONIC UE5 PIE TRANSPORT CLUSTER (> Play | || Frozen | [] Reset)
        const float pieW = 214.0f * sc;
        d->fillRect(d->user, cx - 3.0f * sc, by - 2.0f * sc, pieW + 6.0f * sc, bh + 4.0f * sc, kUeChrome, 4.0f * sc);
        d->strokeRect(d->user, cx - 3.0f * sc, by - 2.0f * sc, pieW + 6.0f * sc, bh + 4.0f * sc, kUeBorder, 1.0f, 4.0f * sc);

        // 5: Play (ACTION!)
        if (ueButton(d, cx, by, 68.0f * sc, bh, sc, "> Play", kUeGreen, zTop && g_topFocus == 5, !hud.sceneFrozen && hud.sceneActorCount > 0, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            g_pendingActions.push_back(ActionId::SceneActionTrigger);
        }
        cx += 72.0f * sc;

        // 6: Frozen / Live
        if (ueButton(d, cx, by, 72.0f * sc, bh, sc, hud.sceneFrozen ? "|| Static" : "> Live", kUeOrange, zTop && g_topFocus == 6, hud.sceneFrozen, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            g_pendingActions.push_back(ActionId::SceneToggleFreeze);
        }
        cx += 76.0f * sc;

        // 7: Reset
        if (ueButton(d, cx, by, 66.0f * sc, bh, sc, "[] Reset", kUeRed, zTop && g_topFocus == 7, false, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
            g_pendingActions.push_back(ActionId::SceneResetPositions);
        }
        cx += 76.0f * sc;

        // 8: Time Dilation (Slow-Mo Dropdown!)
        static const std::vector<const char*> kSmLabels = { "1.0x Realtime", "0.5x Half Speed", "0.25x Cinematic", "0.1x Bullet Time" };
        char smBuf[20]; std::snprintf(smBuf, sizeof(smBuf), "%.2gx", kSlowMoPresets[g_slowMoIdx]);
        if (ueDropdownBox(d, cx, by, 58.0f * sc, bh, sc, smBuf, 9010, zTop && g_topFocus == 8,
                          !ddOpen && hasPtr, mx, my, clicked, navAccept, nullptr, 0, false, false)) {
            openIntDropdownC(9010, cx, by, 140.0f * sc, bh, &g_slowMoIdx, kSmLabels);
        }

        // Right Cluster: Pilot Cam + C1..C6 Camera Bookmarks + Set
        const float camAreaW = 308.0f * sc;
        float camX = W - camAreaW - 8.0f * sc;
        if (camX > cx + 64.0f * sc) {
            tipIf(tipOk, mx, my, camX, by, 76.0f * sc, bh, "Fly the Studio camera (menu hides; F4 / Insert brings the editor back)");
            tipIf(tipOk, mx, my, camX + 82.0f * sc, by, 6.0f * 29.0f * sc, bh, "Camera bookmarks: empty slot saves the view, filled slot jumps to it");
            tipIf(tipOk, mx, my, camX + 82.0f * sc + 6.0f * 29.0f * sc + 4.0f * sc, by, 44.0f * sc, bh, "Save the current view into the highlighted bookmark");
            // 9: Pilot Cam (Studio FreeCam)
            if (ueButton(d, camX, by, 76.0f * sc, bh, sc, s.sceneStudioCam ? "Piloting" : "Pilot Cam", kUeBlue, zTop && g_topFocus == 9, s.sceneStudioCam, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
                s.sceneStudioCam = !s.sceneStudioCam;
                if (s.sceneStudioCam) {
                    g_menuOpen.store(false);
                    if (g_bridge && g_bridge->setMenuOpen) g_bridge->setMenuOpen(0);
                    if (s.lockControlsOpen) shviClearAllControlLocks();
                }
            }
            float chipX0 = camX + 82.0f * sc;
            const float chipW = 26.0f * sc;
            for (int c = 0; c < 6; ++c) {
                float cxp = chipX0 + c * (chipW + 3.0f * sc);
                bool pop = (hud.sceneCamBookmarksMask & (1u << c)) != 0;
                bool isSel = (s.sceneCamBookmarkIdx == c);
                char cb[8]; std::snprintf(cb, sizeof(cb), "C%d", c + 1);
                if (ueButton(d, cxp, by, chipW, bh, sc, cb, pop ? kUeBlue : kUeMuted, zTop && g_topFocus == 10 && isSel, isSel || pop, !ddOpen && hasPtr, mx, my, clicked, navAccept && isSel)) {
                    s.sceneCamBookmarkIdx = c;
                    if (pop) g_pendingActions.push_back(ActionId::SceneJumpCamBookmark);
                    else g_pendingActions.push_back(ActionId::SceneSaveCamBookmark);
                }
            }
            if (zTop && g_topFocus == 10 && (navUp || navDown)) {
                s.sceneCamBookmarkIdx = (s.sceneCamBookmarkIdx + (navUp ? 5 : 1)) % 6;
            }
            float svX = chipX0 + 6 * (chipW + 3.0f * sc) + 4.0f * sc;
            if (ueButton(d, svX, by, 44.0f * sc, bh, sc, "Set", kUeBlue, zTop && g_topFocus == 11, false, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
                g_pendingActions.push_back(ActionId::SceneSaveCamBookmark);
            }
        }
    }

    // ========================================================================
    // 3. OPEN CENTER 3D VIEWPORT — UE5 FLOATING VIEWPORT PILLS, SNAP DROPDOWNS & CORNER AXES
    // ========================================================================
    {
        const float vTop = bodyY + 6.0f * sc;
        const float ph = 20.0f * sc;

        // Top-Left Viewport Pills: Perspective | Reticle | Clear Set 85m
        float vx = 8.0f * sc;
        {
            const float tx = 8.0f * sc;
            tipIf(tipOk, mx, my, tx, vTop, 74.0f * sc, ph, "Toggle the Studio fly camera");
            tipIf(tipOk, mx, my, tx + 78.0f * sc, vTop, 68.0f * sc, ph, "Show / hide the placement ring, gizmo and FX markers");
            tipIf(tipOk, mx, my, tx + 150.0f * sc, vTop, 74.0f * sc, ph, "Clear ambient traffic, peds and fires within 85 m (your scene items stay)");
            tipIf(tipOk, mx, my, tx + 228.0f * sc, vTop, 56.0f * sc, ph, "Undo the last move / rotate (Ctrl+Z)");
            tipIf(tipOk, mx, my, tx + 288.0f * sc, vTop, 46.0f * sc, ph, "Gizmo axes: World or the item's Local axes");
            const float sy2 = vTop + ph + 5.0f * sc;
            tipIf(tipOk, mx, my, tx, sy2, 84.0f * sc, ph, "Open / close the Sequencer timeline");
            tipIf(tipOk, mx, my, tx + 88.0f * sc, sy2, 96.0f * sc, ph, "Play / pause the Sequencer");
            tipIf(tipOk, mx, my, tx + 188.0f * sc, sy2, 92.0f * sc, ph, "Stop the game's idle camera from kicking in while you direct");
            tipIf(tipOk, mx, my, tx + 284.0f * sc, sy2, 92.0f * sc, ph, "Blueprint Mode: drag Outliner rows onto each other to attach (experimental)");
            tipIf(tipOk, mx, my, tx + 380.0f * sc, sy2, 92.0f * sc, ph, "Safe Mode: blocks direct engine-memory edits (turns back ON every session)");
        }
        if (ueButton(d, vx, vTop, 74.0f * sc, ph, sc, "Perspective", kUeBlue, false, s.sceneStudioCam, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneStudioCam = !s.sceneStudioCam;
        }
        vx += 78.0f * sc;
        if (ueButton(d, vx, vTop, 68.0f * sc, ph, sc, s.sceneShowReticle ? "Gizmo: ON" : "Gizmo: OFF", kUeBlue, false, s.sceneShowReticle, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneShowReticle = !s.sceneShowReticle;
        }
        vx += 72.0f * sc;
        if (ueButton(d, vx, vTop, 74.0f * sc, ph, sc, "Clear 85m", kUeOrange, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
            g_pendingActions.push_back(ActionId::SceneClearAreaNow);
        }
        vx += 78.0f * sc;
        char uBuf[24]; std::snprintf(uBuf, sizeof(uBuf), "Undo(%d)", hud.sceneUndoCount);
        if (ueButton(d, vx, vTop, 56.0f * sc, ph, sc, uBuf, kUeBlue, false, hud.sceneUndoCount > 0, !ddOpen && hasPtr, mx, my, clicked, false)) {
            g_pendingActions.push_back(ActionId::SceneUndo);
        }
        vx += 60.0f * sc;
        if (ueButton(d, vx, vTop, 46.0f * sc, ph, sc, s.sceneLocalSpace ? "Local" : "World", kUeViolet, false, s.sceneLocalSpace, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneLocalSpace = !s.sceneLocalSpace;
        }

        // Second Row Top-Left Viewport Strip: Cinematic Sequencer (BETA) shortcut + transport pill
        const float seqY = vTop + ph + 5.0f * sc;
        float sx = 8.0f * sc;
        if (ueButton(d, sx, seqY, 84.0f * sc, ph, sc, "Sequencer", kUeOrange, false, g_drawerOpen && g_bottomTab == 1, !ddOpen && hasPtr, mx, my, clicked, false)) {
            if (g_drawerOpen && g_bottomTab == 1) g_drawerOpen = false; else { g_drawerOpen = true; g_bottomTab = 1; }
        }
        sx += 88.0f * sc;
        {
            char plLbl[40]{};
            bool seqPlaying = false;
            bool hasSeq = false;
            guardPanel(d, "Seq:StatusLine", [&](const NodDrawApi*) { hasSeq = shades::ui::seqpanel::statusLine(plLbl, sizeof(plLbl), seqPlaying); });
            plLbl[sizeof(plLbl) - 1] = '\0';
            if (!hasSeq) std::snprintf(plLbl, sizeof(plLbl), "> Play");
            if (ueButton(d, sx, seqY, 96.0f * sc, ph, sc, plLbl, kUeBlue, false, seqPlaying, !ddOpen && hasPtr, mx, my, clicked, false)) {
                if (hasSeq) guardPanel(d, "Seq:TogglePlay", [&](const NodDrawApi*) { shades::ui::seqpanel::togglePlay(); });
                else { g_drawerOpen = true; g_bottomTab = 1; }
            }
        }
        sx += 100.0f * sc;
        if (ueButton(d, sx, seqY, 92.0f * sc, ph, sc, s.sceneDisableIdleCam ? "NoIdleCam: ON" : "NoIdleCam: OFF", kUeGreen, false, s.sceneDisableIdleCam, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneDisableIdleCam = !s.sceneDisableIdleCam;
        }
        sx += 96.0f * sc;
        if (ueButton(d, sx, seqY, 92.0f * sc, ph, sc, s.sceneBlueprintMode ? "BP Mode: ON" : "BP Mode (EXP)", kUeViolet, false, s.sceneBlueprintMode, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneBlueprintMode = !s.sceneBlueprintMode;
        }
        sx += 96.0f * sc;
        if (ueButton(d, sx, seqY, 92.0f * sc, ph, sc, s.sceneSafeMode ? "Safe: ON" : "Safe: OFF", s.sceneSafeMode ? kUeGreen : kUeOrange, false, s.sceneSafeMode, !ddOpen && hasPtr, mx, my, clicked, false)) {
            s.sceneSafeMode = !s.sceneSafeMode;
        }

        // Interactive 3D Viewport Gizmo Drag & Click-to-Select (open center viewport below pill strips)
        const float openVpY = seqY + ph + 6.0f * sc;
        const float openVpH = std::max(20.0f, (bodyY + vpH) - openVpY);
        const bool inOpenVp = !ddOpen && hasPtr && !g_dragSlider && hitRect(mx, my, 0.0f, openVpY, vpW, openVpH);
        g_gizmoHoverAxis = -1;
        if (hud.sceneGizmoValid && (inOpenVp || g_gizmoDragAxis >= 0)) {
            const float ox = hud.sceneGizmoOX * W, oy = hud.sceneGizmoOY * H;
            const float tips[3][2] = {
                { hud.sceneGizmoXX * W, hud.sceneGizmoXY * H },
                { hud.sceneGizmoYX * W, hud.sceneGizmoYY * H },
                { hud.sceneGizmoZX * W, hud.sceneGizmoZY * H }
            };
            if (g_gizmoDragAxis < 0) {
                float bestDist = 18.0f * sc;
                for (int a = 0; a < 3; ++a) {
                    float ddx = mx - tips[a][0], ddy = my - tips[a][1];
                    float dist = std::sqrt(ddx * ddx + ddy * ddy);
                    if (dist < bestDist) { bestDist = dist; g_gizmoHoverAxis = a; }
                }
                if (clicked && g_gizmoHoverAxis >= 0) {
                    g_gizmoDragAxis = g_gizmoHoverAxis;
                    g_gizmoPrevMx = mx;
                    g_gizmoPrevMy = my;
                } else if (clicked && inOpenVp) {
                    s.sceneViewportClickNX = mx / std::max(1.0f, W);
                    s.sceneViewportClickNY = my / std::max(1.0f, H);
                    s.sceneViewportClickPending = true;
                }
            } else if (in->mouseDown) {
                float dmx = mx - g_gizmoPrevMx;
                float dmy = my - g_gizmoPrevMy;
                g_gizmoPrevMx = mx;
                g_gizmoPrevMy = my;
                const bool fineMod = ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) || (kPosSnaps[g_posSnapIdx] <= 0.025f);
                if (g_gizmoMode == 1) {
                    s.sceneDragRotYaw += dmx * (fineMod ? 0.12f : 0.45f);
                } else {
                    float ax = tips[g_gizmoDragAxis][0] - ox;
                    float ay = tips[g_gizmoDragAxis][1] - oy;
                    float alen = std::max(12.0f, std::sqrt(ax * ax + ay * ay));
                    float sens = fineMod ? 0.006f : 0.025f;
                    float proj = (dmx * (ax / alen) + dmy * (ay / alen)) * sens;
                    if (g_gizmoDragAxis == 0) s.sceneDragDeltaX += proj;
                    else if (g_gizmoDragAxis == 1) s.sceneDragDeltaY += proj;
                    else s.sceneDragDeltaZ += proj;
                }
            }
        } else if (clicked && inOpenVp) {
            s.sceneViewportClickNX = mx / std::max(1.0f, W);
            s.sceneViewportClickNY = my / std::max(1.0f, H);
            s.sceneViewportClickPending = true;
        }

        // Top-Right Viewport Gizmo & Real UE5 Snap Dropdowns (Move | Rot | Grid v | Rot v | Speed v)
        const float gizW = 290.0f * sc;
        float gx = vpW - gizW - 8.0f * sc;
        if (gx > vx + 80.0f * sc) {
            if (ueButton(d, gx, vTop, 40.0f * sc, ph, sc, "Move", kUeBlue, false, g_gizmoMode == 0, !ddOpen && hasPtr, mx, my, clicked, false)) g_gizmoMode = 0;
            gx += 43.0f * sc;
            if (ueButton(d, gx, vTop, 34.0f * sc, ph, sc, "Rot",  kUeBlue, false, g_gizmoMode == 1, !ddOpen && hasPtr, mx, my, clicked, false)) g_gizmoMode = 1;
            gx += 38.0f * sc;

            static const std::vector<const char*> kPosOpts = {
                "0.005m (5mm Ultra)", "0.01m (1cm Micro)", "0.025m (2.5cm)", "0.05m (5cm Fine)",
                "0.10m (10cm Std)",   "0.25m (25cm)",      "0.50m (50cm)",   "1.00m (1m Coarse)"
            };
            char psBuf[24]; std::snprintf(psBuf, sizeof(psBuf), "Grid %s", kPosSnapChipLabels[g_posSnapIdx]);
            if (ueDropdownBox(d, gx, vTop, 74.0f * sc, ph, sc, psBuf, 9011, false, !ddOpen && hasPtr, mx, my, clicked, false, nullptr, 0, false, false)) {
                openIntDropdownC(9011, gx, vTop, 152.0f * sc, ph, &g_posSnapIdx, kPosOpts);
            }
            gx += 78.0f * sc;

            static const std::vector<const char*> kRotOpts = {
                "0.25 deg Ultra", "0.5 deg Micro", "1 deg Fine", "2 deg Precision",
                "5 deg Standard", "15 deg Snap",   "45 deg Quarter"
            };
            char rsBuf[22];
            if (kRotSnaps[g_rotSnapIdx] < 1.0f) std::snprintf(rsBuf, sizeof(rsBuf), "Rot %.2gd", kRotSnaps[g_rotSnapIdx]);
            else std::snprintf(rsBuf, sizeof(rsBuf), "Rot %.0fd", kRotSnaps[g_rotSnapIdx]);
            if (ueDropdownBox(d, gx, vTop, 64.0f * sc, ph, sc, rsBuf, 9012, false, !ddOpen && hasPtr, mx, my, clicked, false, nullptr, 0, false, false)) {
                openIntDropdownC(9012, gx, vTop, 140.0f * sc, ph, &g_rotSnapIdx, kRotOpts);
            }
            gx += 68.0f * sc;

            static const std::vector<const char*> kSpdOpts = { "8 m/s Slow", "18 m/s Normal", "35 m/s Fast", "60 m/s Turbo" };
            char csBuf[18]; std::snprintf(csBuf, sizeof(csBuf), "%.0fm/s", kCamSpeeds[g_camSpdIdx]);
            if (ueDropdownBox(d, gx, vTop, 58.0f * sc, ph, sc, csBuf, 9013, false, !ddOpen && hasPtr, mx, my, clicked, false, nullptr, 0, false, false)) {
                openIntDropdownC(9013, gx, vTop, 130.0f * sc, ph, &g_camSpdIdx, kSpdOpts);
            }
        }

        // Bottom-Left Iconic UE5 Mini Axis Triad (X Red, Y Green, Z Blue)
        const float triX = 22.0f * sc;
        const float triY = bodyY + vpH - 18.0f * sc;
        d->drawLine(d->user, triX, triY, triX + 16.0f * sc, triY + 3.0f * sc, 1.8f, kUeAxisX);
        d->drawLine(d->user, triX, triY, triX + 10.0f * sc, triY - 8.0f * sc, 1.8f, kUeAxisY);
        d->drawLine(d->user, triX, triY, triX,              triY - 16.0f * sc, 1.8f, kUeAxisZ);
        d->drawText(d->user, triX + 18.0f * sc, triY - 2.0f * sc,  8.0f * sc, kUeAxisX, "X");
        d->drawText(d->user, triX + 12.0f * sc, triY - 12.0f * sc, 8.0f * sc, kUeAxisY, "Y");
        d->drawText(d->user, triX - 3.0f * sc,  triY - 26.0f * sc, 8.0f * sc, kUeAxisZ, "Z");
    }

    // ========================================================================
    // 4. ZONE 1 — COLLAPSIBLE UE5 BOTTOM CONTENT DRAWER (Folder Tree + Dropdowns + Visual Asset Tiles)
    // ========================================================================
    if (g_drawerOpen && drawerH > 20.0f && g_bottomTab == 1) {
        // Guarded: a throw inside the Sequencer (e.g. a toast taking g_mutex again) skips only this panel for one frame
        const bool seqOk = guardPanel(d, "Seq:Panel", [&](const NodDrawApi* gd) {
            shades::ui::seqpanel::render(gd, in, hud, 0.0f, bodyY + vpH, vpW, drawerH, sc, !ddOpen && !g_scenSearchFocused);
        });
        if (!seqOk) {
            d->fillRect(d->user, 0.0f, bodyY + vpH, vpW, 18.0f * sc, withA(kUeRed, 0.30f), 0.0f);
            d->drawText(d->user, 8.0f * sc, bodyY + vpH + 3.0f * sc, 9.0f * sc, kUeText,
                "Sequencer hit an error this frame and was skipped (logged to ShadesScene.log)");
        }
    } else if (g_drawerOpen && drawerH > 20.0f) {
        const float dx = 0.0f, dy = bodyY + vpH, dw = vpW, dh = drawerH;
        d->fillRect(d->user, dx, dy, dw, dh, kUePanel, 0.0f);
        d->fillRect(d->user, dx, dy, dw, 2.0f * sc, zDraw ? kUeBlueHi : kUeBlue, 0.0f);
        d->drawLine(d->user, dx + dw - 1.0f, dy, dx + dw - 1.0f, dy + dh, 1.0f, kUeSeam);

        // Drawer Header Strip (24px)
        const float hdrH = 24.0f * sc;
        d->fillRect(d->user, dx, dy + 2.0f * sc, dw, hdrH, kUeChrome, 0.0f);
        d->drawLine(d->user, dx, dy + 2.0f * sc + hdrH, dx + dw, dy + 2.0f * sc + hdrH, 1.0f, kUeSeam);

        constexpr int kNumFolders = 9;
        static const char* kFolderNames[kNumFolders] = { "12 Scenarios", "Vehicles", "NPCs / Actors", "Animals", "Props (Pool)", "Pyro / FX", "26k Props", "1.3k MLOs", "Water FX" };
        static const int   kFolderIds[kNumFolders]   = { 5, 0, 1, 2, 3, 4, 6, 7, 8 };
        static const char* kFolderTags[kNumFolders]  = { "SET", "VEH", "NPC", "ANM", "PRP", "FX", "26K", "MLO", "H2O" };
        const NodColor     kFolderCols[kNumFolders]  = { kUeOrange, kUeBlueHi, kUeViolet, kUeGreenHi, kUeOrange, kUePink, kUeGreenHi, kUeBlueHi, kUeWater };

        if (g_drawerTab < 0 || g_drawerTab > 8) g_drawerTab = 5;
        int curFolderSlot = 0;
        for (int f = 0; f < kNumFolders; ++f) if (kFolderIds[f] == g_drawerTab) curFolderSlot = f;

        char bcBuf[64];
        std::snprintf(bcBuf, sizeof(bcBuf), "Content  >  %s", kFolderNames[curFolderSlot]);
        d->drawText(d->user, dx + 10.0f * sc, dy + 8.0f * sc, 9.5f * sc, zDraw ? kUeBlueHi : kUeText, bcBuf);

        // Controller focus switching inside Content Drawer (0=Folder Tree, 1=Category/File Dropdown, 2=Asset Tiles)
        if (zDraw) {
            if (g_drawerFocus == 0) {
                if (navDown) { curFolderSlot = (curFolderSlot + 1) % kNumFolders; g_drawerTab = kFolderIds[curFolderSlot]; if (g_drawerTab < 5) s.scenePlaceKindIdx = g_drawerTab; g_drawerScroll = 0.0f; }
                if (navUp)   { curFolderSlot = (curFolderSlot + kNumFolders - 1) % kNumFolders; g_drawerTab = kFolderIds[curFolderSlot]; if (g_drawerTab < 5) s.scenePlaceKindIdx = g_drawerTab; g_drawerScroll = 0.0f; }
                if (navRight || navAccept) { g_drawerFocus = (g_drawerTab < 4 || g_drawerTab == 5 || g_drawerTab == 6) ? 1 : 2; }
            } else if (g_drawerFocus == 1) {
                if (navDown) g_drawerFocus = 2;
                if (navUp)   g_drawerFocus = 0;
            }
        }

        // Drawer Header Controls (Category/File Dropdown + Yaw + Static + Place + Collapse [X])
        const float hby = dy + 4.0f * sc, hbh = 19.0f * sc;
        float rx = dx + dw - 6.0f * sc;

        // Collapse Drawer [X]
        if (ueButton(d, rx - 20.0f * sc, hby, 20.0f * sc, hbh, sc, "X", kUeMuted, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
            g_drawerOpen = false;
        }
        rx -= 24.0f * sc;

        // + Place Selected (X) or 26k Prop / MLO Jump
        if (g_drawerTab == 6) {
            if (ueButton(d, rx - 94.0f * sc, hby, 94.0f * sc, hbh, sc, "+ Place 26k Prop", kUeGreen, false, true, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneSpawnShadesObject);
            }
            rx -= 98.0f * sc;
            if (ueButton(d, rx - 76.0f * sc, hby, 76.0f * sc, hbh, sc, s.sceneBBoxSnapOnPlace ? "BBoxSnap:ON" : "BBoxSnap:OFF", kUeBlue, false, s.sceneBBoxSnapOnPlace, !ddOpen && hasPtr, mx, my, clicked, false)) {
                s.sceneBBoxSnapOnPlace = !s.sceneBBoxSnapOnPlace;
            }
            rx -= 80.0f * sc;
        } else if (g_drawerTab == 7) {
            if (ueButton(d, rx - 94.0f * sc, hby, 94.0f * sc, hbh, sc, "Jump Into MLO", kUeBlue, false, true, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneJumpInteriorMlo);
            }
            rx -= 98.0f * sc;
        } else if (g_drawerTab == 8) {
            tipIf(tipOk, mx, my, rx - 92.0f * sc, hby, 92.0f * sc, hbh, "Place the picked water prop / water effect at the blue ring (pad X)");
            if (ueButton(d, rx - 92.0f * sc, hby, 92.0f * sc, hbh, sc, "+ Place Water", kUeWater, false, true, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneWaterPlace);
            }
            rx -= 96.0f * sc;
            char yBuf[20]; std::snprintf(yBuf, sizeof(yBuf), "Yaw %.0fd", s.scenePlaceHeading);
            if (ueButton(d, rx - 56.0f * sc, hby, 56.0f * sc, hbh, sc, yBuf, kUeBlue, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                s.scenePlaceHeading = std::fmod(s.scenePlaceHeading + 45.0f, 360.0f);
            }
            rx -= 60.0f * sc;
        } else if (g_drawerTab < 5) {
            if (ueButton(d, rx - 78.0f * sc, hby, 78.0f * sc, hbh, sc, "+ Place (X)", kUeBlue, false, true, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneQuickPlace);
            }
            rx -= 82.0f * sc;

            if (g_drawerTab == 4) {
                s.sceneFxTypeIdx = std::clamp(s.sceneFxTypeIdx, 0, 3);
                if (s.sceneFxTypeIdx == 0) {
                    if (ueButton(d, rx - 62.0f * sc, hby, 62.0f * sc, hbh, sc, "Fire Pyro", kUePink, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneTriggerPyroCues);
                    }
                    rx -= 66.0f * sc;
                }
                // FX type segmented selector (Light / Fog / PP Zone are BETA)
                static const char* kFxTypeNames[4] = { "Pyro", "Light", "Fog", "PP Zone" };
                static const float kFxTypeW[4] = { 38.0f, 40.0f, 34.0f, 54.0f };
                for (int t = 3; t >= 0; --t) {
                    const float bw = kFxTypeW[t] * sc;
                    if (ueButton(d, rx - bw, hby, bw, hbh, sc, kFxTypeNames[t], t == 0 ? kUePink : kUeOrange, false,
                                 s.sceneFxTypeIdx == t, !ddOpen && hasPtr, mx, my, clicked, false)) {
                        if (s.sceneFxTypeIdx != t) { s.sceneFxTypeIdx = t; g_drawerScroll = 0.0f; }
                    }
                    rx -= bw + 2.0f * sc;
                }
                if (s.sceneFxTypeIdx != 0) {
                    const float bw = 34.0f * sc;
                    d->fillRect(d->user, rx - bw, hby + 3.0f * sc, bw, hbh - 6.0f * sc, withA(kUeOrange, 0.28f), 2.5f);
                    drawTextCenter(d, rx - bw * 0.5f, hby + (hbh - 8.0f * sc) * 0.5f, 7.6f * sc, kUeText, "BETA");
                    rx -= bw + 4.0f * sc;
                }
            } else {
                if (ueButton(d, rx - 72.0f * sc, hby, 72.0f * sc, hbh, sc, s.scenePlaceFrozen ? "Static: ON" : "Movable", kUeOrange, false, s.scenePlaceFrozen, !ddOpen && hasPtr, mx, my, clicked, false)) {
                    s.scenePlaceFrozen = !s.scenePlaceFrozen;
                }
                rx -= 76.0f * sc;
            }

            // Placement Yaw micro control
            char yBuf[20]; std::snprintf(yBuf, sizeof(yBuf), "Yaw %.0fd", s.scenePlaceHeading);
            if (ueButton(d, rx - 56.0f * sc, hby, 56.0f * sc, hbh, sc, yBuf, kUeBlue, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                s.scenePlaceHeading = std::fmod(s.scenePlaceHeading + 45.0f, 360.0f);
            }
            rx -= 60.0f * sc;
        } else {
            // Scenarios tab header buttons: Save / Load / Clear (Clear asks first)
            tipIf(tipOk, mx, my, rx - 46.0f * sc, hby, 46.0f * sc, hbh, "Clear the entire scene (asks to confirm)");
            if (ueButton(d, rx - 46.0f * sc, hby, 46.0f * sc, hbh, sc, "Clear", kUeRed, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                queueUiAction(ActionId::SceneClearAll);
            }
            rx -= 50.0f * sc;
            if (ueButton(d, rx - 46.0f * sc, hby, 46.0f * sc, hbh, sc, "Load", kUeBlue, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneLoadFromDisk);
            }
            rx -= 50.0f * sc;
            if (ueButton(d, rx - 46.0f * sc, hby, 46.0f * sc, hbh, sc, "Save", kUeGreen, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneSaveToDisk);
            }
            rx -= 50.0f * sc;
        }

        // Category Dropdown (Tabs 0..3) OR Disk Slot Dropdown (Tab 5) RIGHT IN THE DRAWER HEADER!
        const float ddW = std::min(158.0f * sc, std::max(100.0f * sc, rx - (dx + 150.0f * sc)));
        if (ddW >= 86.0f * sc) {
            float ddX = rx - ddW;
            if (g_drawerTab < 4) {
                const auto& cats = (g_drawerTab == 0) ? features::spawner::vehicleCategoryLabels()
                                 : (g_drawerTab == 1) ? features::spawner::npcCategoryLabels()
                                 : (g_drawerTab == 2) ? features::spawner::animalCategoryLabels()
                                                      : features::spawner::propCategoryLabels();
                int* catPtr = (g_drawerTab == 0) ? &s.spawnerVehCatIdx
                            : (g_drawerTab == 1) ? &s.spawnerNpcCatIdx
                            : (g_drawerTab == 2) ? &s.spawnerAnimalCatIdx
                                               : &s.spawnerPropCatIdx;
                int nCat = std::max(1, (int)cats.size());
                *catPtr = std::clamp(*catPtr, 0, nCat - 1);
                if (ueDropdownBox(d, ddX, hby, ddW, hbh, sc, cats[*catPtr], 100 + g_drawerTab, zDraw && g_drawerFocus == 1,
                                  !ddOpen && hasPtr, mx, my, clicked, navAccept, catPtr, nCat, navLeft, navRight)) {
                    openIntDropdownC(100 + g_drawerTab, ddX, hby, ddW, hbh, catPtr, cats);
                    g_drawerScroll = 0.0f;
                }
            } else if (g_drawerTab == 6) {
                const auto& grps = features::meta_tuning::g_objGroupLabels;
                int nGrp = std::max(1, (int)grps.size());
                s.metaObjGroupIdx = std::clamp(s.metaObjGroupIdx, 0, nGrp - 1);
                const char* gLbl = grps.empty() ? "All" : grps[s.metaObjGroupIdx].c_str();
                if (ueDropdownBox(d, ddX, hby, ddW, hbh, sc, gLbl, 106, zDraw && g_drawerFocus == 1,
                                  !ddOpen && hasPtr, mx, my, clicked, navAccept, &s.metaObjGroupIdx, nGrp, navLeft, navRight)) {
                    openIntDropdown(106, ddX, hby, ddW, hbh, &s.metaObjGroupIdx, grps);
                    g_drawerScroll = 0.0f;
                }
            } else if (g_drawerTab == 5) {
                const auto& slots = features::scene_creator::g_diskSceneLabels;
                int nSlots = std::max(1, (int)slots.size());
                s.sceneDiskSlotIdx = std::clamp(s.sceneDiskSlotIdx, 0, nSlots - 1);
                const char* sLbl = slots.empty() ? "Slot 1" : slots[s.sceneDiskSlotIdx].c_str();
                if (ueDropdownBox(d, ddX, hby, ddW, hbh, sc, sLbl, 105, zDraw && g_drawerFocus == 1,
                                  !ddOpen && hasPtr, mx, my, clicked, navAccept, &s.sceneDiskSlotIdx, nSlots, navLeft, navRight)) {
                    openIntDropdown(105, ddX, hby, ddW, hbh, &s.sceneDiskSlotIdx, slots);
                }
            }
        }

        // Drawer Body Split: Left Folder Tree (124px) | Right 3-Column UE5 Asset Tile Grid
        const float dBodyY = dy + 2.0f * sc + hdrH + 1.0f;
        const float dBodyH = std::max(40.0f * sc, dh - hdrH - 3.0f * sc);
        const float treeW  = 124.0f * sc;

        d->fillRect(d->user, dx, dBodyY, treeW, dBodyH, kUePanelLo, 0.0f);
        d->drawLine(d->user, dx + treeW, dBodyY, dx + treeW, dBodyY + dBodyH, 1.0f, kUeSeam);

        const float fRowH = std::clamp((dBodyH - 8.0f * sc) / (float)kNumFolders, 14.0f * sc, 19.5f * sc);
        d->pushClip(d->user, dx, dBodyY, treeW, dBodyH);
        for (int f = 0; f < kNumFolders; ++f) {
            float fy = dBodyY + 4.0f * sc + f * fRowH;
            bool isAct = (kFolderIds[f] == g_drawerTab);
            bool hov = !ddOpen && hasPtr && hitRect(mx, my, dx + 3.0f * sc, fy, treeW - 6.0f * sc, fRowH - 2.0f * sc);
            if (isAct) {
                d->fillRect(d->user, dx + 3.0f * sc, fy, treeW - 6.0f * sc, fRowH - 2.0f * sc, kUeBlueSel, 2.5f * sc);
                if (zDraw && g_drawerFocus == 0) {
                    d->strokeRect(d->user, dx + 3.0f * sc, fy, treeW - 6.0f * sc, fRowH - 2.0f * sc, kUeBlueHi, 1.2f, 2.5f * sc);
                }
            } else if (hov) {
                d->fillRect(d->user, dx + 3.0f * sc, fy, treeW - 6.0f * sc, fRowH - 2.0f * sc, kUeRaised, 2.5f * sc);
            }
            d->fillRect(d->user, dx + 7.0f * sc, fy + 5.0f * sc, 3.0f * sc, fRowH - 12.0f * sc, kFolderCols[f], 1.5f);
            d->drawText(d->user, dx + 14.0f * sc, fy + 4.5f * sc, 9.2f * sc, isAct ? kUeText : withA(kUeText, 0.82f), kFolderNames[f]);
            drawTextRight(d, dx + treeW - 7.0f * sc, fy + 5.0f * sc, 8.0f * sc, isAct ? kUeBlueHi : kUeMuted, kFolderTags[f]);
            if (clicked && hov) {
                g_drawerTab = kFolderIds[f];
                if (g_drawerTab < 5) s.scenePlaceKindIdx = g_drawerTab;
                g_drawerScroll = 0.0f;
                g_zone = 1;
                g_drawerFocus = 2;
            }
        }
        d->popClip(d->user);

        // Right 3-Column Visual UE5 Asset / Scenario Tile Grid
        const float gridX = dx + treeW + 6.0f * sc;
        float gridY = dBodyY + 5.0f * sc;
        const float gridW = std::max(100.0f * sc, dw - treeW - 14.0f * sc);

        // ---- Water FX folder: scene "Water & Waves" strip (effects on the existing ocean, never new water) ----
        if (g_drawerTab == 8) {
            const float rowH = 19.0f * sc;
            const float tgW = 112.0f * sc, rsW = 50.0f * sc;
            tipIf(tipOk, mx, my, gridX, gridY, tgW, rowH, "Scene-only sea level & wave override; restored when the Studio closes or the scene is cleared");
            if (ueButton(d, gridX, gridY, tgW, rowH, sc, s.sceneWaterOn ? "Water & Waves: ON" : "Water & Waves: OFF", kUeWater, false,
                         s.sceneWaterOn, !ddOpen && hasPtr, mx, my, clicked, false)) {
                s.sceneWaterOn = !s.sceneWaterOn;
            }
            if (ueButton(d, gridX + gridW - rsW - 6.0f * sc, gridY, rsW, rowH, sc, "Reset", kUeOrange, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneWaterReset);
            }
            drawTextFit(d, gridX + tgW + 8.0f * sc, gridY + 5.0f * sc, gridW - tgW - rsW - 22.0f * sc, 8.2f * sc, kUeMuted,
                "Water EFFECTS only - real swimmable water can't be added or moved");
            gridY += rowH + 3.0f * sc;
            const float half = (gridW - 12.0f * sc) * 0.5f;
            const bool inGrid = !ddOpen && hasPtr;
            if (!std::isfinite(s.sceneWaterLevel)) s.sceneWaterLevel = 0.0f;
            if (!std::isfinite(s.sceneWaveLevel))  s.sceneWaveLevel = -1.0f;
            ueAxisSlider(d, gridX, gridY, half, rowH, sc, "Lv", kUeWater, &s.sceneWaterLevel, -20.0f, 30.0f, 0.5f, 2.5f, "%+.1fm",
                         false, inGrid, mx, my, clicked, inGrid, false, false, navFast);
            ueAxisSlider(d, gridX + half + 6.0f * sc, gridY, half, rowH, sc, "Wv", kUeBlueHi, &s.sceneWaveLevel, -1.0f, 12.0f, 1.0f, 3.0f,
                         s.sceneWaveLevel < -0.5f ? "Auto" : "%.0f", false, inGrid, mx, my, clicked, inGrid, false, false, navFast);
            s.sceneWaterLevel = std::clamp(s.sceneWaterLevel, -20.0f, 30.0f);
            s.sceneWaveLevel  = std::clamp(std::round(s.sceneWaveLevel), -1.0f, 12.0f);
            tipIf(tipOk, mx, my, gridX, gridY, half, rowH, "Sea level offset (m) on top of the World menu setting - turn Water & Waves ON to apply");
            tipIf(tipOk, mx, my, gridX + half + 6.0f * sc, gridY, half, rowH, "Ocean wave strength 0-12 (Beaufort); Auto keeps the World / weather waves");
            gridY += rowH + 4.0f * sc;
        }

        // ---- Filter box for the tile list (click, type; Enter / Esc to finish) ----
        {
            const float fbH = 17.0f * sc, clrW = 22.0f * sc;
            const float fbW = gridW - clrW - 9.0f * sc;
            const bool foc = g_scenSearchFocused && g_searchTarget == 2;
            const bool fbHov = !ddOpen && hasPtr && hitRect(mx, my, gridX, gridY, fbW, fbH);
            d->fillRect(d->user, gridX, gridY, fbW, fbH, foc ? kUeRaised : kUeInput, 2.5f * sc);
            d->strokeRect(d->user, gridX, gridY, fbW, fbH, foc ? kUeBlueHi : (fbHov ? withA(kUeBlue, 0.70f) : kUeBorder), foc ? 1.4f : 1.0f, 2.5f * sc);
            char fl[72];
            if (g_drawerFilter[0]) std::snprintf(fl, sizeof(fl), "Filter: %s%s", g_drawerFilter, foc ? "_" : "");
            else std::snprintf(fl, sizeof(fl), "%s", foc ? "Type to filter this folder..." : "Click to filter this folder...");
            drawTextFit(d, gridX + 5.0f * sc, gridY + (fbH - 8.6f * sc) * 0.5f, fbW - 8.0f * sc, 8.4f * sc, (g_drawerFilter[0] || foc) ? kUeText : kUeMuted, fl);
            if (clicked) {
                if (fbHov) {
                    g_scenSearchFocused = true;
                    g_searchTarget = 2;
                    std::memset(g_prevSearchKeys, 0, sizeof(g_prevSearchKeys));
                } else if (foc && !hitRect(mx, my, gridX + fbW + 3.0f * sc, gridY, clrW, fbH)) {
                    g_scenSearchFocused = false;
                }
            }
            if (ueButton(d, gridX + fbW + 3.0f * sc, gridY, clrW, fbH, sc, "X", kUeRed, false, g_drawerFilter[0] != '\0', !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_drawerFilter[0] = '\0';
                if (foc) g_scenSearchFocused = false;
            }
            gridY += fbH + 4.0f * sc;
        }

        const float gridH = std::max(30.0f * sc, (dBodyY + dBodyH - 5.0f * sc) - gridY);
        const int   cols  = (gridW > 420.0f * sc) ? 3 : 2;
        const float gap   = 5.0f * sc;
        const float tileW = (gridW - (float)(cols - 1) * gap - 6.0f * sc) / (float)cols;
        const float tileH = (g_drawerTab == 5) ? (38.0f * sc) : (32.0f * sc);

        int itemCount = 0;
        int* idxPtr = nullptr;
        if (g_drawerTab == 5)      { itemCount = (int)features::scene_creator::scenarioLabels().size(); idxPtr = &s.sceneScenarioIdx; }
        else if (g_drawerTab == 6) { itemCount = (int)features::meta_tuning::g_objLabels.size();        idxPtr = &s.metaObjIdx; }
        else if (g_drawerTab == 7) { itemCount = (int)features::meta_tuning::g_interiorLabels.size();   idxPtr = &s.metaInteriorIdx; }
        else if (g_drawerTab == 0) { itemCount = (int)features::spawner::g_vehLabels.size();            idxPtr = &s.spawnerVehIdx; }
        else if (g_drawerTab == 1) { itemCount = (int)features::spawner::g_npcLabels.size();            idxPtr = &s.spawnerNpcIdx; }
        else if (g_drawerTab == 2) { itemCount = (int)features::spawner::g_animalLabels.size();         idxPtr = &s.spawnerAnimalIdx; }
        else if (g_drawerTab == 3) { itemCount = (int)features::spawner::g_propLabels.size();           idxPtr = &s.spawnerPropIdx; }
        else if (g_drawerTab == 8) { itemCount = features::scene_creator::waterKitCount();             idxPtr = &s.sceneWaterKitIdx; }
        else if (s.sceneFxTypeIdx == 1) { itemCount = features::scene_creator::fxPresetCount(1); idxPtr = &s.sceneLightPresetIdx; }
        else if (s.sceneFxTypeIdx == 2) { itemCount = features::scene_creator::fxPresetCount(2); idxPtr = &s.sceneFogPresetIdx; }
        else if (s.sceneFxTypeIdx == 3) { itemCount = (int)features::meta_tuning::g_timecycleLabels.size(); idxPtr = &s.scenePpTcIdx; }
        else                       { itemCount = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0])); idxPtr = &s.ptfxOneShotIdx; }
        const int fxTileType = (g_drawerTab == 4) ? std::clamp(s.sceneFxTypeIdx, 0, 3) : 0;

        // Bounds-checked tile label (lists can be refilled by loaders; never index past the end)
        auto tileLabel = [&](int i) -> const char* {
            auto vs = [i](const std::vector<std::string>& v) -> const char* { return (i >= 0 && i < (int)v.size()) ? v[i].c_str() : ""; };
            if (g_drawerTab == 5) { const auto& v = features::scene_creator::scenarioLabels(); return (i >= 0 && i < (int)v.size() && v[i]) ? v[i] : ""; }
            if (g_drawerTab == 6) return vs(features::meta_tuning::g_objLabels);
            if (g_drawerTab == 7) return vs(features::meta_tuning::g_interiorLabels);
            if (g_drawerTab == 0) return vs(features::spawner::g_vehLabels);
            if (g_drawerTab == 1) return vs(features::spawner::g_npcLabels);
            if (g_drawerTab == 2) return vs(features::spawner::g_animalLabels);
            if (g_drawerTab == 3) return vs(features::spawner::g_propLabels);
            if (g_drawerTab == 8) return features::scene_creator::waterKitLabel(i);
            if (fxTileType == 1 || fxTileType == 2) return features::scene_creator::fxPresetLabel(fxTileType, i);
            if (fxTileType == 3) return vs(features::meta_tuning::g_timecycleLabels);
            constexpr int kOs = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
            return (i >= 0 && i < kOs) ? data::kPtfxOneShots[i].label : "";
        };

        // Filtered position list, rebuilt only when the folder, the list size or the filter text changes
        const bool filtering = (g_drawerFilter[0] != '\0');
        if (filtering && (g_drawerFilterTab != g_drawerTab || g_drawerFilterCount != itemCount || g_drawerFilterFx != fxTileType ||
                          std::strcmp(g_drawerFilterSeen, g_drawerFilter) != 0)) {
            g_drawerFilterTab = g_drawerTab; g_drawerFilterCount = itemCount; g_drawerFilterFx = fxTileType;
            std::snprintf(g_drawerFilterSeen, sizeof(g_drawerFilterSeen), "%s", g_drawerFilter);
            g_drawerFiltered.clear();
            g_drawerFiltered.reserve(256);
            std::string tmp;
            for (int i = 0; i < itemCount; ++i) {
                tmp.assign(tileLabel(i));
                if (ddContainsCI(tmp, g_drawerFilter)) g_drawerFiltered.push_back(i);
            }
        }
        const int nPos = filtering ? (int)g_drawerFiltered.size() : itemCount;
        auto posReal = [&](int p) -> int {
            if (p < 0 || p >= nPos) return -1;
            return filtering ? g_drawerFiltered[p] : p;
        };

        if (itemCount > 0 && idxPtr && nPos > 0) {
            *idxPtr = std::clamp(*idxPtr, 0, itemCount - 1);
            if (g_drawerTab < 5) s.scenePlaceKindIdx = g_drawerTab;
            int curPos = *idxPtr;
            if (filtering) {
                curPos = -1;
                for (int p = 0; p < nPos; ++p) if (g_drawerFiltered[p] == *idxPtr) { curPos = p; break; }
            }

            if (zDraw && g_drawerFocus == 2) {
                const int cp = std::max(0, curPos);
                int np = cp;
                int step = navFast ? (cols * 3) : 1;
                if (navRight) np = (cp + step) % nPos;
                if (navLeft) {
                    if (cp == 0 && !navFast) g_drawerFocus = 0;
                    else np = (cp - step + nPos * 8) % nPos;
                }
                if (navDown) np = std::min(nPos - 1, cp + cols);
                if (navUp) {
                    if (cp < cols) g_drawerFocus = (g_drawerTab < 4 || g_drawerTab == 5) ? 1 : 0;
                    else np = cp - cols;
                }
                if (np != cp || (curPos < 0 && (navRight || navDown))) {
                    const int rr = posReal(np);
                    if (rr >= 0) { *idxPtr = rr; curPos = np; }
                }
                if (navAccept && curPos >= 0) {
                    if (g_drawerTab == 5) g_pendingActions.push_back(ActionId::SceneLoadBuiltInScenario);
                    else if (g_drawerTab == 6) g_pendingActions.push_back(ActionId::SceneSpawnShadesObject);
                    else if (g_drawerTab == 7) g_pendingActions.push_back(ActionId::SceneJumpInteriorMlo);
                    else if (g_drawerTab == 8) g_pendingActions.push_back(ActionId::SceneWaterPlace);
                    else g_pendingActions.push_back(ActionId::SceneQuickPlace);
                }
            }

            const int totalRows = (nPos + cols - 1) / cols;
            const float totalH = totalRows * (tileH + gap);
            const float maxSc = std::max(0.0f, totalH - gridH);
            if (!ddOpen && hasPtr && in->mouseWheel != 0.0f && hitRect(mx, my, gridX, gridY, gridW, gridH)) {
                g_drawerScroll -= in->mouseWheel * 44.0f * sc;
            }
            if (zDraw && g_drawerFocus == 2 && curPos >= 0 && (navUp || navDown || navLeft || navRight)) {
                float sy = (float)(curPos / cols) * (tileH + gap);
                if (sy < g_drawerScroll) g_drawerScroll = sy;
                else if (sy + tileH > g_drawerScroll + gridH) g_drawerScroll = sy + tileH - gridH;
            }
            g_drawerScroll = std::clamp(g_drawerScroll, 0.0f, maxSc);

            d->pushClip(d->user, gridX, gridY, gridW - 5.0f * sc, gridH);
            const int firstRow = std::max(0, (int)std::floor(g_drawerScroll / (tileH + gap)) - 1);
            const int visRows  = (int)std::ceil(gridH / (tileH + gap)) + 3;
            const int firstP   = firstRow * cols;
            const int lastP    = std::min(nPos - 1, (firstRow + visRows) * cols - 1);

            for (int p = firstP; p <= lastP; ++p) {
                const int i = posReal(p);
                if (i < 0) continue;
                int r = p / cols, c = p % cols;
                float tx = gridX + c * (tileW + gap);
                float ty = gridY + r * (tileH + gap) - g_drawerScroll;
                if (ty + tileH < gridY - 2.0f || ty > gridY + gridH + 2.0f) continue;

                bool isSel = (*idxPtr == i);
                bool hov = !ddOpen && hasPtr && hitRect(mx, my, tx, std::max(gridY, ty), tileW, std::min(gridY + gridH, ty + tileH) - std::max(gridY, ty));
                NodColor barCol = (g_drawerTab == 5) ? kScenarioColors[i % 12]
                                : (g_drawerTab == 6) ? kUeGreenHi
                                : (g_drawerTab == 7) ? kUeBlueHi
                                : (g_drawerTab == 8) ? kUeWater
                                                     : kindColor(g_drawerTab);

                d->fillRect(d->user, tx, ty, tileW, tileH, isSel ? rgba(0.11f, 0.21f, 0.33f, 0.96f) : (hov ? kUeRaisedHi : kUeRaised), 3.0f * sc);
                d->fillRect(d->user, tx, ty, tileW, 2.5f * sc, barCol, 1.5f);
                d->strokeRect(d->user, tx, ty, tileW, tileH, isSel ? kUeBlueHi : (hov ? withA(kUeBlue, 0.70f) : kUeBorder), isSel ? 1.3f : 1.0f, 3.0f * sc);

                const char* lbl = tileLabel(i);

                drawTextFit(d, tx + 6.0f * sc, ty + 6.0f * sc, tileW - 46.0f * sc, 9.2f * sc, kUeText, lbl);
                if (g_drawerTab == 8) {
                    drawTextFit(d, tx + 6.0f * sc, ty + 18.5f * sc, tileW - 46.0f * sc, 7.8f * sc,
                        features::scene_creator::waterKitIsEmitter(i) ? kUeWater : kUeMuted, features::scene_creator::waterKitSubLabel(i));
                } else if (g_drawerTab == 5) {
                    drawTextFit(d, tx + 6.0f * sc, ty + 21.0f * sc, tileW - 46.0f * sc, 8.0f * sc, kUeMuted, kScenarioMeta[i % 12]);
                } else if (g_drawerTab == 6) {
                    drawTextFit(d, tx + 6.0f * sc, ty + 18.5f * sc, tileW - 46.0f * sc, 7.8f * sc, kUeMuted, "ShadesData BBox Prop");
                } else if (g_drawerTab == 7) {
                    drawTextFit(d, tx + 6.0f * sc, ty + 18.5f * sc, tileW - 46.0f * sc, 7.8f * sc, kUeMuted, "MLO Interior (Click Warp)");
                } else if (fxTileType != 0) {
                    static const char* kFxSub[4] = { "", "Point Light (BETA)", "Fog Volume (BETA)", "Post-Process Zone (BETA)" };
                    drawTextFit(d, tx + 6.0f * sc, ty + 18.5f * sc, tileW - 46.0f * sc, 7.8f * sc, kUeMuted, kFxSub[fxTileType]);
                } else {
                    drawTextFit(d, tx + 6.0f * sc, ty + 18.5f * sc, tileW - 46.0f * sc, 7.8f * sc, kUeMuted, kindClassName(g_drawerTab));
                }

                // Action Pill on Selected Tile
                if (g_drawerTab == 5) {
                    float pw = 36.0f * sc, ph = 15.0f * sc;
                    d->fillRect(d->user, tx + tileW - pw - 4.0f * sc, ty + (tileH - ph) * 0.5f + 1.0f, pw, ph, withA(kUeGreen, isSel ? 0.55f : 0.30f), 2.5f);
                    drawTextCenter(d, tx + tileW - pw * 0.5f - 4.0f * sc, ty + (tileH - 8.5f * sc) * 0.5f + 1.0f, 7.8f * sc, kUeGreenHi, "STAGE");
                } else if (g_drawerTab == 7 && isSel) {
                    float pw = 36.0f * sc, ph = 15.0f * sc;
                    d->fillRect(d->user, tx + tileW - pw - 4.0f * sc, ty + (tileH - ph) * 0.5f + 1.0f, pw, ph, kUeBlueSel, 2.5f);
                    drawTextCenter(d, tx + tileW - pw * 0.5f - 4.0f * sc, ty + (tileH - 8.5f * sc) * 0.5f + 1.0f, 7.8f * sc, kUeText, "WARP");
                } else if (isSel) {
                    float pw = 24.0f * sc, ph = 15.0f * sc;
                    d->fillRect(d->user, tx + tileW - pw - 4.0f * sc, ty + (tileH - ph) * 0.5f + 1.0f, pw, ph, kUeBlueSel, 2.5f);
                    drawTextCenter(d, tx + tileW - pw * 0.5f - 4.0f * sc, ty + (tileH - 8.5f * sc) * 0.5f + 1.0f, 8.0f * sc, kUeText, "+X");
                }

                if (clicked && hov) {
                    bool wasSel = (*idxPtr == i);
                    *idxPtr = i;
                    g_zone = 1;
                    g_drawerFocus = 2;
                    if (g_drawerTab == 5) {
                        g_pendingActions.push_back(ActionId::SceneLoadBuiltInScenario);
                    } else if (g_drawerTab == 6 && wasSel) {
                        g_pendingActions.push_back(ActionId::SceneSpawnShadesObject);
                    } else if (g_drawerTab == 7 && wasSel) {
                        g_pendingActions.push_back(ActionId::SceneJumpInteriorMlo);
                    } else if (g_drawerTab == 8 && wasSel) {
                        g_pendingActions.push_back(ActionId::SceneWaterPlace);
                    } else if (wasSel) {
                        g_pendingActions.push_back(ActionId::SceneQuickPlace);
                    }
                }
                if (hov && tipOk) {
                    g_tipText = (g_drawerTab == 5) ? "Click to stage this scenario"
                              : (g_drawerTab == 7) ? "Click to pick, click again to warp inside"
                              : "Click to pick, click again (or press X) to place";
                    g_tipX = mx; g_tipY = std::min(ty + tileH, gridY + gridH);
                }
            }
            d->popClip(d->user);

            if (maxSc > 0.5f) {
                const float sbX = gridX + gridW - 4.0f * sc;
                const float thH = std::max(18.0f * sc, (gridH / totalH) * gridH);
                const float thY = gridY + (g_drawerScroll / maxSc) * (gridH - thH);
                d->fillRect(d->user, sbX, gridY, 3.5f * sc, gridH, kUeChrome, 2.0f);
                d->fillRect(d->user, sbX, thY, 3.5f * sc, thH, kUeBorder, 2.0f);
            }
        } else {
            // Empty state: say why there is nothing to show and what to do about it
            const char* l1 = (itemCount > 0 && filtering) ? "No items match the filter"
                           : (g_drawerTab == 6 || g_drawerTab == 7 || fxTileType == 3) ? "This list is still loading..."
                           : "Nothing in this folder yet";
            const char* l2 = (itemCount > 0 && filtering) ? "Press X next to the filter box to clear it"
                           : (g_drawerTab == 6 || g_drawerTab == 7 || fxTileType == 3) ? "ShadesData loads in the background - give it a few seconds"
                           : "Pick another category or folder on the left";
            drawTextCenter(d, gridX + gridW * 0.5f, gridY + gridH * 0.32f, 9.6f * sc, kUeText, l1);
            drawTextCenter(d, gridX + gridW * 0.5f, gridY + gridH * 0.32f + 15.0f * sc, 8.6f * sc, kUeMuted, l2);
        }
    }

    // ========================================================================
    // 5. RIGHT DOCK — UE5 WORLD OUTLINER (TOP 38%) + UE5 DETAILS INSPECTOR (BOTTOM 62%)
    // ========================================================================
    {
        const float rx = vpW, ry = bodyY, rw = rightW, rh = bodyH;
        const float outH = std::max(145.0f * sc, rh * 0.38f);
        const float detY = ry + outH;
        const float detH = std::max(160.0f * sc, rh - outH);
        const float tabH = 23.0f * sc;

        // Vertical dock splitter line
        d->drawLine(d->user, rx, ry, rx, ry + rh, 1.5f, kUeSeam);

        // ---- ZONE 2: UE5 OUTLINER ----
        d->fillRect(d->user, rx + 1.0f, ry, rw - 1.0f, outH, kUePanel, 0.0f);
        if (zOut) d->strokeRect(d->user, rx + 1.0f, ry + 1.0f, rw - 2.0f, outH - 2.0f, kUeBlue, 1.2f, 0.0f);

        // Tab Well + Active "Outliner" Tab
        d->fillRect(d->user, rx + 1.0f, ry, rw - 1.0f, tabH, kUeChrome, 0.0f);
        const float oTabW = 72.0f * sc;
        d->fillRect(d->user, rx + 1.0f, ry, oTabW, tabH, kUePanel, 0.0f);
        d->fillRect(d->user, rx + 1.0f, ry, oTabW, 2.0f * sc, zOut ? kUeBlueHi : kUeBlue, 0.0f);
        drawTextCenter(d, rx + 1.0f + oTabW * 0.5f, ry + 6.0f * sc, 9.5f * sc, kUeText, "Outliner");

        // Quick 5-Button Actor Strip in Outliner Header: Pick | Focus | Dup | Ground | Del
        const float qx0 = rx + oTabW + 6.0f * sc;
        const float qAvail = rw - oTabW - 12.0f * sc;
        const float qbW = (qAvail - 4.0f * 2.5f * sc) / 5.0f;
        const float qbY = ry + 3.0f * sc, qbH = tabH - 6.0f * sc;
        if (ueButton(d, qx0 + 0 * (qbW + 2.5f * sc), qbY, qbW, qbH, sc, "Pick",   kUeBlue,   false, false, !ddOpen && hasPtr, mx, my, clicked, false)) g_pendingActions.push_back(ActionId::SceneSelectAimed);
        if (ueButton(d, qx0 + 1 * (qbW + 2.5f * sc), qbY, qbW, qbH, sc, "Focus",  kUeViolet, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) g_pendingActions.push_back(ActionId::SceneTpToSelected);
        if (ueButton(d, qx0 + 2 * (qbW + 2.5f * sc), qbY, qbW, qbH, sc, "Dup",    kUeGreen,  false, false, !ddOpen && hasPtr, mx, my, clicked, false)) g_pendingActions.push_back(ActionId::SceneCloneSelected);
        if (ueButton(d, qx0 + 3 * (qbW + 2.5f * sc), qbY, qbW, qbH, sc, "Ground", kUeOrange, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) g_pendingActions.push_back(ActionId::SceneSnapSelectedGround);
        if (ueButton(d, qx0 + 4 * (qbW + 2.5f * sc), qbY, qbW, qbH, sc, "Del",    kUeRed,    false, false, !ddOpen && hasPtr, mx, my, clicked, false)) queueUiAction(ActionId::SceneDeleteSelected);
        {
            static const char* kQTips[5] = {
                "Adopt the NPC or car you are aiming at into the scene",
                "Fly the camera to the selected item",
                "Duplicate the selected item (Ctrl+D)",
                "Drop the selected item onto the ground",
                "Delete the selected item (asks to confirm)"
            };
            for (int q = 0; q < 5; ++q) tipIf(tipOk, mx, my, qx0 + q * (qbW + 2.5f * sc), qbY, qbW, qbH, kQTips[q]);
        }

        // Experimental Blueprint Mode Bar (shown when BP Mode ON or a Blueprint Head is active!)
        const bool showBpBar = s.sceneBlueprintMode || (hud.sceneActiveBpRootUid > 0);
        const float bpBarY = ry + tabH;
        const float bpBarH = showBpBar ? (21.0f * sc) : 0.0f;
        if (showBpBar) {
            d->fillRect(d->user, rx + 1.0f, bpBarY, rw - 1.0f, bpBarH, rgba(0.135f, 0.110f, 0.185f, 0.96f), 0.0f);
            d->drawLine(d->user, rx + 1.0f, bpBarY + bpBarH - 1.0f, rx + rw, bpBarY + bpBarH - 1.0f, 1.0f, withA(kUeViolet, 0.55f));
            const float bby = bpBarY + 2.5f * sc, bbh = bpBarH - 5.0f * sc;
            float bx = rx + 6.0f * sc;
            char bpHeadTxt[44];
            std::snprintf(bpHeadTxt, sizeof(bpHeadTxt), "BP:%s", hud.sceneActiveBpRootUid > 0 ? hud.sceneActiveBpLabel : "None");
            float lblW = std::max(46.0f * sc, rw - 196.0f * sc);
            drawTextFit(d, bx, bpBarY + 5.5f * sc, lblW, 8.2f * sc, kUeViolet, bpHeadTxt);
            float btnX = rx + rw - 186.0f * sc;
            if (ueButton(d, btnX, bby, 44.0f * sc, bbh, sc, "Head", kUeViolet, false, hud.sceneSelIsBpRoot, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneSetBlueprintRoot);
            }
            btnX += 46.0f * sc;
            if (ueButton(d, btnX, bby, 46.0f * sc, bbh, sc, "+Attach", kUeBlue, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneAttachToBlueprintRoot);
            }
            btnX += 48.0f * sc;
            if (ueButton(d, btnX, bby, 42.0f * sc, bbh, sc, "DupBP", kUeGreen, false, false, !ddOpen && hasPtr, mx, my, clicked, false)) {
                g_pendingActions.push_back(ActionId::SceneCloneBlueprint);
            }
            btnX += 44.0f * sc;
            if (ueButton(d, btnX, bby, 44.0f * sc, bbh, sc, s.sceneBpAutoAttachPlace ? "Auto:ON" : "Auto", kUeOrange, false, s.sceneBpAutoAttachPlace, !ddOpen && hasPtr, mx, my, clicked, false)) {
                s.sceneBpAutoAttachPlace = !s.sceneBpAutoAttachPlace;
            }
        }

        // UE5 Outliner Column Header (also acts as "Drop here to Detach" target during Blueprint Drag!)
        const float colY = bpBarY + bpBarH;
        const float colH = 18.0f * sc;
        const bool hovDetachHdr = g_outDragging && hasPtr && hitRect(mx, my, rx + 1.0f, colY, rw - 2.0f, colH);
        if (hovDetachHdr) {
            g_outDropDstUid = 0;
            std::snprintf(g_outDropDstLbl, sizeof(g_outDropDstLbl), "World Root (Detach)");
        }
        d->fillRect(d->user, rx + 1.0f, colY, rw - 1.0f, colH, hovDetachHdr ? withA(kUeOrange, 0.35f) : kUePanelLo, 0.0f);
        d->drawLine(d->user, rx + 1.0f, colY + colH - 1.0f, rx + rw, colY + colH - 1.0f, 1.0f, hovDetachHdr ? kUeOrange : kUeSeam);
        d->drawText(d->user, rx + 10.0f * sc, colY + 4.0f * sc, 8.5f * sc, hovDetachHdr ? kUeText : kUeMuted,
            g_outDragging ? "Drop Here to Detach to World Root" : "Item Label (Drag onto row = Attach)");
        if (!g_outDragging) {
            drawTextRight(d, rx + rw - 54.0f * sc, colY + 4.0f * sc, 8.5f * sc, kUeMuted, "Type");
            drawTextRight(d, rx + rw - 10.0f * sc, colY + 4.0f * sc, 8.5f * sc, kUeMuted, "State");
        }

        const float footH = 18.0f * sc;
        const float listY = colY + colH;
        const float listH = std::max(36.0f * sc, outH - tabH - bpBarH - colH - footH);
        const float rowH  = 21.0f * sc;
        const int   nOut  = (int)hud.sceneOutliner.size();

        // Map real selection index -> visual row index (since Blueprint children are grouped under their parent!)
        int visSelRow = 0;
        if (nOut > 0) {
            s.sceneSelectedIdx = std::clamp(s.sceneSelectedIdx, 0, nOut - 1);
            for (int r = 0; r < nOut; ++r) {
                if (hud.sceneOutliner[r].realItemIdx == s.sceneSelectedIdx) { visSelRow = r; break; }
            }
            if (zOut) {
                if (navDown) {
                    visSelRow = (visSelRow + 1) % nOut;
                    s.sceneSelectedIdx = std::clamp(hud.sceneOutliner[visSelRow].realItemIdx, 0, nOut - 1);
                }
                if (navUp) {
                    visSelRow = (visSelRow - 1 + nOut) % nOut;
                    s.sceneSelectedIdx = std::clamp(hud.sceneOutliner[visSelRow].realItemIdx, 0, nOut - 1);
                }
                if (navAccept) g_zone = 3; // A jumps directly into Details Inspector!
            }
            const float maxSc = std::max(0.0f, nOut * rowH - listH);
            if (!ddOpen && hasPtr && in->mouseWheel != 0.0f && hitRect(mx, my, rx, listY, rw, listH)) {
                g_outlinerScroll -= in->mouseWheel * 36.0f * sc;
            }
            if (zOut && (navUp || navDown)) {
                float sy = visSelRow * rowH;
                if (sy < g_outlinerScroll) g_outlinerScroll = sy;
                else if (sy + rowH > g_outlinerScroll + listH) g_outlinerScroll = sy + rowH - listH;
            }
            g_outlinerScroll = std::clamp(g_outlinerScroll, 0.0f, maxSc);
        }

        // Update Blueprint Outliner Drag-and-Drop state machine
        if (g_outDragArmed && !ddOpen && hasPtr && in->mouseDown) {
            float dx = mx - g_outDragStartX, dy = my - g_outDragStartY;
            if (!g_outDragging && (dx * dx + dy * dy) > (6.0f * sc) * (6.0f * sc)) {
                g_outDragging = true;
            }
        }
        if (!hovDetachHdr) {
            g_outDropDstUid = -1;
            g_outDropDstLbl[0] = '\0';
        }

        d->pushClip(d->user, rx + 1.0f, listY, rw - 2.0f, listH);
        if (nOut == 0) {
            drawTextCenter(d, rx + rw * 0.5f, listY + listH * 0.36f, 9.5f * sc, kUeMuted, "World Outliner is empty");
            drawTextCenter(d, rx + rw * 0.5f, listY + listH * 0.54f, 8.8f * sc, kUeBlueHi, "Place from Content Drawer or press Pick");
        } else {
            for (int i = 0; i < nOut; ++i) {
                float iy = listY + i * rowH - g_outlinerScroll;
                if (iy + rowH < listY || iy > listY + listH) continue;
                const auto& row = hud.sceneOutliner[i];
                const NodColor kc = kindColor(row.kind);
                const bool sel = (s.sceneSelectedIdx == row.realItemIdx);
                const bool hov = !ddOpen && hasPtr && hitRect(mx, my, rx + 1.0f, std::max(listY, iy), rw - 2.0f, rowH);
                const bool isDragSrc = g_outDragging && (row.uid == g_outDragSrcUid);
                const bool isDropTarget = g_outDragging && hov && (row.uid != g_outDragSrcUid) && (row.kind != 4);
                if (isDropTarget) {
                    g_outDropDstUid = row.uid;
                    std::snprintf(g_outDropDstLbl, sizeof(g_outDropDstLbl), "%s", row.label);
                }

                NodColor bg = isDropTarget ? withA(kUeViolet, 0.42f)
                            : isDragSrc    ? withA(kUeBlue, 0.28f)
                            : sel          ? kUeBlueSel
                            : hov          ? kUeRaised
                                           : ((i % 2 == 0) ? kUePanel : kUePanelAlt);
                d->fillRect(d->user, rx + 1.0f, iy, rw - 2.0f, rowH, bg, 0.0f);
                if (isDropTarget) {
                    d->strokeRect(d->user, rx + 2.0f, iy + 1.0f, rw - 4.0f, rowH - 2.0f, kUeViolet, 1.6f, 2.0f);
                } else if (row.isBpRoot && row.uid == hud.sceneActiveBpRootUid) {
                    d->strokeRect(d->user, rx + 2.0f, iy + 1.0f, rw - 4.0f, rowH - 2.0f, withA(kUeViolet, 0.72f), 1.0f, 1.5f);
                }

                // Colored Actor Class Indicator Pip + UE5 Tree Connector for attached Blueprint children!
                const float indent = (row.parentUid > 0) ? (14.0f * sc) : 0.0f;
                if (row.parentUid > 0) {
                    d->drawLine(d->user, rx + 10.0f * sc, iy, rx + 10.0f * sc, iy + rowH * 0.55f, 1.2f, withA(kUeViolet, 0.75f));
                    d->drawLine(d->user, rx + 10.0f * sc, iy + rowH * 0.55f, rx + 18.0f * sc, iy + rowH * 0.55f, 1.2f, withA(kUeViolet, 0.75f));
                }
                d->fillRect(d->user, rx + 8.0f * sc + indent, iy + 5.5f * sc, 3.0f * sc, rowH - 11.0f * sc,
                    sel ? kUeText : (row.isBpRoot ? kUeViolet : (row.parentUid > 0 ? kUeBlueHi : kc)), 1.5f);

                char dispLbl[72];
                if (row.isBpRoot && row.bpChildCount > 0) {
                    std::snprintf(dispLbl, sizeof(dispLbl), "[BP:%d] %s", row.bpChildCount, row.label);
                } else if (row.isBpRoot) {
                    std::snprintf(dispLbl, sizeof(dispLbl), "[BP] %s", row.label);
                } else if (row.parentUid > 0 && row.attachBoneIdx > 0 && row.attachBoneIdx < 7) {
                    std::snprintf(dispLbl, sizeof(dispLbl), "[%s] %s", kBpBoneShort[row.attachBoneIdx], row.label);
                } else {
                    std::snprintf(dispLbl, sizeof(dispLbl), "%s", row.label);
                }
                drawTextFit(d, rx + 15.0f * sc + indent, iy + 4.5f * sc, rw - 112.0f * sc - indent, 9.1f * sc,
                    sel ? kUeText : (row.isBpRoot ? kUeViolet : withA(kUeText, 0.88f)), dispLbl);

                drawTextRight(d, rx + rw - 54.0f * sc, iy + 5.0f * sc, 8.3f * sc, sel ? withA(kUeText, 0.90f) : kc, kindTag(row.kind));

                char stBuf[24];
                if (row.pending) std::snprintf(stBuf, sizeof(stBuf), "load..");
                else std::snprintf(stBuf, sizeof(stBuf), "%s %.0fm", row.frozen ? "FRZ" : "LIV", row.dist);
                drawTextRight(d, rx + rw - 8.0f * sc, iy + 5.0f * sc, 8.2f * sc, sel ? kUeText : (row.pending ? kUeOrange : kUeMuted), stBuf);

                if (clicked && hov) {
                    s.sceneSelectedIdx = std::clamp(row.realItemIdx, 0, nOut - 1);
                    g_zone = 2;
                    if (row.kind != 4 && !row.pending) {
                        g_outDragArmed = true;
                        g_outDragging  = false;
                        g_outDragSrcUid = row.uid;
                        std::snprintf(g_outDragSrcLbl, sizeof(g_outDragSrcLbl), "%s", row.label);
                        g_outDragStartX = mx;
                        g_outDragStartY = my;
                    }
                }
            }
        }
        d->popClip(d->user);

        // Complete Outliner Drag-and-Drop Attach / Detach on mouse release!
        if ((g_outDragArmed || g_outDragging) && (!in->mouseDown || ddOpen)) {
            if (g_outDragging && !ddOpen && g_outDragSrcUid > 0 && g_outDropDstUid >= 0) {
                s.sceneBpDragSrcUid = g_outDragSrcUid;
                s.sceneBpDragDstUid = g_outDropDstUid;
                s.sceneBpDragPending = true;
            }
            g_outDragArmed  = false;
            g_outDragging   = false;
            g_outDragSrcUid = 0;
            g_outDropDstUid = -1;
        }

        // Outliner Status Footer
        const float oFootY = ry + outH - footH;
        d->fillRect(d->user, rx + 1.0f, oFootY, rw - 1.0f, footH, kUeChrome, 0.0f);
        d->drawLine(d->user, rx + 1.0f, oFootY, rx + rw, oFootY, 1.0f, kUeSeam);
        char fLeft[48], fRight[48];
        std::snprintf(fLeft, sizeof(fLeft), "%d actors (%d sel)", nOut, nOut > 0 ? 1 : 0);
        std::snprintf(fRight, sizeof(fRight), "V:%d A:%d P:%d FX:%d", hud.sceneVehCount, hud.sceneActorCount, hud.scenePropCount, hud.sceneFxCount);
        d->drawText(d->user, rx + 8.0f * sc, oFootY + 4.0f * sc, 8.3f * sc, kUeMuted, fLeft);
        drawTextRight(d, rx + rw - 8.0f * sc, oFootY + 4.0f * sc, 8.3f * sc, kUeBlueHi, fRight);

        // ---- ZONE 3: UE5 DETAILS INSPECTOR ----
        d->fillRect(d->user, rx + 1.0f, detY, rw - 1.0f, detH, kUePanel, 0.0f);
        d->drawLine(d->user, rx + 1.0f, detY, rx + rw, detY, 2.0f, kUeSeam);
        if (zDet) d->strokeRect(d->user, rx + 1.0f, detY + 1.0f, rw - 2.0f, detH - 2.0f, kUeBlue, 1.2f, 0.0f);

        // Details Tab Strip
        d->fillRect(d->user, rx + 1.0f, detY + 1.0f, rw - 1.0f, tabH, kUeChrome, 0.0f);
        const float dTabW = 68.0f * sc;
        d->fillRect(d->user, rx + 1.0f, detY + 1.0f, dTabW, tabH, kUePanel, 0.0f);
        d->fillRect(d->user, rx + 1.0f, detY + 1.0f, dTabW, 2.0f * sc, zDet ? kUeBlueHi : kUeBlue, 0.0f);
        drawTextCenter(d, rx + 1.0f + dTabW * 0.5f, detY + 7.0f * sc, 9.5f * sc, kUeText, "Details");

        const int selKind = hud.sceneSelKind;
        drawTextRight(d, rx + rw - 8.0f * sc, detY + 7.0f * sc, 8.5f * sc, selKind >= 0 ? kindColor(selKind) : kUeMuted,
            selKind >= 0 ? kindClassName(selKind) : "No Selection");

        // Asset picture card (left of the Details panel): the selected scene item, else the asset-deck pick
        if (s.sceneShowPreview) {
            namespace PV = shades::ui::preview;
            PV::ensureLoading();
            auto kindChar = [](int k) -> char { return k == 0 ? 'V' : (k == 1 || k == 2) ? 'P' : '\0'; };
            char pk = '\0'; uint32_t ph = 0; const char* title = nullptr;
            if (selKind >= 0 && kindChar(selKind) && PV::has(kindChar(selKind), hud.sceneSelHash)) {
                pk = kindChar(selKind); ph = hud.sceneSelHash; title = "Selected";
            } else if (g_drawerOpen && hud.sceneDeckKind >= 0 && kindChar(hud.sceneDeckKind) && PV::has(kindChar(hud.sceneDeckKind), hud.sceneDeckHash)) {
                pk = kindChar(hud.sceneDeckKind); ph = hud.sceneDeckHash; title = hud.sceneDeckLabel[0] ? hud.sceneDeckLabel : "Asset deck";
            }
            if (pk) {
                const float cardW = 124.0f * sc, cardH = cardW + 16.0f * sc;
                const float cx = rx - cardW - 8.0f * sc, cy = detY;
                d->fillRect(d->user, cx, cy, cardW, cardH, rgba(0.10f, 0.11f, 0.13f, 0.92f), 4.0f * sc);
                d->strokeRect(d->user, cx, cy, cardW, cardH, kUeBorder, 1.0f, 4.0f * sc);
                drawTextFit(d, cx + 6.0f * sc, cy + 4.0f * sc, cardW - 12.0f * sc, 8.4f * sc, kUeMuted, title);
                PV::draw(d, cx + 6.0f * sc, cy + 16.0f * sc, cardW - 12.0f * sc, pk, ph, 1.0f);
            }
        }

        // Selected Actor Banner (Actor Name + Static/Movable + Invinc)
        const float banY = detY + tabH + 1.0f;
        const float banH = 26.0f * sc;
        d->fillRect(d->user, rx + 1.0f, banY, rw - 1.0f, banH, rgba(0.145f, 0.145f, 0.152f, 0.96f), 0.0f);
        d->drawLine(d->user, rx + 1.0f, banY + banH - 1.0f, rx + rw, banY + banH - 1.0f, 1.0f, kUeSeam);

        if (selKind < 0) {
            d->drawText(d->user, rx + 10.0f * sc, banY + 7.0f * sc, 9.2f * sc, kUeMuted, "Select an actor in the Outliner");
            drawTextCenter(d, rx + rw * 0.5f, detY + detH * 0.54f, 9.5f * sc, kUeMuted, "Select any placed actor or press Pick");
            drawTextCenter(d, rx + rw * 0.5f, detY + detH * 0.64f, 8.8f * sc, kUeBlueHi, "to edit UE5 Transform, AI & Voice.");
        } else {
            drawTextFit(d, rx + 8.0f * sc, banY + 6.5f * sc, rw - 118.0f * sc, 9.6f * sc, kUeText, hud.sceneSelSummary);

            // Mobility Pill (Static / Movable) + Invincible Pill (Row 6: Col 0 = Static, Col 1 = Inv)
            if (ueButton(d, rx + rw - 104.0f * sc, banY + 4.0f * sc, 54.0f * sc, banH - 8.0f * sc, sc,
                         s.sceneEditFrozen ? "Static" : "Movable", kUeBlue, zDet && g_detailsRow == 6 && (g_detailsCol % 2) == 0, s.sceneEditFrozen,
                         !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
                s.sceneEditFrozen = !s.sceneEditFrozen;
            }
            if (ueButton(d, rx + rw - 46.0f * sc, banY + 4.0f * sc, 40.0f * sc, banH - 8.0f * sc, sc,
                         "Inv", kUeGreen, zDet && g_detailsRow == 6 && (g_detailsCol % 2) == 1, s.sceneEditInvincible, !ddOpen && hasPtr, mx, my, clicked, navAccept)) {
                s.sceneEditInvincible = !s.sceneEditInvincible;
            }

            // Scrollable Details Property Viewport
            const float clipTop = banY + banH;
            const float clipH   = std::max(60.0f * sc, (detY + detH) - clipTop - 2.0f);

            // Rows:
            //  0..2: Location X/Y/Z | 3..5: Rotation Yaw/Pitch/Roll | 6: Mobility/Inv Banner Pills
            //  NPC (1|2): 7=Team(dd), 8=Role(dd), 9=WeaponKit(dd), 10=SpecificGun(dd)+Give, 11=Emote(dd), 12=Voice(dd), 13=Delivery(dd), 14=Apply/All/Emote, 15=Scan/Speak
            //  VEH (0):   7=Repair/Engine, 8=Siren/Flip, 9=SeatDriver
            //  FX  (4):   7=Effect(dd), 8=Scale bar, 9=Pulse bar, 10=Fire Cue
            static const int kFxRows[4] = { 11, 12, 10, 13 };   // pyro / light / fog / pp zone
            const int totalRows = (selKind == 1 || selKind == 2) ? 16 : (selKind == 0 ? 10
                                : (selKind == 4 ? kFxRows[std::clamp(s.sceneEditFxType, 0, 3)] : 7));
            if (g_detailsRow < 0 || g_detailsRow >= totalRows) { g_detailsRow = 0; g_detailsCol = 0; }
            if (zDet) {
                if (navDown) { g_detailsRow = (g_detailsRow + 1) % totalRows; g_detailsCol = 0; }
                if (navUp)   { g_detailsRow = (g_detailsRow - 1 + totalRows) % totalRows; g_detailsCol = 0; }
                // Multi-button rows use D-Pad Left/Right to pick which button in the row is active
                int colCount = 1;
                if (g_detailsRow == 6) colCount = 2;
                else if ((selKind == 1 || selKind == 2) && g_detailsRow == 14) colCount = 3;
                else if ((selKind == 1 || selKind == 2) && g_detailsRow == 15) colCount = 2;
                else if (selKind == 0 && (g_detailsRow == 7 || g_detailsRow == 8)) colCount = 2;
                g_detailsCol = std::clamp(g_detailsCol, 0, colCount - 1);
                if (colCount > 1) {
                    if (navRight) g_detailsCol = (g_detailsCol + 1) % colCount;
                    if (navLeft)  g_detailsCol = (g_detailsCol + colCount - 1) % colCount;
                }
            }

            const float stepH = 23.0f * sc;
            const float bpExtraH      = (hud.sceneSelParentUid > 0 || hud.sceneSelIsBpRoot) ? (30.0f * sc) : 0.0f;
            const float transformEstH = (selKind != 4) ? (356.0f * sc + bpExtraH) : (218.0f * sc);
            const float assetEstH     = (selKind != 4)
                                      ? (g_secAssetOpen ? (hud.sceneAssetScanned
                                          ? (selKind == 0 ? 450.0f * sc : selKind == 1 ? 380.0f * sc : selKind == 2 ? 270.0f * sc : 285.0f * sc)
                                          : 64.0f * sc) : 26.0f * sc)
                                      : 0.0f;
            const float contextEstH   = g_secContextOpen ? ((totalRows - 7) * stepH + ((selKind == 1 || selKind == 2) ? 318.0f * sc : 108.0f * sc)) : 26.0f * sc;
            // Real height measured at the end of last frame's layout (the estimate is only used for the first frame
            // after a selection change), so the scroll range always matches what is actually drawn.
            const float estContentH   = (g_detMeasuredH > 1.0f) ? g_detMeasuredH
                                      : ((g_secTransformOpen ? transformEstH : 26.0f * sc) + assetEstH + contextEstH);
            const float maxDetSc = std::max(0.0f, estContentH - clipH);
            if (!ddOpen && hasPtr && in->mouseWheel != 0.0f && hitRect(mx, my, rx, clipTop, rw, clipH)) {
                g_detailsScroll -= in->mouseWheel * 38.0f * sc;
            }
            if (zDet && (navUp || navDown)) {
                float approxY = (g_detailsRow <= 6) ? (26.0f * sc + g_detailsRow * stepH) : (210.0f * sc + (g_detailsRow - 7) * stepH);
                if (approxY < g_detailsScroll) g_detailsScroll = std::max(0.0f, approxY - 22.0f * sc);
                else if (approxY + stepH + 14.0f * sc > g_detailsScroll + clipH) g_detailsScroll = approxY + stepH + 14.0f * sc - clipH;
            }
            g_detailsScroll = std::clamp(g_detailsScroll, 0.0f, maxDetSc);

            const bool ptrInDet = !ddOpen && hasPtr && hitRect(mx, my, rx + 1.0f, clipTop, rw - 2.0f, clipH);
            const float ix = rx + 8.0f * sc;
            const float iw = rw - (maxDetSc > 0.5f ? 22.0f * sc : 16.0f * sc);
            float cy = clipTop - g_detailsScroll;

            d->pushClip(d->user, rx + 1.0f, clipTop, rw - 2.0f, clipH);

            // ---- Collapsible Category 1: v Transform ----
            {
                const float hdrH = 21.0f * sc;
                bool hov = ptrInDet && hitRect(mx, my, rx + 1.0f, cy, rw - 2.0f, hdrH);
                d->fillRect(d->user, rx + 1.0f, cy, rw - 2.0f, hdrH, hov ? kUeRaisedHi : kUeRaised, 0.0f);
                d->drawLine(d->user, rx + 1.0f, cy + hdrH - 1.0f, rx + rw, cy + hdrH - 1.0f, 1.0f, kUeSeam);
                d->drawText(d->user, ix, cy + 5.0f * sc, 9.2f * sc, kUeText, g_secTransformOpen ? "v  Transform" : ">  Transform");
                drawTextRight(d, ix + iw, cy + 5.5f * sc, 8.2f * sc, kUeMuted, "Relative Offset");
                if (clicked && hov) g_secTransformOpen = !g_secTransformOpen;
                cy += hdrH;
            }

            if (g_secTransformOpen) {
                const float pStep = kPosSnaps[g_posSnapIdx];
                const float rStep = kRotSnaps[g_rotSnapIdx];
                const char* posFmt = (pStep < 0.01f) ? "%+.3fm" : ((pStep < 0.1f) ? "%+.2fm" : "%+.1fm");
                const char* yawFmt = (rStep < 1.0f)  ? "%.2fd"  : "%.0f d";
                const char* rotFmt = (rStep < 1.0f)  ? "%+.2fd" : "%+.0f d";
                const float rowB  = 21.0f * sc;
                cy += 4.0f * sc;

                // Location sub-header + Snap Ground (Lower to Ground!) + Zero XYZ
                d->drawText(d->user, ix, cy + 2.0f * sc, 8.3f * sc, kUeMuted, hud.sceneSelBBoxInfo[0] ? hud.sceneSelBBoxInfo : "Location");
                if (ueButton(d, ix + iw - 54.0f * sc, cy, 54.0f * sc, 15.0f * sc, sc, "Zero XYZ", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(ActionId::SceneRecenterAnchor);
                }
                if (ueButton(d, ix + iw - 128.0f * sc, cy, 70.0f * sc, 15.0f * sc, sc, "Snap Ground", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(ActionId::SceneSnapBBoxGround);
                }
                cy += 18.0f * sc;

                // Blueprint Hierarchy & Attachment Strip
                drawTextFit(d, ix, cy + 2.0f * sc, iw - 146.0f * sc, 8.1f * sc, hud.sceneSelIsBpRoot ? kUeViolet : kUeBlueHi, hud.sceneSelParentLabel);
                if (ueButton(d, ix + iw - 142.0f * sc, cy, 46.0f * sc, 15.0f * sc, sc, hud.sceneSelIsBpRoot ? "BP Head" : "Set BP", kUeViolet, false, hud.sceneSelIsBpRoot, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(ActionId::SceneSetBlueprintRoot);
                }
                if (ueButton(d, ix + iw - 93.0f * sc, cy, 45.0f * sc, 15.0f * sc, sc, "Attach", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(hud.sceneActiveBpRootUid > 0 ? ActionId::SceneAttachToBlueprintRoot : ActionId::SceneAttachToSelectedPrev);
                }
                if (ueButton(d, ix + iw - 45.0f * sc, cy, 45.0f * sc, 15.0f * sc, sc, "Detach", kUeOrange, false, hud.sceneSelParentUid > 0, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(ActionId::SceneDetachParent);
                }
                cy += 18.0f * sc;

                // Contextual Blueprint Bone / Collision Row (for Attached Children) OR BP Head Quick Actions
                if (hud.sceneSelParentUid > 0) {
                    static const std::vector<const char*> kBpBoneOpts = {
                        "Entity Root", "Head Bone", "Right Hand", "Left Hand", "Pelvis", "Spine / Chest", "Feet"
                    };
                    s.sceneEditAttachBoneIdx = std::clamp(s.sceneEditAttachBoneIdx, 0, 6);
                    const float colW = 46.0f * sc, snpW = 54.0f * sc;
                    const float boneDdW = std::max(60.0f * sc, iw - colW - snpW - 8.0f * sc);
                    if (ueDropdownBox(d, ix, cy, boneDdW, 18.0f * sc, sc, kBpBoneOpts[s.sceneEditAttachBoneIdx], 248, false,
                                      ptrInDet, mx, my, clicked, false, &s.sceneEditAttachBoneIdx, 7, false, false)) {
                        openIntDropdownC(248, ix, cy, boneDdW, 18.0f * sc, &s.sceneEditAttachBoneIdx, kBpBoneOpts);
                    }
                    if (ueButton(d, ix + boneDdW + 3.0f * sc, cy, snpW, 18.0f * sc, sc, "SnapBone", kUeViolet, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneSnapChildToBone);
                    }
                    if (ueButton(d, ix + boneDdW + snpW + 6.0f * sc, cy, colW, 18.0f * sc, sc, s.sceneEditAttachCol ? "Col:ON" : "Col:0", kUeOrange, false, s.sceneEditAttachCol, ptrInDet, mx, my, clicked, false)) {
                        s.sceneEditAttachCol = !s.sceneEditAttachCol;
                    }
                    cy += 21.0f * sc;
                } else if (hud.sceneSelIsBpRoot) {
                    const float hw2 = (iw - 4.0f * sc) * 0.5f;
                    if (ueButton(d, ix, cy, hw2, 18.0f * sc, sc, "Clone Entire Blueprint", kUeGreen, false, true, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneCloneBlueprint);
                    }
                    if (ueButton(d, ix + hw2 + 4.0f * sc, cy, hw2, 18.0f * sc, sc, "Detach All Children", kUeOrange, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneDetachAllChildren);
                    }
                    cy += 21.0f * sc;
                }

                ueAxisSlider(d, ix, cy, iw, rowB, sc, "X", kUeAxisX, &s.sceneEditOffX, -20.0f, 20.0f, pStep, pStep * 5.0f, posFmt, zDet && g_detailsRow == 0, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 2.0f * sc;
                ueAxisSlider(d, ix, cy, iw, rowB, sc, "Y", kUeAxisY, &s.sceneEditOffY, -20.0f, 20.0f, pStep, pStep * 5.0f, posFmt, zDet && g_detailsRow == 1, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 2.0f * sc;
                ueAxisSlider(d, ix, cy, iw, rowB, sc, "Z", kUeAxisZ, &s.sceneEditOffZ, -10.0f, 25.0f, pStep, pStep * 5.0f, posFmt, zDet && g_detailsRow == 2, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 6.0f * sc;

                // Rotation sub-header + 0 Rot
                d->drawLine(d->user, ix, cy - 2.0f * sc, ix + iw, cy - 2.0f * sc, 1.0f, kUeSeam);
                d->drawText(d->user, ix, cy + 2.0f * sc, 8.5f * sc, kUeMuted, "Rotation (Yaw / Pitch / Roll)");
                if (ueButton(d, ix + iw - 46.0f * sc, cy, 46.0f * sc, 15.0f * sc, sc, "0 Rot", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                    g_pendingActions.push_back(ActionId::SceneResetRotation);
                }
                cy += 18.0f * sc;

                ueAxisSlider(d, ix, cy, iw, rowB, sc, "Z", kUeAxisZ, &s.sceneEditYaw,   0.0f,   360.0f, rStep, std::max(rStep * 5.0f, 5.0f), yawFmt, zDet && g_detailsRow == 3, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 2.0f * sc;
                ueAxisSlider(d, ix, cy, iw, rowB, sc, "Y", kUeAxisY, &s.sceneEditPitch, -90.0f,  90.0f, rStep, std::max(rStep * 5.0f, 5.0f), rotFmt, zDet && g_detailsRow == 4, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 2.0f * sc;
                ueAxisSlider(d, ix, cy, iw, rowB, sc, "X", kUeAxisX, &s.sceneEditRoll,  -180.0f, 180.0f, rStep, std::max(rStep * 5.0f, 5.0f), rotFmt, zDet && g_detailsRow == 5, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast, true);
                cy += rowB + 6.0f * sc;

                // Native Entity Resizer (Cars, Props, NPCs, Animals — fwEntity::SetMatrix +0x5C/+0x6C & Metabolism Scale!)
                if (selKind != 4) {
                    d->drawLine(d->user, ix, cy - 2.0f * sc, ix + iw, cy - 2.0f * sc, 1.0f, kUeSeam);
                    d->drawText(d->user, ix, cy + 2.0f * sc, 8.5f * sc, kUeGreenHi, "Scale (Native Resizer)");
                    if (ueButton(d, ix + iw - 46.0f * sc, cy, 46.0f * sc, 15.0f * sc, sc, "1.0x", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneResetScale);
                    }
                    cy += 18.0f * sc;

                    ueAxisSlider(d, ix, cy, iw, rowB, sc, "S", kUeGreenHi, &s.sceneEditScale,   0.20f, 5.00f, 0.05f, 0.25f, "%.2fx", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                    cy += rowB + 2.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, rowB, sc, "W", kUeAxisX,   &s.sceneEditScaleXY, 0.20f, 5.00f, 0.05f, 0.25f, "%.2fx", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                    cy += rowB + 2.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, rowB, sc, "H", kUeAxisZ,   &s.sceneEditScaleZ,  0.20f, 5.00f, 0.05f, 0.25f, "%.2fx", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                    cy += rowB + 6.0f * sc;
                }
            }

            // ---- Collapsible Category 1b: Per-Asset Capability Scanner & Safe Material / Physics Inspector ----
            if (selKind != 4) {
                const float hdrH = 21.0f * sc;
                bool hov = ptrInDet && hitRect(mx, my, rx + 1.0f, cy, rw - 2.0f, hdrH);
                d->fillRect(d->user, rx + 1.0f, cy, rw - 2.0f, hdrH, hov ? kUeRaisedHi : kUeRaised, 0.0f);
                d->drawLine(d->user, rx + 1.0f, cy + hdrH - 1.0f, rx + rw, cy + hdrH - 1.0f, 1.0f, kUeSeam);
                d->drawText(d->user, ix, cy + 5.0f * sc, 9.2f * sc, hud.sceneAssetScanned ? kUeGreenHi : kUeOrange,
                    g_secAssetOpen ? "v  Asset Scanner & Material" : ">  Asset Scanner & Material");
                drawTextRight(d, ix + iw, cy + 5.5f * sc, 8.0f * sc, hud.sceneAssetScanned ? kUeGreenHi : kUeMuted,
                    hud.sceneAssetScanned ? "Scanned" : "Scan First");
                if (clicked && hov) g_secAssetOpen = !g_secAssetOpen;
                cy += hdrH + 4.0f * sc;

                if (g_secAssetOpen) {
                    const float rowB = 20.0f * sc;
                    if (!hud.sceneAssetScanned) {
                        if (ueButton(d, ix, cy, iw, 23.0f * sc, sc, "Scan Asset Capabilities (Safe Check)", kUeOrange, false, true, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneScanSelectedAsset);
                        }
                        cy += 26.0f * sc;
                        drawTextFit(d, ix, cy, iw, 8.2f * sc, kUeMuted, "Probes tint/material, fragment, physics & alpha safely");
                        cy += 15.0f * sc;
                    } else {
                        const uint32_t caps = hud.sceneAssetCapMask;
                        drawTextFit(d, ix, cy + 2.0f * sc, iw - 92.0f * sc, 8.0f * sc, kUeGreenHi, hud.sceneAssetSummary);
                        if (ueButton(d, ix + iw - 88.0f * sc, cy, 44.0f * sc, 15.0f * sc, sc, "Rescan", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneScanSelectedAsset);
                        }
                        if (ueButton(d, ix + iw - 42.0f * sc, cy, 42.0f * sc, 15.0f * sc, sc, "Reset", kUeOrange, false, false, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneAssetResetVisuals);
                        }
                        cy += 19.0f * sc;

                        // Safe Toggle Pills Row (Visible | Collision | Dynamic | Gravity)
                        const float pw4 = (iw - 9.0f * sc) / 4.0f;
                        if (caps & (1u << 0)) {
                            if (ueButton(d, ix, cy, pw4, 19.0f * sc, sc, s.sceneEditVisible ? "Vis:ON" : "Vis:OFF", kUeBlue, false, s.sceneEditVisible, ptrInDet, mx, my, clicked, false)) {
                                s.sceneEditVisible = !s.sceneEditVisible;
                            }
                        }
                        if (caps & (1u << 3)) {
                            if (ueButton(d, ix + (pw4 + 3.0f * sc) * 1.0f, cy, pw4, 19.0f * sc, sc, s.sceneEditCollision ? "Col:ON" : "Col:OFF", kUeGreen, false, s.sceneEditCollision, ptrInDet, mx, my, clicked, false)) {
                                s.sceneEditCollision = !s.sceneEditCollision;
                            }
                            if (ueButton(d, ix + (pw4 + 3.0f * sc) * 2.0f, cy, pw4, 19.0f * sc, sc, s.sceneEditDynamic ? "Dyn:ON" : "Dyn:OFF", kUeOrange, false, s.sceneEditDynamic, ptrInDet, mx, my, clicked, false)) {
                                s.sceneEditDynamic = !s.sceneEditDynamic;
                            }
                            if (ueButton(d, ix + (pw4 + 3.0f * sc) * 3.0f, cy, pw4, 19.0f * sc, sc, s.sceneEditGravity ? "Grav:ON" : "Grav:0G", kUeViolet, false, s.sceneEditGravity, ptrInDet, mx, my, clicked, false)) {
                                s.sceneEditGravity = !s.sceneEditGravity;
                            }
                        }
                        cy += 23.0f * sc;

                        // Material / Tint Palette Slider (Props with tint shader!)
                        if ((caps & (1u << 1)) && selKind == 3) {
                            float maxT = static_cast<float>(std::max(1, hud.sceneAssetMaxTint - 1));
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "T", kUePink, &s.sceneEditTintIdx, 0.0f, maxT, 1.0f, 4.0f, "Tint %.0f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 2.0f * sc;
                        }
                        // Opacity / Alpha Slider (DrawData verified!)
                        if (caps & (1u << 0)) {
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "A", kUeBlueHi, &s.sceneEditAlpha, 0.0f, 255.0f, 15.0f, 51.0f, "Alp %.0f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 2.0f * sc;
                        }
                        // Burn / Char Level (Props only!)
                        if ((caps & (1u << 4)) && selKind == 3) {
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "B", kUeRed, &s.sceneEditBurnLevel, 0.0f, 1.0f, 0.05f, 0.25f, "Brn %.2f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 2.0f * sc;
                        }
                        // Material Fill / Wear (DrawData verified!)
                        if (caps & (1u << 5)) {
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "M", kUeOrange, &s.sceneEditMatFill, 0.0f, 1.0f, 0.05f, 0.25f, "Mat %.2f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 2.0f * sc;
                        }
                        // LOD Distance
                        ueAxisSlider(d, ix, cy, iw, rowB, sc, "L", kUeMuted, &s.sceneEditLodDist, 50.0f, 2000.0f, 50.0f, 250.0f, "%.0fm", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                        cy += rowB + 3.0f * sc;

                        // Prop Fragment, Break Scale & Kickable Controls (ONLY shown when scanned!)
                        if (selKind == 3) {
                            const bool hasFrag = (caps & (1u << 2)) != 0u;
                            if (hasFrag) {
                                ueAxisSlider(d, ix, cy, iw, rowB, sc, "F", kUeRed, &s.sceneEditBreakScale, 0.20f, 5.00f, 0.10f, 0.50f, "Brk %.1fx", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                                cy += rowB + 3.0f * sc;
                                float bw3 = (iw - 6.0f * sc) / 3.0f;
                                if (ueButton(d, ix, cy, bw3, 20.0f * sc, sc, "Break Frag", kUeRed, false, false, ptrInDet, mx, my, clicked, false)) {
                                    g_pendingActions.push_back(ActionId::SceneAssetBreakFrag);
                                }
                                if (ueButton(d, ix + bw3 + 3.0f * sc, cy, bw3, 20.0f * sc, sc, "Fix Frag", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                    g_pendingActions.push_back(ActionId::SceneAssetFixFrag);
                                }
                                if (ueButton(d, ix + (bw3 + 3.0f * sc) * 2.0f, cy, bw3, 20.0f * sc, sc, s.sceneEditKickable ? "Kick:ON" : "Kick:OFF", kUeOrange, false, s.sceneEditKickable, ptrInDet, mx, my, clicked, false)) {
                                    s.sceneEditKickable = !s.sceneEditKickable;
                                }
                                cy += 24.0f * sc;
                            } else if (caps & (1u << 3)) {
                                if (ueButton(d, ix, cy, iw, 20.0f * sc, sc, s.sceneEditKickable ? "Kickable Physics: ON" : "Kickable Physics: OFF", kUeOrange, false, s.sceneEditKickable, ptrInDet, mx, my, clicked, false)) {
                                    s.sceneEditKickable = !s.sceneEditKickable;
                                }
                                cy += 24.0f * sc;
                            }
                        }

                        // ---- VEHICLE CHOPSHOP & MATERIAL CUSTOMIZER (Scanned Vehicle!) ----
                        if (selKind == 0) {
                            const float propH = 21.0f * sc;
                            const float lblW  = iw * 0.31f;
                            const float ctlX  = ix + lblW + 3.0f * sc;
                            const float ctlW  = iw - lblW - 3.0f * sc;
                            const float btnW  = 34.0f * sc;
                            const float ddW1  = ctlW - btnW - 3.0f * sc;
                            const float ddW2  = ctlW - btnW * 2.0f - 5.0f * sc;

                            static const std::vector<const char*> kPaintNames = {
                                "Vice Neon Pink", "Miami Cyan", "Midnight Obsidian", "Pearl White",
                                "Ferrari Corsa Red", "Sunset Orange", "Solar Gold", "Emerald Viper",
                                "Cobalt Hyperblue", "Ultraviolet", "Crimson Wine", "Military Olive",
                                "Desert Sand", "Graphite Steel", "Acid Lime", "Chrome Silver"
                            };

                            d->drawLine(d->user, ix, cy, ix + iw, cy, 1.0f, kUeSeam);
                            cy += 4.0f * sc;
                            d->drawText(d->user, ix, cy, 8.3f * sc, kUePink, "Vehicle Chopshop, Paint & Doors");
                            cy += 15.0f * sc;

                            // 1. Scanned Compatible Mods / Parts + Add / Rem
                            const auto& parts = features::scene_creator::g_sceneVehPartLabels;
                            const int pCnt = std::max(1, (int)parts.size());
                            s.sceneVehPartIdx = std::clamp(s.sceneVehPartIdx, 0, pCnt - 1);
                            const char* pLbl = parts.empty() ? "(Rescan vehicle)" : parts[s.sceneVehPartIdx].c_str();
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Mod Part");
                            if (ueDropdownBox(d, ctlX, cy, ddW2, propH - 2.0f, sc, pLbl, 220, false, ptrInDet, mx, my, clicked, false, &s.sceneVehPartIdx, pCnt, false, false)) {
                                if (!parts.empty()) openIntDropdown(220, ctlX, cy, ddW2, propH - 2.0f, &s.sceneVehPartIdx, parts);
                            }
                            if (ueButton(d, ctlX + ddW2 + 2.0f * sc, cy, btnW, propH - 2.0f, sc, "Add", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehInstallPart);
                            }
                            if (ueButton(d, ctlX + ddW2 + btnW + 4.0f * sc, cy, btnW, propH - 2.0f, sc, "Rem", kUeRed, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehRemovePart);
                            }
                            cy += propH + 2.0f * sc;

                            if (ueButton(d, ix, cy, iw, 20.0f * sc, sc, "Install All Compatible Mods (Full Build)", kUeGreen, false, true, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehMaxAllParts);
                            }
                            cy += 23.0f * sc;

                            // 2. Scanned Look Presets + Apply
                            const auto& looks = features::scene_creator::g_sceneVehLookLabels;
                            const int lCnt = std::max(1, (int)looks.size());
                            s.sceneVehLookIdx = std::clamp(s.sceneVehLookIdx, 0, lCnt - 1);
                            const char* lLbl = looks.empty() ? "(No presets)" : looks[s.sceneVehLookIdx].c_str();
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Look Preset");
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, lLbl, 221, false, ptrInDet, mx, my, clicked, false, &s.sceneVehLookIdx, lCnt, false, false)) {
                                if (!looks.empty()) openIntDropdown(221, ctlX, cy, ddW1, propH - 2.0f, &s.sceneVehLookIdx, looks);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Set", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehApplyLook);
                            }
                            cy += propH + 2.0f * sc;

                            // 3. Direct RAGE Shader Primary / Secondary RGB Paint + Neon Underglow
                            if (caps & (1u << 6)) {
                                s.sceneEditVehPaintIdx = std::clamp(s.sceneEditVehPaintIdx, 0, 15);
                                s.sceneEditVehSecIdx   = std::clamp(s.sceneEditVehSecIdx,   0, 15);
                                s.sceneEditVehNeonIdx  = std::clamp(s.sceneEditVehNeonIdx,  0, 15);

                                d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUePink, "Primary RGB");
                                if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, kPaintNames[s.sceneEditVehPaintIdx], 222, false, ptrInDet, mx, my, clicked, false, &s.sceneEditVehPaintIdx, 16, false, false)) {
                                    openIntDropdownC(222, ctlX, cy, ddW1, propH - 2.0f, &s.sceneEditVehPaintIdx, kPaintNames);
                                }
                                if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Set", kUePink, false, false, ptrInDet, mx, my, clicked, false)) {
                                    g_pendingActions.push_back(ActionId::SceneVehApplyPriPaint);
                                }
                                cy += propH + 2.0f * sc;

                                d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Second RGB");
                                if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, kPaintNames[s.sceneEditVehSecIdx], 223, false, ptrInDet, mx, my, clicked, false, &s.sceneEditVehSecIdx, 16, false, false)) {
                                    openIntDropdownC(223, ctlX, cy, ddW1, propH - 2.0f, &s.sceneEditVehSecIdx, kPaintNames);
                                }
                                if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Set", kUeViolet, false, false, ptrInDet, mx, my, clicked, false)) {
                                    g_pendingActions.push_back(ActionId::SceneVehApplySecPaint);
                                }
                                cy += propH + 2.0f * sc;

                                d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeBlueHi, "Neon Glow");
                                if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, kPaintNames[s.sceneEditVehNeonIdx], 224, false, ptrInDet, mx, my, clicked, false, &s.sceneEditVehNeonIdx, 16, false, false)) {
                                    openIntDropdownC(224, ctlX, cy, ddW1, propH - 2.0f, &s.sceneEditVehNeonIdx, kPaintNames);
                                }
                                if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, s.sceneEditVehNeonOn ? "ON" : "OFF", kUeBlue, false, s.sceneEditVehNeonOn, ptrInDet, mx, my, clicked, false)) {
                                    g_pendingActions.push_back(ActionId::SceneVehToggleNeon);
                                }
                                cy += propH + 3.0f * sc;
                            }

                            // 4. Livery & Dirt Sliders
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "V", kUeBlueHi, &s.sceneEditVehLivery, 0.0f, 24.0f, 1.0f, 4.0f, "Liv %.0f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 2.0f * sc;
                            ueAxisSlider(d, ix, cy, iw, rowB, sc, "D", kUeOrange, &s.sceneEditVehDirt,   0.0f, 1.0f,  0.05f, 0.25f, "Drt %.2f", false, ptrInDet, mx, my, clicked, ptrInDet, false, false, navFast);
                            cy += rowB + 3.0f * sc;

                            // 5. Open / Shut All Doors
                            const float hw2 = (iw - 4.0f * sc) * 0.5f;
                            if (ueButton(d, ix, cy, hw2, 20.0f * sc, sc, "Open All Doors", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehDoorsOpenAll);
                            }
                            if (ueButton(d, ix + hw2 + 4.0f * sc, cy, hw2, 20.0f * sc, sc, "Shut All Doors", kUeOrange, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneVehDoorsShutAll);
                            }
                            cy += 24.0f * sc;
                        }

                        // ---- NPC WARDROBE, BAGS, BODY MORPHS & WALK STYLE (Scanned Human NPC!) ----
                        if (selKind == 1) {
                            const float propH = 21.0f * sc;
                            const float lblW  = iw * 0.31f;
                            const float ctlX  = ix + lblW + 3.0f * sc;
                            const float ctlW  = iw - lblW - 3.0f * sc;
                            const float btnW  = 38.0f * sc;
                            const float ddW1  = ctlW - btnW - 3.0f * sc;

                            d->drawLine(d->user, ix, cy, ix + iw, cy, 1.0f, kUeSeam);
                            cy += 4.0f * sc;
                            d->drawText(d->user, ix, cy, 8.3f * sc, kUeGreenHi, "NPC Wardrobe, Body Morphs & Gait");
                            cy += 15.0f * sc;

                            // 1. MetaPed Outfits (353)
                            const auto& outfits = features::wardrobe_morphs::g_outfitLabels;
                            const int oCnt = std::max(1, (int)outfits.size());
                            s.sceneNpcOutfitIdx = std::clamp(s.sceneNpcOutfitIdx, 0, oCnt - 1);
                            const char* oLbl = outfits.empty() ? "(Loading outfits...)" : outfits[s.sceneNpcOutfitIdx].c_str();
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Outfit (353)");
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, oLbl, 230, false, ptrInDet, mx, my, clicked, false, &s.sceneNpcOutfitIdx, oCnt, false, false)) {
                                if (!outfits.empty()) openIntDropdown(230, ctlX, cy, ddW1, propH - 2.0f, &s.sceneNpcOutfitIdx, outfits);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Wear", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcApplyOutfit);
                            }
                            cy += propH + 2.0f * sc;

                            // Strip | Default | Clean Blood
                            const float bw3 = (iw - 6.0f * sc) / 3.0f;
                            if (ueButton(d, ix, cy, bw3, 19.0f * sc, sc, "Strip", kUeRed, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcStripOutfit);
                            }
                            if (ueButton(d, ix + bw3 + 3.0f * sc, cy, bw3, 19.0f * sc, sc, "Default", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcRestoreOutfit);
                            }
                            if (ueButton(d, ix + (bw3 + 3.0f * sc) * 2.0f, cy, bw3, 19.0f * sc, sc, "Clean", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcCleanDamage);
                            }
                            cy += 22.0f * sc;

                            // 2. Carry Bags (9)
                            const auto& bags = features::wardrobe_morphs::carryBagLabels();
                            const int bCnt = std::max(1, (int)bags.size());
                            s.sceneNpcBagIdx = std::clamp(s.sceneNpcBagIdx, 0, bCnt - 1);
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Carry Bag");
                            const char* bagLbl = (s.sceneNpcBagIdx < (int)bags.size() && bags[s.sceneNpcBagIdx]) ? bags[s.sceneNpcBagIdx] : "(none)";
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, bagLbl, 231, false, ptrInDet, mx, my, clicked, false, &s.sceneNpcBagIdx, bCnt, false, false)) {
                                if (!bags.empty()) openIntDropdownC(231, ctlX, cy, ddW1, propH - 2.0f, &s.sceneNpcBagIdx, bags);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Equip", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcEquipBag);
                            }
                            cy += propH + 2.0f * sc;

                            // 3. Body Morph Presets (4-button row)
                            const float bw4 = (iw - 9.0f * sc) / 4.0f;
                            if (ueButton(d, ix, cy, bw4, 19.0f * sc, sc, "Athletic", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcMorphAthletic);
                            }
                            if (ueButton(d, ix + (bw4 + 3.0f * sc) * 1.0f, cy, bw4, 19.0f * sc, sc, "Hulk", kUeOrange, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcMorphHulk);
                            }
                            if (ueButton(d, ix + (bw4 + 3.0f * sc) * 2.0f, cy, bw4, 19.0f * sc, sc, "Curvy", kUePink, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcMorphCurvy);
                            }
                            if (ueButton(d, ix + (bw4 + 3.0f * sc) * 3.0f, cy, bw4, 19.0f * sc, sc, "Reset", kUeViolet, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcMorphReset);
                            }
                            cy += 22.0f * sc;

                            // 4. Walk / Gait Style (6)
                            const auto& moves = features::wardrobe_morphs::moveStyleLabels();
                            const int mCnt = std::max(1, (int)moves.size());
                            s.sceneNpcMoveIdx = std::clamp(s.sceneNpcMoveIdx, 0, mCnt - 1);
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Walk Style");
                            const char* mvLbl = (s.sceneNpcMoveIdx < (int)moves.size() && moves[s.sceneNpcMoveIdx]) ? moves[s.sceneNpcMoveIdx] : "(none)";
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, mvLbl, 232, false, ptrInDet, mx, my, clicked, false, &s.sceneNpcMoveIdx, mCnt, false, false)) {
                                if (!moves.empty()) openIntDropdownC(232, ctlX, cy, ddW1, propH - 2.0f, &s.sceneNpcMoveIdx, moves);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Set", kUeViolet, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcApplyMoveStyle);
                            }
                            cy += propH + 3.0f * sc;
                        }

                        // ---- ANIMAL BREED SWAPPER & VOCALS (Scanned Animal!) ----
                        if (selKind == 2) {
                            const float propH = 21.0f * sc;
                            const float lblW  = iw * 0.31f;
                            const float ctlX  = ix + lblW + 3.0f * sc;
                            const float ctlW  = iw - lblW - 3.0f * sc;
                            const float btnW  = 38.0f * sc;
                            const float ddW1  = ctlW - btnW - 3.0f * sc;

                            d->drawLine(d->user, ix, cy, ix + iw, cy, 1.0f, kUeSeam);
                            cy += 4.0f * sc;
                            d->drawText(d->user, ix, cy, 8.3f * sc, kUeOrange, "Animal Species Swapper & Vocals");
                            cy += 15.0f * sc;

                            // 1. Live 261-Animal Breed / Species Swapper
                            const auto& breeds = features::spawner::g_allAnimalLabels;
                            const int aCnt = std::max(1, (int)breeds.size());
                            s.sceneAnimalBreedIdx = std::clamp(s.sceneAnimalBreedIdx, 0, aCnt - 1);
                            const char* aLbl = breeds.empty() ? "(Scanning fauna...)" : breeds[s.sceneAnimalBreedIdx].c_str();
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Breed (261)");
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, aLbl, 240, false, ptrInDet, mx, my, clicked, false, &s.sceneAnimalBreedIdx, aCnt, false, false)) {
                                if (!breeds.empty()) openIntDropdown(240, ctlX, cy, ddW1, propH - 2.0f, &s.sceneAnimalBreedIdx, breeds);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Swap", kUeOrange, false, true, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneAnimalSwapBreed);
                            }
                            cy += propH + 2.0f * sc;

                            // 2. Animal Vocalizations (7)
                            const auto& vocals = features::wardrobe_morphs::animalVocalLabels();
                            const int vCnt = std::max(1, (int)vocals.size());
                            s.sceneAnimalVocalIdx = std::clamp(s.sceneAnimalVocalIdx, 0, vCnt - 1);
                            d->drawText(d->user, ix, cy + 4.0f * sc, 8.6f * sc, kUeMuted, "Vocal Call");
                            const char* voLbl = (s.sceneAnimalVocalIdx < (int)vocals.size() && vocals[s.sceneAnimalVocalIdx]) ? vocals[s.sceneAnimalVocalIdx] : "(none)";
                            if (ueDropdownBox(d, ctlX, cy, ddW1, propH - 2.0f, sc, voLbl, 241, false, ptrInDet, mx, my, clicked, false, &s.sceneAnimalVocalIdx, vCnt, false, false)) {
                                if (!vocals.empty()) openIntDropdownC(241, ctlX, cy, ddW1, propH - 2.0f, &s.sceneAnimalVocalIdx, vocals);
                            }
                            if (ueButton(d, ctlX + ddW1 + 3.0f * sc, cy, btnW, propH - 2.0f, sc, "Play", kUePink, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneAnimalPlayVocal);
                            }
                            cy += propH + 2.0f * sc;

                            if (ueButton(d, ix, cy, iw, 19.0f * sc, sc, "Clean Blood / Heal Animal", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                                g_pendingActions.push_back(ActionId::SceneNpcCleanDamage);
                            }
                            cy += 23.0f * sc;
                        }
                    }
                    cy += 3.0f * sc;
                }
            }

            // ---- Collapsible Category 2: Smart Context Deck (Actor / Vehicle / Pyro FX) ----
            {
                const char* ctxHdr = (selKind == 1 || selKind == 2) ? "Actor Director (AI & Voice)"
                                   : (selKind == 0)                 ? "Vehicle Stage"
                                   : (selKind == 4 && s.sceneEditFxType == 1) ? "Point Light (BETA)"
                                   : (selKind == 4 && s.sceneEditFxType == 2 && s.sceneEditFxFogIdx >= features::scene_creator::fxPresetCount(2))
                                                                    ? "Water Effect (not swimmable)"
                                   : (selKind == 4 && s.sceneEditFxType == 2) ? "Fog Volume (BETA)"
                                   : (selKind == 4 && s.sceneEditFxType == 3) ? "Post-Process Zone (BETA)"
                                   : (selKind == 4)                 ? "Pyro / Niagara FX Emitter"
                                                                    : "Prop Properties";
                const float hdrH = 21.0f * sc;
                bool hov = ptrInDet && hitRect(mx, my, rx + 1.0f, cy, rw - 2.0f, hdrH);
                d->fillRect(d->user, rx + 1.0f, cy, rw - 2.0f, hdrH, hov ? kUeRaisedHi : kUeRaised, 0.0f);
                d->drawLine(d->user, rx + 1.0f, cy + hdrH - 1.0f, rx + rw, cy + hdrH - 1.0f, 1.0f, kUeSeam);
                char hTxt[64];
                std::snprintf(hTxt, sizeof(hTxt), "%s  %s", g_secContextOpen ? "v" : ">", ctxHdr);
                d->drawText(d->user, ix, cy + 5.0f * sc, 9.2f * sc, kUeText, hTxt);
                if (clicked && hov) g_secContextOpen = !g_secContextOpen;
                cy += hdrH + 4.0f * sc;
            }

            if (g_secContextOpen) {
                const float propH = 22.0f * sc;
                const float lblW  = iw * 0.39f;
                const float ctlX  = ix + lblW + 4.0f * sc;
                const float ctlW  = iw - lblW - 4.0f * sc;

                // ---- CONTEXT A: ACTOR DIRECTOR WITH REAL SCROLLABLE UE5 DROPDOWNS ----
                if ((selKind == 1 || selKind == 2) &&
                    (features::scene_creator::actorFactionLabels().empty() || features::scene_creator::actorRoleLabels().empty())) {
                    d->drawText(d->user, ix, cy + 4.0f * sc, 9.0f * sc, kUeMuted, "Actor lists are still loading...");
                    cy += propH;
                } else if (selKind == 1 || selKind == 2) {
                    const auto& facs  = features::scene_creator::actorFactionLabels();
                    const auto& roles = features::scene_creator::actorRoleLabels();
                    constexpr int kKitCnt = (int)(sizeof(data::kLoadoutKits) / sizeof(data::kLoadoutKits[0]));
                    constexpr int kEmCnt  = (int)(sizeof(data::kEmotePresets) / sizeof(data::kEmotePresets[0]));
                    static const std::vector<const char*> kStyleOpts = { "Force", "Allow Repeat", "Shouted", "Shout Max", "Close Mic", "Megaphone", "Natural" };

                    s.sceneActorFactionIdx = std::clamp(s.sceneActorFactionIdx, 0, (int)facs.size() - 1);
                    s.sceneActorRoleIdx    = std::clamp(s.sceneActorRoleIdx, 0, (int)roles.size() - 1);
                    s.sceneActorKitIdx     = std::clamp(s.sceneActorKitIdx, 0, kKitCnt - 1);
                    s.sceneActorAnimIdx    = std::clamp(s.sceneActorAnimIdx, 0, kEmCnt - 1);
                    s.sceneActorSpeechVar  = std::clamp(s.sceneActorSpeechVar, 0, 6);

                    const auto& spList = features::scene_creator::g_actorSpeechLabels;
                    const int spMax = std::max(1, (int)spList.size());
                    s.sceneActorSpeechIdx = ((s.sceneActorSpeechIdx % spMax) + spMax) % spMax;

                    // Row 7: Faction / Team Dropdown
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Faction / Team");
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, facs[s.sceneActorFactionIdx], 201, zDet && g_detailsRow == 7,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorFactionIdx, (int)facs.size(), navLeft, navRight)) {
                        openIntDropdownC(201, ctlX, cy, ctlW, propH - 2.0f, &s.sceneActorFactionIdx, facs);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 8: AI Role Dropdown
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "AI Role");
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, roles[s.sceneActorRoleIdx], 202, zDet && g_detailsRow == 8,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorRoleIdx, (int)roles.size(), navLeft, navRight)) {
                        openIntDropdownC(202, ctlX, cy, ctlW, propH - 2.0f, &s.sceneActorRoleIdx, roles);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 9: Weapon Kit Dropdown (21 kits!)
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Weapon Kit");
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, data::kLoadoutKits[s.sceneActorKitIdx].label, 203, zDet && g_detailsRow == 9,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorKitIdx, kKitCnt, navLeft, navRight)) {
                        std::vector<std::string> kOpts; kOpts.reserve(kKitCnt);
                        for (int k = 0; k < kKitCnt; ++k) kOpts.emplace_back(data::kLoadoutKits[k].label);
                        openIntDropdown(203, ctlX, cy, ctlW, propH - 2.0f, &s.sceneActorKitIdx, kOpts);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 10: Specific Individual Weapon Dropdown (106 GTA VI Guns!) + Inline Give Button
                    const float miniBtnW = 34.0f * sc;
                    const float ddSubW = ctlW - miniBtnW - 3.0f * sc;
                    s.sceneActorWeaponIdx = std::clamp(s.sceneActorWeaponIdx, 0, data::kIndividualWeaponCount - 1);
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeBlueHi, "Specific Gun");
                    if (ueDropdownBox(d, ctlX, cy, ddSubW, propH - 2.0f, sc, data::kIndividualWeapons[s.sceneActorWeaponIdx].label, 208, zDet && g_detailsRow == 10,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorWeaponIdx, data::kIndividualWeaponCount, navLeft, navRight)) {
                        std::vector<std::string> wOpts; wOpts.reserve(data::kIndividualWeaponCount);
                        for (int w = 0; w < data::kIndividualWeaponCount; ++w) wOpts.emplace_back(data::kIndividualWeapons[w].label);
                        openIntDropdown(208, ctlX, cy, ddSubW, propH - 2.0f, &s.sceneActorWeaponIdx, wOpts);
                    }
                    if (ueButton(d, ctlX + ddSubW + 3.0f * sc, cy, miniBtnW, propH - 2.0f, sc, "Give", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneActorGiveWeapon);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 11: Emote Dropdown (24 emotes!) + Inline Play Button
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Emote / Anim");
                    if (ueDropdownBox(d, ctlX, cy, ddSubW, propH - 2.0f, sc, data::kEmotePresets[s.sceneActorAnimIdx].label, 204, zDet && g_detailsRow == 11,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorAnimIdx, kEmCnt, navLeft, navRight)) {
                        std::vector<std::string> eOpts; eOpts.reserve(kEmCnt);
                        for (int e = 0; e < kEmCnt; ++e) eOpts.emplace_back(data::kEmotePresets[e].label);
                        openIntDropdown(204, ctlX, cy, ddSubW, propH - 2.0f, &s.sceneActorAnimIdx, eOpts);
                    }
                    if (ueButton(d, ctlX + ddSubW + 3.0f * sc, cy, miniBtnW, propH - 2.0f, sc, "Play", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneActorPlayEmoteNow);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 12: Voice Line Dropdown (Scanned Valid List OR Full 116 Bank!) + Inline Speak Button
                    char vHdr[32];
                    if (selKind == 2) std::snprintf(vHdr, sizeof(vHdr), "Animal Sound");
                    else std::snprintf(vHdr, sizeof(vHdr), "%s", hud.sceneSpeechStatus[0] ? hud.sceneSpeechStatus : "Voice Line");
                    d->drawText(d->user, ix, cy + 5.0f * sc, 8.8f * sc, (selKind == 2 || hud.sceneSpeechValidCount > 0) ? kUeBlueHi : kUeMuted, vHdr);
                    const char* spLbl = (selKind == 2) ? "Cycle Animal Vocal" : (hud.sceneSpeechCurLabel[0] ? hud.sceneSpeechCurLabel : (spList.empty() ? "Curse (High)" : spList[s.sceneActorSpeechIdx].c_str()));
                    if (ueDropdownBox(d, ctlX, cy, ddSubW, propH - 2.0f, sc, spLbl, 205, zDet && g_detailsRow == 12,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorSpeechIdx, spMax, navLeft, navRight)) {
                        if (selKind == 1) openIntDropdown(205, ctlX, cy, ddSubW, propH - 2.0f, &s.sceneActorSpeechIdx, spList);
                    }
                    if (ueButton(d, ctlX + ddSubW + 3.0f * sc, cy, miniBtnW, propH - 2.0f, sc, selKind == 2 ? "Call" : "Say", kUePink, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneActorSpeakNow);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 13: Delivery Style Dropdown (7 GTA Speech Params)
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Delivery Style");
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, kStyleOpts[s.sceneActorSpeechVar], 206, zDet && g_detailsRow == 13,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneActorSpeechVar, (int)kStyleOpts.size(), navLeft, navRight)) {
                        openIntDropdownC(206, ctlX, cy, ctlW, propH - 2.0f, &s.sceneActorSpeechVar, kStyleOpts);
                    }
                    cy += propH + 2.0f * sc;

                    // Row 13b: Voice Variation / Take Picker (Auto or Take #1..#20) + Quick Next Button!
                    if (selKind == 1) {
                        static const std::vector<const char*> kTakeOpts = {
                            "Auto (Random)", "Take #1", "Take #2", "Take #3", "Take #4", "Take #5",
                            "Take #6", "Take #7", "Take #8", "Take #9", "Take #10",
                            "Take #11", "Take #12", "Take #13", "Take #14", "Take #15",
                            "Take #16", "Take #17", "Take #18", "Take #19", "Take #20"
                        };
                        s.sceneActorSpeechTake = std::clamp(s.sceneActorSpeechTake, 0, (int)kTakeOpts.size() - 1);
                        d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Voice Take");
                        if (ueDropdownBox(d, ctlX, cy, ddSubW, propH - 2.0f, sc, kTakeOpts[s.sceneActorSpeechTake], 242, false,
                                          ptrInDet, mx, my, clicked, false, &s.sceneActorSpeechTake, (int)kTakeOpts.size(), false, false)) {
                            openIntDropdownC(242, ctlX, cy, ddSubW, propH - 2.0f, &s.sceneActorSpeechTake, kTakeOpts);
                        }
                        if (ueButton(d, ctlX + ddSubW + 3.0f * sc, cy, miniBtnW, propH - 2.0f, sc, "Next", kUeBlue, false, false, ptrInDet, mx, my, clicked, false)) {
                            s.sceneActorSpeechTake = (s.sceneActorSpeechTake % 20) + 1;
                            g_pendingActions.push_back(ActionId::SceneActorSpeakNow);
                        }
                        cy += propH + 3.0f * sc;
                    } else {
                        cy += 3.0f * sc;
                    }

                    // Row 14: Apply AI | All NPCs | Play Emote
                    float bw3 = (iw - 8.0f * sc) / 3.0f;
                    if (ueButton(d, ix, cy, bw3, 23.0f * sc, sc, "Apply AI", kUeGreen, zDet && g_detailsRow == 14 && (g_detailsCol % 3) == 0, true, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneApplyActorDirector);
                    }
                    if (ueButton(d, ix + bw3 + 4.0f * sc, cy, bw3, 23.0f * sc, sc, "All NPCs", kUeViolet, zDet && g_detailsRow == 14 && (g_detailsCol % 3) == 1, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneApplyActorAll);
                    }
                    if (ueButton(d, ix + (bw3 + 4.0f * sc) * 2.0f, cy, bw3, 23.0f * sc, sc, "Play Emote", kUeBlue, zDet && g_detailsRow == 14 && (g_detailsCol % 3) == 2, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneActorPlayEmoteNow);
                    }
                    cy += 27.0f * sc;

                    // Row 15: Scan Voice | Speak Line
                    float hw = (iw - 4.0f * sc) * 0.5f;
                    char scanLbl[32];
                    std::snprintf(scanLbl, sizeof(scanLbl), "Scan Voice (%d)", (int)(sizeof(data::kAmbientSpeechLines) / sizeof(data::kAmbientSpeechLines[0])));
                    if (ueButton(d, ix, cy, hw, 23.0f * sc, sc, scanLbl, kUeOrange, zDet && g_detailsRow == 15 && (g_detailsCol % 2) == 0, hud.sceneSpeechValidCount > 0, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneActorScanVoice);
                    }
                    if (ueButton(d, ix + hw + 4.0f * sc, cy, hw, 23.0f * sc, sc, "Speak Line", kUeBlue, zDet && g_detailsRow == 15 && (g_detailsCol % 2) == 1, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneActorSpeakNow);
                    }
                    cy += 27.0f * sc;

                    // World Scenarios: Live Search Box + Per-Actor Compatibility Scanner + Searchable Dropdown!
                    d->drawLine(d->user, ix, cy - 2.0f * sc, ix + iw, cy - 2.0f * sc, 1.0f, kUeSeam);
                    cy += 3.0f * sc;
                    const char* scStatus = hud.sceneScenStatus[0] ? hud.sceneScenStatus : "1,536 Scenarios";
                    drawTextFit(d, ix, cy + 2.0f * sc, iw - 86.0f * sc, 8.2f * sc,
                        (hud.sceneScenValidCount > 0 || hud.sceneScenScanning) ? kUeGreenHi : kUeMuted, scStatus);
                    if (hud.sceneScenScanning) {
                        if (ueButton(d, ix + iw - 82.0f * sc, cy, 82.0f * sc, 17.0f * sc, sc, "Stop Scan", kUeRed, false, true, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneActorStopScanScenarios);
                        }
                    } else {
                        if (ueButton(d, ix + iw - 82.0f * sc, cy, 82.0f * sc, 17.0f * sc, sc, "Scan Compat", kUeOrange, false, hud.sceneScenValidCount > 0, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneActorScanScenarios);
                        }
                    }
                    cy += 21.0f * sc;

                    // Inline Live Search Box for 1,536 Scenarios (Click & type: sit, lean, gator, dog, smoke...)
                    {
                        const float clrW = 24.0f * sc;
                        const float sbW  = iw - clrW - 3.0f * sc;
                        const float sbH  = 19.0f * sc;
                        const bool scFoc = g_scenSearchFocused && g_searchTarget == 0;
                        bool sbHov = ptrInDet && hitRect(mx, my, ix, cy, sbW, sbH);
                        d->fillRect(d->user, ix, cy, sbW, sbH, scFoc ? kUeRaised : kUeInput, 2.5f * sc);
                        d->strokeRect(d->user, ix, cy, sbW, sbH, scFoc ? kUeBlueHi : (sbHov ? withA(kUeBlue, 0.70f) : kUeBorder), scFoc ? 1.4f : 1.0f, 2.5f * sc);
                        char sLbl[72];
                        if (s.sceneScenSearch[0]) {
                            std::snprintf(sLbl, sizeof(sLbl), "Filter: %s%s", s.sceneScenSearch, scFoc ? "_" : "");
                        } else {
                            std::snprintf(sLbl, sizeof(sLbl), "%s", scFoc ? "Type keyword (sit, dog, smoke)..." : "Click to search 1,536 scenarios...");
                        }
                        drawTextFit(d, ix + 5.0f * sc, cy + (sbH - 8.8f * sc) * 0.5f, sbW - 8.0f * sc, 8.6f * sc,
                            (s.sceneScenSearch[0] || scFoc) ? kUeText : kUeMuted, sLbl);
                        if (clicked) {
                            if (sbHov) {
                                g_scenSearchFocused = true;
                                g_searchTarget = 0;
                                std::memset(g_prevSearchKeys, 0, sizeof(g_prevSearchKeys));
                            } else if (scFoc && !hitRect(mx, my, ix + sbW + 3.0f * sc, cy, clrW, sbH)) {
                                g_scenSearchFocused = false;
                            }
                        }
                        if (ueButton(d, ix + sbW + 3.0f * sc, cy, clrW, sbH, sc, "X", kUeRed, false, s.sceneScenSearch[0] != '\0', ptrInDet, mx, my, clicked, false)) {
                            s.sceneScenSearch[0] = '\0';
                            s.sceneActorScenIdx = 0;
                            g_scenSearchFocused = false;
                        }
                        cy += sbH + 3.0f * sc;
                    }

                    // Filtered / Scanned Scenario Dropdown (also supports typing inside the popup!) + Run Button
                    const auto& actorScens = features::scene_creator::g_actorScenarioLabels;
                    int nScen = std::max(1, (int)actorScens.size());
                    s.sceneActorScenIdx = std::clamp(s.sceneActorScenIdx, 0, nScen - 1);
                    d->drawText(d->user, ix, cy + 5.0f * sc, 8.6f * sc, kUeGreenHi, "Scenario");
                    const char* curScLbl = actorScens.empty() ? "Loading..." : actorScens[s.sceneActorScenIdx].c_str();
                    if (ueDropdownBox(d, ctlX, cy, ddSubW, propH - 2.0f, sc, curScLbl, 209, false,
                                      ptrInDet, mx, my, clicked, false, &s.sceneActorScenIdx, nScen, false, false)) {
                        openIntDropdown(209, ctlX, cy, ddSubW, propH - 2.0f, &s.sceneActorScenIdx, actorScens);
                    }
                    if (ueButton(d, ctlX + ddSubW + 3.0f * sc, cy, miniBtnW, propH - 2.0f, sc, "Run", kUeGreen, false, false, ptrInDet, mx, my, clicked, false)) {
                        g_pendingActions.push_back(ActionId::SceneApplyWorldScenario);
                    }
                    cy += propH + 6.0f * sc;

                    // Animation Library: search 478k GTA VI clips, play on the selected actor
                    d->drawLine(d->user, ix, cy - 2.0f * sc, ix + iw, cy - 2.0f * sc, 1.0f, kUeSeam);
                    cy += 3.0f * sc;
                    {
                        namespace AL = shades::animlib;
                        const AL::State als = AL::state();
                        const uint32_t gen = AL::resultGeneration();
                        if (gen != g_animLibGen) {
                            g_animLibGen = gen;
                            g_animLibTotal = AL::copyResultLabels(g_animLibLabels);
                            s.sceneAnimLibIdx = 0;
                            // the open clip list is a copy of the old results: close it so a pick can't map to the wrong clip
                            if (g_dd.mode != UeDdMode::None && g_dd.id == 261) closeDropdown();
                        }
                        char alStat[96];
                        if (als == AL::State::Missing)       std::snprintf(alStat, sizeof(alStat), "Animation Library: anims.spack missing");
                        else if (als == AL::State::Loading)  std::snprintf(alStat, sizeof(alStat), "Animation Library: loading...");
                        else if (AL::searchBusy())           std::snprintf(alStat, sizeof(alStat), "Animation Library: searching...");
                        else if (s.sceneAnimSearch[0] && als == AL::State::Ready)
                            std::snprintf(alStat, sizeof(alStat), "%u matches%s", g_animLibTotal, g_animLibTotal > g_animLibLabels.size() ? " (first 400 shown)" : "");
                        else if (als == AL::State::Ready)    std::snprintf(alStat, sizeof(alStat), "Animation Library: %u clips", AL::clipCount());
                        else                                 std::snprintf(alStat, sizeof(alStat), "Animation Library (478k clips)");
                        drawTextFit(d, ix, cy + 2.0f * sc, iw - 86.0f * sc, 8.2f * sc, g_animLibLabels.empty() ? kUeMuted : kUeGreenHi, alStat);
                        if (ueButton(d, ix + iw - 82.0f * sc, cy, 82.0f * sc, 17.0f * sc, sc, s.sceneAnimLibLoop ? "Loop: ON" : "Loop: OFF",
                                     s.sceneAnimLibLoop ? kUeGreen : kUeOrange, false, s.sceneAnimLibLoop, ptrInDet, mx, my, clicked, false)) {
                            s.sceneAnimLibLoop = !s.sceneAnimLibLoop;
                        }
                        cy += 21.0f * sc;

                        const bool alFoc = g_scenSearchFocused && g_searchTarget == 1;
                        const float clrW = 24.0f * sc;
                        const float sbW  = iw - clrW - 3.0f * sc;
                        const float sbH  = 19.0f * sc;
                        const bool sbHov = ptrInDet && hitRect(mx, my, ix, cy, sbW, sbH);
                        d->fillRect(d->user, ix, cy, sbW, sbH, alFoc ? kUeRaised : kUeInput, 2.5f * sc);
                        d->strokeRect(d->user, ix, cy, sbW, sbH, alFoc ? kUeBlueHi : (sbHov ? withA(kUeBlue, 0.70f) : kUeBorder), alFoc ? 1.4f : 1.0f, 2.5f * sc);
                        char aLbl[72];
                        if (s.sceneAnimSearch[0]) std::snprintf(aLbl, sizeof(aLbl), "Anim: %s%s", s.sceneAnimSearch, alFoc ? "_" : "");
                        else std::snprintf(aLbl, sizeof(aLbl), "%s", alFoc ? "Type words (dance, sit chair, phone)..." : "Click to search animations...");
                        drawTextFit(d, ix + 5.0f * sc, cy + (sbH - 8.8f * sc) * 0.5f, sbW - 8.0f * sc, 8.6f * sc,
                            (s.sceneAnimSearch[0] || alFoc) ? kUeText : kUeMuted, aLbl);
                        if (clicked) {
                            if (sbHov) {
                                g_scenSearchFocused = true;
                                g_searchTarget = 1;
                                AL::ensureLoading();
                                std::memset(g_prevSearchKeys, 0, sizeof(g_prevSearchKeys));
                            } else if (alFoc && !hitRect(mx, my, ix + sbW + 3.0f * sc, cy, clrW, sbH)) {
                                g_scenSearchFocused = false;
                            }
                        }
                        if (ueButton(d, ix + sbW + 3.0f * sc, cy, clrW, sbH, sc, "X", kUeRed, false, s.sceneAnimSearch[0] != '\0', ptrInDet, mx, my, clicked, false)) {
                            s.sceneAnimSearch[0] = '\0';
                            s.sceneAnimLibIdx = 0;
                            if (alFoc) g_scenSearchFocused = false;
                            AL::requestSearch("");
                        }
                        cy += sbH + 3.0f * sc;

                        const int nAl = std::max(1, (int)g_animLibLabels.size());
                        s.sceneAnimLibIdx = std::clamp(s.sceneAnimLibIdx, 0, nAl - 1);
                        d->drawText(d->user, ix, cy + 5.0f * sc, 8.6f * sc, kUeGreenHi, "Clip");
                        const char* curAl = g_animLibLabels.empty() ? (s.sceneAnimSearch[0] ? "No matches" : "Search above") : g_animLibLabels[s.sceneAnimLibIdx].c_str();
                        const float playW = miniBtnW, stopW = miniBtnW;
                        const float alDdW = std::max(40.0f * sc, ddSubW - stopW - 3.0f * sc);
                        if (ueDropdownBox(d, ctlX, cy, alDdW, propH - 2.0f, sc, curAl, 261, false,
                                          ptrInDet, mx, my, clicked, false, &s.sceneAnimLibIdx, nAl, false, false)) {
                            openIntDropdown(261, ctlX, cy, std::max(alDdW, 300.0f * sc), propH - 2.0f, &s.sceneAnimLibIdx, g_animLibLabels);
                        }
                        if (ueButton(d, ctlX + alDdW + 3.0f * sc, cy, playW, propH - 2.0f, sc, "Play", kUeGreen, false, !g_animLibLabels.empty(), ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneAnimLibPlay);
                        }
                        if (ueButton(d, ctlX + alDdW + playW + 6.0f * sc, cy, stopW, propH - 2.0f, sc, "Stop", kUeRed, false, false, ptrInDet, mx, my, clicked, false)) {
                            g_pendingActions.push_back(ActionId::SceneAnimLibStop);
                        }
                        cy += propH + 6.0f * sc;
                    }
                }
                // ---- CONTEXT B: VEHICLE STAGE ----
                else if (selKind == 0) {
                    float hw = (iw - 4.0f * sc) * 0.5f;
                    if (ueButton(d, ix, cy, hw, 23.0f * sc, sc, "Repair & Clean", kUeGreen, zDet && g_detailsRow == 7 && (g_detailsCol % 2) == 0, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneVehRepair);
                    }
                    if (ueButton(d, ix + hw + 4.0f * sc, cy, hw, 23.0f * sc, sc, "Engine On/Off", kUeBlue, zDet && g_detailsRow == 7 && (g_detailsCol % 2) == 1, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneVehToggleEngine);
                    }
                    cy += 27.0f * sc;

                    if (ueButton(d, ix, cy, hw, 23.0f * sc, sc, "Siren / Lights", kUeRed, zDet && g_detailsRow == 8 && (g_detailsCol % 2) == 0, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneVehToggleSiren);
                    }
                    if (ueButton(d, ix + hw + 4.0f * sc, cy, hw, 23.0f * sc, sc, "Flip Upright", kUeOrange, zDet && g_detailsRow == 8 && (g_detailsCol % 2) == 1, false, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneVehFlipUpright);
                    }
                    cy += 27.0f * sc;

                    if (ueButton(d, ix, cy, iw, 24.0f * sc, sc, "Seat Nearest Scene NPC as Driver", kUeBlue, zDet && g_detailsRow == 9, true, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneVehSeatActor);
                    }
                }
                // ---- CONTEXT C2: BETA POINT LIGHT ----
                else if (selKind == 4 && s.sceneEditFxType == 1) {
                    const NodColor sw = rgba(std::clamp(s.sceneEditFxR, 0.0f, 1.0f), std::clamp(s.sceneEditFxG, 0.0f, 1.0f),
                                             std::clamp(s.sceneEditFxB, 0.0f, 1.0f), 1.0f);
                    d->drawText(d->user, ix, cy + 4.0f * sc, 9.0f * sc, kUeMuted, "Light Color");
                    d->fillRect(d->user, ctlX, cy + 1.0f * sc, ctlW, 15.0f * sc, sw, 2.5f);
                    d->strokeRect(d->user, ctlX, cy + 1.0f * sc, ctlW, 15.0f * sc, kUeBorder, 1.0f, 2.5f);
                    cy += 20.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "R", kUeRed,    &s.sceneEditFxR, 0.0f, 1.0f, 0.01f, 0.1f,  "%.2f", zDet && g_detailsRow == 7, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "G", kUeGreen,  &s.sceneEditFxG, 0.0f, 1.0f, 0.01f, 0.1f, "%.2f", zDet && g_detailsRow == 8, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "B", kUeBlueHi, &s.sceneEditFxB, 0.0f, 1.0f, 0.01f, 0.1f, "%.2f", zDet && g_detailsRow == 9, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 27.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "D", kUeOrange, &s.sceneEditFxRange, 0.5f, 60.0f, 0.25f, 2.0f, "%.1fm", zDet && g_detailsRow == 10, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "I", kUeOrange, &s.sceneEditFxIntensity, 0.0f, 40.0f, 0.1f, 1.0f, "%.2f", zDet && g_detailsRow == 11, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 26.0f * sc;
                    d->drawText(d->user, ix, cy, 8.0f * sc, kUeMuted, "D range, I intensity. BETA: 16 nearest lights draw.");
                }
                // ---- CONTEXT C3: BETA FOG VOLUME ----
                else if (selKind == 4 && s.sceneEditFxType == 2) {
                    // One looped-volume runtime, two families: fog presets first, then the Water FX emitters.
                    const int fogCnt = std::max(1, features::scene_creator::fxPresetCount(2));
                    const int wCnt   = std::max(1, features::scene_creator::waterEmitterCount());
                    const bool isWater = s.sceneEditFxFogIdx >= fogCnt;
                    if (isWater) {
                        if (g_waterEmitPick != g_waterEmitPrev) {            // picked in the dropdown / D-Pad last frame
                            g_waterEmitPick = std::clamp(g_waterEmitPick, 0, wCnt - 1);
                            s.sceneEditFxFogIdx = fogCnt + g_waterEmitPick;
                        } else {
                            g_waterEmitPick = std::clamp(s.sceneEditFxFogIdx - fogCnt, 0, wCnt - 1);
                        }
                        g_waterEmitPrev = g_waterEmitPick;
                        d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeWater, "Water Effect");
                        if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, features::scene_creator::waterEmitterLabel(g_waterEmitPick), 250, zDet && g_detailsRow == 7,
                                          ptrInDet, mx, my, clicked, navAccept, &g_waterEmitPick, wCnt, navLeft, navRight)) {
                            std::vector<std::string> opts; opts.reserve(wCnt);
                            for (int f = 0; f < wCnt; ++f) { const char* l = features::scene_creator::waterEmitterLabel(f); opts.emplace_back(l ? l : ""); }
                            openIntDropdown(250, ctlX, cy, ctlW, propH - 2.0f, &g_waterEmitPick, opts);
                        }
                    } else {
                        s.sceneEditFxFogIdx = std::clamp(s.sceneEditFxFogIdx, 0, fogCnt - 1);
                        d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Fog Preset");
                        if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, features::scene_creator::fxPresetLabel(2, s.sceneEditFxFogIdx), 251, zDet && g_detailsRow == 7,
                                          ptrInDet, mx, my, clicked, navAccept, &s.sceneEditFxFogIdx, fogCnt, navLeft, navRight)) {
                            std::vector<std::string> opts; opts.reserve(fogCnt);
                            for (int f = 0; f < fogCnt; ++f) { const char* l = features::scene_creator::fxPresetLabel(2, f); opts.emplace_back(l ? l : ""); }
                            openIntDropdown(251, ctlX, cy, ctlW, propH - 2.0f, &s.sceneEditFxFogIdx, opts);
                        }
                    }
                    cy += propH + 4.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "S", kUeOrange, &s.sceneEditFxScale, 0.1f, 10.0f, 0.05f, 0.5f, "%.2fx", zDet && g_detailsRow == 8, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "A", kUeBlueHi, &s.sceneEditFxStrength, 0.0f, 1.0f, 0.02f, 0.2f, "%.2f", zDet && g_detailsRow == 9, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 26.0f * sc;
                    d->drawText(d->user, ix, cy, 8.0f * sc, kUeMuted, isWater
                        ? "S scale, A opacity. Water EFFECT only - not swimmable."
                        : "S scale, A opacity. BETA: fog runs within 140m.");
                    cy += 14.0f * sc;
                }
                // ---- CONTEXT C4: BETA POST-PROCESS ZONE ----
                else if (selKind == 4 && s.sceneEditFxType == 3) {
                    const auto& tcl = features::meta_tuning::g_timecycleLabels;
                    const int tcCnt = std::max(1, (int)tcl.size());
                    s.sceneEditFxTcIdx = std::clamp(s.sceneEditFxTcIdx, 0, tcCnt - 1);
                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "Timecycle");
                    const char* tcLbl = tcl.empty() ? "(none)" : tcl[s.sceneEditFxTcIdx].c_str();
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, tcLbl, 252, zDet && g_detailsRow == 7,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneEditFxTcIdx, tcCnt, navLeft, navRight)) {
                        if (!tcl.empty()) openIntDropdown(252, ctlX, cy, ctlW, propH - 2.0f, &s.sceneEditFxTcIdx, tcl);
                    }
                    cy += propH + 4.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "S", kUeOrange, &s.sceneEditFxStrength, 0.0f, 1.0f, 0.02f, 0.2f, "%.2f", zDet && g_detailsRow == 8, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 27.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "X", kUeRed,    &s.sceneEditFxExtX, 0.5f, 200.0f, 0.25f, 4.0f, "%.1fm", zDet && g_detailsRow == 9, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "Y", kUeGreen,  &s.sceneEditFxExtY, 0.5f, 200.0f, 0.25f, 4.0f, "%.1fm", zDet && g_detailsRow == 10, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "Z", kUeBlueHi, &s.sceneEditFxExtZ, 0.5f, 100.0f, 0.25f, 2.0f, "%.1fm", zDet && g_detailsRow == 11, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 27.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "F", kUeOrange, &s.sceneEditFxFeather, 0.0f, 50.0f, 0.25f, 2.0f, "%.1fm", zDet && g_detailsRow == 12, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 26.0f * sc;
                    d->drawText(d->user, ix, cy, 8.0f * sc, kUeMuted, "S strength, XYZ half-size, F edge fade. BETA.");
                }
                // ---- CONTEXT C: PYRO / NIAGARA FX EMITTER ----
                else if (selKind == 4) {
                    constexpr int kOsCnt = (int)(sizeof(data::kPtfxOneShots) / sizeof(data::kPtfxOneShots[0]));
                    s.sceneEditFxPresetIdx = std::clamp(s.sceneEditFxPresetIdx, 0, kOsCnt - 1);

                    d->drawText(d->user, ix, cy + 5.0f * sc, 9.0f * sc, kUeMuted, "FX Preset");
                    if (ueDropdownBox(d, ctlX, cy, ctlW, propH - 2.0f, sc, data::kPtfxOneShots[s.sceneEditFxPresetIdx].label, 207, zDet && g_detailsRow == 7,
                                      ptrInDet, mx, my, clicked, navAccept, &s.sceneEditFxPresetIdx, kOsCnt, navLeft, navRight)) {
                        std::vector<std::string> fxOpts; fxOpts.reserve(kOsCnt);
                        for (int f = 0; f < kOsCnt; ++f) fxOpts.emplace_back(data::kPtfxOneShots[f].label);
                        openIntDropdown(207, ctlX, cy, ctlW, propH - 2.0f, &s.sceneEditFxPresetIdx, fxOpts);
                    }
                    cy += propH + 4.0f * sc;

                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "S", kUeOrange, &s.sceneEditFxScale, 0.1f, 25.0f, 0.25f, 1.5f, "%.2fx", zDet && g_detailsRow == 8, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 24.0f * sc;
                    ueAxisSlider(d, ix, cy, iw, 21.0f * sc, sc, "P", kUeBlueHi, &s.sceneEditFxPulse, 0.15f, 3.0f, 0.05f, 0.25f, "%.2fs", zDet && g_detailsRow == 9, ptrInDet, mx, my, clicked, ptrInDet, navLeft, navRight, navFast);
                    cy += 27.0f * sc;

                    if (ueButton(d, ix, cy, iw, 24.0f * sc, sc, "Fire Pyro Cue Now", kUePink, zDet && g_detailsRow == 10, true, ptrInDet, mx, my, clicked, navAccept)) {
                        g_pendingActions.push_back(ActionId::SceneFxFireSelected);
                    }
                } else {
                    d->drawText(d->user, ix, cy + 4.0f * sc, 9.0f * sc, kUeMuted, "Static Prop selected — drag X/Y/Z or Rotation bars above.");
                }
            }

            g_detMeasuredH = std::max(40.0f * sc, (cy + g_detailsScroll) - clipTop + 10.0f * sc);
            d->popClip(d->user);

            // Details Scrollbar
            if (maxDetSc > 0.5f) {
                const float sbX = rx + rw - 5.5f * sc;
                const float thH = std::max(20.0f * sc, (clipH / estContentH) * clipH);
                const float thY = clipTop + (g_detailsScroll / maxDetSc) * (clipH - thH);
                d->fillRect(d->user, sbX, clipTop, 3.5f * sc, clipH, kUeChrome, 2.0f);
                d->fillRect(d->user, sbX, thY, 3.5f * sc, thH, zDet ? kUeBlue : kUeBorder, 2.0f);
            }
        }
    }

    // ========================================================================
    // 6. UE5 BOTTOM STATUS BAR (24px — [Content Drawer] + Output Log + Controls)
    // ========================================================================
    {
        const float sy = H - statusH;
        d->fillRect(d->user, 0.0f, sy, W, statusH, kUeChrome, 0.0f);
        d->drawLine(d->user, 0.0f, sy, W, sy, 1.0f, kUeSeam);

        // Toggleable [Content Drawer] Button
        const bool cdOpen = g_drawerOpen && g_bottomTab == 0;
        if (ueButton(d, 6.0f * sc, sy + 3.0f * sc, 102.0f * sc, statusH - 6.0f * sc, sc,
                     cdOpen ? "Content Drawer v" : "Content Drawer ^", kUeBlue, false, cdOpen,
                     !ddOpen && hasPtr, mx, my, clicked, false)) {
            if (cdOpen) g_drawerOpen = false; else { g_drawerOpen = true; g_bottomTab = 0; g_zone = 1; }
        }
        const bool sqOpen = g_drawerOpen && g_bottomTab == 1;
        if (ueButton(d, 112.0f * sc, sy + 3.0f * sc, 86.0f * sc, statusH - 6.0f * sc, sc,
                     sqOpen ? "Sequencer v" : "Sequencer ^", kUeOrange, false, sqOpen,
                     !ddOpen && hasPtr, mx, my, clicked, false)) {
            if (sqOpen) g_drawerOpen = false; else { g_drawerOpen = true; g_bottomTab = 1; }
        }

        // Live Output Log (shows latest real toast message just like UE5 Output Log!)
        const float logX = 206.0f * sc;
        const float hintW = 350.0f * sc;
        const float logW = std::max(80.0f * sc, W - logX - hintW - 14.0f * sc);
        d->drawLine(d->user, logX - 4.0f * sc, sy + 5.0f * sc, logX - 4.0f * sc, sy + statusH - 5.0f * sc, 1.0f, kUeBorder);
        d->drawText(d->user, logX, sy + 6.5f * sc, 8.8f * sc, kUeMuted, "Output Log:");
        const char* lastLog = !g_toasts.empty() ? g_toasts.front().text.c_str() : "Ready — UE5 Director Studio active.";
        drawTextFit(d, logX + 60.0f * sc, sy + 6.5f * sc, std::max(40.0f * sc, logW - 64.0f * sc), 8.8f * sc, kUeBlueHi, lastLog);

        // Right Controls Hint
        const char* padHint = padConnected
            ? "LB/RB: Dock | D-Pad: Nav | A: Dropdown/Act | X: Place | Y: Freeze | B: Exit"
            : "Click Dropdowns & Bars | Wheel: Scroll | Tab: Dock | Esc: Exit";
        drawTextRight(d, W - 8.0f * sc, sy + 6.5f * sc, 8.6f * sc, kUeMuted, padHint);
    }

    // ========================================================================
    // 7. FLOATING BLUEPRINT DRAG GHOST & SCROLLABLE UE5 DROPDOWN OVERLAY (DRAWN LAST!)
    // ========================================================================
    if (g_outDragging && hasPtr && !ddOpen) {
        char ghostBuf[120];
        NodColor gCol = kUeViolet;
        if (g_outDropDstUid == 0) {
            std::snprintf(ghostBuf, sizeof(ghostBuf), "Detach '%s' -> World Root", g_outDragSrcLbl);
            gCol = kUeOrange;
        } else if (g_outDropDstUid > 0) {
            std::snprintf(ghostBuf, sizeof(ghostBuf), "Attach '%s' -> '%s'", g_outDragSrcLbl, g_outDropDstLbl);
            gCol = kUeViolet;
        } else {
            std::snprintf(ghostBuf, sizeof(ghostBuf), "Drag '%s' onto any row to attach...", g_outDragSrcLbl);
            gCol = kUeBlueHi;
        }
        float gw = std::clamp(d->measureText(d->user, 9.0f * sc, ghostBuf) + 18.0f * sc, 130.0f * sc, 310.0f * sc);
        float gh = 20.0f * sc;
        float gx = std::clamp(mx - gw * 0.5f, 6.0f * sc, std::max(6.0f * sc, W - gw - 6.0f * sc));
        float gy = std::clamp(my - gh - 8.0f * sc, 6.0f * sc, std::max(6.0f * sc, H - gh - 6.0f * sc));
        d->fillRect(d->user, gx + 2.0f, gy + 3.0f, gw, gh, rgba(0.0f, 0.0f, 0.0f, 0.55f), 4.0f * sc);
        d->fillRect(d->user, gx, gy, gw, gh, rgba(0.11f, 0.09f, 0.16f, 0.96f), 4.0f * sc);
        d->strokeRect(d->user, gx, gy, gw, gh, gCol, 1.4f, 4.0f * sc);
        drawTextCenterFit(d, gx + gw * 0.5f, gy + 5.0f * sc, gw - 10.0f * sc, 9.0f * sc, kUeText, ghostBuf);
    }

    renderFloatingDropdown(d, in, W, H, sc);
    if (g_dd.mode == UeDdMode::None) renderConfirm(d, in, W, H, sc);   // modal sits above everything
    if (!ddOpen) renderTooltip(d, W, H, sc);
    g_tipText = nullptr;

    return exitToMenu;
}

// Public entry: the whole workspace is shielded too. A throw anywhere in the layout pops its clips, is logged once,
// and the frame ends early - the workspace stays open (shades_ui used to close it on any fault).
bool renderStudioWorkspace(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud, float dt, float animTime,
                           bool padConnected, bool padXPressed, bool padYPressed)
{
    if (!d || !in) return false;
    bool exitToMenu = false;
    const bool ok = guardPanel(d, "UI:StudioWorkspace", [&](const NodDrawApi* gd) {
        exitToMenu = renderStudioWorkspaceImpl(gd, in, hud, dt, animTime, padConnected, padXPressed, padYPressed);
    });
    if (!ok) {
        // Drop transient popup / drag state that may have been half-updated when the fault hit.
        closeDropdown();
        g_confirm = UeConfirm{};
        g_dragSlider = nullptr;
        g_gizmoDragAxis = -1;
        g_outDragArmed = false;
        g_outDragging = false;
        g_tipText = nullptr;
        g_detMeasuredH = 0.0f;
        return false;
    }
    return exitToMenu;
}

void onClose() {
    closeDropdown();
    g_confirm = UeConfirm{};
    g_tipText = nullptr;
    g_drawerFilter[0] = '\0';
    g_detMeasuredH = 0.0f;
    g_detSelKind = -99;
    try { shades::ui::seqpanel::onClose(); } catch (...) { logUiFault("Seq:onClose", "exception"); }
    g_dragSlider = nullptr;
    g_scenSearchFocused = false;
    g_gizmoHoverAxis = -1;
    g_gizmoDragAxis = -1;
    g_outDragArmed = false;
    g_outDragging = false;
    g_outDragSrcUid = 0;
    g_outDropDstUid = -1;
}

} // namespace shades::ui::studio
