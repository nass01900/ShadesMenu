// Cinematic Sequencer (BETA) — see sequencer_fx.h for the threading rules.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "features/sequencer_fx.h"
#include "features/sequencer_bridge.h"
#include "engine/scene_log.h"
#include "engine/script_ctx.h"
#include "native_caller.h"
#include "natives.h"
#include "state.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace shades::sequencer {

namespace SB = shades::features::scene_creator::seqbridge;
namespace SL = shades::engine::scene_log;
namespace N  = shvi::natives;

namespace {

// ============================================================================
// Lock — try-lock with stale-holder recovery (a holder aborted by the Crash Shield never runs its destructor)
// ============================================================================
std::atomic<bool>     g_lockFlag{ false };
std::atomic<DWORD>    g_lockOwner{ 0 };
std::atomic<uint64_t> g_lockSince{ 0 };
std::atomic<uint32_t> g_rev{ 1 };
std::atomic<uint32_t> g_lockSteals{ 0 };

Sequence         g_seq;
Transport        g_tp;
std::vector<Cmd> g_cmds;

// Scene items published by the script tick (fixed storage: no allocation)
ItemRef          g_itemRefs[kMaxItemRefs];
int              g_itemRefCount = 0;
bool             g_itemsKnown = false;

// Undo / redo (whole-sequence snapshots, committed when the data revision changes)
struct UndoStep {
    Sequence seq;
    char     label[40]{};
    uint64_t atMs = 0;
    bool     coalesce = false;
    size_t   weight = 0;             // keys + sections + events (memory budget)
};
std::vector<UndoStep> g_undo, g_redo;
Sequence  g_undoBase;
uint32_t  g_undoBaseRev = 0;
bool      g_undoBaseValid = false;
char      g_undoNextLabel[40] = "";
bool      g_undoNextCoalesce = false;
constexpr int    kUndoMaxSteps  = 40;
constexpr size_t kUndoMaxWeight = 400000;

constexpr float kDeg2Rad = 0.01745329252f;
constexpr float kRad2Deg = 57.2957795f;

// ---- Camera natives (rage.tools vi-natives: corroborated) ----
namespace nh {
constexpr uint64_t CREATE_CAMERA      = 0x15B993B9A8320786ULL;  // (Hash, BOOL) -> Cam
constexpr uint64_t DOES_CAM_EXIST     = 0x89B028FBEAC52BA8ULL;  // (Cam) -> BOOL
constexpr uint64_t DESTROY_CAM        = 0x2802AEBAB1981F49ULL;  // (Cam, BOOL)
constexpr uint64_t SET_CAM_ACTIVE     = 0x9EC7FF3778D6A435ULL;  // (Cam, BOOL)
constexpr uint64_t SET_CAM_COORD      = 0x611B6219061182BEULL;  // (Cam, Vector3, BOOL)
constexpr uint64_t SET_CAM_ROT        = 0xF52878E69C20597EULL;  // (Cam, Vector3, int order, BOOL)
constexpr uint64_t SET_CAM_FOV        = 0x77262BD6D89991A6ULL;  // (Cam, float)
constexpr uint64_t RENDER_SCRIPT_CAMS = 0x1B6BD1B0CCD7EE98ULL;  // (BOOL, BOOL, int, BOOL, BOOL, int)
}

bool isFinite3(const float v[3]) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }
bool sane3(const float v[3]) { return isFinite3(v) && std::fabs(v[0]) < 30000.0f && std::fabs(v[1]) < 30000.0f && std::fabs(v[2]) < 5000.0f; }

int clampFrame(int f) { return std::clamp(f, -kMaxFrame, kMaxFrame); }

float wrapNear(float v, float ref) {
    if (!std::isfinite(v) || !std::isfinite(ref)) return v;
    while (v - ref > 180.0f) v -= 360.0f;
    while (v - ref < -180.0f) v += 360.0f;
    return v;
}

} // namespace

// ============================================================================
// Guard
// ============================================================================
Guard::Guard(int maxWaitUs) noexcept {
    const DWORD me = GetCurrentThreadId();
    const uint64_t t0 = GetTickCount64();
    int spins = 0;
    for (;;) {
        bool expected = false;
        if (g_lockFlag.compare_exchange_weak(expected, true, std::memory_order_acquire)) {
            g_lockOwner.store(me, std::memory_order_relaxed);
            g_lockSince.store(GetTickCount64(), std::memory_order_relaxed);
            m_ok = true;
            return;
        }
        const DWORD own = g_lockOwner.load(std::memory_order_relaxed);
        const uint64_t since = g_lockSince.load(std::memory_order_relaxed);
        // Same thread already "holds" it: that holder was aborted by an SEH fault (we never nest Guards).
        // Another thread holding it for > 1.5 s: same story. Reclaim instead of freezing the game.
        if (own == me || (since != 0 && GetTickCount64() - since > 1500)) {
            g_lockOwner.store(me, std::memory_order_relaxed);
            g_lockSince.store(GetTickCount64(), std::memory_order_relaxed);
            g_lockSteals.fetch_add(1, std::memory_order_relaxed);
            m_ok = true;
            return;
        }
        if (++spins > 64) {
            if ((GetTickCount64() - t0) * 1000ull >= static_cast<uint64_t>(std::max(0, maxWaitUs))) return;
            SwitchToThread();
        } else {
            YieldProcessor();
        }
    }
}

Guard::~Guard() noexcept {
    if (!m_ok) return;
    if (g_lockOwner.load(std::memory_order_relaxed) != GetCurrentThreadId()) return;   // stolen from us
    g_lockOwner.store(0, std::memory_order_relaxed);
    g_lockSince.store(0, std::memory_order_relaxed);
    g_lockFlag.store(false, std::memory_order_release);
}

Sequence&  seq() { return g_seq; }
Transport& transport() { return g_tp; }
void       markDirty() { g_rev.fetch_add(1, std::memory_order_relaxed); }
uint32_t   revision() { return g_rev.load(std::memory_order_relaxed); }

void pushCmd(const Cmd& c) {
    if (g_cmds.size() < 64) g_cmds.push_back(c);
}

// ============================================================================
// Data helpers (Guard held)
// ============================================================================
int channelCount(TrackType t) {
    switch (t) {
        case TrackType::Camera:     return 8;
        case TrackType::Transform:  return 8;
        case TrackType::Fade:       return 1;
        case TrackType::TimeOfDay:  return 1;
        case TrackType::Visibility: return 1;
        case TrackType::TimeScale:  return 1;
        default:                    return 0;
    }
}

const char* channelName(TrackType t, int ch) {
    static const char* kCam[8] = { "Location.X", "Location.Y", "Location.Z", "Rotation.Pitch", "Rotation.Roll", "Rotation.Yaw", "Field Of View", "Handheld Shake" };
    static const char* kXf[8]  = { "Location.X", "Location.Y", "Location.Z", "Rotation.Pitch", "Rotation.Roll", "Rotation.Yaw", "Scale.Width", "Scale.Height" };
    switch (t) {
        case TrackType::Camera:     return (ch >= 0 && ch < 8) ? kCam[ch] : "?";
        case TrackType::Transform:  return (ch >= 0 && ch < 8) ? kXf[ch] : "?";
        case TrackType::Fade:       return "Fade Amount";
        case TrackType::TimeOfDay:  return "Hour";
        case TrackType::Visibility: return "Visible";
        case TrackType::TimeScale:  return "Time Scale";
        default:                    return "?";
    }
}

const char* trackTypeName(TrackType t) {
    switch (t) {
        case TrackType::Camera:     return "Cine Camera";
        case TrackType::CameraCuts: return "Camera Cuts";
        case TrackType::Transform:  return "Transform";
        case TrackType::Animation:  return "Animation";
        case TrackType::Event:      return "Event";
        case TrackType::Fade:       return "Fade";
        case TrackType::TimeOfDay:  return "Time of Day";
        case TrackType::Visibility: return "Visibility";
        case TrackType::TimeScale:  return "Slow Motion";
        case TrackType::Text:       return "Text Cards";
        default:                    return "Track";
    }
}

const char* interpName(int ip) {
    static const char* k[kInterpCount] = { "Cubic (Auto)", "Linear", "Constant", "Ease In", "Ease Out", "Ease In-Out" };
    return (ip >= 0 && ip < kInterpCount) ? k[ip] : "?";
}

const char* textStyleName(int style) {
    static const char* k[kTextStyleCount] = { "Subtitle", "Title Card", "Lower Third" };
    return (style >= 0 && style < kTextStyleCount) ? k[style] : "?";
}

const char* kindTag(int kind) {
    switch (kind) {
        case 0: return "VEH";
        case 1: return "NPC";
        case 2: return "ANM";
        case 3: return "PRP";
        case 4: return "FX";
        default: return "?";
    }
}

bool trackNeedsItem(TrackType t) {
    return t == TrackType::Transform || t == TrackType::Animation || t == TrackType::Visibility;
}

const ItemRef* itemRefs(int& count) {
    count = std::clamp(g_itemRefCount, 0, kMaxItemRefs);
    return g_itemRefs;
}

const ItemRef* findItemRef(int uid) {
    if (uid <= 0) return nullptr;
    const int n = std::clamp(g_itemRefCount, 0, kMaxItemRefs);
    for (int i = 0; i < n; ++i) if (g_itemRefs[i].uid == uid) return &g_itemRefs[i];
    return nullptr;
}

bool itemsKnown() { return g_itemsKnown; }

bool trackItemMissing(const Track& t) {
    return trackNeedsItem(t.type) && t.bindUid > 0 && g_itemsKnown && !findItemRef(t.bindUid);
}

float channelDefault(TrackType t, int ch) {
    if (t == TrackType::TimeOfDay) return 12.0f;
    if (t == TrackType::Visibility || t == TrackType::TimeScale) return 1.0f;
    if (t == TrackType::Camera && ch == kCamFov) return 50.0f;
    if (t == TrackType::Transform && (ch == kXfScaleXY || ch == kXfScaleZ)) return 1.0f;
    return 0.0f;
}

float clampChannelValue(TrackType t, int ch, float v) {
    if (!std::isfinite(v)) return channelDefault(t, ch);
    switch (t) {
        case TrackType::Fade:       return std::clamp(v, 0.0f, 1.0f);
        case TrackType::TimeOfDay:  return std::clamp(v, 0.0f, 23.99f);
        case TrackType::Visibility: return v >= 0.5f ? 1.0f : 0.0f;
        case TrackType::TimeScale:  return std::clamp(v, 0.1f, 1.0f);
        case TrackType::Camera:
            if (ch == kCamFov) return std::clamp(v, 5.0f, 130.0f);
            if (ch == kCamShake) return std::clamp(v, 0.0f, kMaxShake);
            break;
        case TrackType::Transform:
            if (ch == kXfScaleXY || ch == kXfScaleZ) return std::clamp(v, 0.2f, 5.0f);
            break;
        default: break;
    }
    return std::clamp(v, -100000.0f, 100000.0f);
}

