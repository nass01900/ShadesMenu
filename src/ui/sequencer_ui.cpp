// UE5-style Sequencer panel (BETA). Render thread only.
//
// Everything here runs while holding sequencer::Guard and never calls a native: anything that needs the game
// (key the current view, key an actor) is queued with sequencer::pushCmd() for the script thread.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "ui/sequencer_ui.h"
#include "features/sequencer_fx.h"
#include "data/anim_library.h"
#include "engine/scene_log.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace shades::ui::seqpanel {

namespace SQ = shades::sequencer;

namespace {

// ============================================================================
// Look (matches the Scene Studio UE5 palette)
// ============================================================================
inline NodColor rgba(float r, float g, float b, float a) { return NodColor{ r, g, b, a }; }
inline NodColor withA(NodColor c, float a) { return NodColor{ c.r, c.g, c.b, c.a * a }; }

const NodColor kChrome   = rgba(0.082f, 0.082f, 0.086f, 0.97f);
const NodColor kPanel    = rgba(0.122f, 0.122f, 0.126f, 0.95f);
const NodColor kPanelLo  = rgba(0.102f, 0.102f, 0.106f, 0.95f);
const NodColor kPanelAlt = rgba(0.135f, 0.135f, 0.140f, 0.95f);
const NodColor kRaised   = rgba(0.168f, 0.168f, 0.174f, 0.97f);
const NodColor kRaisedHi = rgba(0.220f, 0.220f, 0.230f, 0.98f);
const NodColor kInput    = rgba(0.062f, 0.062f, 0.066f, 0.98f);
const NodColor kSeam     = rgba(0.055f, 0.055f, 0.058f, 1.00f);
const NodColor kBorder   = rgba(0.220f, 0.220f, 0.230f, 0.90f);
const NodColor kBlue     = rgba(0.000f, 0.439f, 0.878f, 1.00f);
const NodColor kBlueSel  = rgba(0.000f, 0.384f, 0.769f, 0.55f);
const NodColor kBlueHi   = rgba(0.240f, 0.620f, 1.000f, 1.00f);
const NodColor kGreen    = rgba(0.180f, 0.627f, 0.263f, 1.00f);
const NodColor kGreenHi  = rgba(0.320f, 0.860f, 0.440f, 1.00f);
const NodColor kOrange   = rgba(0.941f, 0.604f, 0.141f, 1.00f);
const NodColor kRed      = rgba(0.851f, 0.220f, 0.220f, 1.00f);
const NodColor kViolet   = rgba(0.560f, 0.400f, 0.900f, 1.00f);
const NodColor kPink     = rgba(0.960f, 0.420f, 0.690f, 1.00f);
const NodColor kTeal     = rgba(0.200f, 0.640f, 0.700f, 1.00f);
const NodColor kYellow   = rgba(0.950f, 0.820f, 0.300f, 1.00f);
const NodColor kText     = rgba(0.920f, 0.925f, 0.940f, 1.00f);
const NodColor kMuted    = rgba(0.600f, 0.610f, 0.635f, 1.00f);
const NodColor kBlack    = rgba(0.0f, 0.0f, 0.0f, 1.0f);

inline bool hitRect(float mx, float my, float x, float y, float w, float h) {
    return mx >= x && mx < x + w && my >= y && my < y + h;
}

void textFit(const NodDrawApi* d, float x, float y, float maxW, float sz, NodColor c, const char* txt) {
    if (!txt || !txt[0] || maxW <= 4.0f) return;
    if (d->measureText(d->user, sz, txt) <= maxW) { d->drawText(d->user, x, y, sz, c, txt); return; }
    char buf[96];
    size_t len = std::min<size_t>(std::strlen(txt), sizeof(buf) - 4);
    std::memcpy(buf, txt, len);
    buf[len] = '\0';
    while (len > 1) {
        buf[len - 1] = '.'; buf[len] = '.'; buf[len + 1] = '\0';
        if (d->measureText(d->user, sz, buf) <= maxW) break;
        --len;
    }
    d->drawText(d->user, x, y, sz, c, buf);
}

void textCenter(const NodDrawApi* d, float cx, float y, float sz, NodColor c, const char* txt) {
    d->drawText(d->user, cx - d->measureText(d->user, sz, txt) * 0.5f, y, sz, c, txt);
}

void textRight(const NodDrawApi* d, float rx, float y, float sz, NodColor c, const char* txt) {
    d->drawText(d->user, rx - d->measureText(d->user, sz, txt), y, sz, c, txt);
}

// A rotated square drawn as one thick line (r = half diagonal).
void diamond(const NodDrawApi* d, float cx, float cy, float r, NodColor c) {
    const float q = r * 0.5f;
    d->drawLine(d->user, cx - q, cy - q, cx + q, cy + q, r * 1.41421f, c);
}

// Filled triangle from 1px scanlines. dir: 0 = right, 1 = left, 2 = down.
void tri(const NodDrawApi* d, float cx, float cy, float s, int dir, NodColor c) {
    const int n = std::max(2, static_cast<int>(s * 1.6f));
    for (int i = 0; i <= n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        const float half = s * (1.0f - t);
        if (dir == 2) {
            const float yy = cy - s * 0.5f + t * s;
            d->drawLine(d->user, cx - half, yy, cx + half, yy, 1.25f, c);
            continue;
        }
        const float xx = (dir == 0) ? (cx - s * 0.5f + t * s) : (cx + s * 0.5f - t * s);
        d->drawLine(d->user, xx, cy - half, xx, cy + half, 1.25f, c);
    }
}

// ============================================================================
// State
// ============================================================================
enum class Drag { None, Scrub, Keys, SecMove, SecL, SecR, RangeStart, RangeEnd, ViewPan, ViewL, ViewR, Value, Events, FrameSpin };

float g_viewStart = -6.0f, g_viewEnd = 320.0f;
bool  g_viewInit = false;
float g_scrollY = 0.0f;
char  g_search[32] = "";
bool  g_searchFocus = false;
bool  g_prevKeys[256]{};
bool  g_prevRmb = false;
bool  g_prevMmb = false;

Drag  g_drag = Drag::None;
float g_dragMx0 = 0.0f;
float g_dragF0 = 0.0f;        // frame under the mouse when the drag started
float g_dragV0 = 0.0f;        // value / range start when the drag started
float g_dragV1 = 0.0f;
int   g_dragTrack = 0;
int   g_dragCh = -1;
int   g_dragSec = -1;
int   g_dragDelta = 0;        // whole frames (keys / events ghost offset)

std::string g_deferredToast;     // pushed after the sequencer lock is released (never hold both locks)
void toastLater(const std::string& m) { if (!m.empty()) g_deferredToast = m; }

// The whole UI frame runs under g_mutex, so pushToast() (which locks g_mutex again) would throw. Insert directly.
void toastUnderUiLock(const std::string& m) {
    if (m.empty()) return;
    g_toasts.insert(g_toasts.begin(), ToastEntry{ m, 2.6f, 2.6f, 28.0f });
    if (g_toasts.size() > 3) g_toasts.pop_back();
    shades::engine::scene_log::event("TOAST", "%s", m.c_str());
}

// ---- Tooltips (string literals / static buffers only: no allocation) ----
const char* g_tip = nullptr;          // hovered this frame
const char* g_tipShown = nullptr;     // hovered last frame
uint64_t    g_tipSince = 0;
void tip(bool hovered, const char* text) { if (hovered && text) g_tip = text; }

// ---- Outliner item picker ----
struct Picker {
    bool  open = false;
    float x = 0.0f, y = 0.0f;
    int   rebindTrack = 0;            // > 0: pick a new item for this track instead of adding tracks
    float scroll = 0.0f;
    int   filter = -1;                // -1 = all kinds
};
Picker g_picker;

// ---- Text card editor ----
struct TextEdit {
    bool active = false;
    int  track = 0;
    int  start = 0;                   // section start frame (identifies the section across sorts)
    char buf[SQ::kMaxTextLen + 1]{};
};
TextEdit g_textEdit;

// ---- Destructive edits wait for a confirmation popup ----
struct Confirm {
    int      op = 0;                  // 1 = delete keys, 2 = delete track, 3 = clear track
    int      track = 0;
    uint32_t mask = 0;
    int      f0 = 0, f1 = 0;
    bool     withItems = false;
    char     label[40]{};
};
Confirm g_confirm;

// ---- Key clipboard (filled on Copy only) ----
struct ClipKey {
    int        track = 0;
    int        ch = 0;
    int        dframe = 0;            // frame offset from the first copied key
    float      value = 0.0f;
    SQ::Interp interp = SQ::Interp::Cubic;
};
std::vector<ClipKey> g_clip;

int g_dragAnchorF = 0;               // frame of the key / section edge being dragged (snapping)

uint64_t g_cinemaHintUntil = 0;
float g_cinemaMx = -1.0f, g_cinemaMy = -1.0f;
bool  g_cinemaWasPlaying = false;

struct Popup {
    bool open = false;
    float x = 0.0f, y = 0.0f;
    int kind = 0;               // see PopupKind
    int track = 0, ch = -1, frame = 0, idx = -1;
    std::vector<std::string> items;
    std::vector<int> ids;
};
Popup g_pop;
// Items whose id is -1 are drawn as a non-clickable heading.
void openPopup(float x, float y, int kind, std::vector<std::string> items, std::vector<int> ids,
               int track = 0, int ch = -1, int frame = 0, int idx = -1);

enum PopupKind { PK_AddTrack = 1, PK_Key, PK_Section, PK_Event, PK_Lane, PK_Ruler, PK_TrackRow, PK_AddEvent, PK_CutCamera,
                 PK_Confirm, PK_ItemAdd, PK_ChannelRow, PK_TextStyle, PK_FpsMenu = 100, PK_InterpMenu = 101 };

// Track-row / channel-row popup action ids
enum RowAct {
    RA_Key = 0, RA_Mute, RA_Lock, RA_Pilot, RA_BindSel, RA_DeleteTrack, RA_CutHere, RA_Rebind, RA_Unbind,
    RA_DelAtPlayhead, RA_DelInRange, RA_ClearTrack, RA_AddText, RA_KeyChannel, RA_DelChannelAtPlayhead, RA_DelChannelAll,
    RA_DelGroupBase = 100            // + group index
};

// Actions chosen in a popup or a row button are applied at the end of the frame (no container changes mid-loop).
struct Pending {
    int removeTrack = 0;
    bool any = false;
};

bool keyEdge(int vk) {
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool trig = down && !g_prevKeys[vk & 0xFF];
    g_prevKeys[vk & 0xFF] = down;
    return trig;
}

void pollSearch() {
    size_t len = std::strlen(g_search);
    if (keyEdge(VK_BACK) && len > 0) g_search[--len] = '\0';
    for (int vk = 'A'; vk <= 'Z'; ++vk) {
        if (keyEdge(vk) && len + 1 < sizeof(g_search)) { g_search[len++] = static_cast<char>('a' + (vk - 'A')); g_search[len] = '\0'; }
    }
    for (int vk = '0'; vk <= '9'; ++vk) {
        if (keyEdge(vk) && len + 1 < sizeof(g_search)) { g_search[len++] = static_cast<char>(vk); g_search[len] = '\0'; }
    }
    if (keyEdge(VK_SPACE) && len + 1 < sizeof(g_search)) { g_search[len++] = ' '; g_search[len] = '\0'; }
    if (keyEdge(VK_RETURN) || keyEdge(VK_ESCAPE)) g_searchFocus = false;
}

// Free text typing for text cards (US layout). Returns 1 = Enter (save), -1 = Esc (cancel), 0 = still typing.
int pollText(char* buf, size_t cap) {
    if (!buf || cap < 2) return -1;
    size_t len = 0;
    while (len < cap - 1 && buf[len] != '\0') ++len;
    buf[len] = '\0';
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    auto put = [&](char c) { if (len + 1 < cap) { buf[len++] = c; buf[len] = '\0'; } };
    const bool erase1 = keyEdge(VK_BACK);
    const bool erase2 = keyEdge(VK_DELETE);
    if ((erase1 || erase2) && len > 0) buf[--len] = '\0';
    for (int vk = 'A'; vk <= 'Z'; ++vk) {
        if (keyEdge(vk)) put(static_cast<char>((shift != caps) ? vk : ('a' + (vk - 'A'))));
    }
    static const char kShiftDigits[11] = ")!@#$%^&*(";
    for (int vk = '0'; vk <= '9'; ++vk) {
        if (keyEdge(vk)) put(shift ? kShiftDigits[vk - '0'] : static_cast<char>(vk));
    }
    for (int vk = VK_NUMPAD0; vk <= VK_NUMPAD9; ++vk) {
        if (keyEdge(vk)) put(static_cast<char>('0' + (vk - VK_NUMPAD0)));
    }
    struct Oem { int vk; char lo, hi; };
    static const Oem kOem[] = { { VK_OEM_PERIOD, '.', '>' }, { VK_OEM_COMMA, ',', '<' }, { VK_OEM_MINUS, '-', '_' },
                                { VK_OEM_PLUS, '=', '+' }, { VK_OEM_1, ';', ':' }, { VK_OEM_2, '/', '?' },
                                { VK_OEM_7, '\'', '"' }, { VK_OEM_4, '[', '{' }, { VK_OEM_6, ']', '}' } };
    for (const auto& o : kOem) if (keyEdge(o.vk)) put(shift ? o.hi : o.lo);
    if (keyEdge(VK_SPACE)) put(' ');
    if (keyEdge(VK_RETURN)) return 1;
    if (keyEdge(VK_ESCAPE)) return -1;
    return 0;
}

bool containsCI(const char* hay, const char* needle) {
    if (!needle || !*needle) return true;
    const size_t n = std::strlen(needle);
    for (const char* p = hay; *p; ++p) {
        size_t i = 0;
        while (i < n && p[i] && std::tolower(static_cast<unsigned char>(p[i])) == std::tolower(static_cast<unsigned char>(needle[i]))) ++i;
        if (i == n) return true;
    }
    return false;
}

NodColor trackColor(SQ::TrackType t) {
    switch (t) {
        case SQ::TrackType::Camera:     return kBlueHi;
        case SQ::TrackType::CameraCuts: return kOrange;
        case SQ::TrackType::Transform:  return kGreenHi;
        case SQ::TrackType::Animation:  return kViolet;
        case SQ::TrackType::Event:      return kPink;
        case SQ::TrackType::Fade:       return kMuted;
        case SQ::TrackType::TimeOfDay:  return kYellow;
        case SQ::TrackType::Visibility: return kTeal;
        case SQ::TrackType::TimeScale:  return kRed;
        case SQ::TrackType::Text:       return rgba(0.85f, 0.85f, 0.60f, 1.0f);
        default:                        return kText;
    }
}

const char* trackGlyph(SQ::TrackType t) {
    switch (t) {
        case SQ::TrackType::Camera:     return "C";
        case SQ::TrackType::CameraCuts: return "X";
        case SQ::TrackType::Transform:  return "T";
        case SQ::TrackType::Animation:  return "A";
        case SQ::TrackType::Event:      return "E";
        case SQ::TrackType::Fade:       return "F";
        case SQ::TrackType::TimeOfDay:  return "D";
        case SQ::TrackType::Visibility: return "V";
        case SQ::TrackType::TimeScale:  return "S";
        case SQ::TrackType::Text:       return "W";
        default:                        return "?";
    }
}

NodColor kindColor(int kind) {
    switch (kind) {
        case 0: return kBlueHi;
        case 1: return kGreenHi;
        case 2: return kOrange;
        case 3: return kYellow;
        case 4: return kPink;
        default: return kMuted;
    }
}

NodColor channelColor(int ch) {
    static const NodColor c[8] = { rgba(0.90f, 0.32f, 0.32f, 1), rgba(0.40f, 0.82f, 0.35f, 1), rgba(0.30f, 0.55f, 0.95f, 1),
                                   rgba(0.95f, 0.55f, 0.55f, 1), rgba(0.65f, 0.90f, 0.60f, 1), rgba(0.60f, 0.75f, 1.00f, 1),
                                   rgba(0.95f, 0.82f, 0.30f, 1), rgba(0.80f, 0.60f, 0.95f, 1) };
    return (ch >= 0 && ch < 8) ? c[ch] : kText;
}

bool hasChildren(const SQ::Track& t) {
    return t.type == SQ::TrackType::Camera || t.type == SQ::TrackType::Transform;
}

bool keyedOnTrackRow(const SQ::Track& t) {   // single-channel tracks show their keys on the track row
    return t.type == SQ::TrackType::Fade || t.type == SQ::TrackType::TimeOfDay ||
           t.type == SQ::TrackType::Visibility || t.type == SQ::TrackType::TimeScale;
}

bool hasKeyChannels(const SQ::Track& t) { return SQ::channelCount(t.type) > 0; }
bool hasSections(const SQ::Track& t) {
    return t.type == SQ::TrackType::CameraCuts || t.type == SQ::TrackType::Animation || t.type == SQ::TrackType::Text;
}

float valueStep(SQ::TrackType t, int ch) {
    if (t == SQ::TrackType::Fade) return 0.005f;
    if (t == SQ::TrackType::TimeOfDay) return 0.02f;
    if (t == SQ::TrackType::TimeScale) return 0.004f;
    if (t == SQ::TrackType::Camera && ch == SQ::kCamShake) return 0.02f;
    if (t == SQ::TrackType::Transform && ch >= SQ::kXfScaleXY) return 0.005f;
    if (ch == 6) return 0.2f;               // FOV
    if (ch >= 3) return 0.4f;               // rotation
    return 0.04f;                           // metres
}

// Readable value for the outliner value box.
void formatValue(const SQ::Track& t, int ch, float v, char* out, size_t cap) {
    switch (t.type) {
        case SQ::TrackType::TimeOfDay: {
            const int tm = std::clamp(static_cast<int>(v * 60.0f), 0, 24 * 60 - 1);
            std::snprintf(out, cap, "%02d:%02d", tm / 60, tm % 60);
            return;
        }
        case SQ::TrackType::Visibility: std::snprintf(out, cap, "%s", v >= 0.5f ? "Shown" : "Hidden"); return;
        case SQ::TrackType::TimeScale:  std::snprintf(out, cap, "%.2fx", v); return;
        case SQ::TrackType::Transform:
            if (ch >= SQ::kXfScaleXY) { std::snprintf(out, cap, "%.2fx", v); return; }
            break;
        default: break;
    }
    std::snprintf(out, cap, "%.2f", v);
}

// "0123" or "4.10s" depending on the ruler mode.
void formatTime(int frame, int fps, bool secs, char* out, size_t cap) {
    if (secs) std::snprintf(out, cap, "%.2fs", static_cast<double>(frame) / static_cast<double>(fps > 0 ? fps : 30));
    else      std::snprintf(out, cap, "%04d", frame);
}

float clampChannel(SQ::TrackType t, int ch, float v) { return SQ::clampChannelValue(t, ch, v); }

SQ::Interp defInterp(const SQ::Transport& tp) {
    return static_cast<SQ::Interp>(std::min<int>(tp.defaultInterp, SQ::kInterpCount - 1));
}

void clearSelection(SQ::Sequence& q) {
    for (auto& t : q.tracks) {
        for (int c = 0; c < SQ::kMaxChannels; ++c) for (auto& k : t.ch[c].keys) k.selected = false;
        for (auto& s : t.sections) s.selected = false;
        for (auto& e : t.events) e.selected = false;
    }
}

int countSelected(const SQ::Sequence& q) {
    int n = 0;
    for (const auto& t : q.tracks) {
        for (int c = 0; c < SQ::kMaxChannels; ++c) for (const auto& k : t.ch[c].keys) n += k.selected ? 1 : 0;
        for (const auto& s : t.sections) n += s.selected ? 1 : 0;
        for (const auto& e : t.events) n += e.selected ? 1 : 0;
    }
    return n;
}

// Returns how many keys / sections / events were deleted (locked tracks are skipped).
int deleteSelected(SQ::Sequence& q) {
    SQ::undoCheckpoint("Delete selection");
    int n = 0;
    for (auto& t : q.tracks) {
        if (t.locked) continue;
        for (int c = 0; c < SQ::kMaxChannels; ++c) {
            auto& k = t.ch[c].keys;
            const size_t b = k.size();
            k.erase(std::remove_if(k.begin(), k.end(), [](const SQ::Key& a) { return a.selected; }), k.end());
            n += static_cast<int>(b - k.size());
        }
        const size_t s0 = t.sections.size(), e0 = t.events.size();
        t.sections.erase(std::remove_if(t.sections.begin(), t.sections.end(), [](const SQ::Section& s) { return s.selected; }), t.sections.end());
        t.events.erase(std::remove_if(t.events.begin(), t.events.end(), [](const SQ::EventKey& e) { return e.selected; }), t.events.end());
        n += static_cast<int>((s0 - t.sections.size()) + (e0 - t.events.size()));
    }
    if (n > 0) SQ::markDirty();
    return n;
}

void setInterpSelected(SQ::Sequence& q, SQ::Interp ip) {
    SQ::undoCheckpoint("Change interpolation");
    bool any = false;
    for (auto& t : q.tracks) {
        if (t.locked) continue;
        for (int c = 0; c < SQ::kMaxChannels; ++c)
            for (auto& k : t.ch[c].keys) if (k.selected) { k.interp = ip; any = true; }
    }
    if (any) SQ::markDirty();
}

// Copies the selected keys (relative to the earliest one). Returns how many were copied.
int copySelected(const SQ::Sequence& q) {
    int first = SQ::kMaxFrame + 1, n = 0;
    for (const auto& t : q.tracks)
        for (int c = 0; c < SQ::channelCount(t.type) && c < SQ::kMaxChannels; ++c)
            for (const auto& k : t.ch[c].keys) if (k.selected) { first = std::min(first, k.frame); ++n; }
    if (n == 0) return 0;
    g_clip.clear();
    g_clip.reserve(static_cast<size_t>(std::min(n, 4000)));
    for (const auto& t : q.tracks)
        for (int c = 0; c < SQ::channelCount(t.type) && c < SQ::kMaxChannels; ++c)
            for (const auto& k : t.ch[c].keys) {
                if (!k.selected || g_clip.size() >= 4000) continue;
                ClipKey ck; ck.track = t.id; ck.ch = c; ck.dframe = k.frame - first; ck.value = k.value; ck.interp = k.interp;
                g_clip.push_back(ck);
            }
    return static_cast<int>(g_clip.size());
}

// Pastes the clipboard at `frame` onto the same tracks / channels. The pasted keys become the selection.
int pasteAt(SQ::Sequence& q, int frame, std::string& msg) {
    if (g_clip.empty()) { msg = "Nothing copied yet — select keys and press Ctrl+C"; return 0; }
    SQ::undoCheckpoint("Paste keys");
    int n = 0, skipped = 0;
    bool cleared = false;
    for (const auto& ck : g_clip) {
        SQ::Track* t = SQ::findTrack(ck.track);
        if (!t || t->locked || ck.ch < 0 || ck.ch >= SQ::channelCount(t->type)) { ++skipped; continue; }
        if (!cleared) { clearSelection(q); cleared = true; }
        const int f = std::clamp(frame + ck.dframe, -SQ::kMaxFrame, SQ::kMaxFrame);
        auto& keys = t->ch[ck.ch].keys;
        SQ::setKey(t->ch[ck.ch], f, clampChannel(t->type, ck.ch, ck.value), ck.interp, false);
        bool found = false;
        for (auto& k : keys) if (k.frame == f) { k.selected = true; found = true; break; }
        if (found) ++n; else ++skipped;
    }
    char b[96];
    if (skipped > 0) std::snprintf(b, sizeof(b), "Pasted %d key(s) at %04d (%d skipped: track deleted or locked)", n, frame, skipped);
    else std::snprintf(b, sizeof(b), "Pasted %d key(s) at %04d", n, frame);
    msg = b;
    return n;
}

// Snaps a frame to the playhead, marks or the playback range when within `tolPx` pixels.
int snapFrame(const SQ::Sequence& q, int f, int playhead, float pxPerFrame, float tolPx) {
    if (!(pxPerFrame > 0.0f)) return f;
    int best = f;
    float bestD = tolPx;
    auto consider = [&](int c) {
        const float dpx = std::fabs(static_cast<float>(c - f)) * pxPerFrame;
        if (dpx < bestD) { bestD = dpx; best = c; }
    };
    consider(playhead);
    consider(q.startFrame);
    consider(q.endFrame);
    for (int m : q.marks) consider(m);
    return best;
}

// Applies the ghost offset of a key drag: selected keys move by `delta` frames and replace keys they land on.
void commitKeyMove(SQ::Sequence& q, int delta) {
    if (delta == 0) return;
    for (auto& t : q.tracks) {
        if (t.locked) continue;
        for (int c = 0; c < SQ::kMaxChannels; ++c) {
            auto& k = t.ch[c].keys;
            bool any = false;
            for (auto& key : k) if (key.selected) { key.frame = std::clamp(key.frame + delta, -SQ::kMaxFrame, SQ::kMaxFrame); any = true; }
            if (!any) continue;
            // selected keys win collisions
            std::stable_sort(k.begin(), k.end(), [](const SQ::Key& a, const SQ::Key& b) {
                if (a.frame != b.frame) return a.frame < b.frame;
                return a.selected && !b.selected;
            });
            k.erase(std::unique(k.begin(), k.end(), [](const SQ::Key& a, const SQ::Key& b) { return a.frame == b.frame; }), k.end());
        }
        for (auto& e : t.events) if (e.selected) e.frame = std::clamp(e.frame + delta, -SQ::kMaxFrame, SQ::kMaxFrame);
        std::stable_sort(t.events.begin(), t.events.end(), [](const SQ::EventKey& a, const SQ::EventKey& b) { return a.frame < b.frame; });
    }
    SQ::markDirty();
}

int roundFrame(float f) { return static_cast<int>(std::lround(f)); }

void startPlayback(SQ::Sequence& q, SQ::Transport& tp, int dir) {
    if (!g_state.sceneStudioCam) g_state.sceneStudioCam = true;   // the camera needs the studio cam (hidden player + streaming)
    if (dir > 0 && tp.frame >= static_cast<float>(q.endFrame) - 0.5f) tp.frame = static_cast<float>(q.startFrame);
    if (dir < 0 && tp.frame <= static_cast<float>(q.startFrame) + 0.5f) tp.frame = static_cast<float>(q.endFrame);
    tp.dir = dir;
    tp.playing = true;
}

void jumpTo(SQ::Transport& tp, float f, bool restoreAnims) {
    tp.playing = false;
    tp.frame = f;
    if (restoreAnims) {
        SQ::Cmd c; c.type = SQ::CmdType::StopAndRestore;
        SQ::pushCmd(c);
    }
}

// Previous / next key frame on a track (or on every track when trackId == 0).
bool neighbourKey(const SQ::Sequence& q, int trackId, float from, int dir, int& out) {
    bool found = false;
    int best = 0;
    auto consider = [&](int f) {
        if (dir > 0 && static_cast<float>(f) > from + 0.01f && (!found || f < best)) { best = f; found = true; }
        if (dir < 0 && static_cast<float>(f) < from - 0.01f && (!found || f > best)) { best = f; found = true; }
    };
    for (const auto& t : q.tracks) {
        if (trackId && t.id != trackId) continue;
        for (int c = 0; c < SQ::kMaxChannels; ++c) for (const auto& k : t.ch[c].keys) consider(k.frame);
        for (const auto& s : t.sections) { consider(s.start); consider(s.end); }
        for (const auto& e : t.events) consider(e.frame);
    }
    out = best;
    return found;
}

void fitView(const SQ::Sequence& q) {
    const float s = static_cast<float>(q.startFrame), e = static_cast<float>(q.endFrame);
    const float pad = std::max(4.0f, (e - s) * 0.04f);
    g_viewStart = s - pad;
    g_viewEnd = e + pad;
}

void rescaleFps(SQ::Sequence& q, SQ::Transport& tp, int newFps) {
    const int old = q.fps > 0 ? q.fps : 30;
    if (newFps == old) return;
    SQ::undoCheckpoint("Change frame rate");
    const double r = static_cast<double>(newFps) / static_cast<double>(old);
    auto sc = [r](int f) { return static_cast<int>(std::lround(static_cast<double>(f) * r)); };
    for (auto& t : q.tracks) {
        for (int c = 0; c < SQ::kMaxChannels; ++c) for (auto& k : t.ch[c].keys) k.frame = sc(k.frame);
        for (auto& s : t.sections) { s.start = sc(s.start); s.end = std::max(s.start + 1, sc(s.end)); }
        for (auto& e : t.events) e.frame = sc(e.frame);
    }
    for (auto& m : q.marks) m = sc(m);
    q.startFrame = sc(q.startFrame);
    q.endFrame = sc(q.endFrame);
    tp.frame = static_cast<float>(tp.frame * r);
    g_viewStart = static_cast<float>(g_viewStart * r);
    g_viewEnd = static_cast<float>(g_viewEnd * r);
    q.fps = newFps;
    SQ::clampSequence();
    SQ::markDirty();
}

// uid of the item selected in the Scene Studio Outliner (0 = none). g_mutex is held by the UI frame.
int outlinerSelectedUid(const HudSnapshot& hud) {
    const int idx = g_state.sceneSelectedIdx;
    for (const auto& r : hud.sceneOutliner) if (r.realItemIdx == idx) return r.uid;
    return 0;
}

// Why an item cannot take a track of this type (nullptr = it can).
const char* bindRefusal(SQ::TrackType t, const SQ::ItemRef& it) {
    if (t == SQ::TrackType::Transform && it.attached) return "Attached items follow their parent — use the parent";
    if (t == SQ::TrackType::Animation && it.kind != 1 && it.kind != 2) return "Animation tracks need an NPC or animal";
    if (t == SQ::TrackType::Visibility && it.kind == 4) return "FX emitters can't be hidden by a Visibility track";
    return nullptr;
}

// Adds a 3-second text card at `frame` (trimmed so it never overlaps the next card). False when full.
bool addTextCard(SQ::Track& t, int frame, int fps, const char* text) {
    if ((int)t.sections.size() >= SQ::kMaxSections) return false;
    SQ::undoCheckpoint("Add text card");
    SQ::Section s;
    s.start = std::clamp(frame, -SQ::kMaxFrame, SQ::kMaxFrame - 1);
    s.end = std::min(SQ::kMaxFrame, s.start + std::max(6, 3 * (fps > 0 ? fps : 30)));
    for (const auto& o : t.sections) if (o.start > s.start) s.end = std::min(s.end, o.start);   // don't overlap the next card
    s.end = std::max(s.end, s.start + 1);
    s.text = (text && *text) ? text : "New text";
    if (s.text.size() > static_cast<size_t>(SQ::kMaxTextLen)) s.text.resize(SQ::kMaxTextLen);
    t.sections.push_back(std::move(s));
    std::stable_sort(t.sections.begin(), t.sections.end(), [](const SQ::Section& a, const SQ::Section& b) { return a.start < b.start; });
    SQ::markDirty();
    return true;
}

void beginTextEdit(const SQ::Track& t, const SQ::Section& s) {
    g_textEdit.active = true;
    g_textEdit.track = t.id;
    g_textEdit.start = s.start;
    std::snprintf(g_textEdit.buf, sizeof(g_textEdit.buf), "%s", s.text.c_str());
}

// Opens a confirmation popup for a multi-key delete. Small deletes (<= 3 keys) run directly (undo covers them).
void askDeleteKeys(float x, float y, int op, int track, uint32_t mask, int f0, int f1, bool withItems, const char* what, std::string& toast) {
    if (op == 1) {
        const int n = SQ::countKeys(track, mask, f0, f1, withItems);
        if (n <= 0) {
            const SQ::Track* t = track > 0 ? SQ::findTrack(track) : nullptr;
            toast = (t && t->locked) ? std::string("Track is locked: ") + t->name : std::string("No keys there to delete");
            return;
        }
        if (n <= 3) {
            SQ::undoCheckpoint(what);
            const int d = SQ::deleteKeys(track, mask, f0, f1, withItems);
            char b[96]; std::snprintf(b, sizeof(b), "Deleted %d key(s) — press Z (or Undo) to bring them back", d);
            toast = b;
            return;
        }
        g_confirm = Confirm{};
        g_confirm.op = 1; g_confirm.track = track; g_confirm.mask = mask; g_confirm.f0 = f0; g_confirm.f1 = f1; g_confirm.withItems = withItems;
        std::snprintf(g_confirm.label, sizeof(g_confirm.label), "%s", what);
        char b[96]; std::snprintf(b, sizeof(b), "Delete %d keys? (%s)", n, what);
        openPopup(x, y, PK_Confirm, { b, "Yes, delete them (Z undoes)", "Cancel" }, { -1, 1, 0 });
        return;
    }
    const SQ::Track* t = SQ::findTrack(track);
    if (!t) return;
    int n = 0;
    for (int c = 0; c < SQ::kMaxChannels; ++c) n += static_cast<int>(t->ch[c].keys.size());
    n += static_cast<int>(t->sections.size() + t->events.size());
    g_confirm = Confirm{};
    g_confirm.op = op; g_confirm.track = track;
    std::snprintf(g_confirm.label, sizeof(g_confirm.label), "%s", what);
    char b[112];
    if (op == 2) std::snprintf(b, sizeof(b), "Delete track '%.30s' (%d keys)?", t->name, n);
    else         std::snprintf(b, sizeof(b), "Clear all %d keys on '%.30s'?", n, t->name);
    if (op == 3 && n == 0) { toast = "That track has no keys"; return; }
    openPopup(x, y, PK_Confirm, { b, op == 2 ? "Yes, delete the track (Z undoes)" : "Yes, clear it (Z undoes)", "Cancel" }, { -1, 1, 0 });
}

// Adds an animation section from the Details > Animation Library pick.
bool addAnimSectionFromLibrary(SQ::Track& t, int frame, int fps, std::string& msg) {
    shades::animlib::Pick pick;
    if (!shades::animlib::getResult(g_state.sceneAnimLibIdx, pick) || pick.dict.empty() || pick.clip.empty()) {
        msg = "Pick a clip in Details > Animation Library first (select the actor)";
        return false;
    }
    if ((int)t.sections.size() >= SQ::kMaxSections) { msg = "Section limit reached"; return false; }
    SQ::undoCheckpoint("Add animation section");
    SQ::Section s;
    s.start = frame;
    const float secs = (pick.seconds > 0.05f) ? pick.seconds : 3.0f;
    s.end = frame + std::max(6, static_cast<int>(std::lround(secs * static_cast<float>(fps))));
    s.dict = pick.dict;
    s.clip = pick.clip;
    s.loop = g_state.sceneAnimLibLoop;
    s.clipSecs = pick.seconds;
    t.sections.push_back(std::move(s));
    std::stable_sort(t.sections.begin(), t.sections.end(), [](const SQ::Section& a, const SQ::Section& b) { return a.start < b.start; });
    SQ::markDirty();
    msg = "Added animation section: " + pick.clip;
    return true;
}

// Adds a camera cut at `frame` for `camId`, trimming the cut it lands in (UE behaviour).
void addCut(SQ::Sequence& q, SQ::Track& cuts, int frame, int camId) {
    if ((int)cuts.sections.size() >= SQ::kMaxSections) return;
    SQ::undoCheckpoint("Add camera cut");
    int end = q.endFrame;
    for (auto& s : cuts.sections) {
        if (s.start <= frame && s.end > frame) {
            if (s.start == frame) { s.camTrackId = camId; SQ::markDirty(); return; }
            end = s.end;
            s.end = frame;
        } else if (s.start > frame) {
            end = std::min(end, s.start);
        }
    }
    SQ::Section n;
    n.start = frame;
    n.end = std::max(frame + 1, end);
    n.camTrackId = camId;
    cuts.sections.push_back(n);
    std::stable_sort(cuts.sections.begin(), cuts.sections.end(), [](const SQ::Section& a, const SQ::Section& b) { return a.start < b.start; });
    SQ::markDirty();
}

void keyTrackNow(SQ::Sequence& q, SQ::Transport& tp, SQ::Track& t, int frame) {
    if (t.locked) { toastLater(std::string("Track is locked: ") + t.name); return; }
    switch (t.type) {
        case SQ::TrackType::Camera: {
            SQ::Cmd c; c.type = SQ::CmdType::KeyCameraFromView; c.trackId = t.id; c.frame = frame;
            SQ::pushCmd(c);
            break;
        }
        case SQ::TrackType::Transform: {
            SQ::Cmd c; c.type = SQ::CmdType::KeyTransformFromItem; c.trackId = t.id; c.frame = frame;
            SQ::pushCmd(c);
            break;
        }
        case SQ::TrackType::Fade:
        case SQ::TrackType::TimeOfDay:
        case SQ::TrackType::TimeScale: {
            SQ::undoCheckpoint("Add key");
            const float v = SQ::evalCurve(t.ch[0], static_cast<float>(frame), SQ::channelDefault(t.type, 0));
            SQ::setKey(t.ch[0], frame, clampChannel(t.type, 0, v), defInterp(tp));
            break;
        }
        case SQ::TrackType::Visibility: {
            // Key the item's current visibility (or the curve's value when the item is gone)
            float v = SQ::evalCurve(t.ch[0], static_cast<float>(frame), 1.0f);
            if (const SQ::ItemRef* ir = SQ::findItemRef(t.bindUid)) v = ir->visible ? 1.0f : 0.0f;
            SQ::undoCheckpoint("Add visibility key");
            SQ::setKey(t.ch[0], frame, v >= 0.5f ? 1.0f : 0.0f, SQ::Interp::Constant, false);
            break;
        }
        case SQ::TrackType::Text: {
            if (addTextCard(t, frame, q.fps, nullptr)) {
                for (const auto& s : t.sections) if (s.start == frame) { beginTextEdit(t, s); g_textEdit.buf[0] = '\0'; break; }
                g_searchFocus = false;
                toastLater("Type the text, then Enter to save (Esc cancels)");
            } else {
                toastLater("Text card limit reached on this track");
            }
            break;
        }
        case SQ::TrackType::Animation: {
            std::string msg;
            addAnimSectionFromLibrary(t, frame, q.fps, msg);
            toastLater(msg);
            break;
        }
        case SQ::TrackType::CameraCuts: {
            int camId = 0;
            if (const SQ::Track* sel = SQ::findTrack(tp.selTrackId); sel && sel->type == SQ::TrackType::Camera) camId = sel->id;
            if (!camId) for (const auto& o : q.tracks) if (o.type == SQ::TrackType::Camera) { camId = o.id; break; }
            if (!camId) { toastLater("Add a camera first (+ Camera)"); break; }
            addCut(q, t, frame, camId);
            break;
        }
        case SQ::TrackType::Event: {
            if ((int)t.events.size() < SQ::kMaxEvents) {
                SQ::undoCheckpoint("Add event");
                SQ::EventKey e; e.frame = frame; e.type = 0;
                t.events.push_back(e);
                std::stable_sort(t.events.begin(), t.events.end(), [](const SQ::EventKey& a, const SQ::EventKey& b) { return a.frame < b.frame; });
                SQ::markDirty();
            }
            break;
        }
        default: break;
    }
}

void openPopup(float x, float y, int kind, std::vector<std::string> items, std::vector<int> ids, int track, int ch, int frame, int idx) {
    g_pop.open = true;
    g_pop.x = x; g_pop.y = y;
    g_pop.kind = kind;
    g_pop.items = std::move(items);
    g_pop.ids = std::move(ids);
    g_pop.track = track; g_pop.ch = ch; g_pop.frame = frame; g_pop.idx = idx;
}

struct Row {
    int trackIdx = 0;
    int ch = -1;        // -1 = track row
};
std::vector<Row> g_rows;   // rebuilt every frame, capacity kept (no per-frame allocation)

// Draws one line of text centred / left-aligned with an optional shadow, wrapping once at a space if too wide.
void drawCardText(const NodDrawApi* d, float x, float y, float maxW, float sz, NodColor c, const char* txt, bool center, float sc) {
    char a[256], b[256];
    std::snprintf(a, sizeof(a), "%s", txt);
    b[0] = '\0';
    if (d->measureText(d->user, sz, a) > maxW) {
        const size_t len = std::strlen(a);
        size_t cut = 0;
        for (size_t i = len / 2, j = len / 2; ; ) {   // the space nearest the middle
            if (i < len && a[i] == ' ') { cut = i; break; }
            if (j > 0 && a[j] == ' ') { cut = j; break; }
            if (i >= len && j == 0) break;
            if (i < len) ++i;
            if (j > 0) --j;
        }
        if (cut > 0) { std::snprintf(b, sizeof(b), "%s", a + cut + 1); a[cut] = '\0'; }
    }
    const NodColor sh = rgba(0, 0, 0, 0.85f * c.a);
    const char* lines[2] = { a, b };
    for (int i = 0; i < 2; ++i) {
        if (!lines[i][0]) continue;
        const float ly = y + static_cast<float>(i) * sz * 1.25f;
        if (center) {
            const float tw = std::min(maxW, d->measureText(d->user, sz, lines[i]));
            textFit(d, x - tw * 0.5f + 1.5f * sc, ly + 1.5f * sc, maxW, sz, sh, lines[i]);
            textFit(d, x - tw * 0.5f, ly, maxW, sz, c, lines[i]);
        } else {
            textFit(d, x + 1.5f * sc, ly + 1.5f * sc, maxW, sz, sh, lines[i]);
            textFit(d, x, ly, maxW, sz, c, lines[i]);
        }
    }
}

// Text cards for the current frame (Guard held). Pure drawing, no natives.
void drawTextCards(const NodDrawApi* d, float W, float H, float sc, const SQ::Sequence& q, float frame, bool letterbox) {
    const int fps = q.fps > 0 ? q.fps : 30;
    const float bar = letterbox ? std::max(0.0f, (H - W / 2.39f) * 0.5f) : 0.0f;
    int drawn = 0;
    for (const auto& t : q.tracks) {
        if (t.type != SQ::TrackType::Text || t.muted || drawn >= 4) continue;
        for (const auto& s : t.sections) {
            if (frame < static_cast<float>(s.start) || frame >= static_cast<float>(s.end) || s.text.empty()) continue;
            const float len = static_cast<float>(s.end - s.start);
            const float edge = std::max(1.0f, std::min(0.35f * static_cast<float>(fps), len / 3.0f));
            const float a = std::clamp(std::min(frame - static_cast<float>(s.start), static_cast<float>(s.end) - frame) / edge, 0.0f, 1.0f);
            const char* txt = s.text.c_str();
            switch (s.style) {
                case 1: {   // Title card
                    const float sz = 34.0f * sc;
                    drawCardText(d, W * 0.5f, H * 0.5f - sz * 0.75f, W * 0.8f, sz, rgba(1, 1, 1, a), txt, true, sc);
                    break;
                }
                case 2: {   // Lower third
                    const float sz = 18.0f * sc;
                    const float bx = W * 0.07f, by = H - bar - 150.0f * sc;
                    const float tw = std::min(W * 0.5f, d->measureText(d->user, sz, txt)) + 24.0f * sc;
                    d->fillRect(d->user, bx, by, tw, sz * 2.0f, rgba(0, 0, 0, 0.55f * a), 3.0f * sc);
                    d->fillRect(d->user, bx, by, 4.0f * sc, sz * 2.0f, withA(kOrange, a), 0.0f);
                    textFit(d, bx + 14.0f * sc, by + sz * 0.45f, W * 0.5f, sz, rgba(1, 1, 1, a), txt);
                    break;
                }
                default: {  // Subtitle
                    const float sz = 20.0f * sc;
                    const float tw = std::min(W * 0.8f, d->measureText(d->user, sz, txt));
                    const bool twoLines = d->measureText(d->user, sz, txt) > W * 0.8f;
                    const float bh = sz * (twoLines ? 2.6f : 1.5f);
                    const float by = H - bar - 40.0f * sc - bh;
                    d->fillRect(d->user, W * 0.5f - tw * 0.5f - 12.0f * sc, by, tw + 24.0f * sc, bh, rgba(0, 0, 0, 0.5f * a), 4.0f * sc);
                    drawCardText(d, W * 0.5f, by + sz * 0.25f, W * 0.8f, sz, rgba(1, 1, 1, a), txt, true, sc);
                    break;
                }
            }
            ++drawn;
            break;   // one card per track at a time
        }
    }
}

} // namespace