int channelGroupCount(TrackType t) {
    switch (t) {
        case TrackType::Camera:    return 4;   // Location, Rotation, FOV, Shake
        case TrackType::Transform: return 3;   // Location, Rotation, Scale
        default:                   return channelCount(t) > 0 ? 1 : 0;
    }
}

const char* channelGroupName(TrackType t, int g) {
    if (t == TrackType::Camera) {
        static const char* k[4] = { "Location", "Rotation", "Field Of View", "Shake" };
        return (g >= 0 && g < 4) ? k[g] : "?";
    }
    if (t == TrackType::Transform) {
        static const char* k[3] = { "Location", "Rotation", "Scale" };
        return (g >= 0 && g < 3) ? k[g] : "?";
    }
    return channelName(t, 0);
}

uint32_t channelGroupMask(TrackType t, int g) {
    if (t == TrackType::Camera) {
        switch (g) { case 0: return 0x07u; case 1: return 0x38u; case 2: return 1u << kCamFov; case 3: return 1u << kCamShake; default: return 0u; }
    }
    if (t == TrackType::Transform) {
        switch (g) { case 0: return 0x07u; case 1: return 0x38u; case 2: return (1u << kXfScaleXY) | (1u << kXfScaleZ); default: return 0u; }
    }
    return (g == 0 && channelCount(t) > 0) ? 0x01u : 0u;
}

int channelGroupOf(TrackType t, int ch) {
    for (int g = 0; g < channelGroupCount(t); ++g) if (ch >= 0 && ch < 32 && (channelGroupMask(t, g) & (1u << ch))) return g;
    return -1;
}

namespace {
int keyOps(int trackId, uint32_t chMask, int f0, int f1, bool withItems, bool erase) {
    if (f1 < f0) std::swap(f0, f1);
    int n = 0;
    for (auto& t : g_seq.tracks) {
        if (trackId > 0 && t.id != trackId) continue;
        if (t.locked) continue;
        for (int c = 0; c < channelCount(t.type) && c < kMaxChannels; ++c) {
            if (!(chMask & (1u << c))) continue;
            auto& k = t.ch[c].keys;
            const auto inR = [f0, f1](const Key& a) { return a.frame >= f0 && a.frame <= f1; };
            if (erase) {
                const size_t before = k.size();
                k.erase(std::remove_if(k.begin(), k.end(), inR), k.end());
                n += static_cast<int>(before - k.size());
            } else {
                n += static_cast<int>(std::count_if(k.begin(), k.end(), inR));
            }
        }
        if (!withItems) continue;
        const auto secIn = [f0, f1](const Section& s) { return s.start >= f0 && s.start <= f1; };
        const auto evtIn = [f0, f1](const EventKey& e) { return e.frame >= f0 && e.frame <= f1; };
        if (erase) {
            const size_t s0 = t.sections.size(), e0 = t.events.size();
            t.sections.erase(std::remove_if(t.sections.begin(), t.sections.end(), secIn), t.sections.end());
            t.events.erase(std::remove_if(t.events.begin(), t.events.end(), evtIn), t.events.end());
            n += static_cast<int>((s0 - t.sections.size()) + (e0 - t.events.size()));
        } else {
            n += static_cast<int>(std::count_if(t.sections.begin(), t.sections.end(), secIn));
            n += static_cast<int>(std::count_if(t.events.begin(), t.events.end(), evtIn));
        }
    }
    if (erase && n > 0) markDirty();
    return n;
}
} // namespace

int deleteKeys(int trackId, uint32_t chMask, int f0, int f1, bool withItems) { return keyOps(trackId, chMask, f0, f1, withItems, true); }
int countKeys(int trackId, uint32_t chMask, int f0, int f1, bool withItems)  { return keyOps(trackId, chMask, f0, f1, withItems, false); }

const char* eventTypeName(int type) {
    switch (type) {
        case 0: return "Fire Pyro FX";
        case 1: return "Action! (Unfreeze)";
        case 2: return "Freeze Scene";
        default: return "Event";
    }
}

bool isAngleChannel(TrackType t, int ch) {
    return (t == TrackType::Camera || t == TrackType::Transform) && ch >= 3 && ch <= 5;
}

Track* findTrack(int id) {
    if (id <= 0) return nullptr;
    for (auto& t : g_seq.tracks) if (t.id == id) return &t;
    return nullptr;
}

Track* addTrack(TrackType type, const char* name, int bindUid) {
    if ((int)g_seq.tracks.size() >= kMaxTracks) return nullptr;
    // Singletons: one Camera Cuts / Fade / Time of Day track per sequence (like UE)
    if (type == TrackType::CameraCuts || type == TrackType::Fade || type == TrackType::TimeOfDay || type == TrackType::TimeScale) {
        for (auto& t : g_seq.tracks) if (t.type == type) return &t;
    }
    Track t;
    t.id = g_seq.nextTrackId++;
    t.type = type;
    t.bindUid = bindUid;
    std::snprintf(t.name, sizeof(t.name), "%s", (name && *name) ? name : trackTypeName(type));
    // Camera Cuts always sits on top (UE order)
    if (type == TrackType::CameraCuts) g_seq.tracks.insert(g_seq.tracks.begin(), std::move(t));
    else g_seq.tracks.push_back(std::move(t));
    markDirty();
    return findTrack(g_seq.nextTrackId - 1);
}

void removeTrack(int id) {
    auto& v = g_seq.tracks;
    v.erase(std::remove_if(v.begin(), v.end(), [id](const Track& t) { return t.id == id; }), v.end());
    // Drop cuts that pointed at it
    for (auto& t : v) {
        if (t.type != TrackType::CameraCuts) continue;
        t.sections.erase(std::remove_if(t.sections.begin(), t.sections.end(),
                                        [id](const Section& s) { return s.camTrackId == id; }), t.sections.end());
    }
    if (g_tp.selTrackId == id) g_tp.selTrackId = 0;
    markDirty();
}

void setKey(Curve& c, int frame, float value, Interp interp, bool keepInterpIfExists) {
    if (!std::isfinite(value)) return;
    frame = clampFrame(frame);
    auto& k = c.keys;
    auto it = std::lower_bound(k.begin(), k.end(), frame, [](const Key& a, int f) { return a.frame < f; });
    if (it != k.end() && it->frame == frame) {
        it->value = value;
        if (!keepInterpIfExists) it->interp = interp;
    } else {
        if ((int)k.size() >= kMaxKeysPerCh) return;
        Key nk; nk.frame = frame; nk.value = value; nk.interp = interp;
        k.insert(it, nk);
    }
    markDirty();
}

bool removeKeyAt(Curve& c, int frame) {
    auto& k = c.keys;
    auto it = std::lower_bound(k.begin(), k.end(), frame, [](const Key& a, int f) { return a.frame < f; });
    if (it == k.end() || it->frame != frame) return false;
    k.erase(it);
    markDirty();
    return true;
}

// UE "Cubic (Auto)": flat tangents at the ends and at local extrema (no overshoot), Catmull-Rom slope elsewhere.
static float autoTangent(const std::vector<Key>& k, size_t i) {
    const size_t n = k.size();
    if (n < 3 || i == 0 || i + 1 >= n) return 0.0f;
    const Key& a = k[i - 1];
    const Key& b = k[i];
    const Key& c = k[i + 1];
    if ((b.value >= a.value && b.value >= c.value) || (b.value <= a.value && b.value <= c.value)) return 0.0f;
    const float df = static_cast<float>(c.frame - a.frame);
    const float d0 = static_cast<float>(b.frame - a.frame);
    const float d1 = static_cast<float>(c.frame - b.frame);
    if (df <= 0.0f || d0 <= 0.0f || d1 <= 0.0f) return 0.0f;
    // "Smart Auto": clamp to 3x the flatter neighbouring secant (Fritsch-Carlson) so unevenly
    // spaced keys never overshoot past a key.
    const float lim = 3.0f * std::min(std::fabs((b.value - a.value) / d0), std::fabs((c.value - b.value) / d1));
    return std::clamp((c.value - a.value) / df, -lim, lim);
}

float evalCurve(const Curve& c, float frame, float fallback, bool* has) {
    const auto& k = c.keys;
    if (k.empty() || !std::isfinite(frame)) { if (has) *has = false; return fallback; }
    if (has) *has = true;
    if (frame <= static_cast<float>(k.front().frame)) return k.front().value;
    if (frame >= static_cast<float>(k.back().frame))  return k.back().value;
    // first key with frame > `frame`
    auto it = std::upper_bound(k.begin(), k.end(), frame, [](float f, const Key& a) { return f < static_cast<float>(a.frame); });
    const size_t j = static_cast<size_t>(it - k.begin());
    const size_t i = j - 1;
    const Key& k0 = k[i];
    const Key& k1 = k[j];
    const float h = static_cast<float>(k1.frame - k0.frame);
    if (h <= 0.0f) return k1.value;
    const float t = std::clamp((frame - static_cast<float>(k0.frame)) / h, 0.0f, 1.0f);
    switch (k0.interp) {
        case Interp::Constant:  return k0.value;
        case Interp::Linear:    return k0.value + (k1.value - k0.value) * t;
        case Interp::EaseIn:    return k0.value + (k1.value - k0.value) * (t * t * t);
        case Interp::EaseOut:   { const float u = 1.0f - t; return k0.value + (k1.value - k0.value) * (1.0f - u * u * u); }
        case Interp::EaseInOut: return k0.value + (k1.value - k0.value) * (t * t * (3.0f - 2.0f * t));
        default: break;
    }
    const float m0 = autoTangent(k, i) * h;
    const float m1 = (k1.interp == Interp::Constant) ? 0.0f : autoTangent(k, j) * h;
    const float t2 = t * t, t3 = t2 * t;
    const float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
    const float h10 = t3 - 2.0f * t2 + t;
    const float h01 = -2.0f * t3 + 3.0f * t2;
    const float h11 = t3 - t2;
    const float v = h00 * k0.value + h10 * m0 + h01 * k1.value + h11 * m1;
    return std::isfinite(v) ? v : k0.value;
}

int lastContentFrame() {
    int last = 0;
    for (const auto& t : g_seq.tracks) {
        for (int c = 0; c < kMaxChannels; ++c) if (!t.ch[c].keys.empty()) last = std::max(last, t.ch[c].keys.back().frame);
        for (const auto& s : t.sections) last = std::max(last, s.end);
        for (const auto& e : t.events) last = std::max(last, e.frame);
    }
    return last;
}

bool isEmpty() {
    for (const auto& t : g_seq.tracks) {
        for (int c = 0; c < kMaxChannels; ++c) if (!t.ch[c].keys.empty()) return false;
        if (!t.sections.empty() || !t.events.empty()) return false;
    }
    return true;
}

void clampSequence() {
    auto& q = g_seq;
    if (q.fps != 24 && q.fps != 25 && q.fps != 30 && q.fps != 48 && q.fps != 50 && q.fps != 60) q.fps = 30;
    q.startFrame = std::clamp(q.startFrame, 0, kMaxFrame - 1);
    q.endFrame = std::clamp(q.endFrame, q.startFrame + 1, kMaxFrame);
    if ((int)q.tracks.size() > kMaxTracks) q.tracks.resize(kMaxTracks);
    int maxId = 0;
    for (auto& t : q.tracks) {
        if ((int)t.type < 0 || t.type >= TrackType::Count) t.type = TrackType::Event;
        t.name[sizeof(t.name) - 1] = 0;
        maxId = std::max(maxId, t.id);
        for (int c = 0; c < kMaxChannels; ++c) {
            auto& k = t.ch[c].keys;
            if (c >= channelCount(t.type)) { k.clear(); continue; }
            k.erase(std::remove_if(k.begin(), k.end(), [](const Key& a) { return !std::isfinite(a.value); }), k.end());
            for (auto& key : k) {
                key.frame = clampFrame(key.frame);
                if ((int)key.interp >= kInterpCount) key.interp = Interp::Cubic;
                key.value = clampChannelValue(t.type, c, key.value);
            }
            std::stable_sort(k.begin(), k.end(), [](const Key& a, const Key& b) { return a.frame < b.frame; });
            k.erase(std::unique(k.begin(), k.end(), [](const Key& a, const Key& b) { return a.frame == b.frame; }), k.end());
            if ((int)k.size() > kMaxKeysPerCh) k.resize(kMaxKeysPerCh);
        }
        if ((int)t.sections.size() > kMaxSections) t.sections.resize(kMaxSections);
        for (auto& s : t.sections) {
            s.start = clampFrame(s.start);
            s.end = std::clamp(s.end, s.start + 1, kMaxFrame);
            if (!std::isfinite(s.clipSecs) || s.clipSecs < 0.0f || s.clipSecs > 3600.0f) s.clipSecs = 0.0f;
            if (s.text.size() > static_cast<size_t>(kMaxTextLen)) s.text.resize(kMaxTextLen);
            for (char& ch : s.text) if (static_cast<unsigned char>(ch) < 0x20) ch = ' ';
            if (s.style >= kTextStyleCount) s.style = 0;
        }
        std::stable_sort(t.sections.begin(), t.sections.end(), [](const Section& a, const Section& b) { return a.start < b.start; });
        if ((int)t.events.size() > kMaxEvents) t.events.resize(kMaxEvents);
        for (auto& e : t.events) { e.frame = clampFrame(e.frame); if (e.type >= (uint8_t)EventType::Count) e.type = 0; }
        std::stable_sort(t.events.begin(), t.events.end(), [](const EventKey& a, const EventKey& b) { return a.frame < b.frame; });
    }
    if (q.nextTrackId <= maxId) q.nextTrackId = maxId + 1;
    if ((int)q.marks.size() > kMaxMarks) q.marks.resize(kMaxMarks);
    for (int& m : q.marks) m = clampFrame(m);
    if (!std::isfinite(g_tp.frame)) g_tp.frame = static_cast<float>(q.startFrame);
    if (g_tp.defaultInterp >= kInterpCount) g_tp.defaultInterp = 0;
}

// ============================================================================
// Undo / redo (Guard held)
// ============================================================================
namespace {
size_t seqWeight(const Sequence& q) {
    size_t n = q.tracks.size() + q.marks.size();
    for (const auto& t : q.tracks) {
        for (int c = 0; c < kMaxChannels; ++c) n += t.ch[c].keys.size();
        n += t.sections.size() + t.events.size();
    }
    return n;
}
void trimUndo() {
    size_t total = 0;
    for (const auto& s : g_undo) total += s.weight;
    while (!g_undo.empty() && ((int)g_undo.size() > kUndoMaxSteps || total > kUndoMaxWeight)) {
        total -= g_undo.front().weight;
        g_undo.erase(g_undo.begin());
    }
}
} // namespace

void undoCommit() {
    if (!g_undoBaseValid) {
        g_undoBase = g_seq;
        g_undoBaseRev = revision();
        g_undoBaseValid = true;
        return;
    }
    if (revision() == g_undoBaseRev) return;
    const uint64_t now = GetTickCount64();
    const char* label = g_undoNextLabel[0] ? g_undoNextLabel : "Edit";
    const bool merge = g_undoNextCoalesce && !g_undo.empty() && g_undo.back().coalesce &&
                       std::strcmp(g_undo.back().label, label) == 0 && now - g_undo.back().atMs < 1500;
    if (merge) {
        g_undo.back().atMs = now;   // keep the older snapshot: one step for the whole burst
    } else {
        UndoStep st;
        st.weight = seqWeight(g_undoBase);
        st.seq = std::move(g_undoBase);
        std::snprintf(st.label, sizeof(st.label), "%s", label);
        st.atMs = now;
        st.coalesce = g_undoNextCoalesce;
        g_undo.push_back(std::move(st));
        trimUndo();
    }
    g_undoBase = g_seq;
    g_undoBaseRev = revision();
    g_redo.clear();
    g_undoNextLabel[0] = 0;
    g_undoNextCoalesce = false;
}

void undoCheckpoint(const char* label, bool coalesce) {
    undoCommit();
    std::snprintf(g_undoNextLabel, sizeof(g_undoNextLabel), "%s", (label && *label) ? label : "Edit");
    g_undoNextCoalesce = coalesce;
}

static bool undoSwap(std::vector<UndoStep>& from, std::vector<UndoStep>& to, char* labelOut, size_t cap) {
    undoCommit();
    if (from.empty()) return false;
    UndoStep step = std::move(from.back());
    from.pop_back();
    const int nextId = g_seq.nextTrackId;
    UndoStep back;
    back.weight = seqWeight(g_seq);
    back.seq = std::move(g_seq);
    std::snprintf(back.label, sizeof(back.label), "%s", step.label);
    back.atMs = GetTickCount64();
    to.push_back(std::move(back));
    trimUndo();
    g_seq = std::move(step.seq);
    g_seq.nextTrackId = std::max(g_seq.nextTrackId, nextId);   // never reuse a track id
    clampSequence();
    if (g_tp.selTrackId && !findTrack(g_tp.selTrackId)) g_tp.selTrackId = 0;
    markDirty();
    g_undoBase = g_seq;
    g_undoBaseRev = revision();
    g_undoNextLabel[0] = 0;
    g_undoNextCoalesce = false;
    if (labelOut && cap) std::snprintf(labelOut, cap, "%s", step.label);
    return true;
}

bool undo(char* labelOut, size_t cap) { return undoSwap(g_undo, g_redo, labelOut, cap); }
bool redo(char* labelOut, size_t cap) { return undoSwap(g_redo, g_undo, labelOut, cap); }
int  undoDepth() { return static_cast<int>(g_undo.size()); }
int  redoDepth() { return static_cast<int>(g_redo.size()); }

void undoReset() {
    g_undo.clear();
    g_redo.clear();
    g_undoBaseValid = false;
    g_undoBase = Sequence{};
    g_undoNextLabel[0] = 0;
    g_undoNextCoalesce = false;
}

// ============================================================================
// Persistence
// ============================================================================
namespace {

void appendf(std::string& out, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > 0) out.append(buf, std::min<size_t>(static_cast<size_t>(n), sizeof(buf) - 1));
}

std::string esc(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (static_cast<unsigned char>(c) < 0x20) o.push_back(' ');
        else o.push_back(c);
    }
    return o;
}

bool fieldNum(const std::string& line, const char* key, double& out) {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < line.size() && line[p] == ' ') ++p;
    const char* b = line.c_str() + p;
    char* e = nullptr;
    double v = std::strtod(b, &e);
    if (e == b || !std::isfinite(v)) return false;
    out = v;
    return true;
}
int fieldInt(const std::string& line, const char* key, int def) {
    double v; if (!fieldNum(line, key, v)) return def;
    v = std::clamp(v, -2.0e9, 2.0e9);
    return static_cast<int>(v);
}
float fieldF(const std::string& line, const char* key, float def) {
    double v; if (!fieldNum(line, key, v)) return def;
    return static_cast<float>(v);
}
bool fieldStr(const std::string& line, const char* key, std::string& out) {
    std::string pat = std::string("\"") + key + "\":\"";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    out.clear();
    for (; p < line.size() && out.size() < 200; ++p) {
        char c = line[p];
        if (c == '\\' && p + 1 < line.size()) { out.push_back(line[++p]); continue; }
        if (c == '"') return true;
        out.push_back(c);
    }
    return true;
}

Sequence g_loadSeq;
bool     g_loading = false;

// Editor preferences saved on the "seq" line (absent in older projects -> keep the current values)
struct LoadPrefs {
    bool    has = false;
    bool    loop = true, letterbox = true, snap = true, showSecs = false;
    uint8_t interp = 0;
    CamMode camMode = CamMode::ScriptCam;
};
LoadPrefs g_loadPrefs;

} // namespace

// Last successfully serialized section: if the editor lock is busy during a save we write this
// instead of nothing, so a save can never silently wipe the user's sequence.
static std::mutex  g_lastSectionMx;
static std::string g_lastSection;

void writeJsonSection(std::string& out) {
    Guard g(20000);
    if (!g) {
        std::lock_guard<std::mutex> lk(g_lastSectionMx);
        out += g_lastSection;   // may be empty -> caller writes "sequencer": []
        return;
    }
    const size_t base = out.size();
    const auto& q = g_seq;
    out += "  \"sequencer\": [\n";
    appendf(out, "    {\"seq\":1,\"fps\":%d,\"start\":%d,\"end\":%d,\"loop\":%d,\"lbox\":%d,\"snap\":%d,\"tsec\":%d,\"ip\":%d,\"cmode\":%d},\n",
            q.fps, q.startFrame, q.endFrame, g_tp.loop ? 1 : 0, g_tp.letterbox ? 1 : 0, g_tp.snap ? 1 : 0, g_tp.showSecs ? 1 : 0,
            std::clamp<int>(g_tp.defaultInterp, 0, kInterpCount - 1), (int)g_tp.camMode);
    for (int m : q.marks) appendf(out, "    {\"mark\":%d},\n", m);
    for (const auto& t : q.tracks) {
        appendf(out, "    {\"trk\":%d,\"type\":%d,\"name\":\"%s\",\"uid\":%d,\"mute\":%d,\"lock\":%d,\"exp\":%d},\n",
                t.id, (int)t.type, esc(t.name).c_str(), t.bindUid, t.muted ? 1 : 0, t.locked ? 1 : 0, t.expanded ? 1 : 0);
        for (int c = 0; c < channelCount(t.type); ++c) {
            for (const auto& k : t.ch[c].keys)
                appendf(out, "    {\"key\":%d,\"ch\":%d,\"f\":%d,\"v\":%.5f,\"i\":%d},\n", t.id, c, k.frame, k.value, (int)k.interp);
        }
        for (const auto& s : t.sections) {
            if (t.type == TrackType::Text)
                appendf(out, "    {\"sec\":%d,\"s\":%d,\"e\":%d,\"sty\":%d,\"text\":\"%s\"},\n",
                        t.id, s.start, s.end, (int)s.style, esc(s.text).c_str());
            else
                appendf(out, "    {\"sec\":%d,\"s\":%d,\"e\":%d,\"cam\":%d,\"dict\":\"%s\",\"clip\":\"%s\",\"loop\":%d,\"len\":%.3f},\n",
                        t.id, s.start, s.end, s.camTrackId, esc(s.dict).c_str(), esc(s.clip).c_str(), s.loop ? 1 : 0, s.clipSecs);
        }
        for (const auto& e : t.events)
            appendf(out, "    {\"evt\":%d,\"f\":%d,\"type\":%d},\n", t.id, e.frame, (int)e.type);
    }
    out += "    {\"end\":1}\n  ]\n";
    std::lock_guard<std::mutex> lk(g_lastSectionMx);
    g_lastSection.assign(out, base, std::string::npos);
}