// ============================================================================
// Public
// ============================================================================
bool cinemaActive() {
    SQ::Guard g(800);
    return g && SQ::transport().cinema;
}

void togglePlay() {
    SQ::Guard g(3000);
    if (!g) return;
    auto& tp = SQ::transport();
    if (tp.playing) tp.playing = false;
    else startPlayback(SQ::seq(), tp, 1);
}

bool statusLine(char* buf, size_t cap, bool& playing) {
    SQ::Guard g(1500);
    if (!g || !buf || cap == 0) return false;
    const auto& q = SQ::seq();
    const auto& tp = SQ::transport();
    playing = tp.playing;
    if (q.tracks.empty()) return false;
    std::snprintf(buf, cap, "%s %04d / %04d", tp.playing ? "||" : ">", roundFrame(tp.frame), q.endFrame);
    return true;
}

void onClose() {
    g_drag = Drag::None;
    g_pop.open = false;
    g_searchFocus = false;
    g_picker.open = false;
    g_textEdit.active = false;
    g_confirm = Confirm{};
}

bool wantsKeyboard() {
    return g_searchFocus || g_textEdit.active;
}

void renderViewOverlay(const NodDrawApi* d, const NodInput* in, bool menuVisible) {
    if (!d || !in) return;
    SQ::Guard g(800);
    if (!g) return;
    const auto& tp = SQ::transport();
    const float fade = tp.fade;
    const bool live = tp.camLive, cinema = tp.cinema, letterbox = tp.letterbox;
    if (!(live || tp.playing) || cinema) return;   // cinema mode draws its own overlay
    const float W = in->screenW, H = in->screenH;
    const bool bars = !menuVisible && letterbox && live;
    if (bars) {
        const float bar = std::max(0.0f, (H - W / 2.39f) * 0.5f);
        if (bar > 1.0f) {
            d->fillRect(d->user, 0.0f, 0.0f, W, bar, kBlack, 0.0f);
            d->fillRect(d->user, 0.0f, H - bar, W, bar, kBlack, 0.0f);
        }
    }
    if (live && fade > 0.002f) d->fillRect(d->user, 0.0f, 0.0f, W, H, rgba(0, 0, 0, std::clamp(fade, 0.0f, 1.0f)), 0.0f);
    if (!menuVisible) drawTextCards(d, W, H, std::clamp(in->dpiScale, 0.75f, 2.0f), SQ::seq(), tp.frame, bars);
}

bool renderCinema(const NodDrawApi* d, const NodInput* in, float sc) {
    if (!d || !in) return false;
    SQ::Guard g(1500);
    if (!g) return false;
    auto& q = SQ::seq();
    auto& tp = SQ::transport();
    if (!tp.cinema) return false;

    const float W = in->screenW, H = in->screenH;
    if (tp.letterbox) {
        const float bar = std::max(0.0f, (H - W / 2.39f) * 0.5f);
        if (bar > 1.0f) {
            d->fillRect(d->user, 0.0f, 0.0f, W, bar, kBlack, 0.0f);
            d->fillRect(d->user, 0.0f, H - bar, W, bar, kBlack, 0.0f);
        }
    }
    if (tp.fade > 0.002f) d->fillRect(d->user, 0.0f, 0.0f, W, H, rgba(0, 0, 0, std::clamp(tp.fade, 0.0f, 1.0f)), 0.0f);
    drawTextCards(d, W, H, sc, q, tp.frame, tp.letterbox);

    // Controls: Space play/pause, Esc / Backspace exit
    const uint64_t now = GetTickCount64();
    if (std::fabs(in->mouseX - g_cinemaMx) > 2.0f || std::fabs(in->mouseY - g_cinemaMy) > 2.0f) {
        g_cinemaMx = in->mouseX; g_cinemaMy = in->mouseY;
        g_cinemaHintUntil = now + 2500;
    }
    if (keyEdge(VK_SPACE)) {
        if (tp.playing) tp.playing = false; else startPlayback(q, tp, 1);
        g_cinemaHintUntil = now + 2500;
    }
    bool exit = keyEdge(VK_ESCAPE);
    exit = keyEdge(VK_BACK) || exit;
    // Reaching the end of a non-looping sequence leaves the preview (like UE's fullscreen play)
    if (g_cinemaWasPlaying && !tp.playing && !tp.loop && tp.frame >= static_cast<float>(q.endFrame) - 0.5f) exit = true;
    g_cinemaWasPlaying = tp.playing;
    if (exit) {
        tp.cinema = false;
        tp.playing = false;
        g_cinemaWasPlaying = false;
        return false;
    }
    if (now < g_cinemaHintUntil || !tp.playing) {
        char hb[128];
        std::snprintf(hb, sizeof(hb), "CINEMATIC PREVIEW (BETA)   %04d / %04d   Space: Play/Pause   Esc: Exit", roundFrame(tp.frame), q.endFrame);
        const float tw = d->measureText(d->user, 10.0f * sc, hb) + 20.0f * sc;
        const float bx = (W - tw) * 0.5f, by = H - 40.0f * sc;
        d->fillRect(d->user, bx, by, tw, 22.0f * sc, rgba(0, 0, 0, 0.65f), 4.0f * sc);
        textCenter(d, W * 0.5f, by + 5.5f * sc, 10.0f * sc, kText, hb);
    }
    return true;
}