void beginLoad() {
    g_loadSeq = Sequence{};
    g_loadPrefs = LoadPrefs{};
    g_loading = true;
    std::lock_guard<std::mutex> lk(g_lastSectionMx);
    g_lastSection.clear();   // never write a previous project's sequence into a new one
}

void loadJsonLine(const std::string& line) {
    if (!g_loading || line.size() > 2400) return;
    auto& q = g_loadSeq;
    if (line.find("\"seq\":") != std::string::npos) {
        q.fps = fieldInt(line, "fps", 30);
        q.startFrame = fieldInt(line, "start", 0);
        q.endFrame = fieldInt(line, "end", 300);
        if (line.find("\"loop\":") != std::string::npos) {   // newer projects also carry the editor preferences
            auto& p = g_loadPrefs;
            p.has = true;
            p.loop = fieldInt(line, "loop", 1) != 0;
            p.letterbox = fieldInt(line, "lbox", 1) != 0;
            p.snap = fieldInt(line, "snap", 1) != 0;
            p.showSecs = fieldInt(line, "tsec", 0) != 0;
            p.interp = static_cast<uint8_t>(std::clamp(fieldInt(line, "ip", 0), 0, kInterpCount - 1));
            p.camMode = fieldInt(line, "cmode", 0) == 1 ? CamMode::StudioCam : CamMode::ScriptCam;
        }
        return;
    }
    if (line.find("\"mark\":") != std::string::npos) {
        if ((int)q.marks.size() < kMaxMarks) q.marks.push_back(clampFrame(fieldInt(line, "mark", 0)));
        return;
    }
    if (line.find("\"trk\":") != std::string::npos) {
        if ((int)q.tracks.size() >= kMaxTracks) return;
        Track t;
        t.id = fieldInt(line, "trk", 0);
        if (t.id <= 0) return;
        for (const auto& o : q.tracks) if (o.id == t.id) return;   // duplicate id
        const int ty = fieldInt(line, "type", 0);
        if (ty < 0 || ty >= (int)TrackType::Count) return;
        t.type = static_cast<TrackType>(ty);
        std::string nm; fieldStr(line, "name", nm);
        std::snprintf(t.name, sizeof(t.name), "%s", nm.empty() ? trackTypeName(t.type) : nm.c_str());
        t.bindUid = fieldInt(line, "uid", 0);
        t.muted = fieldInt(line, "mute", 0) != 0;
        t.locked = fieldInt(line, "lock", 0) != 0;
        t.expanded = fieldInt(line, "exp", 1) != 0;
        q.tracks.push_back(std::move(t));
        return;
    }
    auto trackById = [&](int id) -> Track* {
        for (auto& t : q.tracks) if (t.id == id) return &t;
        return nullptr;
    };
    if (line.find("\"key\":") != std::string::npos) {
        Track* t = trackById(fieldInt(line, "key", 0));
        const int ch = fieldInt(line, "ch", -1);
        if (!t || ch < 0 || ch >= channelCount(t->type)) return;
        auto& k = t->ch[ch].keys;
        if ((int)k.size() >= kMaxKeysPerCh) return;
        Key key;
        key.frame = clampFrame(fieldInt(line, "f", 0));
        key.value = fieldF(line, "v", 0.0f);
        key.interp = static_cast<Interp>(std::clamp(fieldInt(line, "i", 0), 0, kInterpCount - 1));
        if (std::isfinite(key.value)) k.push_back(key);   // values are range-clamped per channel in clampSequence()
        return;
    }
    if (line.find("\"sec\":") != std::string::npos) {
        Track* t = trackById(fieldInt(line, "sec", 0));
        if (!t || (int)t->sections.size() >= kMaxSections) return;
        Section s;
        s.start = fieldInt(line, "s", 0);
        s.end = fieldInt(line, "e", s.start + 30);
        s.camTrackId = fieldInt(line, "cam", 0);
        fieldStr(line, "dict", s.dict);
        fieldStr(line, "clip", s.clip);
        s.loop = fieldInt(line, "loop", 1) != 0;
        s.clipSecs = fieldF(line, "len", 0.0f);
        if (t->type == TrackType::Text) {
            fieldStr(line, "text", s.text);
            s.style = static_cast<uint8_t>(std::clamp(fieldInt(line, "sty", 0), 0, kTextStyleCount - 1));
        }
        t->sections.push_back(std::move(s));
        return;
    }
    if (line.find("\"evt\":") != std::string::npos) {
        Track* t = trackById(fieldInt(line, "evt", 0));
        if (!t || (int)t->events.size() >= kMaxEvents) return;
        EventKey e;
        e.frame = fieldInt(line, "f", 0);
        e.type = static_cast<uint8_t>(std::clamp(fieldInt(line, "type", 0), 0, (int)EventType::Count - 1));
        t->events.push_back(e);
    }
}

void endLoad() {
    if (!g_loading) return;
    g_loading = false;
    Guard g(50000);
    if (!g) return;
    g_seq = std::move(g_loadSeq);
    g_loadSeq = Sequence{};
    g_tp.playing = false;
    g_tp.frame = static_cast<float>(g_seq.startFrame);
    g_tp.selTrackId = 0;
    if (g_loadPrefs.has) {
        g_tp.loop = g_loadPrefs.loop;
        g_tp.letterbox = g_loadPrefs.letterbox;
        g_tp.snap = g_loadPrefs.snap;
        g_tp.showSecs = g_loadPrefs.showSecs;
        g_tp.defaultInterp = g_loadPrefs.interp;
        g_tp.camMode = g_loadPrefs.camMode;
    }
    g_cmds.clear();
    g_itemsKnown = false;   // the loader assigns new uids: re-publish before flagging tracks as missing
    clampSequence();
    markDirty();
    undoReset();
}

void remapBindings(const std::vector<std::pair<int, int>>& oldToNew) {
    Guard g(50000);
    if (!g) return;
    for (auto& t : g_seq.tracks) {
        if (t.bindUid <= 0) continue;
        int mapped = 0;
        for (const auto& p : oldToNew) if (p.first == t.bindUid) { mapped = p.second; break; }
        t.bindUid = mapped;   // 0 = unbound (item did not load)
    }
    g_itemsKnown = false;
    markDirty();
    undoReset();
}

bool importLegacy(const std::vector<LegacyKey>& keys, int secondsPerKey) {
    if (keys.size() < 2) return false;
    Guard g(50000);
    if (!g) return false;
    if (!isEmpty()) return false;
    const int step = std::max(1, std::clamp(secondsPerKey, 1, 20) * g_seq.fps);
    Track* cam = addTrack(TrackType::Camera, "Camera (imported)");
    if (!cam) return false;
    const int camId = cam->id;
    float prevYaw = 0.0f, prevPitch = 0.0f;
    int f = 0;
    for (size_t i = 0; i < keys.size() && (int)i < kMaxKeysPerCh; ++i, f += step) {
        const auto& k = keys[i];
        if (!std::isfinite(k.x) || !std::isfinite(k.y) || !std::isfinite(k.z)) continue;
        float yaw = k.yawRad * kRad2Deg, pitch = k.pitchRad * kRad2Deg;
        if (i > 0) { yaw = wrapNear(yaw, prevYaw); pitch = wrapNear(pitch, prevPitch); }
        prevYaw = yaw; prevPitch = pitch;
        Track* t = findTrack(camId);
        if (!t) return false;
        setKey(t->ch[0], f, k.x, Interp::Cubic, false);
        setKey(t->ch[1], f, k.y, Interp::Cubic, false);
        setKey(t->ch[2], f, k.z, Interp::Cubic, false);
        setKey(t->ch[3], f, pitch, Interp::Cubic, false);
        setKey(t->ch[4], f, 0.0f, Interp::Cubic, false);
        setKey(t->ch[5], f, yaw, Interp::Cubic, false);
    }
    Track* cuts = addTrack(TrackType::CameraCuts, "Camera Cuts");
    if (cuts && cuts->sections.empty()) {
        Section s; s.start = 0; s.end = std::max(1, f - step); s.camTrackId = camId;
        cuts->sections.push_back(s);
    }
    g_seq.startFrame = 0;
    g_seq.endFrame = std::max(30, f - step);
    clampSequence();
    markDirty();
    undoReset();
    return true;
}

void clearAll() {
    {
        std::lock_guard<std::mutex> lk(g_lastSectionMx);
        g_lastSection.clear();
    }
    Guard g(50000);
    if (!g) return;
    g_seq = Sequence{};
    g_tp.playing = false;
    g_tp.frame = 0.0f;
    g_tp.selTrackId = 0;
    g_cmds.clear();
    markDirty();
    undoReset();
}