void render(const NodDrawApi* d, const NodInput* in, const HudSnapshot& hud,
            float x, float y, float w, float h, float sc, bool inputEnabled)
{
    if (!g_deferredToast.empty()) {   // from last frame, now that no sequencer lock is held
        std::string m;
        m.swap(g_deferredToast);
        toastUnderUiLock(m);
    }
    g_tip = nullptr;
    if (!d || !in || w < 200.0f || h < 80.0f) return;

    d->fillRect(d->user, x, y, w, h, kPanel, 0.0f);
    d->fillRect(d->user, x, y, w, 2.0f * sc, kBlue, 0.0f);

    SQ::Guard guard(4000);
    if (!guard) {
        textCenter(d, x + w * 0.5f, y + h * 0.5f - 6.0f * sc, 10.0f * sc, kMuted, "Sequencer busy...");
        return;
    }
    auto& q = SQ::seq();
    auto& tp = SQ::transport();
    const int fps = (q.fps > 0) ? q.fps : 30;

    const bool hasPtr = inputEnabled && in->hasPointer != 0;
    const float mx = in->mouseX, my = in->mouseY;
    const bool hoverPanel = hasPtr && hitRect(mx, my, x, y, w, h);
    const bool popupHover = g_pop.open && hasPtr;
    bool lmbPressed = hasPtr && in->mousePressed != 0;
    const bool lmbDown = in->mouseDown != 0;
    const bool rmbDown = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    const bool rmbPressed = hasPtr && rmbDown && !g_prevRmb;
    g_prevRmb = rmbDown;
    const bool mmbDown = (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
    const bool mmbPressed = hasPtr && mmbDown && !g_prevMmb;
    g_prevMmb = mmbDown;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;

    if (!g_viewInit) { fitView(q); g_viewInit = true; }

    // ---- Geometry ----
    const float toolH = 28.0f * sc;
    const float hdrH = 26.0f * sc;
    const float trnH = 28.0f * sc;
    const float rowH = 20.0f * sc;
    const float outW = std::clamp(w * 0.30f, 230.0f * sc, 340.0f * sc);
    const float sbW = 8.0f * sc;
    const float tlX = x + outW;
    const float tlW = std::max(40.0f, w - outW - sbW);
    const float rulerY = y + toolH;
    const float rowsY = rulerY + hdrH;
    const float rowsH = std::max(rowH, h - toolH - hdrH - trnH);
    const float trnY = y + h - trnH;

    float span = std::max(10.0f, g_viewEnd - g_viewStart);
    auto f2x = [&](float f) { return tlX + (f - g_viewStart) / span * tlW; };
    auto x2f = [&](float px) { return g_viewStart + (px - tlX) / tlW * span; };
    const float curFrame = tp.frame;
    const int curF = roundFrame(curFrame);
    std::string toast;

    // Popup swallows clicks outside its own rect (handled at the end)
    bool popupEatsClick = false;
    if (g_pop.open && (lmbPressed || rmbPressed)) {
        const float pw = 250.0f * sc, ph = static_cast<float>(g_pop.items.size()) * 19.0f * sc + 6.0f * sc;
        if (!hitRect(mx, my, g_pop.x, g_pop.y, pw, ph)) { g_pop.open = false; popupEatsClick = true; }
    }
    if (g_pop.open) lmbPressed = false;          // clicks go to the popup only
    if (popupEatsClick) lmbPressed = false;

    // Outliner item picker (drawn last): swallows clicks inside its box, a click outside closes it
    int pkCount = 0;
    const SQ::ItemRef* pkItems = SQ::itemRefs(pkCount);
    const float pkW = 340.0f * sc, pkRowH = 20.0f * sc, pkHdrH = 52.0f * sc;
    const float pkH = std::min(std::max(140.0f * sc, in->screenH * 0.45f), pkHdrH + static_cast<float>(std::max(1, pkCount)) * pkRowH + 10.0f * sc);
    bool pickerHover = false;
    if (g_picker.open) {
        g_picker.x = std::clamp(g_picker.x, 0.0f, std::max(0.0f, in->screenW - pkW));
        g_picker.y = std::clamp(g_picker.y, 0.0f, std::max(0.0f, in->screenH - pkH));
        pickerHover = hasPtr && hitRect(mx, my, g_picker.x, g_picker.y, pkW, pkH);
        if (!g_pop.open && (lmbPressed || rmbPressed) && !pickerHover) { g_picker.open = false; lmbPressed = false; popupEatsClick = true; }
    }
    const bool pickerClick = g_picker.open && pickerHover && lmbPressed;
    if (pickerHover) lmbPressed = false;           // the timeline under the picker never sees it
    const bool overlayHover = g_pop.open || pickerHover;
    const bool rmbUsable = rmbPressed && !popupEatsClick && !g_pop.open && !pickerHover;

    auto button = [&](float bx, float by, float bw, float bh, const char* label, NodColor accent, bool active) -> bool {
        const bool hov = hasPtr && !overlayHover && hitRect(mx, my, bx, by, bw, bh);
        d->fillRect(d->user, bx, by, bw, bh, active ? withA(accent, 0.34f) : (hov ? kRaisedHi : kRaised), 3.0f * sc);
        d->strokeRect(d->user, bx, by, bw, bh, active ? withA(accent, 0.9f) : (hov ? withA(kText, 0.35f) : kBorder), 1.0f, 3.0f * sc);
        const float tw = d->measureText(d->user, 9.2f * sc, label);
        if (tw <= bw - 6.0f * sc) d->drawText(d->user, bx + (bw - tw) * 0.5f, by + (bh - 9.4f * sc) * 0.5f, 9.2f * sc, (active || hov) ? kText : withA(kText, 0.88f), label);
        else textFit(d, bx + 3.0f * sc, by + (bh - 9.4f * sc) * 0.5f, bw - 6.0f * sc, 9.2f * sc, kText, label);
        return hov && lmbPressed;
    };
    auto hovered = [&](float bx, float by, float bw, float bh) { return hasPtr && !overlayHover && hitRect(mx, my, bx, by, bw, bh); };
    auto openPicker = [&](float px, float py, int rebindTrack) {
        g_picker.open = true;
        g_picker.x = px; g_picker.y = py;
        g_picker.rebindTrack = rebindTrack;
        g_picker.scroll = 0.0f;
        g_pop.open = false;
    };
    auto doUndo = [&](bool redoIt) {
        char lb[40] = "";
        g_drag = Drag::None;
        g_textEdit.active = false;
        if (redoIt ? SQ::redo(lb, sizeof(lb)) : SQ::undo(lb, sizeof(lb))) toast = std::string(redoIt ? "Sequencer redo: " : "Sequencer undo: ") + lb;
        else toast = redoIt ? "Nothing to redo in the Sequencer" : "Nothing to undo in the Sequencer";
    };

    // ========================================================================
    // 1. Toolbar (buttons shrink on narrow docks)
    // ========================================================================
    {
        d->fillRect(d->user, x, y + 2.0f * sc, w, toolH - 2.0f * sc, kChrome, 0.0f);
        d->drawLine(d->user, x, y + toolH, x + w, y + toolH, 1.0f, kSeam);
        const float by = y + 5.0f * sc, bh = toolH - 9.0f * sc;
        const float ts = std::clamp((w - 150.0f * sc) / (900.0f * sc), 0.6f, 1.0f);
        auto BW = [&](float px) { return px * sc * ts; };
        const float gap = 4.0f * sc * ts;
        float bx = x + 6.0f * sc;
        auto sep = [&]() {
            d->drawLine(d->user, bx, by + 2.0f * sc, bx, by + bh - 2.0f * sc, 1.0f, kBorder);
            bx += 5.0f * sc;
        };
        tip(hovered(bx, by, BW(74), bh), "Add a camera track keyed from the current view. Turn on Perspective and fly to frame the shot first.");
        if (button(bx, by, BW(74), bh, "+ Camera", kGreen, false)) {
            SQ::Cmd c; c.type = SQ::CmdType::NewCameraFromView; c.frame = curF;
            SQ::pushCmd(c);
            if (!g_state.sceneStudioCam) toast = "Tip: turn on Perspective (studio camera) and fly to frame the shot";
        }
        bx += BW(74) + gap;
        tip(hovered(bx, by, BW(64), bh), "Add tracks for any scene item in the Outliner: move / rotate / resize it, hide it, or play animations.");
        if (button(bx, by, BW(64), bh, "+ Item v", kGreen, g_picker.open && g_picker.rebindTrack == 0)) {
            if (g_picker.open) g_picker.open = false;
            else openPicker(bx, by + bh + 2.0f * sc, 0);
        }
        bx += BW(64) + gap;
        tip(hovered(bx, by, BW(58), bh), "Add a key on the selected track at the playhead (K or Enter). Cameras key the current view, items key their current pose.");
        if (button(bx, by, BW(58), bh, "Key (K)", kOrange, false)) {
            if (SQ::Track* t = SQ::findTrack(tp.selTrackId)) keyTrackNow(q, tp, *t, curF);
            else toast = "Select a track first (click its name), then Key";
        }
        bx += BW(58) + gap;
        sep();
        static char s_undoTip[96], s_redoTip[96];
        std::snprintf(s_undoTip, sizeof(s_undoTip), "Undo the last Sequencer edit (Z over the timeline). %d step(s) available.", SQ::undoDepth());
        std::snprintf(s_redoTip, sizeof(s_redoTip), "Redo (Shift+Z over the timeline). %d step(s) available.", SQ::redoDepth());
        tip(hovered(bx, by, BW(46), bh), s_undoTip);
        if (button(bx, by, BW(46), bh, "Undo", kBlue, false)) doUndo(false);
        bx += BW(46) + gap;
        tip(hovered(bx, by, BW(46), bh), s_redoTip);
        if (button(bx, by, BW(46), bh, "Redo", kBlue, false)) doUndo(true);
        bx += BW(46) + gap;
        sep();
        tip(hovered(bx, by, BW(70), bh), "Auto Key: moving a bound scene item while stopped keys it at the playhead.");
        if (button(bx, by, BW(70), bh, "Auto Key", kRed, tp.autoKey)) tp.autoKey = !tp.autoKey;
        if (tp.autoKey) d->fillRect(d->user, bx + 5.0f * sc, by + bh * 0.5f - 3.0f * sc, 6.0f * sc, 6.0f * sc, kRed, 3.0f * sc);
        bx += BW(70) + gap;
        tip(hovered(bx, by, BW(48), bh), "Snap: scrub to whole frames, and dragged keys / sections snap to the playhead, marks and range ends.");
        if (button(bx, by, BW(48), bh, "Snap", kBlue, tp.snap)) tp.snap = !tp.snap;
        bx += BW(48) + gap;
        char fpsBuf[16]; std::snprintf(fpsBuf, sizeof(fpsBuf), "%d fps v", fps);
        tip(hovered(bx, by, BW(58), bh), "Frame rate of the sequence. Changing it rescales every key so timing stays the same.");
        if (button(bx, by, BW(58), bh, fpsBuf, kBlue, false)) {
            openPopup(bx, by + bh + 2.0f * sc, PK_FpsMenu, { "24 fps (film)", "25 fps (PAL)", "30 fps", "48 fps", "50 fps", "60 fps" }, { 24, 25, 30, 48, 50, 60 });
        }
        bx += BW(58) + gap;
        char ipBuf[32]; std::snprintf(ipBuf, sizeof(ipBuf), "%s v", SQ::interpName(std::min<int>(tp.defaultInterp, SQ::kInterpCount - 1)));
        tip(hovered(bx, by, BW(84), bh), "Easing for new keys (and for the selected keys when you pick one): Cubic, Linear, Constant, Ease In / Out / In-Out.");
        if (button(bx, by, BW(84), bh, ipBuf, kBlue, false)) {
            std::vector<std::string> it; std::vector<int> ids;
            for (int i = 0; i < SQ::kInterpCount; ++i) { it.emplace_back(SQ::interpName(i)); ids.push_back(i); }
            openPopup(bx, by + bh + 2.0f * sc, PK_InterpMenu, std::move(it), std::move(ids));
        }
        bx += BW(84) + gap;
        sep();
        tip(hovered(bx, by, BW(74), bh), "Cam Lock: look through the sequencer camera while stopped / scrubbing. Moving with WASD unlocks it to pilot.");
        if (button(bx, by, BW(74), bh, tp.lockCam ? "Cam Lock: ON" : "Cam Lock: OFF", kBlueHi, tp.lockCam)) tp.lockCam = !tp.lockCam;
        bx += BW(74) + gap;
        tip(hovered(bx, by, BW(82), bh), "Script camera supports roll and FOV. Studio camera is the fallback (pitch / yaw only).");
        if (button(bx, by, BW(82), bh, tp.camMode == SQ::CamMode::ScriptCam ? "Cam: Script" : "Cam: Studio", kViolet, tp.camMode == SQ::CamMode::ScriptCam)) {
            tp.camMode = (tp.camMode == SQ::CamMode::ScriptCam) ? SQ::CamMode::StudioCam : SQ::CamMode::ScriptCam;
        }
        bx += BW(82) + gap;
        tip(hovered(bx, by, BW(50), bh), "Cinematic 2.39:1 letterbox bars while the camera is live (menu closed) and in Cinema.");
        if (button(bx, by, BW(50), bh, "2.39:1", kMuted, tp.letterbox)) tp.letterbox = !tp.letterbox;
        bx += BW(50) + gap;
        tip(hovered(bx, by, BW(76), bh), "Fullscreen preview from the start of the range. Space plays / pauses, Esc exits.");
        if (button(bx, by, BW(76), bh, "Cinema >", kGreen, false)) {
            if (q.tracks.empty()) toast = "Add a camera first (+ Camera)";
            else {
                tp.cinema = true;
                g_cinemaHintUntil = GetTickCount64() + 3000;
                g_cinemaWasPlaying = false;
                tp.frame = static_cast<float>(q.startFrame);
                startPlayback(q, tp, 1);
            }
        }
        bx += BW(76) + gap;

        // Right: BETA badge + live status
        const float bw = 40.0f * sc;
        const float rx = x + w - bw - 6.0f * sc;
        d->fillRect(d->user, rx, by + 1.0f * sc, bw, bh - 2.0f * sc, withA(kOrange, 0.22f), 3.0f * sc);
        d->strokeRect(d->user, rx, by + 1.0f * sc, bw, bh - 2.0f * sc, kOrange, 1.0f, 3.0f * sc);
        textCenter(d, rx + bw * 0.5f, by + (bh - 9.0f * sc) * 0.5f, 8.6f * sc, kOrange, "BETA");
        const float stW = rx - bx - 10.0f * sc;
        if (stW > 40.0f * sc) {
            const NodColor stc = tp.camLive ? (tp.camScript ? kGreenHi : kYellow) : kMuted;
            textFit(d, bx + 4.0f * sc, by + (bh - 9.0f * sc) * 0.5f, stW, 8.8f * sc, stc, tp.status[0] ? tp.status : "Ready");
        }
    }

    // ========================================================================
    // 2. Build visible rows (filtered)
    // ========================================================================
    auto& rows = g_rows;
    rows.clear();
    if (rows.capacity() < static_cast<size_t>(SQ::kMaxTracks * (SQ::kMaxChannels + 1))) rows.reserve(SQ::kMaxTracks * (SQ::kMaxChannels + 1));
    for (int i = 0; i < (int)q.tracks.size(); ++i) {
        const auto& t = q.tracks[i];
        if (g_search[0] && !containsCI(t.name, g_search) && !containsCI(SQ::trackTypeName(t.type), g_search)) continue;
        rows.push_back(Row{ i, -1 });
        if (t.expanded && hasChildren(t)) {
            for (int c = 0; c < SQ::channelCount(t.type); ++c) rows.push_back(Row{ i, c });
        }
    }
    const float contentH = static_cast<float>(rows.size()) * rowH;
    const float maxScroll = std::max(0.0f, contentH - rowsH);
    g_scrollY = std::clamp(g_scrollY, 0.0f, maxScroll);

    // ========================================================================
    // 3. Mouse wheel: scroll rows / Ctrl zoom / Shift pan
    // ========================================================================
    if (pickerHover && !g_pop.open && std::fabs(in->mouseWheel) > 0.01f) {
        const float maxPk = std::max(0.0f, static_cast<float>(pkCount) * pkRowH - (pkH - pkHdrH - 10.0f * sc));
        g_picker.scroll = std::clamp(g_picker.scroll - in->mouseWheel * pkRowH * 3.0f, 0.0f, maxPk);
    } else if (hoverPanel && !overlayHover && std::fabs(in->mouseWheel) > 0.01f && my >= rulerY && my < trnY + trnH) {
        if (ctrl && mx >= tlX) {
            const float pivot = x2f(mx);
            const float factor = (in->mouseWheel > 0.0f) ? 0.8f : 1.25f;
            float ns = std::clamp(span * factor, 10.0f, static_cast<float>(SQ::kMaxFrame));
            g_viewStart = pivot - (pivot - g_viewStart) * (ns / span);
            g_viewEnd = g_viewStart + ns;
        } else if (shift && mx >= tlX) {
            const float pan = span * 0.12f * (in->mouseWheel > 0.0f ? -1.0f : 1.0f);
            g_viewStart += pan; g_viewEnd += pan;
        } else {
            g_scrollY = std::clamp(g_scrollY - in->mouseWheel * rowH * 3.0f, 0.0f, maxScroll);
        }
        span = std::max(10.0f, g_viewEnd - g_viewStart);
    }

    // ========================================================================
    // 4. Outliner header (+ Track, search, current frame) and the time ruler
    // ========================================================================
    {
        d->fillRect(d->user, x, rulerY, outW, hdrH, kChrome, 0.0f);
        const float by = rulerY + 4.0f * sc, bh = hdrH - 8.0f * sc;
        tip(hovered(x + 6.0f * sc, by, 66.0f * sc, bh), "Add a track: cameras, Outliner items (move / scale / hide / animate), events, fade, time of day, slow motion, text cards.");
        if (button(x + 6.0f * sc, by, 66.0f * sc, bh, "+ Track v", kGreen, false)) {
            openPopup(x + 6.0f * sc, by + bh + 2.0f * sc, PK_AddTrack,
                      { "Cine Camera (from view)", "Camera Cuts", "Outliner Item... (pick from list)", "Transform (selected item)",
                        "Visibility (selected item)", "Animation (selected actor)", "Event", "Fade To Black",
                        "Time of Day", "Slow Motion (time scale)", "Text Cards / Subtitles" },
                      { 0, 1, 7, 2, 8, 3, 4, 5, 6, 9, 10 });
        }
        // search box
        const float sx = x + 76.0f * sc, sw = std::max(40.0f * sc, outW - 76.0f * sc - 58.0f * sc);
        const bool sHov = hasPtr && !overlayHover && hitRect(mx, my, sx, by, sw, bh);
        d->fillRect(d->user, sx, by, sw, bh, kInput, 3.0f * sc);
        d->strokeRect(d->user, sx, by, sw, bh, g_searchFocus ? kBlueHi : (sHov ? withA(kText, 0.35f) : kBorder), 1.0f, 3.0f * sc);
        if (sHov && lmbPressed) { g_searchFocus = true; g_textEdit.active = false; }
        else if (lmbPressed && !sHov) g_searchFocus = false;
        if (g_searchFocus && !g_textEdit.active) pollSearch();
        tip(sHov, "Filter tracks by name or type. Click, type, Enter to finish.");
        char sb[48];
        std::snprintf(sb, sizeof(sb), "%s%s", g_search[0] ? g_search : (g_searchFocus ? "" : "Search Tracks"), g_searchFocus ? "_" : "");
        textFit(d, sx + 5.0f * sc, by + (bh - 9.0f * sc) * 0.5f, sw - 8.0f * sc, 8.8f * sc, g_search[0] || g_searchFocus ? kText : kMuted, sb);
        // current frame (orange, drag to scrub — like the UE spin box)
        char fb[16]; formatTime(curF, fps, tp.showSecs, fb, sizeof(fb));
        const float fx = x + outW - 54.0f * sc;
        const bool fHov = hasPtr && !overlayHover && hitRect(mx, my, fx, by, 50.0f * sc, bh);
        tip(fHov, "Current frame. Drag left / right to scrub.");
        d->fillRect(d->user, fx, by, 50.0f * sc, bh, kInput, 3.0f * sc);
        d->strokeRect(d->user, fx, by, 50.0f * sc, bh, fHov ? kOrange : withA(kOrange, 0.5f), 1.0f, 3.0f * sc);
        textCenter(d, fx + 25.0f * sc, by + (bh - 9.6f * sc) * 0.5f, 9.6f * sc, kOrange, fb);
        if (fHov && lmbPressed) {
            g_drag = Drag::FrameSpin; g_dragMx0 = mx; g_dragV0 = curFrame; tp.playing = false;
        }
        d->drawLine(d->user, x + outW - 1.0f, rulerY, x + outW - 1.0f, trnY, 1.0f, kSeam);
    }

    // Ruler
    {
        d->fillRect(d->user, tlX, rulerY, tlW + sbW, hdrH, kChrome, 0.0f);
        d->pushClip(d->user, tlX, rulerY, tlW, hdrH);
        const float ppf = tlW / span;
        int major = 36000;
        if (tp.showSecs) {   // whole / nice seconds
            static const float kSecSteps[] = { 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f, 15.0f, 30.0f, 60.0f, 120.0f, 300.0f, 600.0f, 1200.0f };
            for (float s : kSecSteps) {
                const int st = std::max(1, static_cast<int>(std::lround(s * static_cast<float>(fps))));
                if (static_cast<float>(st) * ppf >= 64.0f * sc) { major = st; break; }
            }
        } else {
            static const int kSteps[] = { 1, 2, 5, 10, 15, 30, 60, 120, 150, 300, 600, 900, 1800, 3600, 9000, 18000, 36000 };
            for (int st : kSteps) if (static_cast<float>(st) * ppf >= 64.0f * sc) { major = st; break; }
        }
        const int minor = (major >= 10 && major % 5 == 0) ? major / 5 : ((major >= 4 && major % 2 == 0) ? major / 2 : major);
        const int f0 = static_cast<int>(std::floor(g_viewStart / static_cast<float>(minor))) * minor;
        for (int f = f0, guardN = 0; static_cast<float>(f) <= g_viewEnd && guardN < 600; f += minor, ++guardN) {
            const float px = f2x(static_cast<float>(f));
            const bool isMajor = (f % major) == 0;
            d->drawLine(d->user, px, rulerY + hdrH - (isMajor ? 10.0f : 5.0f) * sc, px, rulerY + hdrH, 1.0f, isMajor ? kMuted : withA(kMuted, 0.5f));
            if (isMajor) {
                char lb[16];
                if (tp.showSecs) {
                    const double secs = static_cast<double>(f) / static_cast<double>(fps);
                    if (f % fps == 0 && std::fabs(secs) >= 60.0) {
                        const int si = static_cast<int>(secs);
                        std::snprintf(lb, sizeof(lb), "%s%d:%02d", si < 0 ? "-" : "", std::abs(si) / 60, std::abs(si) % 60);
                    } else if (f % fps == 0) std::snprintf(lb, sizeof(lb), "%ds", static_cast<int>(secs));
                    else std::snprintf(lb, sizeof(lb), "%.2fs", secs);
                } else {
                    std::snprintf(lb, sizeof(lb), "%04d", f);
                }
                d->drawText(d->user, px + 3.0f * sc, rulerY + 3.0f * sc, 8.4f * sc, withA(kText, 0.75f), lb);
            }
        }
        // marks (click one to jump there, right-click near one to delete it)
        for (int m : q.marks) {
            const float px = f2x(static_cast<float>(m));
            d->fillRect(d->user, px - 3.0f * sc, rulerY + hdrH - 7.0f * sc, 6.0f * sc, 6.0f * sc, kOrange, 1.0f * sc);
        }
        // playback range markers (green start / red end)
        const float sxp = f2x(static_cast<float>(q.startFrame)), exp = f2x(static_cast<float>(q.endFrame));
        d->fillRect(d->user, sxp - 1.0f, rulerY, 2.0f * sc, hdrH, kGreen, 0.0f);
        d->fillRect(d->user, sxp, rulerY + hdrH - 8.0f * sc, 6.0f * sc, 8.0f * sc, kGreen, 0.0f);
        d->fillRect(d->user, exp - 1.0f, rulerY, 2.0f * sc, hdrH, kRed, 0.0f);
        d->fillRect(d->user, exp - 6.0f * sc, rulerY + hdrH - 8.0f * sc, 6.0f * sc, 8.0f * sc, kRed, 0.0f);
        d->popClip(d->user);

        if (hasPtr && !overlayHover && hitRect(mx, my, tlX, rulerY, tlW, hdrH)) {
            int nearMark = -1;
            for (int i = 0; i < (int)q.marks.size(); ++i) if (std::fabs(f2x(static_cast<float>(q.marks[i])) - mx) <= 5.0f * sc) { nearMark = i; break; }
            tip(true, "Time ruler: click / drag to scrub. Drag the green / red flags to set the playback range. Right-click for marks, range and delete options.");
            if (lmbPressed) {
                if (std::fabs(mx - sxp) <= 5.0f * sc) { SQ::undoCheckpoint("Playback range"); g_drag = Drag::RangeStart; }
                else if (std::fabs(mx - exp) <= 5.0f * sc) { SQ::undoCheckpoint("Playback range"); g_drag = Drag::RangeEnd; }
                else if (nearMark >= 0 && my >= rulerY + hdrH - 9.0f * sc) { jumpTo(tp, static_cast<float>(q.marks[nearMark]), false); }
                else { g_drag = Drag::Scrub; tp.playing = false; }
            }
            if (rmbUsable) {
                const int fr = roundFrame(x2f(mx));
                std::vector<std::string> it = { "Set Start of Playback Range [", "Set End of Playback Range ]", "Add Mark Here (M)", "Clear All Marks",
                                                "Fit Range to Content", "Zoom to Playback Range (F)",
                                                tp.showSecs ? "Ruler: Show Frames" : "Ruler: Show Seconds",
                                                "Delete All Keys At Playhead (all tracks)", "Delete Keys In Playback Range (all tracks)..." };
                std::vector<int> ids = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
                if (nearMark >= 0) { it.insert(it.begin() + 3, "Delete This Mark"); ids.insert(ids.begin() + 3, 20 + nearMark); }
                openPopup(mx, my, PK_Ruler, std::move(it), std::move(ids), 0, -1, fr);
            }
        }
        if (mmbPressed && hitRect(mx, my, tlX, rulerY, tlW, hdrH)) { g_drag = Drag::Scrub; tp.playing = false; }
    }

    // ========================================================================
    // 5. Track rows (outliner side + timeline side)
    // ========================================================================
    Pending pend;
    const float diaR = 5.0f * sc;
    const float hitR = 6.5f * sc;
    bool clickHandled = false;
    // dimmed area outside the playback range
    d->pushClip(d->user, x, rowsY, w, rowsH);
    {
        const float sxp = f2x(static_cast<float>(q.startFrame)), exp = f2x(static_cast<float>(q.endFrame));
        if (sxp > tlX) d->fillRect(d->user, tlX, rowsY, std::min(tlW, sxp - tlX), rowsH, rgba(0, 0, 0, 0.22f), 0.0f);
        if (exp < tlX + tlW) d->fillRect(d->user, std::max(tlX, exp), rowsY, tlX + tlW - std::max(tlX, exp), rowsH, rgba(0, 0, 0, 0.22f), 0.0f);
    }

    for (int r = 0; r < (int)rows.size(); ++r) {
        const float ry = rowsY + static_cast<float>(r) * rowH - g_scrollY;
        if (ry + rowH < rowsY || ry > rowsY + rowsH) continue;
        if (rows[r].trackIdx >= (int)q.tracks.size()) continue;
        auto& t = q.tracks[rows[r].trackIdx];
        const int ch = rows[r].ch;
        const bool isTrackRow = (ch < 0);
        const bool selTrack = (t.id == tp.selTrackId);
        const NodColor tc = trackColor(t.type);

        // ---- background ----
        d->fillRect(d->user, x, ry, outW - 1.0f, rowH, selTrack && isTrackRow ? kBlueSel : ((r & 1) ? kPanelAlt : kPanelLo), 0.0f);
        d->fillRect(d->user, tlX, ry, tlW, rowH, (r & 1) ? withA(kPanelAlt, 0.55f) : withA(kPanelLo, 0.35f), 0.0f);
        d->drawLine(d->user, x, ry + rowH - 0.5f, x + w, ry + rowH - 0.5f, 1.0f, withA(kSeam, 0.7f));

        // ---- outliner side ----
        const bool rowHover = hasPtr && !overlayHover && hitRect(mx, my, x, ry, outW, rowH);
        const bool missing = SQ::trackItemMissing(t);
        float ox = x + 6.0f * sc + (isTrackRow ? 0.0f : 16.0f * sc);
        const float ty = ry + (rowH - 9.0f * sc) * 0.5f;
        if (isTrackRow) {
            if (hasChildren(t)) {
                const bool arrowHov = rowHover && mx < ox + 12.0f * sc;
                tri(d, ox + 5.0f * sc, ry + rowH * 0.5f, 3.5f * sc, t.expanded ? 2 : 0, arrowHov ? kText : kMuted);
                if (arrowHov && lmbPressed) { t.expanded = !t.expanded; clickHandled = true; }
            }
            ox += 13.0f * sc;
            d->fillRect(d->user, ox, ry + 4.0f * sc, 12.0f * sc, rowH - 8.0f * sc, withA(tc, 0.85f), 2.0f * sc);
            textCenter(d, ox + 6.0f * sc, ry + (rowH - 8.0f * sc) * 0.5f, 7.8f * sc, kBlack, trackGlyph(t.type));
            ox += 16.0f * sc;
            char nm[96];
            const bool needs = SQ::trackNeedsItem(t.type);
            const SQ::ItemRef* ir = (needs && t.bindUid > 0) ? SQ::findItemRef(t.bindUid) : nullptr;
            if (needs && missing)            std::snprintf(nm, sizeof(nm), "%s (missing item)", t.name);
            else if (needs && t.bindUid <= 0) std::snprintf(nm, sizeof(nm), "%s (unbound)", t.name);
            else if (ir && ir->pending)      std::snprintf(nm, sizeof(nm), "%s (spawning...)", t.name);
            else                             std::snprintf(nm, sizeof(nm), "%s", t.name);
            const NodColor nc = (needs && (missing || t.bindUid <= 0)) ? kRed : (t.muted ? kMuted : kText);
            const float nameW = outW - (ox - x) - 78.0f * sc;
            textFit(d, ox, ty, nameW, 9.2f * sc, nc, nm);
            if (t.locked) d->drawText(d->user, ox + std::min(nameW, d->measureText(d->user, 9.2f * sc, nm)) + 4.0f * sc, ty, 8.0f * sc, kMuted, "[L]");
            if (rowHover) {
                if (needs && missing) tip(true, "The scene item this track animates was deleted. Right-click: Rebind to another Outliner item, Unbind, or Delete the track. It is skipped during playback.");
                else if (needs && t.bindUid <= 0) tip(true, "Not bound to a scene item. Right-click > Bind To Outliner Item...");
                else if (t.type == SQ::TrackType::TimeScale) tip(true, "Slow Motion: world time scale during playback (1.00x = normal). Restored to normal when playback stops.");
                else if (t.type == SQ::TrackType::Text) tip(true, "Text cards: subtitles, titles and lower thirds drawn over the view during playback / Cinema. Double-click a card to edit.");
                else if (t.type == SQ::TrackType::Visibility) tip(true, "Show / hide the bound item over time. Click the value box to flip it at the playhead.");
                else tip(true, "Click to select. Right-click for key, bind and delete options. Arrow: show channels.");
            }
        } else {
            textFit(d, ox, ty, outW * 0.45f, 8.8f * sc, withA(channelColor(ch), 0.95f), SQ::channelName(t.type, ch));
            if (rowHover) tip(true, "Channel row. Right-click to key or delete keys of just this channel.");
        }

        // value field (channel rows, and single-channel track rows)
        const bool hasValue = (!isTrackRow) || keyedOnTrackRow(t);
        const int vch = isTrackRow ? 0 : ch;
        const float btnW = 13.0f * sc;
        const float navX = x + outW - 3.0f * btnW - 8.0f * sc;
        if (hasValue) {
            bool has = false;
            float v = SQ::evalCurve(t.ch[vch], curFrame, SQ::channelDefault(t.type, vch), &has);
            // unkeyed item channels show the item's live value (scale / visibility)
            if (!has && t.bindUid > 0) {
                if (const SQ::ItemRef* ir = SQ::findItemRef(t.bindUid)) {
                    if (t.type == SQ::TrackType::Visibility) v = ir->visible ? 1.0f : 0.0f;
                    else if (t.type == SQ::TrackType::Transform && vch == SQ::kXfScaleXY) v = ir->scale[0];
                    else if (t.type == SQ::TrackType::Transform && vch == SQ::kXfScaleZ) v = ir->scale[1];
                }
            }
            bool keySelHere = false;
            for (const auto& k : t.ch[vch].keys) if (k.frame == curF && k.selected) { keySelHere = true; break; }
            char vb[24];
            formatValue(t, vch, v, vb, sizeof(vb));
            const float vw = 58.0f * sc;
            const float vx = navX - vw - 4.0f * sc;
            const bool vHov = hasPtr && !overlayHover && hitRect(mx, my, vx, ry + 2.0f * sc, vw, rowH - 4.0f * sc);
            d->fillRect(d->user, vx, ry + 2.0f * sc, vw, rowH - 4.0f * sc, keySelHere ? withA(kOrange, 0.22f) : kInput, 2.0f * sc);
            d->strokeRect(d->user, vx, ry + 2.0f * sc, vw, rowH - 4.0f * sc, vHov ? kBlueHi : (keySelHere ? kOrange : kBorder), 1.0f, 2.0f * sc);
            textRight(d, vx + vw - 4.0f * sc, ty, 8.6f * sc, has ? kText : kMuted, vb);
            if (vHov) tip(true, t.type == SQ::TrackType::Visibility ? "Click to flip Shown / Hidden at the playhead (adds a key)."
                                                                     : "Drag left / right to change the value at the playhead (adds a key). Ctrl = fine, Shift = coarse.");
            if (vHov && lmbPressed && t.locked) { toast = "Track is locked (right-click > Unlock Track)"; clickHandled = true; }
            else if (vHov && lmbPressed) {
                tp.playing = false; clickHandled = true; tp.selTrackId = t.id;
                if (t.type == SQ::TrackType::Visibility) {
                    SQ::undoCheckpoint(v >= 0.5f ? "Hide item" : "Show item");
                    SQ::setKey(t.ch[0], curF, v >= 0.5f ? 0.0f : 1.0f, SQ::Interp::Constant, false);
                    SQ::markDirty();
                } else {
                    SQ::undoCheckpoint("Edit value");
                    g_drag = Drag::Value; g_dragTrack = t.id; g_dragCh = vch; g_dragMx0 = mx; g_dragV0 = v;
                }
            }
        }
        // key navigation: <  key  >
        {
            const float by = ry + 3.0f * sc, bh = rowH - 6.0f * sc;
            for (int b = 0; b < 3; ++b) {
                const float bx = navX + static_cast<float>(b) * (btnW + 2.0f * sc);
                const bool bh2 = hasPtr && !overlayHover && hitRect(mx, my, bx, by, btnW, bh);
                if (bh2) d->fillRect(d->user, bx, by, btnW, bh, kRaisedHi, 2.0f * sc);
                tip(bh2, b == 0 ? "Previous key on this track" : (b == 2 ? "Next key on this track" : "Add a key here at the playhead (filled = a key already exists here)"));
                const float cx = bx + btnW * 0.5f, cy = by + bh * 0.5f;
                if (b == 0) tri(d, cx, cy, 3.0f * sc, 1, bh2 ? kText : kMuted);
                else if (b == 2) tri(d, cx, cy, 3.0f * sc, 0, bh2 ? kText : kMuted);
                else {
                    // filled diamond when a key / section starts exactly here
                    bool onKey = false;
                    const int cc0 = isTrackRow ? 0 : ch, cc1 = isTrackRow ? SQ::kMaxChannels : ch + 1;
                    for (int cc = cc0; cc < cc1 && !onKey; ++cc) for (const auto& k : t.ch[cc].keys) if (k.frame == curF) { onKey = true; break; }
                    for (const auto& s : t.sections) if (s.start == curF) onKey = true;
                    for (const auto& e : t.events) if (e.frame == curF) onKey = true;
                    diamond(d, cx, cy, 4.0f * sc, onKey ? kOrange : (bh2 ? kText : kMuted));
                    if (!onKey) diamond(d, cx, cy, 2.2f * sc, bh2 ? kRaisedHi : kPanelLo);
                }
                if (bh2 && lmbPressed) {
                    clickHandled = true;
                    tp.selTrackId = t.id;
                    if (b == 1) {
                        if (t.locked) toast = "Track is locked (right-click > Unlock Track)";
                        else if (isTrackRow || t.type == SQ::TrackType::Camera || t.type == SQ::TrackType::Transform) keyTrackNow(q, tp, t, curF);
                        else if (ch >= 0 && ch < SQ::kMaxChannels) {
                            SQ::undoCheckpoint("Add key");
                            const float v = SQ::evalCurve(t.ch[ch], curFrame, SQ::channelDefault(t.type, ch));
                            SQ::setKey(t.ch[ch], curF, clampChannel(t.type, ch, v), defInterp(tp));
                        }
                    } else {
                        int nf = 0;
                        if (neighbourKey(q, t.id, curFrame, b == 0 ? -1 : 1, nf)) jumpTo(tp, static_cast<float>(nf), false);
                    }
                }
            }
        }
        if (rowHover && lmbPressed && !clickHandled) {
            tp.selTrackId = t.id;
            clickHandled = true;
        }
        if (rowHover && rmbUsable && isTrackRow) {
            tp.selTrackId = t.id;
            std::vector<std::string> it;
            std::vector<int> ids;
            auto add = [&](const char* s, int id) { it.emplace_back(s); ids.push_back(id); };
            if (t.type == SQ::TrackType::Text) add("Add Text Card At Playhead", RA_AddText);
            else add("Key Now (K)", RA_Key);
            add(t.muted ? "Unmute Track" : "Mute Track", RA_Mute);
            add(t.locked ? "Unlock Track" : "Lock Track", RA_Lock);
            if (t.type == SQ::TrackType::Camera) { add("Pilot This Camera", RA_Pilot); add("Cut To This Camera Here", RA_CutHere); }
            if (SQ::trackNeedsItem(t.type)) {
                add(missing ? "Rebind To Outliner Item... (item missing)" : "Rebind To Outliner Item...", RA_Rebind);
                add("Bind To Item Selected In Outliner", RA_BindSel);
                if (t.bindUid > 0) add("Unbind Item", RA_Unbind);
            }
            add("-- Delete --", -1);
            add("Delete Keys At Playhead", RA_DelAtPlayhead);
            add("Delete Keys In Playback Range...", RA_DelInRange);
            const int ng = SQ::channelGroupCount(t.type);
            if (ng > 1) {
                for (int g2 = 0; g2 < ng && g2 < 8; ++g2) {
                    char lb[64]; std::snprintf(lb, sizeof(lb), "Delete All %s Keys...", SQ::channelGroupName(t.type, g2));
                    add(lb, RA_DelGroupBase + g2);
                }
            }
            add(hasSections(t) || t.type == SQ::TrackType::Event ? "Clear Track (all keys / sections)..." : "Clear All Keys On Track...", RA_ClearTrack);
            add("Delete Track...", RA_DeleteTrack);
            openPopup(mx, my, PK_TrackRow, std::move(it), std::move(ids), t.id, -1, curF);
        }
        if (rowHover && rmbUsable && !isTrackRow && ch >= 0) {
            tp.selTrackId = t.id;
            char a[64], b2[64], c2[64];
            std::snprintf(a, sizeof(a), "Key %s Here", SQ::channelName(t.type, ch));
            std::snprintf(b2, sizeof(b2), "Delete %s Key At Playhead", SQ::channelName(t.type, ch));
            std::snprintf(c2, sizeof(c2), "Delete All %s Keys...", SQ::channelName(t.type, ch));
            openPopup(mx, my, PK_ChannelRow, { a, b2, c2 }, { RA_KeyChannel, RA_DelChannelAtPlayhead, RA_DelChannelAll }, t.id, ch, curF);
        }

        // ---- timeline side ----
        d->pushClip(d->user, tlX, std::max(ry, rowsY), tlW, std::min(ry + rowH, rowsY + rowsH) - std::max(ry, rowsY));
        const float cy = ry + rowH * 0.5f;
        const bool laneHover = hasPtr && !overlayHover && hitRect(mx, my, tlX, ry, tlW, rowH) && my >= rowsY && my < rowsY + rowsH;
        if (missing) d->fillRect(d->user, tlX, ry + 1.0f, tlW, rowH - 2.0f, withA(kRed, 0.08f), 0.0f);
        const int ghost = (g_drag == Drag::Keys || g_drag == Drag::Events) ? g_dragDelta : 0;
        bool laneHit = false;

        auto drawKeys = [&](int cc, bool summary) {
            const auto& keys = t.ch[cc].keys;
            if (keys.empty()) return;
            // visible range only (binary search)
            auto it0 = std::lower_bound(keys.begin(), keys.end(), static_cast<int>(std::floor(g_viewStart)) - 2,
                                        [](const SQ::Key& a, int f) { return a.frame < f; });
            int lastPx = -100000;
            for (auto it = it0; it != keys.end(); ++it) {
                const int kf = it->frame + (it->selected ? ghost : 0);
                if (static_cast<float>(it->frame) > g_viewEnd + 2.0f + std::abs(ghost)) break;
                const float px = f2x(static_cast<float>(kf));
                if (summary) {   // de-dupe identical pixels on summary rows
                    const int ipx = static_cast<int>(px);
                    if (ipx == lastPx && !it->selected) continue;
                    lastPx = ipx;
                }
                const NodColor kc = summary ? withA(kText, 0.75f) : channelColor(cc);
                if (it->selected) diamond(d, px, cy, diaR + 1.6f * sc, kOrange);
                diamond(d, px, cy, diaR, it->interp == SQ::Interp::Constant ? withA(kc, 0.55f) : kc);
                if (it->interp == SQ::Interp::Linear) d->fillRect(d->user, px - 1.0f, cy - 1.0f, 2.0f, 2.0f, kBlack, 0.0f);
            }
        };
        auto hitKey = [&](int cc0, int cc1, int& hitCh, int& hitFrame) -> bool {
            float best = hitR;
            bool found = false;
            for (int cc = cc0; cc < cc1; ++cc) {
                for (const auto& k : t.ch[cc].keys) {
                    const float dpx = std::fabs(f2x(static_cast<float>(k.frame)) - mx);
                    if (dpx <= best) { best = dpx; hitCh = cc; hitFrame = k.frame; found = true; }
                }
            }
            return found;
        };

        // curve preview for fade / time of day / slow motion / visibility
        if (isTrackRow && keyedOnTrackRow(t) && !t.ch[0].keys.empty()) {
            const float lo = 0.0f;
            const float hi = (t.type == SQ::TrackType::TimeOfDay) ? 24.0f : 1.0f;
            float prevX = tlX, prevY = 0.0f;
            const int steps = std::clamp(static_cast<int>(tlW / (4.0f * sc)), 16, 400);
            for (int i = 0; i <= steps; ++i) {
                const float px = tlX + tlW * static_cast<float>(i) / static_cast<float>(steps);
                const float v = SQ::evalCurve(t.ch[0], x2f(px), SQ::channelDefault(t.type, 0));
                const float py = ry + rowH - 3.0f * sc - (std::clamp(v, lo, hi) - lo) / (hi - lo) * (rowH - 6.0f * sc);
                if (i > 0) d->drawLine(d->user, prevX, prevY, px, py, 1.2f, withA(tc, 0.55f));
                prevX = px; prevY = py;
            }
        }

        if (t.type == SQ::TrackType::Camera || t.type == SQ::TrackType::Transform) {
            if (isTrackRow) {
                for (int cc = 0; cc < SQ::channelCount(t.type); ++cc) drawKeys(cc, true);
            } else {
                drawKeys(ch, false);
            }
        } else if (keyedOnTrackRow(t)) {
            drawKeys(0, false);
        } else if (t.type == SQ::TrackType::CameraCuts || t.type == SQ::TrackType::Animation || t.type == SQ::TrackType::Text) {
            for (int si = 0; si < (int)t.sections.size(); ++si) {
                const auto& s = t.sections[si];
                const float sx0 = f2x(static_cast<float>(s.start)), sx1 = f2x(static_cast<float>(s.end));
                if (sx1 < tlX || sx0 > tlX + tlW) continue;
                const NodColor sc0 = (t.type == SQ::TrackType::CameraCuts) ? kTeal : (t.type == SQ::TrackType::Text ? trackColor(t.type) : kViolet);
                d->fillRect(d->user, sx0, ry + 2.0f * sc, std::max(2.0f, sx1 - sx0), rowH - 4.0f * sc, withA(sc0, t.muted ? 0.25f : 0.55f), 2.0f * sc);
                d->strokeRect(d->user, sx0, ry + 2.0f * sc, std::max(2.0f, sx1 - sx0), rowH - 4.0f * sc, s.selected ? kOrange : withA(sc0, 0.95f), s.selected ? 1.6f : 1.0f, 2.0f * sc);
                // loop dividers for animation clips
                if (t.type == SQ::TrackType::Animation && s.loop && s.clipSecs > 0.05f) {
                    const float lenF = s.clipSecs * static_cast<float>(fps);
                    if (lenF * (tlW / span) > 6.0f * sc) {
                        for (float lf = static_cast<float>(s.start) + lenF; lf < static_cast<float>(s.end) - 0.5f; lf += lenF)
                            d->drawLine(d->user, f2x(lf), ry + 4.0f * sc, f2x(lf), ry + rowH - 4.0f * sc, 1.0f, withA(kText, 0.35f));
                    }
                }
                char lb[112];
                if (t.type == SQ::TrackType::CameraCuts) {
                    const SQ::Track* camT = SQ::findTrack(s.camTrackId);
                    std::snprintf(lb, sizeof(lb), "%s", camT ? camT->name : "(no camera)");
                } else if (t.type == SQ::TrackType::Text) {
                    const bool editing = g_textEdit.active && g_textEdit.track == t.id && g_textEdit.start == s.start;
                    std::snprintf(lb, sizeof(lb), "[%s] %s", SQ::textStyleName(s.style), editing ? "(editing below)" : s.text.c_str());
                } else {
                    std::snprintf(lb, sizeof(lb), "%s%s", s.clip.c_str(), s.loop ? "  (loop)" : "");
                }
                textFit(d, std::max(sx0, tlX) + 4.0f * sc, ty, std::max(0.0f, sx1 - std::max(sx0, tlX) - 8.0f * sc), 8.6f * sc, kText, lb);
                if (laneHover && mx >= sx0 - 3.0f * sc && mx <= sx1 + 3.0f * sc && !laneHit) {
                    laneHit = true;
                    tip(true, t.type == SQ::TrackType::Text ? "Drag to move, drag an edge to change how long it shows. Double-click to edit the text. Right-click for style / delete."
                                                            : "Drag to move, drag an edge to trim. Right-click for options. Delete removes selected sections.");
                    if (lmbPressed && t.locked) { toast = "Track is locked (right-click the track > Unlock Track)"; clickHandled = true; }
                    else if (lmbPressed) {
                        static uint64_t s_lastSecClick = 0;
                        static int s_lastSecTrack = 0, s_lastSecStart = 0;
                        const uint64_t nowMs = GetTickCount64();
                        const bool dbl = (nowMs - s_lastSecClick < 380) && s_lastSecTrack == t.id && s_lastSecStart == s.start;
                        s_lastSecClick = nowMs; s_lastSecTrack = t.id; s_lastSecStart = s.start;
                        if (!shift) clearSelection(q);
                        t.sections[si].selected = true;
                        tp.selTrackId = t.id;
                        clickHandled = true;
                        if (dbl && t.type == SQ::TrackType::Text) {
                            beginTextEdit(t, s);
                            g_searchFocus = false;
                        } else {
                            SQ::undoCheckpoint("Move section");
                            g_dragTrack = t.id; g_dragSec = si; g_dragF0 = x2f(mx);
                            g_dragV0 = static_cast<float>(s.start); g_dragV1 = static_cast<float>(s.end);
                            if (std::fabs(mx - sx0) <= 5.0f * sc) { g_drag = Drag::SecL; g_dragAnchorF = s.start; }
                            else if (std::fabs(mx - sx1) <= 5.0f * sc) { g_drag = Drag::SecR; g_dragAnchorF = s.end; }
                            else { g_drag = Drag::SecMove; g_dragAnchorF = s.start; }
                        }
                    }
                    if (rmbUsable) {
                        clearSelection(q);
                        t.sections[si].selected = true;
                        std::vector<std::string> it;
                        std::vector<int> ids;
                        if (t.type == SQ::TrackType::Text) {
                            it.push_back("Edit Text..."); ids.push_back(4);
                            for (int st = 0; st < SQ::kTextStyleCount; ++st) {
                                it.push_back(std::string(st == s.style ? "* Style: " : "Style: ") + SQ::textStyleName(st)); ids.push_back(10 + st);
                            }
                        }
                        it.push_back(t.type == SQ::TrackType::Text ? "Delete Text Card" : "Delete Section"); ids.push_back(0);
                        if (t.type == SQ::TrackType::Animation) { it.push_back(s.loop ? "Play Once (no loop)" : "Loop Clip"); ids.push_back(1); it.push_back("Trim To Clip Length"); ids.push_back(2); }
                        if (t.type == SQ::TrackType::CameraCuts) { it.push_back("Change Camera..."); ids.push_back(3); }
                        openPopup(mx, my, PK_Section, std::move(it), std::move(ids), t.id, -1, roundFrame(x2f(mx)), si);
                    }
                }
            }
        } else if (t.type == SQ::TrackType::Event) {
            for (int ei = 0; ei < (int)t.events.size(); ++ei) {
                const auto& e = t.events[ei];
                const int ef = e.frame + (e.selected ? ghost : 0);
                const float px = f2x(static_cast<float>(ef));
                if (px < tlX - 80.0f * sc || px > tlX + tlW + 4.0f) continue;
                d->drawLine(d->user, px, ry + 2.0f * sc, px, ry + rowH - 2.0f * sc, 1.0f, withA(kPink, 0.7f));
                if (e.selected) diamond(d, px, cy, diaR + 1.6f * sc, kOrange);
                diamond(d, px, cy, diaR, kPink);
                d->drawText(d->user, px + 7.0f * sc, ty, 8.4f * sc, withA(kText, 0.85f), SQ::eventTypeName(e.type));
                if (laneHover && std::fabs(mx - px) <= hitR && !laneHit) {
                    laneHit = true;
                    if (lmbPressed && !t.locked) {
                        if (!shift && !e.selected) clearSelection(q);
                        t.events[ei].selected = shift ? !e.selected : true;
                        SQ::undoCheckpoint("Move events");
                        g_drag = Drag::Events; g_dragF0 = x2f(mx); g_dragDelta = 0; g_dragAnchorF = e.frame;
                        tp.selTrackId = t.id;
                        clickHandled = true;
                    }
                    if (rmbUsable) {
                        clearSelection(q);
                        t.events[ei].selected = true;
                        std::vector<std::string> it;
                        std::vector<int> ids;
                        for (int k = 0; k < (int)SQ::EventType::Count; ++k) { it.push_back(std::string("Type: ") + SQ::eventTypeName(k)); ids.push_back(10 + k); }
                        it.push_back("Delete Event"); ids.push_back(0);
                        openPopup(mx, my, PK_Event, std::move(it), std::move(ids), t.id, -1, e.frame, ei);
                    }
                }
            }
        }

        // keys: hit test + drag
        if ((t.type == SQ::TrackType::Camera || t.type == SQ::TrackType::Transform || keyedOnTrackRow(t)) && laneHover && !laneHit) {
            int hc = -1, hf = 0;
            const int cc0 = isTrackRow ? 0 : ch;
            const int cc1 = isTrackRow ? SQ::channelCount(t.type) : ch + 1;
            if (hitKey(cc0, cc1, hc, hf)) {
                laneHit = true;
                if (lmbPressed) {
                    // select all keys at that frame on this row (summary rows select every channel)
                    bool alreadySel = false;
                    for (int cc = cc0; cc < cc1; ++cc) for (const auto& k : t.ch[cc].keys) if (k.frame == hf && k.selected) alreadySel = true;
                    if (!shift && !alreadySel) clearSelection(q);
                    for (int cc = cc0; cc < cc1; ++cc)
                        for (auto& k : t.ch[cc].keys) if (k.frame == hf) k.selected = shift ? !k.selected : true;
                    if (!t.locked) { SQ::undoCheckpoint("Move keys"); g_drag = Drag::Keys; g_dragF0 = x2f(mx); g_dragDelta = 0; g_dragAnchorF = hf; }
                    tp.selTrackId = t.id;
                    clickHandled = true;
                }
                if (rmbUsable) {
                    bool alreadySel = false;
                    for (int cc = cc0; cc < cc1; ++cc) for (const auto& k : t.ch[cc].keys) if (k.frame == hf && k.selected) alreadySel = true;
                    if (!alreadySel) {
                        clearSelection(q);
                        for (int cc = cc0; cc < cc1; ++cc) for (auto& k : t.ch[cc].keys) if (k.frame == hf) k.selected = true;
                    }
                    tp.selTrackId = t.id;
                    const int nSel = countSelected(q);
                    char hdr[48]; std::snprintf(hdr, sizeof(hdr), "%d key(s) selected", nSel);
                    std::vector<std::string> it = { hdr };
                    std::vector<int> ids = { -1 };
                    for (int i = 0; i < SQ::kInterpCount; ++i) { it.push_back(std::string("Easing: ") + SQ::interpName(i)); ids.push_back(i); }
                    it.push_back("Jump To This Key"); ids.push_back(20);
                    it.push_back("Copy Key(s)  (Ctrl+C)"); ids.push_back(21);
                    it.push_back("Duplicate At Playhead"); ids.push_back(22);
                    it.push_back("Delete Key(s)  (Del)"); ids.push_back(23);
                    openPopup(mx, my, PK_Key, std::move(it), std::move(ids), t.id, ch, hf);
                }
            }
        }
        if (laneHover && !laneHit) {
            if (lmbPressed) {
                if (!shift) clearSelection(q);
                tp.selTrackId = t.id;
                clickHandled = true;
            }
            if (rmbUsable) {
                const int fr = roundFrame(x2f(mx));
                std::vector<std::string> it;
                std::vector<int> ids;
                switch (t.type) {
                    case SQ::TrackType::Camera:     it = { "Key Camera From View Here" }; ids = { 0 }; break;
                    case SQ::TrackType::Transform:  it = { "Key Item Transform Here" }; ids = { 0 }; break;
                    case SQ::TrackType::Animation:  it = { "Add Section From Animation Library Here" }; ids = { 0 }; break;
                    case SQ::TrackType::CameraCuts: it = { "Add Camera Cut Here" }; ids = { 0 }; break;
                    case SQ::TrackType::Event:      it = { "Add Event Here" }; ids = { 0 }; break;
                    case SQ::TrackType::Text:       it = { "Add Text Card Here" }; ids = { 0 }; break;
                    case SQ::TrackType::Visibility: it = { "Key Shown / Hidden Here" }; ids = { 0 }; break;
                    default:                        it = { "Add Key Here" }; ids = { 0 }; break;
                }
                it.push_back("Move Playhead Here"); ids.push_back(1);
                if (!g_clip.empty()) { it.push_back("Paste Key(s) Here  (Ctrl+V)"); ids.push_back(2); }
                if (SQ::countKeys(t.id, isTrackRow ? SQ::kAllChannels : (1u << ch), fr, fr, true) > 0) {
                    it.push_back("Delete Keys At This Frame"); ids.push_back(3);
                }
                tp.selTrackId = t.id;
                openPopup(mx, my, PK_Lane, std::move(it), std::move(ids), t.id, ch, fr);
            }
            if (mmbPressed) { g_drag = Drag::Scrub; tp.playing = false; }
        }
        d->popClip(d->user);
    }
    if (rows.empty()) {
        const float cx = x + w * 0.5f;
        const char* hint1 = q.tracks.empty() ? "Your cinematic is empty - start with a camera or a scene item" : "No tracks match the search.";
        textCenter(d, cx, rowsY + 14.0f * sc, 10.4f * sc, q.tracks.empty() ? kText : kMuted, hint1);
        if (q.tracks.empty()) {
            static const char* kSteps[] = {
                "1) Turn on Perspective, fly to frame a shot, click + Camera",
                "2) Move the playhead, fly to a new spot, press K to add a camera key",
                "3) + Outliner Item: move, resize, hide or animate anything you placed in the scene",
                "4) Space plays  -  Cinema > shows it fullscreen  -  Z undoes any Sequencer edit",
            };
            for (int i = 0; i < 4; ++i) textCenter(d, cx, rowsY + (32.0f + 15.0f * static_cast<float>(i)) * sc, 9.0f * sc, kMuted, kSteps[i]);
            const float bw = 130.0f * sc, bh = 20.0f * sc, by = rowsY + 98.0f * sc;
            if (by + bh < rowsY + rowsH) {
                if (button(cx - bw - 6.0f * sc, by, bw, bh, "+ Camera From View", kGreen, false)) {
                    SQ::Cmd c; c.type = SQ::CmdType::NewCameraFromView; c.frame = curF;
                    SQ::pushCmd(c);
                    if (!g_state.sceneStudioCam) toast = "Tip: turn on Perspective (studio camera) and fly to frame the shot";
                    clickHandled = true;
                }
                if (button(cx + 6.0f * sc, by, bw, bh, "+ Outliner Item...", kGreen, false)) {
                    openPicker(cx + 6.0f * sc, by + bh + 2.0f * sc, 0);
                    clickHandled = true;
                }
            }
        }
    }
    d->popClip(d->user);

    // scrollbar
    if (maxScroll > 0.5f) {
        const float sbx = x + w - sbW + 2.0f * sc;
        d->fillRect(d->user, sbx, rowsY, sbW - 4.0f * sc, rowsH, kInput, 2.0f * sc);
        const float thH = std::max(16.0f * sc, rowsH * rowsH / contentH);
        const float thY = rowsY + (rowsH - thH) * (g_scrollY / maxScroll);
        d->fillRect(d->user, sbx, thY, sbW - 4.0f * sc, thH, kBorder, 2.0f * sc);
    }

    // Click on empty space below rows clears selection
    if (lmbPressed && !clickHandled && hasPtr && hitRect(mx, my, tlX, rowsY, tlW, rowsH) && g_drag == Drag::None) {
        if (!shift) clearSelection(q);
    }

    // ========================================================================
    // 6. Transport + range slider
    // ========================================================================
    {
        d->fillRect(d->user, x, trnY, w, trnH, kChrome, 0.0f);
        d->drawLine(d->user, x, trnY, x + w, trnY, 1.0f, kSeam);
        const float bs = trnH - 8.0f * sc;
        const float by = trnY + 4.0f * sc;
        float bx = x + 6.0f * sc;
        auto tbtn = [&](int icon, bool active) -> bool {
            const bool hov = hasPtr && !overlayHover && hitRect(mx, my, bx, by, bs, bs);
            static const char* kTips[8] = { "Go to start (Home)", "Previous key (,)", "Previous frame (Left)", "Play reverse",
                                            "Play / Pause (Space)", "Next frame (Right)", "Next key (.)", "Go to end (End)" };
            if (icon >= 0 && icon < 8) tip(hov, kTips[icon]);
            d->fillRect(d->user, bx, by, bs, bs, active ? withA(kBlue, 0.35f) : (hov ? kRaisedHi : kRaised), 3.0f * sc);
            const float cx = bx + bs * 0.5f, cy = by + bs * 0.5f, s = bs * 0.26f;
            const NodColor c = hov || active ? kText : withA(kText, 0.8f);
            switch (icon) {
                case 0: d->fillRect(d->user, cx - s - 1.0f, cy - s, 2.0f * sc, 2.0f * s, c, 0); tri(d, cx + 1.5f * sc, cy, s, 1, c); break;      // |<  to start
                case 1: diamond(d, cx + s * 0.6f, cy, s * 0.9f, c); tri(d, cx - s * 0.6f, cy, s * 0.8f, 1, c); break;                          // <<> prev key
                case 2: tri(d, cx - 1.0f * sc, cy, s, 1, c); d->fillRect(d->user, cx + s * 0.5f, cy - s, 2.0f * sc, 2.0f * s, c, 0); break; // <| prev frame
                case 3: tri(d, cx, cy, s * 1.1f, 1, kGreenHi); break;                                                                      // < reverse
                case 4: if (tp.playing) { d->fillRect(d->user, cx - s, cy - s, s * 0.7f, 2.0f * s, c, 0); d->fillRect(d->user, cx + s * 0.3f, cy - s, s * 0.7f, 2.0f * s, c, 0); }
                        else tri(d, cx, cy, s * 1.15f, 0, kGreenHi); break;                                                                // > / ||
                case 5: d->fillRect(d->user, cx - s * 0.5f - 2.0f * sc, cy - s, 2.0f * sc, 2.0f * s, c, 0); tri(d, cx + 1.0f * sc, cy, s, 0, c); break; // |> next frame
                case 6: diamond(d, cx - s * 0.6f, cy, s * 0.9f, c); tri(d, cx + s * 0.6f, cy, s * 0.8f, 0, c); break;                         // <>> next key
                case 7: tri(d, cx - 1.5f * sc, cy, s, 0, c); d->fillRect(d->user, cx + s - 1.0f, cy - s, 2.0f * sc, 2.0f * s, c, 0); break;  // >| to end
                default: break;
            }
            const bool clicked = hov && lmbPressed;
            bx += bs + 3.0f * sc;
            return clicked;
        };
        if (tbtn(0, false)) jumpTo(tp, static_cast<float>(q.startFrame), true);
        if (tbtn(1, false)) { int nf; if (neighbourKey(q, 0, curFrame, -1, nf)) jumpTo(tp, static_cast<float>(nf), false); }
        if (tbtn(2, false)) jumpTo(tp, static_cast<float>(curF - 1), false);
        if (tbtn(3, tp.playing && tp.dir < 0)) { if (tp.playing && tp.dir < 0) tp.playing = false; else startPlayback(q, tp, -1); }
        if (tbtn(4, tp.playing && tp.dir > 0)) { if (tp.playing) tp.playing = false; else startPlayback(q, tp, 1); }
        if (tbtn(5, false)) jumpTo(tp, static_cast<float>(curF + 1), false);
        if (tbtn(6, false)) { int nf; if (neighbourKey(q, 0, curFrame, 1, nf)) jumpTo(tp, static_cast<float>(nf), false); }
        if (tbtn(7, false)) jumpTo(tp, static_cast<float>(q.endFrame), false);
        // loop toggle
        {
            const float lw = 40.0f * sc;
            const bool hov = hasPtr && !overlayHover && hitRect(mx, my, bx, by, lw, bs);
            d->fillRect(d->user, bx, by, lw, bs, tp.loop ? withA(kBlue, 0.35f) : (hov ? kRaisedHi : kRaised), 3.0f * sc);
            textCenter(d, bx + lw * 0.5f, by + (bs - 9.0f * sc) * 0.5f, 8.6f * sc, tp.loop ? kText : kMuted, "Loop");
            tip(hov, "Loop playback inside the green / red playback range.");
            if (hov && lmbPressed) tp.loop = !tp.loop;
            bx += lw + 4.0f * sc;
        }
        // frames / seconds readout toggle
        {
            const float lw = 26.0f * sc;
            const bool hov = hasPtr && !overlayHover && hitRect(mx, my, bx, by, lw, bs);
            d->fillRect(d->user, bx, by, lw, bs, hov ? kRaisedHi : kRaised, 3.0f * sc);
            textCenter(d, bx + lw * 0.5f, by + (bs - 9.0f * sc) * 0.5f, 8.6f * sc, kText, tp.showSecs ? "s" : "fr");
            tip(hov, "Show times in frames or seconds (ruler and readouts).");
            if (hov && lmbPressed) { tp.showSecs = !tp.showSecs; SQ::markDirty(); }
            bx += lw + 6.0f * sc;
        }
        char tb[96], c0[16], c1[16];
        formatTime(curF, fps, tp.showSecs, c0, sizeof(c0));
        formatTime(q.endFrame, fps, tp.showSecs, c1, sizeof(c1));
        const int nSel = countSelected(q);
        if (nSel > 0) std::snprintf(tb, sizeof(tb), "%s / %s   %d selected (Del, Ctrl+C)", c0, c1, nSel);
        else if (std::fabs(tp.timeScale - 1.0f) > 0.001f && tp.playing) std::snprintf(tb, sizeof(tb), "%s / %s   slow-mo %.2fx", c0, c1, tp.timeScale);
        else std::snprintf(tb, sizeof(tb), "%s / %s   %.2fs", c0, c1, SQ::frameToSec(curFrame, fps));
        textFit(d, bx, trnY + (trnH - 9.0f * sc) * 0.5f, x + outW - bx - 4.0f * sc, 8.8f * sc, nSel > 0 ? kOrange : kMuted, tb);

        // Range slider (view window over the whole sequence)
        const float rsx = tlX + 2.0f * sc, rsw = tlW - 4.0f * sc, rsy = trnY + 7.0f * sc, rsh = trnH - 14.0f * sc;
        const float total0 = std::min(static_cast<float>(q.startFrame), g_viewStart) - 10.0f;
        const float total1 = std::max({ static_cast<float>(q.endFrame), static_cast<float>(SQ::lastContentFrame()), g_viewEnd }) + 30.0f;
        const float tspan = std::max(20.0f, total1 - total0);
        auto t2x = [&](float f) { return rsx + (f - total0) / tspan * rsw; };
        d->fillRect(d->user, rsx, rsy, rsw, rsh, kInput, rsh * 0.5f);
        const float thx0 = t2x(g_viewStart), thx1 = t2x(g_viewEnd);
        const bool rsHov = hasPtr && !overlayHover && hitRect(mx, my, rsx, rsy - 3.0f * sc, rsw, rsh + 6.0f * sc);
        d->fillRect(d->user, thx0, rsy, std::max(8.0f * sc, thx1 - thx0), rsh, rsHov ? kRaisedHi : kRaised, rsh * 0.5f);
        d->strokeRect(d->user, thx0, rsy, std::max(8.0f * sc, thx1 - thx0), rsh, kBorder, 1.0f, rsh * 0.5f);
        const float pxh = t2x(curFrame);
        d->drawLine(d->user, pxh, rsy - 2.0f * sc, pxh, rsy + rsh + 2.0f * sc, 1.5f, kRed);
        if (rsHov && lmbPressed) {
            g_dragMx0 = mx; g_dragV0 = g_viewStart; g_dragV1 = g_viewEnd;
            if (std::fabs(mx - thx0) <= 5.0f * sc) g_drag = Drag::ViewL;
            else if (std::fabs(mx - thx1) <= 5.0f * sc) g_drag = Drag::ViewR;
            else if (mx > thx0 && mx < thx1) g_drag = Drag::ViewPan;
            else {   // click outside the thumb: centre the view there
                const float c = total0 + (mx - rsx) / rsw * tspan;
                g_viewStart = c - span * 0.5f; g_viewEnd = c + span * 0.5f;
            }
        }
        // drag state also needs the total mapping
        if (g_drag == Drag::ViewPan || g_drag == Drag::ViewL || g_drag == Drag::ViewR) {
            if (!lmbDown) g_drag = Drag::None;
            else {
                const float df = (mx - g_dragMx0) / rsw * tspan;
                if (g_drag == Drag::ViewPan) { g_viewStart = g_dragV0 + df; g_viewEnd = g_dragV1 + df; }
                else if (g_drag == Drag::ViewL) g_viewStart = std::min(g_dragV0 + df, g_viewEnd - 10.0f);
                else g_viewEnd = std::max(g_dragV1 + df, g_viewStart + 10.0f);
            }
        }
    }

    // ========================================================================
    // 7. Playhead (red tab + line)
    // ========================================================================
    {
        const float px = f2x(curFrame);
        if (px >= tlX - 1.0f && px <= tlX + tlW + 1.0f) {
            d->pushClip(d->user, tlX, rulerY, tlW, rowsH + hdrH);
            d->drawLine(d->user, px, rulerY + hdrH * 0.4f, px, rowsY + rowsH, 1.5f, kRed);
            char fb[16]; std::snprintf(fb, sizeof(fb), "%04d", curF);
            const float tw = d->measureText(d->user, 8.6f * sc, fb) + 8.0f * sc;
            d->fillRect(d->user, px - tw * 0.5f, rulerY + 2.0f * sc, tw, 13.0f * sc, kRed, 2.0f * sc);
            textCenter(d, px, rulerY + 4.0f * sc, 8.6f * sc, kText, fb);
            d->popClip(d->user);
        }
    }

    // ========================================================================
    // 8. Active drags
    // ========================================================================
    if (g_drag != Drag::None && g_drag != Drag::ViewPan && g_drag != Drag::ViewL && g_drag != Drag::ViewR) {
        const bool held = lmbDown || (g_drag == Drag::Scrub && mmbDown);
        const float mf = x2f(mx);
        switch (g_drag) {
            case Drag::Scrub:
                tp.playing = false;
                tp.frame = std::clamp(tp.snap ? static_cast<float>(roundFrame(mf)) : mf, -static_cast<float>(SQ::kMaxFrame), static_cast<float>(SQ::kMaxFrame));
                break;
            case Drag::FrameSpin:
                tp.frame = std::clamp(static_cast<float>(roundFrame(g_dragV0 + (mx - g_dragMx0) * 0.5f)), -static_cast<float>(SQ::kMaxFrame), static_cast<float>(SQ::kMaxFrame));
                break;
            case Drag::RangeStart:
                q.startFrame = std::clamp(roundFrame(mf), 0, q.endFrame - 1);
                SQ::markDirty();
                break;
            case Drag::RangeEnd:
                q.endFrame = std::clamp(roundFrame(mf), q.startFrame + 1, SQ::kMaxFrame);
                SQ::markDirty();
                break;
            case Drag::Keys:
            case Drag::Events: {
                int delta = roundFrame(mf - g_dragF0);
                if (tp.snap && !ctrl) {   // Ctrl while dragging = no snapping
                    const int target = snapFrame(q, g_dragAnchorF + delta, curF, tlW / span, 6.0f * sc);
                    delta = target - g_dragAnchorF;
                }
                g_dragDelta = std::clamp(delta, -2 * SQ::kMaxFrame, 2 * SQ::kMaxFrame);
                if (!held) {
                    commitKeyMove(q, g_dragDelta);
                    g_dragDelta = 0;
                }
                break;
            }
            case Drag::SecMove:
            case Drag::SecL:
            case Drag::SecR: {
                SQ::Track* t = SQ::findTrack(g_dragTrack);
                if (!t || t->locked || g_dragSec < 0 || g_dragSec >= (int)t->sections.size()) { g_drag = Drag::None; break; }
                auto& s = t->sections[g_dragSec];
                const int oldStart = s.start;
                int df = roundFrame(mf - g_dragF0);
                if (tp.snap && !ctrl) df = snapFrame(q, g_dragAnchorF + df, curF, tlW / span, 6.0f * sc) - g_dragAnchorF;
                const int s0 = static_cast<int>(g_dragV0), e0 = static_cast<int>(g_dragV1);
                if (g_drag == Drag::SecMove) {
                    const int lenF = std::max(1, e0 - s0);
                    s.start = std::clamp(s0 + df, -SQ::kMaxFrame, SQ::kMaxFrame - lenF);
                    s.end = s.start + lenF;
                }
                else if (g_drag == Drag::SecL) s.start = std::clamp(s0 + df, -SQ::kMaxFrame, s.end - 1);
                else s.end = std::clamp(e0 + df, s.start + 1, SQ::kMaxFrame);
                // keep the open text editor pointing at the same card
                if (g_textEdit.active && g_textEdit.track == t->id && g_textEdit.start == oldStart) g_textEdit.start = s.start;
                SQ::markDirty();
                if (!held) {
                    std::stable_sort(t->sections.begin(), t->sections.end(), [](const SQ::Section& a, const SQ::Section& b) { return a.start < b.start; });
                }
                break;
            }
            case Drag::Value: {
                SQ::Track* t = SQ::findTrack(g_dragTrack);
                if (!t || t->locked || g_dragCh < 0 || g_dragCh >= SQ::channelCount(t->type)) { g_drag = Drag::None; break; }
                if (std::fabs(mx - g_dragMx0) >= 1.0f) {
                    const float mul = ctrl ? 0.1f : (shift ? 10.0f : 1.0f);
                    const float nv = clampChannel(t->type, g_dragCh, g_dragV0 + (mx - g_dragMx0) * valueStep(t->type, g_dragCh) * mul);
                    if (std::isfinite(nv)) SQ::setKey(t->ch[g_dragCh], curF, nv, defInterp(tp));
                }
                break;
            }
            default: break;
        }
        if (!held) g_drag = Drag::None;
    }

    // ========================================================================
    // 9. Keyboard (only while the mouse is over the panel)
    // ========================================================================
    // Text card editor bar (bottom of the timeline) - captures typing while open
    if (g_textEdit.active) {
        SQ::Track* tt = SQ::findTrack(g_textEdit.track);
        SQ::Section* sec = nullptr;
        if (tt) for (auto& s : tt->sections) if (s.start == g_textEdit.start) { sec = &s; break; }
        if (!tt || !sec || tt->type != SQ::TrackType::Text) {
            g_textEdit.active = false;
        } else {
            const float eh = 24.0f * sc, ey = trnY - eh - 2.0f * sc, ex = tlX + 4.0f * sc, ew = std::max(80.0f * sc, tlW - 8.0f * sc);
            d->fillRect(d->user, ex, ey, ew, eh, kInput, 3.0f * sc);
            d->strokeRect(d->user, ex, ey, ew, eh, kOrange, 1.2f, 3.0f * sc);
            const bool blink = ((GetTickCount64() / 500) & 1) == 0;
            static char s_line[SQ::kMaxTextLen + 48];
            std::snprintf(s_line, sizeof(s_line), "Text: %s%s", g_textEdit.buf, blink ? "_" : " ");
            textFit(d, ex + 6.0f * sc, ey + (eh - 9.4f * sc) * 0.5f, ew - 190.0f * sc, 9.4f * sc, kText, s_line);
            textRight(d, ex + ew - 6.0f * sc, ey + (eh - 8.6f * sc) * 0.5f, 8.6f * sc, kMuted, "Enter = save   Esc = cancel");
            const int r = pollText(g_textEdit.buf, sizeof(g_textEdit.buf));
            if (r == 1) {
                if (g_textEdit.buf[0] && sec->text != g_textEdit.buf) {   // empty Enter keeps the old text
                    SQ::undoCheckpoint("Edit text card");
                    sec->text = g_textEdit.buf;
                    for (auto& ch2 : sec->text) if (static_cast<unsigned char>(ch2) < 32) ch2 = ' ';
                    SQ::markDirty();
                }
                g_textEdit.active = false;
            } else if (r == -1) {
                g_textEdit.active = false;
            }
        }
    }

    const bool typing = g_searchFocus || g_textEdit.active;
    if (g_picker.open && !typing && !g_pop.open && keyEdge(VK_ESCAPE)) g_picker.open = false;
    if (hoverPanel && !typing && !g_pop.open && !g_picker.open) {
        if (keyEdge(VK_SPACE)) { if (tp.playing) tp.playing = false; else startPlayback(q, tp, 1); }
        if (keyEdge(VK_LEFT))  jumpTo(tp, static_cast<float>(curF - (shift ? 10 : 1)), false);
        if (keyEdge(VK_RIGHT)) jumpTo(tp, static_cast<float>(curF + (shift ? 10 : 1)), false);
        if (keyEdge(VK_HOME))  jumpTo(tp, static_cast<float>(q.startFrame), true);
        if (keyEdge(VK_END))   jumpTo(tp, static_cast<float>(q.endFrame), false);
        const bool kK = keyEdge('K');
        const bool kEnter = keyEdge(VK_RETURN);
        if (kK || kEnter) {
            if (SQ::Track* t = SQ::findTrack(tp.selTrackId)) keyTrackNow(q, tp, *t, curF);
            else toast = "Select a track first (click its name)";
        }
        if (keyEdge(VK_DELETE)) {
            const int nSel = countSelected(q);
            if (nSel > 0) {
                const int n = deleteSelected(q);
                char b[96];
                if (n > 0) std::snprintf(b, sizeof(b), "Deleted %d item(s) - Z to undo", n);
                else std::snprintf(b, sizeof(b), "Selected keys are on locked tracks");
                toast = b;
            } else {
                toast = "Nothing selected - click a key (Shift+click for more), then Delete";
            }
        }
        if (keyEdge('F')) fitView(q);
        if (keyEdge('L')) tp.loop = !tp.loop;
        if (keyEdge(VK_OEM_4)) { SQ::undoCheckpoint("Playback range"); q.startFrame = std::clamp(curF, 0, q.endFrame - 1); SQ::markDirty(); }          // [
        if (keyEdge(VK_OEM_6)) { SQ::undoCheckpoint("Playback range"); q.endFrame = std::clamp(curF, q.startFrame + 1, SQ::kMaxFrame); SQ::markDirty(); } // ]
        if (keyEdge('M') && (int)q.marks.size() < SQ::kMaxMarks) { SQ::undoCheckpoint("Add mark"); q.marks.push_back(curF); SQ::markDirty(); }
        // Undo / redo: Z / Shift+Z (Ctrl+Z belongs to the Scene Studio's own undo)
        if (keyEdge('Z') && !ctrl) doUndo(shift);
        // previous / next key: , and .
        if (keyEdge(VK_OEM_COMMA)) { int nf; if (neighbourKey(q, 0, curFrame, -1, nf)) jumpTo(tp, static_cast<float>(nf), false); }
        if (keyEdge(VK_OEM_PERIOD)) { int nf; if (neighbourKey(q, 0, curFrame, 1, nf)) jumpTo(tp, static_cast<float>(nf), false); }
        // copy / paste keys
        const bool kC = keyEdge('C'), kV = keyEdge('V');
        if (ctrl && kC) {
            const int n = copySelected(q);
            char b[64];
            if (n > 0) std::snprintf(b, sizeof(b), "Copied %d key(s) - Ctrl+V pastes at the playhead", n);
            else std::snprintf(b, sizeof(b), "Select keys to copy first");
            toast = b;
        }
        if (ctrl && kV) pasteAt(q, curF, toast);
        if (keyEdge(VK_ESCAPE)) clearSelection(q);
    } else {
        // keep edge state fresh so a key held while hovering in does not fire
        static const int kWatched[] = { VK_SPACE, VK_LEFT, VK_RIGHT, VK_HOME, VK_END, 'K', VK_RETURN, VK_DELETE, 'F', 'L', VK_OEM_4, VK_OEM_6, 'M',
                                        'Z', 'C', 'V', VK_OEM_COMMA, VK_OEM_PERIOD, VK_ESCAPE };
        for (int vk : kWatched) {
            g_prevKeys[vk & 0xFF] = (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
    }

    // ========================================================================
    // 9b. Outliner item picker
    // ========================================================================
    if (g_picker.open) {
        const float px = g_picker.x, py = g_picker.y;
        d->fillRect(d->user, px + 2.0f, py + 3.0f, pkW, pkH, rgba(0, 0, 0, 0.5f), 4.0f * sc);
        d->fillRect(d->user, px, py, pkW, pkH, kRaised, 4.0f * sc);
        d->strokeRect(d->user, px, py, pkW, pkH, kBorder, 1.0f, 4.0f * sc);
        const SQ::Track* rebindT = g_picker.rebindTrack > 0 ? SQ::findTrack(g_picker.rebindTrack) : nullptr;
        if (g_picker.rebindTrack > 0 && !rebindT) g_picker.rebindTrack = 0;
        static char s_title[96];
        if (rebindT) std::snprintf(s_title, sizeof(s_title), "Rebind '%.32s' to...", rebindT->name);
        else std::snprintf(s_title, sizeof(s_title), "Add an Outliner item to the Sequencer");
        textFit(d, px + 8.0f * sc, py + 5.0f * sc, pkW - 30.0f * sc, 9.4f * sc, kText, s_title);
        // close [x]
        const bool xHov = pickerHover && hitRect(mx, my, px + pkW - 20.0f * sc, py + 3.0f * sc, 16.0f * sc, 14.0f * sc);
        textCenter(d, px + pkW - 12.0f * sc, py + 4.0f * sc, 9.4f * sc, xHov ? kRed : kMuted, "x");
        if (xHov && pickerClick) g_picker.open = false;
        // kind filter chips + "Add Selected"
        const float fy = py + 22.0f * sc, fh = 16.0f * sc;
        float fx = px + 6.0f * sc;
        static const char* kChip[6] = { "All", "VEH", "NPC", "ANM", "PRP", "FX" };
        for (int i = 0; i < 6; ++i) {
            const float cw = (i == 0 ? 28.0f : 32.0f) * sc;
            const int kf = i - 1;
            const bool on = g_picker.filter == kf;
            const bool hov = pickerHover && hitRect(mx, my, fx, fy, cw, fh);
            d->fillRect(d->user, fx, fy, cw, fh, on ? withA(kf >= 0 ? kindColor(kf) : kBlue, 0.45f) : (hov ? kRaisedHi : kInput), 3.0f * sc);
            textCenter(d, fx + cw * 0.5f, fy + (fh - 8.2f * sc) * 0.5f, 8.2f * sc, on ? kText : kMuted, kChip[i]);
            if (hov && pickerClick) { g_picker.filter = kf; g_picker.scroll = 0.0f; }
            fx += cw + 3.0f * sc;
        }
        const int selUid = outlinerSelectedUid(hud);
        if (!rebindT) {
            const float aw = px + pkW - 6.0f * sc - fx;
            if (aw > 60.0f * sc) {
                const bool hov = pickerHover && hitRect(mx, my, fx, fy, aw, fh);
                d->fillRect(d->user, fx, fy, aw, fh, selUid > 0 ? (hov ? withA(kGreen, 0.6f) : withA(kGreen, 0.35f)) : kInput, 3.0f * sc);
                textCenter(d, fx + aw * 0.5f, fy + (fh - 8.2f * sc) * 0.5f, 8.2f * sc, selUid > 0 ? kText : kMuted, "+ Add Selected");
                if (hov) tip(true, "One click: add tracks for the item selected in the Outliner (Transform for props / vehicles, Transform + Animation for NPCs and animals).");
                if (hov && pickerClick) {
                    const SQ::ItemRef* ir = selUid > 0 ? SQ::findItemRef(selUid) : nullptr;
                    if (!ir) toast = selUid > 0 ? "That item isn't ready yet - try again in a moment" : "Select an item in the Outliner first";
                    else {
                        int mask = ir->attached ? 0 : SQ::kAddXform;
                        if (ir->kind == 1 || ir->kind == 2) mask |= SQ::kAddAnim;
                        if (ir->kind == 4) mask = SQ::kAddXform;
                        if (mask == 0) toast = "Attached items follow their parent - add the parent instead";
                        else {
                            SQ::Cmd c; c.type = SQ::CmdType::AddTracksForItem; c.uid = ir->uid; c.param = mask; c.frame = curF;
                            SQ::pushCmd(c);
                            g_picker.open = false;
                        }
                    }
                }
            }
        }
        // list
        const float ly = py + pkHdrH, lh = pkH - pkHdrH - 6.0f * sc;
        d->pushClip(d->user, px + 2.0f, ly, pkW - 4.0f, lh);
        if (pkCount == 0) {
            textCenter(d, px + pkW * 0.5f, ly + 10.0f * sc, 9.0f * sc, kMuted, SQ::itemsKnown() ? "The scene has no items yet - spawn some in the Scene Studio" : "Loading scene items...");
        }
        int shown = 0;
        for (int i = 0; i < pkCount; ++i) {
            const SQ::ItemRef& ir = pkItems[i];
            if (g_picker.filter >= 0 && ir.kind != g_picker.filter) continue;
            const float iy = ly + static_cast<float>(shown) * pkRowH - g_picker.scroll;
            ++shown;
            if (iy + pkRowH < ly || iy > ly + lh) continue;
            const bool hov = pickerHover && hitRect(mx, my, px, iy, pkW, pkRowH) && my >= ly && my < ly + lh;
            const bool isSel = ir.uid == selUid;
            int nTracks = 0;
            for (const auto& o : q.tracks) if (o.bindUid == ir.uid && SQ::trackNeedsItem(o.type)) ++nTracks;
            const bool isCur = rebindT && rebindT->bindUid == ir.uid;
            if (hov) d->fillRect(d->user, px + 2.0f, iy, pkW - 4.0f, pkRowH, kBlue, 3.0f * sc);
            else if (isSel) d->fillRect(d->user, px + 2.0f, iy, pkW - 4.0f, pkRowH, withA(kBlue, 0.25f), 3.0f * sc);
            const NodColor kc = kindColor(ir.kind);
            d->fillRect(d->user, px + 6.0f * sc, iy + 3.0f * sc, 28.0f * sc, pkRowH - 6.0f * sc, withA(kc, 0.85f), 2.0f * sc);
            textCenter(d, px + 20.0f * sc, iy + (pkRowH - 7.8f * sc) * 0.5f, 7.8f * sc, kBlack, SQ::kindTag(ir.kind));
            char st[48];
            if (ir.pending) std::snprintf(st, sizeof(st), "spawning");
            else if (isCur) std::snprintf(st, sizeof(st), "current");
            else if (ir.attached) std::snprintf(st, sizeof(st), "attached");
            else if (nTracks > 0) std::snprintf(st, sizeof(st), "%d track%s", nTracks, nTracks > 1 ? "s" : "");
            else st[0] = '\0';
            if (isSel && !st[0]) std::snprintf(st, sizeof(st), "selected");
            const float stW = st[0] ? d->measureText(d->user, 8.2f * sc, st) + 8.0f * sc : 0.0f;
            textFit(d, px + 40.0f * sc, iy + (pkRowH - 9.0f * sc) * 0.5f, pkW - 48.0f * sc - stW, 9.0f * sc, ir.pending ? kMuted : kText, ir.label[0] ? ir.label : "(unnamed)");
            if (st[0]) textRight(d, px + pkW - 8.0f * sc, iy + (pkRowH - 8.2f * sc) * 0.5f, 8.2f * sc, ir.attached || ir.pending ? kYellow : kMuted, st);
            if (hov && pickerClick) {
                if (ir.pending) { toast = "That item is still spawning - try again in a moment"; continue; }
                if (rebindT) {
                    if (const char* why = bindRefusal(rebindT->type, ir)) { toast = why; continue; }
                    if (SQ::Track* rt = SQ::findTrack(rebindT->id)) {
                        SQ::undoCheckpoint("Rebind track");
                        rt->bindUid = ir.uid;
                        std::snprintf(rt->name, sizeof(rt->name), "%s", ir.label[0] ? ir.label : SQ::trackTypeName(rt->type));
                        SQ::markDirty();
                        toast = std::string("Rebound to ") + rt->name;
                    }
                    g_picker.open = false;
                } else {
                    std::vector<std::string> it;
                    std::vector<int> ids;
                    char hdr[64]; std::snprintf(hdr, sizeof(hdr), "%s  %.40s", SQ::kindTag(ir.kind), ir.label);
                    it.emplace_back(hdr); ids.push_back(-1);
                    const bool actor = ir.kind == 1 || ir.kind == 2;
                    if (!ir.attached) {
                        it.emplace_back("Transform (move / rotate / resize)"); ids.push_back(SQ::kAddXform);
                    }
                    if (ir.kind != 4) { it.emplace_back("Visibility (show / hide)"); ids.push_back(SQ::kAddVis); }
                    if (actor) { it.emplace_back("Animation (play clips)"); ids.push_back(SQ::kAddAnim); }
                    if (!ir.attached && ir.kind != 4) { it.emplace_back("Transform + Visibility"); ids.push_back(SQ::kAddXform | SQ::kAddVis); }
                    if (actor && !ir.attached) { it.emplace_back("Transform + Animation"); ids.push_back(SQ::kAddXform | SQ::kAddAnim); }
                    if (ir.attached) { it.emplace_back("(Transform: attached items follow their parent)"); ids.push_back(-1); }
                    openPopup(mx, my, PK_ItemAdd, std::move(it), std::move(ids), 0, -1, curF, ir.uid);
                    g_picker.open = true;   // stays open behind the menu
                }
            }
        }
        d->popClip(d->user);
        // scrollbar
        const float contH = static_cast<float>(shown) * pkRowH;
        if (contH > lh + 1.0f) {
            g_picker.scroll = std::clamp(g_picker.scroll, 0.0f, contH - lh);
            const float thH = std::max(14.0f * sc, lh * lh / contH);
            const float thY = ly + (lh - thH) * (g_picker.scroll / (contH - lh));
            d->fillRect(d->user, px + pkW - 6.0f * sc, thY, 3.0f * sc, thH, kBorder, 1.5f * sc);
        } else {
            g_picker.scroll = 0.0f;
        }
    }

    // ========================================================================
    // 10. Popup menu
    // ========================================================================
    if (g_pop.open) {
        const float pw = 250.0f * sc, ih = 19.0f * sc;
        const float ph = static_cast<float>(g_pop.items.size()) * ih + 6.0f * sc;
        g_pop.x = std::clamp(g_pop.x, 0.0f, std::max(0.0f, in->screenW - pw));
        g_pop.y = std::clamp(g_pop.y, 0.0f, std::max(0.0f, in->screenH - ph));
        d->fillRect(d->user, g_pop.x + 2.0f, g_pop.y + 3.0f, pw, ph, rgba(0, 0, 0, 0.5f), 4.0f * sc);
        d->fillRect(d->user, g_pop.x, g_pop.y, pw, ph, kRaised, 4.0f * sc);
        d->strokeRect(d->user, g_pop.x, g_pop.y, pw, ph, kBorder, 1.0f, 4.0f * sc);
        int chosen = -1;
        for (int i = 0; i < (int)g_pop.items.size(); ++i) {
            const float iy = g_pop.y + 3.0f * sc + static_cast<float>(i) * ih;
            const bool heading = i < (int)g_pop.ids.size() && g_pop.ids[i] == -1;
            const bool hov = !heading && popupHover && hitRect(mx, my, g_pop.x, iy, pw, ih);
            if (heading) {
                if (i > 0) d->drawLine(d->user, g_pop.x + 6.0f * sc, iy + 1.0f, g_pop.x + pw - 6.0f * sc, iy + 1.0f, 1.0f, kBorder);
                textFit(d, g_pop.x + 8.0f * sc, iy + (ih - 8.6f * sc) * 0.5f, pw - 14.0f * sc, 8.6f * sc, kMuted, g_pop.items[i].c_str());
                continue;
            }
            const bool danger = g_pop.items[i].compare(0, 6, "Delete") == 0 || g_pop.items[i].compare(0, 5, "Clear") == 0 ||
                                g_pop.items[i].compare(0, 4, "Yes,") == 0;
            if (hov) d->fillRect(d->user, g_pop.x + 2.0f, iy, pw - 4.0f, ih, danger ? withA(kRed, 0.75f) : kBlue, 3.0f * sc);
            textFit(d, g_pop.x + 8.0f * sc, iy + (ih - 9.0f * sc) * 0.5f, pw - 14.0f * sc, 9.0f * sc, (danger && !hov) ? withA(kRed, 0.95f) : kText, g_pop.items[i].c_str());
            if (hov && in->mousePressed && hasPtr) chosen = i;
        }
        if (chosen >= 0) {
            const int id = (chosen < (int)g_pop.ids.size()) ? g_pop.ids[chosen] : chosen;
            const Popup p = g_pop;
            g_pop.open = false;
            SQ::Track* t = SQ::findTrack(p.track);
            const SQ::Interp defIp = defInterp(tp);
            const int rangeF0 = q.startFrame, rangeF1 = q.endFrame;
            switch (p.kind) {
                case PK_FpsMenu: rescaleFps(q, tp, id); break;
                case PK_InterpMenu:
                    if (id < 0 || id >= SQ::kInterpCount) break;
                    tp.defaultInterp = static_cast<uint8_t>(id);
                    if (countSelected(q) > 0) setInterpSelected(q, static_cast<SQ::Interp>(id));
                    SQ::markDirty();   // saved with the project
                    break;
                case PK_Confirm: {
                    if (id != 1) { g_confirm = Confirm{}; break; }
                    const Confirm c = g_confirm;
                    g_confirm = Confirm{};
                    if (c.op == 1) {
                        SQ::undoCheckpoint(c.label[0] ? c.label : "Delete keys");
                        const int n = SQ::deleteKeys(c.track, c.mask, c.f0, c.f1, c.withItems);
                        char b[96]; std::snprintf(b, sizeof(b), "Deleted %d key(s) - Z to undo", n);
                        toast = b;
                        shades::engine::scene_log::event("SEQ", "delete keys track=%d mask=0x%X %d..%d n=%d", c.track, c.mask, c.f0, c.f1, n);
                    } else if (c.op == 2) {
                        if (SQ::findTrack(c.track)) {
                            SQ::undoCheckpoint("Delete track");
                            pend.removeTrack = c.track; pend.any = true;
                            toast = "Track deleted - Z to undo";
                        }
                    } else if (c.op == 3) {
                        if (SQ::Track* ct = SQ::findTrack(c.track)) {
                            SQ::undoCheckpoint("Clear track");
                            for (int cc = 0; cc < SQ::kMaxChannels; ++cc) ct->ch[cc].keys.clear();
                            ct->sections.clear();
                            ct->events.clear();
                            SQ::markDirty();
                            toast = "Track cleared - Z to undo";
                        }
                    }
                    break;
                }
                case PK_ItemAdd: {
                    // p.idx = item uid, id = kAdd* mask
                    const SQ::ItemRef* ir = SQ::findItemRef(p.idx);
                    if (!ir) { toast = "That item is gone from the scene"; break; }
                    SQ::Cmd c; c.type = SQ::CmdType::AddTracksForItem; c.uid = ir->uid; c.param = id; c.frame = curF;
                    SQ::pushCmd(c);
                    g_picker.open = false;
                    break;
                }
                case PK_ChannelRow: {
                    if (!t || p.ch < 0 || p.ch >= SQ::channelCount(t->type)) break;
                    if (t->locked) { toast = "Track is locked (right-click the track > Unlock Track)"; break; }
                    char lb[64];
                    if (id == RA_KeyChannel) {
                        SQ::undoCheckpoint("Add key");
                        const float v = SQ::evalCurve(t->ch[p.ch], static_cast<float>(curF), SQ::channelDefault(t->type, p.ch));
                        SQ::setKey(t->ch[p.ch], curF, clampChannel(t->type, p.ch, v), defIp);
                    } else if (id == RA_DelChannelAtPlayhead) {
                        std::snprintf(lb, sizeof(lb), "Delete %s key", SQ::channelName(t->type, p.ch));
                        askDeleteKeys(p.x, p.y, 1, t->id, 1u << p.ch, curF, curF, false, lb, toast);
                    } else if (id == RA_DelChannelAll) {
                        std::snprintf(lb, sizeof(lb), "All %s keys", SQ::channelName(t->type, p.ch));
                        askDeleteKeys(p.x, p.y, 1, t->id, 1u << p.ch, -SQ::kMaxFrame, SQ::kMaxFrame, false, lb, toast);
                    }
                    break;
                }
                case PK_AddTrack: {
                    const bool trackListFull = (int)q.tracks.size() >= SQ::kMaxTracks;
                    if (id != 7) SQ::undoCheckpoint("Add track");
                    switch (id) {
                        case 0: { SQ::Cmd c; c.type = SQ::CmdType::NewCameraFromView; c.frame = curF; SQ::pushCmd(c); break; }
                        case 1: { SQ::Track* n = SQ::addTrack(SQ::TrackType::CameraCuts, "Camera Cuts"); if (n) tp.selTrackId = n->id; break; }
                        case 2: { SQ::Cmd c; c.type = SQ::CmdType::AddTransformTrackForSelected; c.frame = curF; SQ::pushCmd(c); break; }
                        case 3: { SQ::Cmd c; c.type = SQ::CmdType::AddAnimTrackForSelected; c.frame = curF; SQ::pushCmd(c); break; }
                        case 4: {
                            int n = 1; for (const auto& o : q.tracks) if (o.type == SQ::TrackType::Event) ++n;
                            char nm[24]; std::snprintf(nm, sizeof(nm), "Events %d", n);
                            if (SQ::Track* nt = SQ::addTrack(SQ::TrackType::Event, nm)) tp.selTrackId = nt->id;
                            break;
                        }
                        case 5: {
                            if (SQ::Track* nt = SQ::addTrack(SQ::TrackType::Fade, "Fade")) {
                                tp.selTrackId = nt->id;
                                if (nt->ch[0].keys.empty()) SQ::setKey(nt->ch[0], curF, 0.0f, defIp);
                            }
                            break;
                        }
                        case 6: {
                            if (SQ::Track* nt = SQ::addTrack(SQ::TrackType::TimeOfDay, "Time of Day")) {
                                tp.selTrackId = nt->id;
                                if (nt->ch[0].keys.empty()) SQ::setKey(nt->ch[0], curF, 12.0f, defIp);
                                toast = "Time of Day: drag the value (HH:MM) to set the hour at the playhead";
                            }
                            break;
                        }
                        case 7: openPicker(p.x, p.y, 0); break;
                        case 8: {
                            const int uid = outlinerSelectedUid(hud);
                            if (uid <= 0) { toast = "Select an item in the Outliner first (or use Outliner Item...)"; break; }
                            SQ::Cmd c; c.type = SQ::CmdType::AddTracksForItem; c.uid = uid; c.param = SQ::kAddVis; c.frame = curF;
                            SQ::pushCmd(c);
                            break;
                        }
                        case 9: {
                            if (SQ::Track* nt = SQ::addTrack(SQ::TrackType::TimeScale, "Slow Motion")) {
                                tp.selTrackId = nt->id;
                                if (nt->ch[0].keys.empty()) SQ::setKey(nt->ch[0], curF, 1.0f, defIp);
                                toast = "Slow Motion: drag the value (1.00x = normal, 0.10x = slowest) and key it over time";
                            }
                            break;
                        }
                        case 10: {
                            int n = 1; for (const auto& o : q.tracks) if (o.type == SQ::TrackType::Text) ++n;
                            char nm[24];
                            if (n > 1) std::snprintf(nm, sizeof(nm), "Text %d", n);
                            else std::snprintf(nm, sizeof(nm), "Text Cards");
                            if (SQ::Track* nt = SQ::addTrack(SQ::TrackType::Text, nm)) {
                                tp.selTrackId = nt->id;
                                keyTrackNow(q, tp, *nt, curF);   // first card + editor
                            }
                            break;
                        }
                        default: break;
                    }
                    if (id == 2 || id == 3) toast = "Adding a track for the item selected in the Outliner...";
                    if (trackListFull && (id == 1 || id == 4 || id == 5 || id == 6 || id == 9 || id == 10) && toast.empty())
                        toast = "Track limit reached (48) - delete a track first";
                    break;
                }
                case PK_Ruler:
                    switch (id) {
                        case 0: SQ::undoCheckpoint("Playback range"); q.startFrame = std::clamp(p.frame, 0, q.endFrame - 1); SQ::markDirty(); break;
                        case 1: SQ::undoCheckpoint("Playback range"); q.endFrame = std::clamp(p.frame, q.startFrame + 1, SQ::kMaxFrame); SQ::markDirty(); break;
                        case 2:
                            if ((int)q.marks.size() >= SQ::kMaxMarks) { toast = "Mark limit reached"; break; }
                            SQ::undoCheckpoint("Add mark"); q.marks.push_back(p.frame); SQ::markDirty();
                            break;
                        case 3: if (!q.marks.empty()) { SQ::undoCheckpoint("Clear marks"); q.marks.clear(); SQ::markDirty(); } break;
                        case 4: {
                            const int last = SQ::lastContentFrame();
                            if (last > q.startFrame) { SQ::undoCheckpoint("Playback range"); q.endFrame = std::min(last, SQ::kMaxFrame); SQ::markDirty(); }
                            break;
                        }
                        case 5: fitView(q); break;                                   // view only: not an edit
                        case 6: tp.showSecs = !tp.showSecs; SQ::markDirty(); break;  // saved preference
                        case 7: askDeleteKeys(p.x, p.y, 1, 0, SQ::kAllChannels, curF, curF, true, "Keys at playhead (all tracks)", toast); break;
                        case 8: askDeleteKeys(p.x, p.y, 1, 0, SQ::kAllChannels, rangeF0, rangeF1, true, "Keys in playback range (all tracks)", toast); break;
                        default:
                            if (id >= 20 && id - 20 < (int)q.marks.size()) {
                                SQ::undoCheckpoint("Delete mark");
                                q.marks.erase(q.marks.begin() + (id - 20));
                                SQ::markDirty();
                            }
                            break;
                    }
                    break;
                case PK_Key:
                    if (id >= 0 && id < SQ::kInterpCount) setInterpSelected(q, static_cast<SQ::Interp>(id));
                    else if (id == 20) jumpTo(tp, static_cast<float>(p.frame), false);
                    else if (id == 21) {
                        const int n = copySelected(q);
                        char b[64]; std::snprintf(b, sizeof(b), "Copied %d key(s)", n);
                        toast = b;
                    } else if (id == 22) {
                        if (copySelected(q) > 0) pasteAt(q, curF, toast);
                    } else if (id == 23) {
                        const int n = deleteSelected(q);
                        char b[64];
                        if (n > 0) std::snprintf(b, sizeof(b), "Deleted %d key(s) - Z to undo", n);
                        else std::snprintf(b, sizeof(b), "Those keys are on a locked track");
                        toast = b;
                    }
                    break;
                case PK_Section:
                    if (!t || p.idx < 0 || p.idx >= (int)t->sections.size()) break;
                    if (t->locked && id != 4) { toast = "Track is locked (right-click the track > Unlock Track)"; break; }
                    if (id == 0) { SQ::undoCheckpoint("Delete section"); t->sections.erase(t->sections.begin() + p.idx); SQ::markDirty(); }
                    else if (id == 1) { SQ::undoCheckpoint("Loop clip"); t->sections[p.idx].loop = !t->sections[p.idx].loop; SQ::markDirty(); }
                    else if (id == 2) {
                        auto& s = t->sections[p.idx];
                        if (s.clipSecs > 0.05f) {
                            SQ::undoCheckpoint("Trim section");
                            s.end = std::min(SQ::kMaxFrame, s.start + std::max(1, static_cast<int>(std::lround(s.clipSecs * static_cast<float>(fps)))));
                            SQ::markDirty();
                        } else toast = "Clip length unknown - drag the right edge instead";
                    } else if (id == 3) {
                        std::vector<std::string> it;
                        std::vector<int> ids;
                        for (const auto& o : q.tracks) if (o.type == SQ::TrackType::Camera) { it.push_back(o.name); ids.push_back(o.id); }
                        if (!it.empty()) openPopup(p.x, p.y, PK_CutCamera, std::move(it), std::move(ids), t->id, -1, p.frame, p.idx);
                    } else if (id == 4 && t->type == SQ::TrackType::Text) {
                        beginTextEdit(*t, t->sections[p.idx]);
                        g_searchFocus = false;
                    } else if (id >= 10 && id < 10 + SQ::kTextStyleCount && t->type == SQ::TrackType::Text) {
                        SQ::undoCheckpoint("Text style");
                        t->sections[p.idx].style = static_cast<uint8_t>(id - 10);
                        SQ::markDirty();
                    }
                    break;
                case PK_CutCamera:
                    if (t && p.idx >= 0 && p.idx < (int)t->sections.size() && SQ::findTrack(id)) {
                        SQ::undoCheckpoint("Change cut camera");
                        t->sections[p.idx].camTrackId = id; SQ::markDirty();
                    }
                    break;
                case PK_Event:
                    if (!t || p.idx < 0 || p.idx >= (int)t->events.size()) break;
                    if (t->locked) { toast = "Track is locked"; break; }
                    if (id == 0) { SQ::undoCheckpoint("Delete event"); t->events.erase(t->events.begin() + p.idx); SQ::markDirty(); }
                    else if (id >= 10 && id - 10 < (int)SQ::EventType::Count) { SQ::undoCheckpoint("Event type"); t->events[p.idx].type = static_cast<uint8_t>(id - 10); SQ::markDirty(); }
                    break;
                case PK_AddEvent:
                    if (t && !t->locked && (int)t->events.size() < SQ::kMaxEvents && id >= 0 && id < (int)SQ::EventType::Count) {
                        SQ::undoCheckpoint("Add event");
                        SQ::EventKey e; e.frame = p.frame; e.type = static_cast<uint8_t>(id);
                        t->events.push_back(e);
                        std::stable_sort(t->events.begin(), t->events.end(), [](const SQ::EventKey& a, const SQ::EventKey& b) { return a.frame < b.frame; });
                        SQ::markDirty();
                    }
                    break;
                case PK_Lane:
                    if (!t) break;
                    if (id == 1) { jumpTo(tp, static_cast<float>(p.frame), false); break; }
                    if (id == 2) { pasteAt(q, p.frame, toast); break; }
                    if (id == 3) {
                        askDeleteKeys(p.x, p.y, 1, t->id, p.ch >= 0 ? (1u << p.ch) : SQ::kAllChannels, p.frame, p.frame, true, "Keys at this frame", toast);
                        break;
                    }
                    if (t->locked) { toast = "Track is locked (right-click the track > Unlock Track)"; break; }
                    if (t->type == SQ::TrackType::Event) {
                        std::vector<std::string> it;
                        std::vector<int> ids;
                        for (int k = 0; k < (int)SQ::EventType::Count; ++k) { it.push_back(SQ::eventTypeName(k)); ids.push_back(k); }
                        openPopup(p.x, p.y, PK_AddEvent, std::move(it), std::move(ids), t->id, -1, p.frame);
                    } else if (p.ch >= 0 && p.ch < SQ::channelCount(t->type) && (t->type == SQ::TrackType::Camera || t->type == SQ::TrackType::Transform)) {
                        // channel row: key just this channel with its current curve value
                        SQ::undoCheckpoint("Add key");
                        const float v = SQ::evalCurve(t->ch[p.ch], static_cast<float>(p.frame), SQ::channelDefault(t->type, p.ch));
                        SQ::setKey(t->ch[p.ch], p.frame, clampChannel(t->type, p.ch, v), defIp);
                    } else {
                        keyTrackNow(q, tp, *t, p.frame);
                    }
                    break;
                case PK_TrackRow: {
                    if (!t) break;
                    const bool lockedEdit = t->locked && (id == RA_Key || id == RA_AddText || id == RA_DelAtPlayhead || id == RA_DelInRange ||
                                                          id == RA_ClearTrack || id >= RA_DelGroupBase);
                    if (lockedEdit) { toast = "Track is locked (Unlock Track first)"; break; }
                    switch (id) {
                        case RA_Key: keyTrackNow(q, tp, *t, curF); break;
                        case RA_AddText: keyTrackNow(q, tp, *t, curF); break;
                        case RA_Mute: SQ::undoCheckpoint("Mute track"); t->muted = !t->muted; SQ::markDirty(); break;
                        case RA_Lock: SQ::undoCheckpoint("Lock track"); t->locked = !t->locked; SQ::markDirty(); break;
                        case RA_Pilot: { SQ::Cmd c; c.type = SQ::CmdType::PilotCamera; c.trackId = t->id; c.frame = curF; SQ::pushCmd(c); break; }
                        case RA_BindSel: {
                            const int uid = outlinerSelectedUid(hud);
                            const SQ::ItemRef* ir = uid > 0 ? SQ::findItemRef(uid) : nullptr;
                            if (uid <= 0) { toast = "Select an item in the Outliner first"; break; }
                            if (!ir) { toast = "That item isn't ready yet - try again in a moment"; break; }
                            if (const char* why = bindRefusal(t->type, *ir)) { toast = why; break; }
                            SQ::undoCheckpoint("Bind track");
                            t->bindUid = uid;
                            std::snprintf(t->name, sizeof(t->name), "%s", ir->label[0] ? ir->label : SQ::trackTypeName(t->type));
                            SQ::markDirty();
                            toast = std::string("Bound to ") + t->name;
                            break;
                        }
                        case RA_Rebind: openPicker(p.x, p.y, t->id); break;
                        case RA_Unbind:
                            SQ::undoCheckpoint("Unbind track");
                            t->bindUid = 0; SQ::markDirty();
                            toast = "Unbound - the track is ignored until you bind an item";
                            break;
                        case RA_DeleteTrack: askDeleteKeys(p.x, p.y, 2, t->id, 0, 0, 0, false, "Delete track", toast); break;
                        case RA_ClearTrack:  askDeleteKeys(p.x, p.y, 3, t->id, 0, 0, 0, false, "Clear track", toast); break;
                        case RA_DelAtPlayhead: askDeleteKeys(p.x, p.y, 1, t->id, SQ::kAllChannels, curF, curF, true, "Keys at playhead", toast); break;
                        case RA_DelInRange: askDeleteKeys(p.x, p.y, 1, t->id, SQ::kAllChannels, rangeF0, rangeF1, true, "Keys in playback range", toast); break;
                        case RA_CutHere: {
                            const int camId = t->id;
                            SQ::Track* cuts = SQ::addTrack(SQ::TrackType::CameraCuts, "Camera Cuts");
                            if (cuts && SQ::findTrack(camId)) addCut(q, *cuts, curF, camId);
                            else if (!cuts) toast = "Track limit reached";
                            break;
                        }
                        default:
                            if (id >= RA_DelGroupBase && id - RA_DelGroupBase < SQ::channelGroupCount(t->type)) {
                                const int g2 = id - RA_DelGroupBase;
                                char lb[40]; std::snprintf(lb, sizeof(lb), "All %s keys", SQ::channelGroupName(t->type, g2));
                                askDeleteKeys(p.x, p.y, 1, t->id, SQ::channelGroupMask(t->type, g2), -SQ::kMaxFrame, SQ::kMaxFrame, false, lb, toast);
                            }
                            break;
                    }
                    break;
                }
                default: break;
            }
        }
    }

    if (pend.any && pend.removeTrack) {
        if (g_textEdit.active && g_textEdit.track == pend.removeTrack) g_textEdit.active = false;
        SQ::removeTrack(pend.removeTrack);
    }
    // keep the view sane
    if (!std::isfinite(g_viewStart) || !std::isfinite(g_viewEnd) || g_viewEnd - g_viewStart < 10.0f) fitView(q);

    // Close the open undo step once nothing is being dragged (a whole drag = one step)
    if (g_drag == Drag::None) SQ::undoCommit();

    // Tooltip after a short hover (string literals / static buffers only)
    {
        const uint64_t nowMs = GetTickCount64();
        if (g_tip != g_tipShown) { g_tipShown = g_tip; g_tipSince = nowMs; }
        if (g_tip && !g_pop.open && g_drag == Drag::None && nowMs - g_tipSince > 450) {
            const float ts = 8.8f * sc, maxW = 440.0f * sc;
            const float tw = std::min(maxW, d->measureText(d->user, ts, g_tip));
            const bool two = d->measureText(d->user, ts, g_tip) > maxW;
            const float bw = tw + 14.0f * sc, bh = (two ? 2.0f : 1.0f) * ts * 1.35f + 9.0f * sc;
            float bx = mx + 14.0f * sc, by = my + 18.0f * sc;
            if (bx + bw > in->screenW) bx = std::max(0.0f, in->screenW - bw - 2.0f);
            if (by + bh > in->screenH) by = std::max(0.0f, my - bh - 6.0f * sc);
            d->fillRect(d->user, bx + 1.5f, by + 2.0f, bw, bh, rgba(0, 0, 0, 0.45f), 4.0f * sc);
            d->fillRect(d->user, bx, by, bw, bh, kChrome, 4.0f * sc);
            d->strokeRect(d->user, bx, by, bw, bh, kBorder, 1.0f, 4.0f * sc);
            drawCardText(d, bx + 7.0f * sc, by + 4.5f * sc, maxW, ts, kText, g_tip, false, 0.0f);
        }
    }
    toastLater(toast);   // pushed next frame before the lock is taken
}

} // namespace shades::ui::seqpanel