// ============================================================================
// Script thread runtime
// ============================================================================
namespace {

struct CamPose {
    bool  valid = false;
    int   trackId = 0;
    float pos[3]{};
    float rot[3]{};     // pitch, roll, yaw (deg)
    float fov = 0.0f;   // deg, <= 0 = leave default
    float shake = 0.0f; // handheld shake amount (applied on top when rendering, never captured)
};

struct XformOut {
    int     uid = 0;
    uint8_t mask = 0;     // bit i = Transform channel i has keys (channels without keys keep the item's value)
    float   pos[3]{};
    float   rot[3]{};
    float   scale[2]{ 1.0f, 1.0f };
};

struct VisOut {
    int  uid = 0;
    bool visible = true;
};

struct AnimWant {
    int         trackId = 0;
    int         uid = 0;
    int         secStart = -1;    // -1 = no section at this frame
    std::string dict, clip;
    bool        loop = true;
    float       clipSecs = 0.0f;
    float       offsetSec = 0.0f;
};

struct AnimRun {
    int   trackId = 0;
    int   uid = 0;
    int   secStart = -1;
    int   waitTicks = 0;
    bool  started = false;
    bool  failed = false;
};

int      g_cam = 0;
bool     g_camRendering = false;
int      g_camCreateFails = 0;
uint64_t g_camRetryAtMs = 0;
bool     g_fovRadians = false;
bool     g_fovProbed = false;
float    g_defaultFovDeg = 50.0f;
CamPose  g_lastPose;
float    g_prevEvalFrame = -99999.0f;
uint32_t g_prevEvalRev = 0;
int      g_lastMinute = -1;
bool     g_wasPlaying = false;
int      g_autoKeyTick = 0;
std::vector<AnimRun> g_animRuns;
std::vector<int>     g_animTouched;          // uids the sequencer animated (restored on stop)
std::unordered_map<int, XformOut> g_lastApplied;
std::vector<int>     g_scaleRefused;         // uids whose scale key was refused (toast once per playback)
bool     g_timeScaleActive = false;          // we changed the world time scale (restore 1.0 when done)
float    g_timeScaleLast = 1.0f;
int      g_itemPublishTick = 0;
bool     g_inNestedCmd = false;              // a command runs another one (one undo step for both)
SB::ItemInfo g_itemScratch[kMaxItemRefs];    // script-thread scratch for SB::listItems (no allocation)

void restoreTimeScale() {
    if (!g_timeScaleActive) return;
    N::WORLD::SET_TIME_SCALE(1.0f);
    g_timeScaleActive = false;
    g_timeScaleLast = 1.0f;
    SL::event("SEQ", "slow motion track released (time scale 1.0)");
}

// Procedural handheld shake (no natives): smooth multi-sine noise, a pure function of the frame so scrubbing
// is stable. amount 0..kMaxShake; 1 ~= gentle handheld.
void applyShake(float pos[3], float rot[3], float amount, float frame, int fps) {
    if (!(amount > 0.001f) || !std::isfinite(amount) || !std::isfinite(frame)) return;
    const float a = std::min(amount, kMaxShake);
    const float t = frame / static_cast<float>(fps > 0 ? fps : 30);
    constexpr float k2Pi = 6.2831853f;
    const float p = std::sin(k2Pi * 0.43f * t) + 0.55f * std::sin(k2Pi * 1.13f * t + 1.7f) + 0.25f * std::sin(k2Pi * 2.71f * t + 0.4f);
    const float y = std::sin(k2Pi * 0.37f * t + 2.1f) + 0.50f * std::sin(k2Pi * 0.97f * t + 0.3f) + 0.25f * std::sin(k2Pi * 2.33f * t + 1.1f);
    const float r = std::sin(k2Pi * 0.29f * t + 0.8f) + 0.40f * std::sin(k2Pi * 1.41f * t + 2.6f);
    rot[0] += a * 0.22f * p;
    rot[2] += a * 0.26f * y;
    rot[1] += a * 0.12f * r;
    pos[2] += a * 0.006f * (std::sin(k2Pi * 0.61f * t + 0.5f) + 0.5f * std::sin(k2Pi * 1.77f * t));
}

bool camNativesAvailable() {
    return shviIsNativeAvailable(nh::CREATE_CAMERA) && shviIsNativeAvailable(nh::DOES_CAM_EXIST) &&
           shviIsNativeAvailable(nh::DESTROY_CAM) && shviIsNativeAvailable(nh::SET_CAM_ACTIVE) &&
           shviIsNativeAvailable(nh::SET_CAM_COORD) && shviIsNativeAvailable(nh::SET_CAM_ROT) &&
           shviIsNativeAvailable(nh::SET_CAM_FOV) && shviIsNativeAvailable(nh::RENDER_SCRIPT_CAMS);
}

void probeFov() {
    if (g_fovProbed) return;
    g_fovProbed = true;
    const float f = N::CAMERA::GET_GAMEPLAY_CAM_FOV();
    if (std::isfinite(f) && f > 0.05f && f < 3.2f) { g_fovRadians = true; g_defaultFovDeg = f * kRad2Deg; }
    else if (std::isfinite(f) && f >= 5.0f && f <= 130.0f) { g_fovRadians = false; g_defaultFovDeg = f; }
    SL::event("SEQ", "camera fov probe: %.3f (%s)", f, g_fovRadians ? "radians" : "degrees");
}

bool ensureCam() {
    if (g_cam > 0) {
        shades::engine::ScriptCtxGuard ctx;
        if (ctx.active() && shvi::invoke<bool>(nh::DOES_CAM_EXIST, g_cam)) return true;
        SL::event("SEQ", "script camera %d vanished — recreating", g_cam);
        g_cam = 0;
        g_camRendering = false;
    }
    if (g_camCreateFails >= 3) return false;
    if (GetTickCount64() < g_camRetryAtMs) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) { ++g_camCreateFails; g_camRetryAtMs = GetTickCount64() + 1000; return false; }
    static const char* kCamTypes[2] = { "DEFAULT_SCRIPTED_CAMERA", "DEFAULT_SCRIPTED_FLY_CAMERA" };
    for (const char* ct : kCamTypes) {
        const int c = shvi::invoke<int>(nh::CREATE_CAMERA, shvi::joaat(ct), false);
        if (c > 0 && shvi::invoke<bool>(nh::DOES_CAM_EXIST, c)) {
            g_cam = c;
            g_camCreateFails = 0;
            SL::event("SEQ", "script camera created (%s) handle=%d", ct, c);
            return true;
        }
    }
    ++g_camCreateFails;
    g_camRetryAtMs = GetTickCount64() + 1500;
    SL::event("SEQ", "script camera create failed (%d/3)", g_camCreateFails);
    return false;
}

void applyScriptCam(const CamPose& p, bool poseChanged) {
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active() || g_cam <= 0) return;
    if (poseChanged || !g_camRendering) {
        shvi::Vec3 pos{ p.pos[0], p.pos[1], p.pos[2] };
        shvi::Vec3 rot{ p.rot[0] * kDeg2Rad, p.rot[1] * kDeg2Rad, p.rot[2] * kDeg2Rad };
        shvi::invoke<void>(nh::SET_CAM_COORD, g_cam, pos, false);
        shvi::invoke<void>(nh::SET_CAM_ROT, g_cam, rot, 2, false);
        const float fovDeg = std::clamp(p.fov > 0.5f ? p.fov : g_defaultFovDeg, 5.0f, 130.0f);
        shvi::invoke<void>(nh::SET_CAM_FOV, g_cam, g_fovRadians ? fovDeg * kDeg2Rad : fovDeg);
    }
    if (!g_camRendering) {
        shvi::invoke<void>(nh::SET_CAM_ACTIVE, g_cam, true);
        shvi::invoke<void>(nh::RENDER_SCRIPT_CAMS, true, false, 0, true, false, 0);
        g_camRendering = true;
        SL::event("SEQ", "script camera live");
    }
}

bool poseDiffers(const CamPose& a, const CamPose& b) {
    if (a.valid != b.valid || a.trackId != b.trackId) return true;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(a.pos[i] - b.pos[i]) > 0.0005f) return true;
        if (std::fabs(a.rot[i] - b.rot[i]) > 0.005f) return true;
    }
    return std::fabs(a.fov - b.fov) > 0.01f;
}

// Guard held
int activeCameraTrack(float frame) {
    const Track* cuts = nullptr;
    for (const auto& t : g_seq.tracks) if (t.type == TrackType::CameraCuts && !t.muted) { cuts = &t; break; }
    auto usable = [](int id) -> bool {
        const Track* t = findTrack(id);
        return t && t->type == TrackType::Camera && !t->muted &&
               !t->ch[0].keys.empty() && !t->ch[1].keys.empty() && !t->ch[2].keys.empty();
    };
    if (cuts && !cuts->sections.empty()) {
        const Section* best = nullptr;
        for (const auto& s : cuts->sections) {
            if (frame >= (float)s.start && frame < (float)s.end) { best = &s; break; }
            if ((float)s.start <= frame) best = &s;          // hold the last cut before this frame
        }
        if (!best) best = &cuts->sections.front();
        if (usable(best->camTrackId)) return best->camTrackId;
    }
    for (const auto& t : g_seq.tracks) if (usable(t.id)) return t.id;
    return 0;
}

// Guard held
bool evalCamera(int trackId, float frame, CamPose& out) {
    const Track* t = findTrack(trackId);
    if (!t) return false;
    out.valid = true;
    out.trackId = trackId;
    for (int i = 0; i < 3; ++i) out.pos[i] = evalCurve(t->ch[i], frame, 0.0f);
    out.rot[0] = evalCurve(t->ch[3], frame, 0.0f);
    out.rot[1] = evalCurve(t->ch[4], frame, 0.0f);
    out.rot[2] = evalCurve(t->ch[5], frame, 0.0f);
    bool hasFov = false;
    out.fov = evalCurve(t->ch[kCamFov], frame, 0.0f, &hasFov);
    if (!hasFov) out.fov = 0.0f;
    const float sh = evalCurve(t->ch[kCamShake], frame, 0.0f);
    out.shake = std::isfinite(sh) ? std::clamp(sh, 0.0f, kMaxShake) : 0.0f;
    out.valid = sane3(out.pos) && isFinite3(out.rot) && std::isfinite(out.fov);
    return out.valid;
}

void collectEvents(float from, float to, std::vector<int>& out) {
    // (from, to] — forward playback only
    for (const auto& t : g_seq.tracks) {
        if (t.type != TrackType::Event || t.muted) continue;
        for (const auto& e : t.events) {
            if ((float)e.frame > from && (float)e.frame <= to && out.size() < 16) out.push_back(e.type);
        }
    }
}

void restoreTouchedAnims() {
    for (int uid : g_animTouched) SB::restoreActorAnim(uid);
    g_animTouched.clear();
    g_animRuns.clear();
}

void setStatus(Transport& tp, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(tp.status, sizeof(tp.status), fmt, ap);
    va_end(ap);
}

void doCaptureCommands(const std::vector<Cmd>& cmds, std::vector<std::string>& toasts) {
    for (const Cmd& c : cmds) {
        switch (c.type) {
            case CmdType::KeyCameraFromView:
            case CmdType::NewCameraFromView: {
                float pos[3]{}, rot[3]{}, fov = 0.0f;
                if (g_camRendering && g_lastPose.valid) {
                    std::memcpy(pos, g_lastPose.pos, sizeof(pos));
                    std::memcpy(rot, g_lastPose.rot, sizeof(rot));
                    fov = g_lastPose.fov > 0.5f ? g_lastPose.fov : g_defaultFovDeg;
                } else if (!SB::getView(pos, rot, fov)) {
                    toasts.emplace_back("Sequencer: camera view unavailable");
                    break;
                }
                if (!sane3(pos) || !isFinite3(rot)) { toasts.emplace_back("Sequencer: invalid camera view"); break; }
                if (!(fov > 1.0f && fov < 170.0f)) fov = g_defaultFovDeg;
                Guard g(20000);
                if (!g) break;
                undoCheckpoint(c.type == CmdType::NewCameraFromView ? "Add camera" : "Key camera");
                Track* t = nullptr;
                if (c.type == CmdType::NewCameraFromView) {
                    int camCount = 0;
                    for (const auto& tr : g_seq.tracks) if (tr.type == TrackType::Camera) ++camCount;
                    char nm[32]; std::snprintf(nm, sizeof(nm), "CineCamera %d", camCount + 1);
                    t = addTrack(TrackType::Camera, nm);
                    if (!t) { toasts.emplace_back("Sequencer: track limit reached"); break; }
                    const int newId = t->id;
                    // UE adds the first camera to the Camera Cuts track automatically
                    Track* cuts = addTrack(TrackType::CameraCuts, "Camera Cuts");
                    t = findTrack(newId);
                    if (cuts && t) {
                        bool covered = false;
                        for (const auto& s : cuts->sections) if (c.frame >= s.start && c.frame < s.end) covered = true;
                        if (!covered) {
                            Section s; s.start = std::max(g_seq.startFrame, c.frame); s.end = std::max(s.start + 1, g_seq.endFrame);
                            for (const auto& o : cuts->sections) if (o.start > s.start) s.end = std::min(s.end, o.start);
                            s.camTrackId = newId;
                            cuts->sections.push_back(s);
                            std::stable_sort(cuts->sections.begin(), cuts->sections.end(), [](const Section& a, const Section& b) { return a.start < b.start; });
                        }
                    }
                    g_tp.selTrackId = newId;
                } else {
                    t = findTrack(c.trackId);
                }
                if (!t || t->type != TrackType::Camera) break;
                if (t->locked) { toasts.emplace_back(std::string("Sequencer: track is locked — ") + t->name); break; }
                const Interp ip = static_cast<Interp>(std::min<int>(g_tp.defaultInterp, kInterpCount - 1));
                // Keep rotations continuous with the existing curve (no 359 -> 1 degree spins)
                for (int i = 0; i < 3; ++i) {
                    if (!t->ch[3 + i].keys.empty()) rot[i] = wrapNear(rot[i], evalCurve(t->ch[3 + i], (float)c.frame, rot[i]));
                }
                for (int i = 0; i < 3; ++i) setKey(t->ch[i], c.frame, pos[i], ip);
                for (int i = 0; i < 3; ++i) setKey(t->ch[3 + i], c.frame, rot[i], ip);
                setKey(t->ch[6], c.frame, fov, ip);
                char tb[96]; std::snprintf(tb, sizeof(tb), "Sequencer: keyed %s @ %04d", t->name, c.frame);
                toasts.emplace_back(tb);
                break;
            }
            case CmdType::KeyTransformFromItem: {
                int uid = 0;
                {
                    Guard g(20000);
                    if (!g) break;
                    Track* t = findTrack(c.trackId);
                    if (!t || t->type != TrackType::Transform) break;
                    uid = t->bindUid;
                }
                SB::ItemInfo info;
                if (uid <= 0 || !SB::getItem(uid, info)) { toasts.emplace_back("Sequencer: the bound item is missing from the scene — rebind or delete the track"); break; }
                if (info.attached) { toasts.emplace_back("Sequencer: attached items follow their parent — key the parent"); break; }
                if (info.pending) { toasts.emplace_back("Sequencer: the item is still spawning — try again in a moment"); break; }
                Guard g(20000);
                if (!g) break;
                Track* t = findTrack(c.trackId);
                if (!t) break;
                if (t->locked) { toasts.emplace_back(std::string("Sequencer: track is locked — ") + t->name); break; }
                if (!g_inNestedCmd) undoCheckpoint(c.param == 1 ? "Auto Key" : "Key transform", c.param == 1);
                const Interp ip = static_cast<Interp>(std::min<int>(g_tp.defaultInterp, kInterpCount - 1));
                float rot[3] = { info.rot[0], info.rot[1], info.rot[2] };
                for (int i = 0; i < 3; ++i) if (!t->ch[3 + i].keys.empty()) rot[i] = wrapNear(rot[i], evalCurve(t->ch[3 + i], (float)c.frame, rot[i]));
                for (int i = 0; i < 3; ++i) setKey(t->ch[i], c.frame, info.pos[i], ip);
                for (int i = 0; i < 3; ++i) setKey(t->ch[3 + i], c.frame, rot[i], ip);
                // Scale is keyed only once the track animates scale, or the item is already resized
                const bool scaleKeyed = !t->ch[kXfScaleXY].keys.empty() || !t->ch[kXfScaleZ].keys.empty();
                const bool resized = std::fabs(info.scale[0] - 1.0f) > 0.005f || std::fabs(info.scale[1] - 1.0f) > 0.005f;
                const bool keyScale = (info.kind != 4) && (scaleKeyed || resized) && std::isfinite(info.scale[0]) && std::isfinite(info.scale[1]);
                if (keyScale) {
                    setKey(t->ch[kXfScaleXY], c.frame, std::clamp(info.scale[0], 0.2f, 5.0f), ip);
                    setKey(t->ch[kXfScaleZ], c.frame, std::clamp(info.scale[1], 0.2f, 5.0f), ip);
                }
                XformOut xo; xo.uid = uid;
                xo.mask = static_cast<uint8_t>(keyScale ? 0xFF : 0x3F);
                std::memcpy(xo.pos, info.pos, sizeof(xo.pos));
                std::memcpy(xo.rot, info.rot, sizeof(xo.rot));
                xo.scale[0] = info.scale[0]; xo.scale[1] = info.scale[1];
                g_lastApplied[uid] = xo;
                char tb[96]; std::snprintf(tb, sizeof(tb), "Sequencer: keyed %s @ %04d", t->name, c.frame);
                toasts.emplace_back(tb);
                break;
            }
            case CmdType::AddTransformTrackForSelected:
            case CmdType::AddAnimTrackForSelected: {
                const int uid = SB::selectedUid();
                SB::ItemInfo info;
                if (uid <= 0 || !SB::getItem(uid, info)) { toasts.emplace_back("Select a scene item in the Outliner first"); break; }
                const bool anim = (c.type == CmdType::AddAnimTrackForSelected);
                if (anim && info.kind != 1 && info.kind != 2) { toasts.emplace_back("Animation tracks need an NPC or animal"); break; }
                if (!anim && info.attached) { toasts.emplace_back("Attached items follow their parent — add the track to the parent"); break; }
                int newId = 0;
                {
                    Guard g(20000);
                    if (!g) break;
                    for (const auto& t : g_seq.tracks) {
                        if (t.bindUid == uid && t.type == (anim ? TrackType::Animation : TrackType::Transform)) { newId = -t.id; break; }
                    }
                    if (newId == 0) {
                        undoCheckpoint(anim ? "Add animation track" : "Add transform track");
                        char nm[48]; std::snprintf(nm, sizeof(nm), "%s", info.label);
                        Track* t = addTrack(anim ? TrackType::Animation : TrackType::Transform, nm, uid);
                        if (!t) { toasts.emplace_back("Sequencer: track limit reached"); break; }
                        newId = t->id;
                    }
                    g_tp.selTrackId = std::abs(newId);
                }
                if (newId < 0) { toasts.emplace_back(std::string("Already has a track: ") + info.label); break; }
                if (!anim) {
                    // First key right away so the track does something (UE adds a key when you add a transform track)
                    Cmd k; k.type = CmdType::KeyTransformFromItem; k.trackId = newId; k.frame = c.frame;
                    std::vector<Cmd> one{ k };
                    g_inNestedCmd = true;
                    doCaptureCommands(one, toasts);
                    g_inNestedCmd = false;
                } else {
                    toasts.emplace_back(std::string("Animation track added for ") + info.label + " — pick a clip in Details > Animation Library, then + Section");
                }
                break;
            }
            case CmdType::AddTracksForItem: {
                SB::ItemInfo info;
                if (c.uid <= 0 || !SB::getItem(c.uid, info)) { toasts.emplace_back("Sequencer: that item is no longer in the scene"); break; }
                const int want = c.param & (kAddXform | kAddVis | kAddAnim);
                if (!want) break;
                const bool actor = (info.kind == 1 || info.kind == 2);
                int keyXformTrack = 0, added = 0;
                std::string why;
                {
                    Guard g(20000);
                    if (!g) break;
                    undoCheckpoint("Add item tracks");
                    auto existing = [&](TrackType ty) -> int {
                        for (const auto& t : g_seq.tracks) if (t.bindUid == c.uid && t.type == ty) return t.id;
                        return 0;
                    };
                    char nm[48];
                    if (want & kAddXform) {
                        if (info.attached) why = "attached items follow their parent (add the parent instead)";
                        else if (int id = existing(TrackType::Transform)) { g_tp.selTrackId = id; why = "it already has a Transform track"; }
                        else {
                            std::snprintf(nm, sizeof(nm), "%s", info.label);
                            if (Track* t = addTrack(TrackType::Transform, nm, c.uid)) { keyXformTrack = t->id; g_tp.selTrackId = t->id; ++added; }
                            else why = "track limit reached";
                        }
                    }
                    if (want & kAddVis) {
                        if (info.kind == 4) why = "FX emitters can't be hidden by a Visibility track";
                        else if (int id = existing(TrackType::Visibility)) { g_tp.selTrackId = id; why = "it already has a Visibility track"; }
                        else {
                            std::snprintf(nm, sizeof(nm), "%.36s - Visible", info.label);
                            if (Track* t = addTrack(TrackType::Visibility, nm, c.uid)) {
                                setKey(t->ch[0], c.frame, info.visible ? 1.0f : 0.0f, Interp::Constant, false);
                                g_tp.selTrackId = t->id;
                                ++added;
                            } else why = "track limit reached";
                        }
                    }
                    if (want & kAddAnim) {
                        if (!actor) why = "Animation tracks need an NPC or animal";
                        else if (int id = existing(TrackType::Animation)) { g_tp.selTrackId = id; why = "it already has an Animation track"; }
                        else {
                            std::snprintf(nm, sizeof(nm), "%.36s - Anim", info.label);
                            if (Track* t = addTrack(TrackType::Animation, nm, c.uid)) { g_tp.selTrackId = t->id; ++added; }
                            else why = "track limit reached";
                        }
                    }
                }
                if (keyXformTrack) {
                    Cmd k; k.type = CmdType::KeyTransformFromItem; k.trackId = keyXformTrack; k.frame = c.frame;
                    std::vector<Cmd> one{ k };
                    g_inNestedCmd = true;
                    doCaptureCommands(one, toasts);
                    g_inNestedCmd = false;
                }
                if (added > 0) {
                    std::string m = std::string("Sequencer: added ") + std::to_string(added) + (added == 1 ? " track for " : " tracks for ") + info.label;
                    if (want & kAddAnim && actor) m += " — pick a clip in Details > Animation Library, then right-click the lane > Add Section";
                    toasts.emplace_back(std::move(m));
                } else if (!why.empty()) {
                    toasts.emplace_back(std::string("Sequencer: nothing added for ") + info.label + " — " + why);
                }
                SL::event("SEQ", "add tracks for uid=%d kind=%d mask=%d added=%d", c.uid, info.kind, want, added);
                break;
            }
            case CmdType::PilotCamera: {
                CamPose p;
                {
                    Guard g(20000);
                    if (!g) break;
                    if (!evalCamera(c.trackId, (float)c.frame, p)) break;
                    g_tp.lockCam = false;
                }
                releaseCamera();
                SB::setFreeCam(p.pos, p.rot[0], p.rot[2], true);
                toasts.emplace_back("Piloting camera — fly to a new spot, then press Key (Enter)");
                break;
            }
            case CmdType::StopAndRestore:
                restoreTouchedAnims();
                break;
        }
    }
}

} // namespace

void releaseCamera() {
    if (g_cam <= 0 && !g_camRendering) return;
    shades::engine::ScriptCtxGuard ctx;
    if (ctx.active()) {
        if (g_camRendering && shviIsNativeAvailable(nh::RENDER_SCRIPT_CAMS))
            shvi::invoke<void>(nh::RENDER_SCRIPT_CAMS, false, false, 0, true, false, 0);
        if (g_cam > 0 && shviIsNativeAvailable(nh::DOES_CAM_EXIST) && shvi::invoke<bool>(nh::DOES_CAM_EXIST, g_cam)) {
            shvi::invoke<void>(nh::SET_CAM_ACTIVE, g_cam, false);
            shvi::invoke<void>(nh::DESTROY_CAM, g_cam, false);
        }
        SL::event("SEQ", "script camera released");
    }
    g_cam = 0;
    g_camRendering = false;
}

void tick(const TickCtx& ctx) {
    // Script thread only: reuse the per-tick buffers (no allocation churn while playing)
    static std::vector<Cmd> cmds;
    static std::vector<int> events;
    static std::vector<XformOut> xforms;
    static std::vector<VisOut> visOuts;
    static std::vector<AnimWant> anims;
    static std::vector<std::string> toasts;
    static std::vector<std::pair<int, int>> autoKeyTracks;   // (trackId, uid)
    cmds.clear(); events.clear(); xforms.clear(); visOuts.clear(); anims.clear(); toasts.clear(); autoKeyTracks.clear();
    CamPose pose;
    float hour = -1.0f;
    float timeScale = -1.0f;                                  // < 0 = no Slow Motion track wants anything
    bool playing = false, lockCam = true, autoKey = false, stoppedNow = false, startedNow = false;
    CamMode camMode = CamMode::ScriptCam;
    float frame = 0.0f;
    int fps = 30;
    bool frameChanged = false;
    bool publishItems = false;

    // Real elapsed time (the script tick rate varies); clamped so a hitch never jumps the playhead far.
    static LARGE_INTEGER s_qpf{}, s_last{};
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (s_qpf.QuadPart == 0) QueryPerformanceFrequency(&s_qpf);
    float realDt = ctx.dt;
    if (s_last.QuadPart != 0 && s_qpf.QuadPart > 0) realDt = static_cast<float>(static_cast<double>(now.QuadPart - s_last.QuadPart) / static_cast<double>(s_qpf.QuadPart));
    s_last = now;
    if (!std::isfinite(realDt) || realDt < 0.0f) realDt = 0.0f;
    realDt = std::min(realDt, 0.1f);

    if (!ctx.enabled) {
        releaseCamera();
        restoreTimeScale();
        return;
    }
    probeFov();

    // ---------------- 0. Scene item list (natives, no lock) ~6x per second ----------------
    int scratchCount = 0;
    if (!g_itemsKnown || ++g_itemPublishTick >= 10) {
        g_itemPublishTick = 0;
        scratchCount = std::clamp(SB::listItems(g_itemScratch, kMaxItemRefs), 0, kMaxItemRefs);
        publishItems = true;
    }

    // ---------------- 1. Snapshot under the lock (no natives here) ----------------
    {
        Guard g(2500);
        if (!g) return;
        auto& tp = g_tp;
        auto& q = g_seq;
        cmds.swap(g_cmds);
        fps = (q.fps > 0) ? q.fps : 30;

        if (publishItems) {
            for (int i = 0; i < scratchCount; ++i) {
                const SB::ItemInfo& s = g_itemScratch[i];
                ItemRef& r = g_itemRefs[i];
                r.uid = s.uid;
                r.kind = static_cast<int8_t>(std::clamp(s.kind, -1, 4));
                r.live = s.live;
                r.attached = s.attached;
                r.pending = s.pending;
                r.visible = s.visible;
                r.scale[0] = std::isfinite(s.scale[0]) ? s.scale[0] : 1.0f;
                r.scale[1] = std::isfinite(s.scale[1]) ? s.scale[1] : 1.0f;
                std::snprintf(r.label, sizeof(r.label), "%s", s.label);
            }
            g_itemRefCount = scratchCount;
            g_itemsKnown = true;
        }

        if (tp.playing && !ctx.studioCam) {
            tp.playing = false;
            toasts.emplace_back("Sequencer paused — Studio camera (Perspective) was turned off");
        }
        const float prev = tp.frame;
        if (tp.playing) {
            const float dt = realDt;
            float nf = tp.frame + dt * static_cast<float>(fps) * (tp.dir >= 0 ? 1.0f : -1.0f);
            const float s0 = static_cast<float>(q.startFrame), e0 = static_cast<float>(q.endFrame);
            if (tp.dir >= 0) {
                if (nf < s0) nf = s0;
                if (nf >= e0) {
                    collectEvents(prev, e0, events);
                    if (tp.loop) { nf = s0 + std::fmod(nf - e0, std::max(1.0f, e0 - s0)); collectEvents(s0 - 0.5f, nf, events); }
                    else { nf = e0; tp.playing = false; }
                } else {
                    collectEvents(prev, nf, events);
                }
            } else {
                if (nf > e0) nf = e0;
                if (nf <= s0) {
                    if (tp.loop) nf = e0 - std::fmod(s0 - nf, std::max(1.0f, e0 - s0));
                    else { nf = s0; tp.playing = false; }
                }
            }
            tp.frame = nf;
        }
        if (!std::isfinite(tp.frame)) tp.frame = static_cast<float>(q.startFrame);

        frame = tp.frame;
        playing = tp.playing;
        lockCam = tp.lockCam;
        autoKey = tp.autoKey;
        camMode = tp.camMode;
        stoppedNow = g_wasPlaying && !playing;
        startedNow = !g_wasPlaying && playing;
        frameChanged = std::fabs(frame - g_prevEvalFrame) > 0.0001f || g_prevEvalRev != revision() || startedNow;
        g_prevEvalFrame = frame;
        g_prevEvalRev = revision();

        const int camId = activeCameraTrack(frame);
        if (camId) evalCamera(camId, frame, pose);

        float fade = 0.0f;
        for (const auto& t : q.tracks) {
            if (t.muted) continue;
            switch (t.type) {
                case TrackType::Transform: {
                    if (t.bindUid <= 0 || trackItemMissing(t)) break;
                    if (const ItemRef* ir = findItemRef(t.bindUid); ir && (ir->pending || ir->attached)) break;
                    XformOut xo; xo.uid = t.bindUid;
                    for (int i = 0; i < kMaxChannels; ++i) if (!t.ch[i].keys.empty()) xo.mask |= static_cast<uint8_t>(1u << i);
                    if (!xo.mask) break;
                    if (autoKey && !playing && !t.locked && (xo.mask & 0x3F)) autoKeyTracks.emplace_back(t.id, t.bindUid);
                    if (!frameChanged && !playing) break;
                    for (int i = 0; i < 3; ++i) xo.pos[i] = evalCurve(t.ch[i], frame, 0.0f);
                    for (int i = 0; i < 3; ++i) xo.rot[i] = evalCurve(t.ch[3 + i], frame, 0.0f);
                    xo.scale[0] = clampChannelValue(TrackType::Transform, kXfScaleXY, evalCurve(t.ch[kXfScaleXY], frame, 1.0f));
                    xo.scale[1] = clampChannelValue(TrackType::Transform, kXfScaleZ, evalCurve(t.ch[kXfScaleZ], frame, 1.0f));
                    if (isFinite3(xo.pos) && isFinite3(xo.rot) && xforms.size() < 48) xforms.push_back(xo);
                    break;
                }
                case TrackType::Visibility: {
                    if (t.bindUid <= 0 || t.ch[0].keys.empty() || trackItemMissing(t)) break;
                    if (!frameChanged && !playing) break;
                    VisOut vo; vo.uid = t.bindUid;
                    vo.visible = evalCurve(t.ch[0], frame, 1.0f) >= 0.5f;
                    if (visOuts.size() < 48) visOuts.push_back(vo);
                    break;
                }
                case TrackType::TimeScale: {
                    bool has = false;
                    const float v = evalCurve(t.ch[0], frame, 1.0f, &has);
                    if (has && playing && std::isfinite(v)) timeScale = std::clamp(v, 0.1f, 1.0f);
                    break;
                }
                case TrackType::Animation: {
                    if (!playing || t.bindUid <= 0 || trackItemMissing(t)) break;
                    AnimWant w; w.trackId = t.id; w.uid = t.bindUid;
                    for (const auto& s : t.sections) {
                        if (frame >= (float)s.start && frame < (float)s.end && !s.dict.empty() && !s.clip.empty()) {
                            w.secStart = s.start; w.dict = s.dict; w.clip = s.clip; w.loop = s.loop; w.clipSecs = s.clipSecs;
                            w.offsetSec = (frame - (float)s.start) / static_cast<float>(fps);
                            break;
                        }
                    }
                    if (anims.size() < 24) anims.push_back(std::move(w));
                    break;
                }
                case TrackType::Fade:
                    fade = std::clamp(evalCurve(t.ch[0], frame, 0.0f), 0.0f, 1.0f);
                    break;
                case TrackType::TimeOfDay: {
                    bool has = false;
                    const float h = evalCurve(t.ch[0], frame, -1.0f, &has);
                    if (has && (frameChanged || playing)) hour = h;
                    break;
                }
                default: break;
            }
        }
        tp.fade = fade;
    }

    // ---------------- 2. Commands that need natives ----------------
    if (!cmds.empty()) doCaptureCommands(cmds, toasts);

    // ---------------- 3. Camera ----------------
    bool camLive = false, camScript = false;
    const bool wantCam = pose.valid && ctx.studioCam && (playing || lockCam);
    if (wantCam) {
        // Pilot: moving the free camera with WASD while locked (and not playing) hands control back to the user
        bool pilot = false;
        if (!playing && !ctx.menuOpen) {
            pilot = (GetAsyncKeyState('W') & 0x8000) || (GetAsyncKeyState('A') & 0x8000) ||
                    (GetAsyncKeyState('S') & 0x8000) || (GetAsyncKeyState('D') & 0x8000);
        }
        if (pilot) {
            releaseCamera();
            SB::setFreeCam(pose.pos, pose.rot[0], pose.rot[2], true);
            Guard g(2500);
            if (g) g_tp.lockCam = false;
            toasts.emplace_back("Sequencer: camera unlocked for piloting (lock it again in the Sequencer toolbar)");
        } else {
            const bool changed = poseDiffers(pose, g_lastPose) || frameChanged;
            CamPose shown = pose;                                   // base pose + handheld shake (never keyed back)
            applyShake(shown.pos, shown.rot, pose.shake, frame, fps);
            bool useScript = (camMode == CamMode::ScriptCam) && camNativesAvailable() && g_camCreateFails < 3;
            if (useScript && ensureCam()) {
                applyScriptCam(shown, changed);
                camLive = g_camRendering;
                camScript = g_camRendering;
            } else {
                if (g_camRendering) releaseCamera();
                if (changed || playing) SB::setFreeCam(shown.pos, shown.rot[0], shown.rot[2], true);
                camLive = true;
            }
            SB::followCamera(pose.pos);
            g_lastPose = pose;
        }
    } else if (g_camRendering || g_cam > 0) {
        releaseCamera();
        if (g_lastPose.valid && ctx.studioCam) SB::setFreeCam(g_lastPose.pos, g_lastPose.rot[0], g_lastPose.rot[2], true);
    }

    // ---------------- 4. Bound items (every entity is re-validated by the bridge) ----------------
    if (publishItems) {
        // Items that left the scene: drop their runtime state (tracks stay, shown as "missing item")
        for (auto it = g_lastApplied.begin(); it != g_lastApplied.end();) {
            bool alive = false;
            for (int i = 0; i < scratchCount && !alive; ++i) alive = (g_itemScratch[i].uid == it->first);
            it = alive ? std::next(it) : g_lastApplied.erase(it);
        }
        auto gone = [&](int uid) {
            for (int i = 0; i < scratchCount; ++i) if (g_itemScratch[i].uid == uid) return false;
            return true;
        };
        g_animTouched.erase(std::remove_if(g_animTouched.begin(), g_animTouched.end(), gone), g_animTouched.end());
        g_animRuns.erase(std::remove_if(g_animRuns.begin(), g_animRuns.end(), [&](const AnimRun& r) { return gone(r.uid); }), g_animRuns.end());
        g_scaleRefused.erase(std::remove_if(g_scaleRefused.begin(), g_scaleRefused.end(), gone), g_scaleRefused.end());
    }
    for (auto& xo : xforms) {
        // Channels without keys keep the item's current value (deleting Location.Y keys never teleports to y = 0)
        if ((xo.mask & 0x3F) != 0x3F || (xo.mask & 0xC0) != 0xC0) {
            SB::ItemInfo cur;
            if (!SB::getItem(xo.uid, cur) || cur.pending || cur.attached) continue;
            for (int i = 0; i < 3; ++i) {
                if (!(xo.mask & (1u << i))) xo.pos[i] = cur.pos[i];
                if (!(xo.mask & (1u << (3 + i)))) xo.rot[i] = cur.rot[i];
            }
            if (!(xo.mask & (1u << kXfScaleXY))) xo.scale[0] = cur.scale[0];
            if (!(xo.mask & (1u << kXfScaleZ)))  xo.scale[1] = cur.scale[1];
        }
        if (!sane3(xo.pos) || !isFinite3(xo.rot)) continue;
        auto it = g_lastApplied.find(xo.uid);
        bool same = false, sameScale = false;
        if (it != g_lastApplied.end()) {
            same = true;
            for (int i = 0; i < 3 && same; ++i) {
                if (std::fabs(it->second.pos[i] - xo.pos[i]) > 0.0005f || std::fabs(it->second.rot[i] - xo.rot[i]) > 0.01f) same = false;
            }
            sameScale = std::fabs(it->second.scale[0] - xo.scale[0]) <= 0.0005f && std::fabs(it->second.scale[1] - xo.scale[1]) <= 0.0005f;
        }
        bool applied = false;
        if ((xo.mask & 0x3F) && !(same && !frameChanged)) applied = SB::setItemTransform(xo.uid, xo.pos, xo.rot);
        if ((xo.mask & 0xC0) && !(sameScale && !frameChanged)) {
            // Through the scene editor's applyItemScale: refuses occupied vehicles (resized + occupied = game crash)
            if (SB::setItemScale(xo.uid, xo.scale[0], xo.scale[1])) {
                applied = true;
            } else if (std::find(g_scaleRefused.begin(), g_scaleRefused.end(), xo.uid) == g_scaleRefused.end() && g_scaleRefused.size() < 64) {
                g_scaleRefused.push_back(xo.uid);
                SB::ItemInfo cur;
                const bool known = SB::getItem(xo.uid, cur);
                toasts.emplace_back(std::string("Sequencer: can't resize ") + (known ? cur.label : "item") +
                                    (known && cur.kind == 0 ? " while someone is inside (resized occupied cars crash the game)" : " right now"));
                SL::event("SEQ", "scale key refused uid=%d", xo.uid);
            }
        }
        if (applied) g_lastApplied[xo.uid] = xo;
    }
    for (const auto& vo : visOuts) SB::setItemVisible(vo.uid, vo.visible);
    if (stoppedNow) g_scaleRefused.clear();

    // Auto-Key: the user moved a bound item while stopped -> key it at the current frame
    if (!autoKeyTracks.empty() && ++g_autoKeyTick >= 4) {
        g_autoKeyTick = 0;
        for (const auto& [trackId, uid] : autoKeyTracks) {
            SB::ItemInfo info;
            if (!SB::getItem(uid, info) || info.attached || info.pending) continue;
            auto it = g_lastApplied.find(uid);
            if (it == g_lastApplied.end()) continue;
            bool moved = false;
            for (int i = 0; i < 3; ++i) {
                if (std::fabs(it->second.pos[i] - info.pos[i]) > 0.01f || std::fabs(wrapNear(info.rot[i], it->second.rot[i]) - it->second.rot[i]) > 0.2f) moved = true;
            }
            if ((it->second.mask & 0xC0) && (std::fabs(it->second.scale[0] - info.scale[0]) > 0.005f || std::fabs(it->second.scale[1] - info.scale[1]) > 0.005f)) moved = true;
            if (!moved) continue;
            Cmd k; k.type = CmdType::KeyTransformFromItem; k.trackId = trackId; k.frame = static_cast<int>(std::lround(frame)); k.param = 1;
            std::vector<Cmd> one{ k };
            doCaptureCommands(one, toasts);
        }
    }

    // ---------------- 4b. Slow Motion track (playback only; released as soon as playback stops) ----------------
    if (timeScale > 0.0f) {
        if (!g_timeScaleActive || std::fabs(timeScale - g_timeScaleLast) > 0.003f) {
            N::WORLD::SET_TIME_SCALE(timeScale);
            if (!g_timeScaleActive) SL::event("SEQ", "slow motion track active (%.2f)", timeScale);
            g_timeScaleActive = true;
            g_timeScaleLast = timeScale;
        }
    } else {
        restoreTimeScale();
    }

    // ---------------- 5. Events / time of day ----------------
    for (int e : events) SB::fireEvent(e);
    if (hour >= 0.0f && std::isfinite(hour)) {
        const float h = std::fmod(std::fmod(hour, 24.0f) + 24.0f, 24.0f);
        const int totalMin = std::clamp(static_cast<int>(h * 60.0f), 0, 24 * 60 - 1);
        if (totalMin != g_lastMinute) {
            g_lastMinute = totalMin;
            SB::setClock(totalMin / 60, totalMin % 60);
        }
    }

    // ---------------- 6. Animation sections (playback only) ----------------
    if (playing) {
        for (const auto& w : anims) {
            AnimRun* run = nullptr;
            for (auto& r : g_animRuns) if (r.trackId == w.trackId) { run = &r; break; }
            if (!run) { g_animRuns.push_back(AnimRun{}); run = &g_animRuns.back(); run->trackId = w.trackId; run->uid = w.uid; }
            if (w.secStart < 0) {
                if (run->secStart >= 0 && run->started) SB::restoreActorAnim(w.uid);
                run->secStart = -1; run->started = false; run->failed = false; run->waitTicks = 0;
                continue;
            }
            if (run->secStart != w.secStart) { run->secStart = w.secStart; run->started = false; run->failed = false; run->waitTicks = 0; }
            if (run->started || run->failed) continue;
            float phase = 0.0f;
            if (w.clipSecs > 0.05f) {
                phase = w.offsetSec / w.clipSecs;
                phase = w.loop ? (phase - std::floor(phase)) : std::clamp(phase, 0.0f, 0.98f);
            }
            const int r = SB::playActorClip(w.uid, w.dict.c_str(), w.clip.c_str(), w.loop, phase);
            if (r > 0) {
                run->started = true;
                if (std::find(g_animTouched.begin(), g_animTouched.end(), w.uid) == g_animTouched.end()) g_animTouched.push_back(w.uid);
            } else if (r < 0 || ++run->waitTicks > 150) {
                run->failed = true;
                SL::event("SEQ", "anim section failed uid=%d %s/%s", w.uid, w.dict.c_str(), w.clip.c_str());
            }
        }
    } else if (stoppedNow) {
        g_animRuns.clear();   // pause keeps the current poses; Stop restores (CmdType::StopAndRestore)
    }
    g_wasPlaying = playing;

    // ---------------- 7. Publish status ----------------
    {
        Guard g(2500);
        if (g) {
            g_tp.camLive = camLive;
            g_tp.camScript = camScript;
            g_tp.liveCamTrackId = pose.valid ? pose.trackId : 0;
            g_tp.camFaults = static_cast<uint32_t>(g_camCreateFails);
            g_tp.timeScale = g_timeScaleActive ? g_timeScaleLast : 1.0f;
            if (!ctx.studioCam && pose.valid) setStatus(g_tp, "Turn on Perspective (Studio camera) to view through the camera");
            else if (camLive && !camScript) setStatus(g_tp, "Studio-cam fallback (no roll / FOV)");
            else if (camLive) setStatus(g_tp, "Viewing through %s", findTrack(pose.trackId) ? findTrack(pose.trackId)->name : "camera");
            else if (!pose.valid) setStatus(g_tp, "No camera keys yet — use + Camera");
            else setStatus(g_tp, "Free camera (lock to preview the shot)");
        }
    }
    for (const auto& t : toasts) shades::pushToast(t);
}

void emergencyRelease() {
    releaseCamera();
    restoreTimeScale();
    Guard g(2000);
    if (g) {
        g_tp.playing = false;
        g_tp.cinema = false;
        g_tp.camLive = false;
        g_tp.timeScale = 1.0f;
    }
}

void shutdown() {
    releaseCamera();
    restoreTimeScale();
    g_animRuns.clear();
    g_animTouched.clear();
    g_lastApplied.clear();
    g_scaleRefused.clear();
}

} // namespace shades::sequencer
