#include "engine/native_firewall.h"
#include "engine/scene_log.h"
#include "engine/script_ctx.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cstdio>
#include <unordered_map>
#include <vector>

namespace shades::engine::fw {

namespace N  = shvi::natives;
namespace SL = shades::engine::scene_log;

namespace {

std::atomic<bool>     g_enabled{ true };
std::atomic<uint32_t> g_passed{ 0 }, g_deferred{ 0 }, g_blocked{ 0 }, g_black{ 0 };
uint64_t              g_frame = 0;

struct PedRec {
    uint64_t  hardClearFrame = 0;   // 0 = never
    ULONGLONG hardClearMs    = 0;
    uint64_t  speechStopFrame = 0;
    uint64_t  lastUseFrame   = 0;
};
std::unordered_map<uint64_t, PedRec> g_peds;

uint64_t keyOf(const Ped& p) { return p.lo * 0x9E3779B97F4A7C15ull ^ p.hi; }

PedRec& rec(const Ped& p) {
    PedRec& r = g_peds[keyOf(p)];
    r.lastUseFrame = g_frame;
    return r;
}

bool exists(const Ped& p) { return p.valid() && N::ENTITY::DOES_ENTITY_EXIST(p); }

// Rate-limited FIREWALL log line (same reason+who at most once every 3s).
void logBlock(const char* what, const char* reason, uint32_t hash) {
    struct Last { const char* what; const char* reason; ULONGLONG at; };
    static Last s_last[16]{};
    static int  s_next = 0;
    const ULONGLONG now = GetTickCount64();
    const char* who = SL::currentPhase(SL::Role::Script);
    for (auto& l : s_last) {
        if (l.what == what && l.reason == reason && now - l.at < 3000) { l.at = now; return; }
    }
    s_last[s_next] = Last{ what, reason, now };
    s_next = (s_next + 1) % 16;
    SL::event("FIREWALL", "%s %s (hash 0x%08X, during %s)", what, reason, hash, who ? who : "-");
}

bool taskGapOpen(const PedRec& r) {
    if (r.hardClearFrame == 0) return true;
    return g_frame >= r.hardClearFrame + kTaskGapTicks && GetTickCount64() >= r.hardClearMs + kTaskGapMs;
}

// ---- Deferred task starts (one per ped, latest wins) ----
struct Deferred {
    enum Kind : uint8_t { Scenario, Anim } kind;
    Ped       ped;
    ULONGLONG queuedMs;
    // scenario
    Hash scHash; int scDur; bool scEnter; int scP4; float scHeading; bool scP6;
    // anim
    Hash dict, clip; float bin, bout; int dur; uint64_t flags; float phase, rate;
};
std::vector<Deferred> g_deferredQ;

void queueDeferred(const Deferred& d) {
    for (auto& q : g_deferredQ) {
        if (q.ped == d.ped) { q = d; return; }   // newer request replaces the waiting one
    }
    g_deferredQ.push_back(d);
}

void cancelDeferred(const Ped& p) {
    for (size_t i = 0; i < g_deferredQ.size(); ++i) {
        if (g_deferredQ[i].ped == p) { g_deferredQ.erase(g_deferredQ.begin() + static_cast<long long>(i)); return; }
    }
}

void execScenario(const Ped& ped, Hash h, int dur, bool enter, int p4, float heading, bool p6) {
    // Note so a freeze/crash during or right after the start blames (and blacklists) this scenario.
    // If a feature already set a more specific note (e.g. the scenario scanner), leave it alone.
    const bool own = !SL::hasRiskNote();
    if (own) SL::setRiskNote("scenario", h, "scenario start");
    N::PED::TASK_START_SCENARIO_IN_PLACE(ped, h, dur, enter, p4, heading, p6);
    if (own) SL::clearRiskNote();   // still blamed for 2s afterwards (async worker crashes)
}

uint32_t animKey(Hash dict, Hash clip) { return dict * 31u + clip; }

void execAnim(const Deferred& d) {
    const uint32_t k = animKey(d.dict, d.clip);
    const bool own = !SL::hasRiskNote();
    if (own) SL::setRiskNote("anim", k, "animation start");
    N::PED::TASK_PLAY_ANIM(d.ped, d.dict, d.clip, d.bin, d.bout, d.dur, d.flags, d.phase, d.rate);
    if (own) SL::clearRiskNote();
}

} // namespace

void setEnabled(bool on) { g_enabled.store(on, std::memory_order_relaxed); }
bool enabled() { return g_enabled.load(std::memory_order_relaxed); }

Stats stats() { return Stats{ g_passed.load(), g_deferred.load(), g_blocked.load(), g_black.load() }; }

void tick() {
    ++g_frame;

    // Run deferred starts whose gap has passed; drop ones that waited > 3s or whose ped is gone.
    if (!g_deferredQ.empty()) {
        const ULONGLONG now = GetTickCount64();
        for (size_t i = 0; i < g_deferredQ.size();) {
            Deferred d = g_deferredQ[i];
            if (!exists(d.ped) || now - d.queuedMs > 3000) {
                g_deferredQ.erase(g_deferredQ.begin() + static_cast<long long>(i));
                g_blocked.fetch_add(1);
                logBlock(d.kind == Deferred::Scenario ? "deferred scenario" : "deferred anim",
                         "dropped (ped gone or waited > 3s)", d.kind == Deferred::Scenario ? d.scHash : d.clip);
                continue;
            }
            if (!taskGapOpen(rec(d.ped))) { ++i; continue; }
            ScriptCtxGuard ctx;
            if (!ctx.active()) { ++i; continue; }
            g_deferredQ.erase(g_deferredQ.begin() + static_cast<long long>(i));
            if (d.kind == Deferred::Scenario) execScenario(d.ped, d.scHash, d.scDur, d.scEnter, d.scP4, d.scHeading, d.scP6);
            else execAnim(d);
            SL::crumb("fw.deferredRun", static_cast<int>(d.kind));
        }
    }

    // Forget peds not touched for ~20s (keeps the table small).
    if ((g_frame % 600) == 0) {
        for (auto it = g_peds.begin(); it != g_peds.end();) {
            if (g_frame - it->second.lastUseFrame > 1200) it = g_peds.erase(it);
            else ++it;
        }
    }
}

// ---------------------------------------------------------------------------
// Guarded natives
// ---------------------------------------------------------------------------
void CLEAR_PED_TASKS(Ped ped, bool p1) {
    if (enabled() && !exists(ped)) { g_blocked.fetch_add(1); logBlock("CLEAR_PED_TASKS", "blocked: ped does not exist", 0); return; }
    g_passed.fetch_add(1);
    N::PED::CLEAR_PED_TASKS(ped, p1);
}

void CLEAR_PED_TASKS_IMMEDIATELY(Ped ped) {
    if (enabled()) {
        if (!exists(ped)) { g_blocked.fetch_add(1); logBlock("CLEAR_PED_TASKS_IMMEDIATELY", "blocked: ped does not exist", 0); return; }
        PedRec& r = rec(ped);
        r.hardClearFrame = g_frame;
        r.hardClearMs    = GetTickCount64();
        cancelDeferred(ped);   // an explicit clear supersedes a start still waiting for its gap
    }
    g_passed.fetch_add(1);
    N::PED::CLEAR_PED_TASKS_IMMEDIATELY(ped);
}

void TASK_START_SCENARIO_IN_PLACE(Ped ped, Hash h, int dur, bool enter, int p4, float heading, bool p6) {
    if (!enabled()) { N::PED::TASK_START_SCENARIO_IN_PLACE(ped, h, dur, enter, p4, heading, p6); return; }
    if (!exists(ped)) { g_blocked.fetch_add(1); logBlock("TASK_START_SCENARIO_IN_PLACE", "blocked: ped does not exist", h); return; }
    if (SL::isBlacklisted("scenario", h)) {
        g_black.fetch_add(1);
        logBlock("TASK_START_SCENARIO_IN_PLACE", "blocked: scenario froze/crashed the game before (blacklist)", h);
        return;
    }
    PedRec& r = rec(ped);
    if (!taskGapOpen(r)) {
        Deferred d{};
        d.kind = Deferred::Scenario; d.ped = ped; d.queuedMs = GetTickCount64();
        d.scHash = h; d.scDur = dur; d.scEnter = enter; d.scP4 = p4; d.scHeading = heading; d.scP6 = p6;
        queueDeferred(d);
        g_deferred.fetch_add(1);
        logBlock("TASK_START_SCENARIO_IN_PLACE", "deferred: too soon after CLEAR_PED_TASKS_IMMEDIATELY on the same ped", h);
        return;
    }
    g_passed.fetch_add(1);
    execScenario(ped, h, dur, enter, p4, heading, p6);
}

void TASK_PLAY_ANIM(Ped ped, Hash dict, Hash clip, float bin, float bout, int dur, uint64_t flags, float phase, float rate) {
    if (!enabled()) { N::PED::TASK_PLAY_ANIM(ped, dict, clip, bin, bout, dur, flags, phase, rate); return; }
    if (!exists(ped)) { g_blocked.fetch_add(1); logBlock("TASK_PLAY_ANIM", "blocked: ped does not exist", clip); return; }
    if (SL::isBlacklisted("anim", animKey(dict, clip))) {
        g_black.fetch_add(1);
        logBlock("TASK_PLAY_ANIM", "blocked: animation froze/crashed the game before (blacklist)", clip);
        return;
    }
    Deferred d{};
    d.kind = Deferred::Anim; d.ped = ped; d.queuedMs = GetTickCount64();
    d.dict = dict; d.clip = clip; d.bin = bin; d.bout = bout; d.dur = dur; d.flags = flags; d.phase = phase; d.rate = rate;
    PedRec& r = rec(ped);
    if (!taskGapOpen(r)) {
        queueDeferred(d);
        g_deferred.fetch_add(1);
        logBlock("TASK_PLAY_ANIM", "deferred: too soon after CLEAR_PED_TASKS_IMMEDIATELY on the same ped", clip);
        return;
    }
    g_passed.fetch_add(1);
    execAnim(d);
}

bool PLAY_PED_AMBIENT_SPEECH_NATIVE(Ped ped, const shvi::natives::AUDIO::AmbientSpeechParams* params) {
    if (!params) return false;
    if (!enabled()) return N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, params);
    if (!exists(ped)) { g_blocked.fetch_add(1); logBlock("PLAY_PED_AMBIENT_SPEECH", "blocked: ped does not exist", params->speechNameHash); return false; }
    if (SL::isBlacklisted("speech", params->speechNameHash)) {
        g_black.fetch_add(1);
        logBlock("PLAY_PED_AMBIENT_SPEECH", "blocked: line froze/crashed the game before (blacklist)", params->speechNameHash);
        return false;
    }
    PedRec& r = rec(ped);
    if (r.speechStopFrame != 0 && g_frame < r.speechStopFrame + kSpeechGapTicks) {
        g_blocked.fetch_add(1);
        logBlock("PLAY_PED_AMBIENT_SPEECH", "blocked: too soon after STOP speech on the same ped (audio slot still busy)", params->speechNameHash);
        return false;
    }
    g_passed.fetch_add(1);
    const bool own = !SL::hasRiskNote();
    if (own) SL::setRiskNote("speech", params->speechNameHash, "ambient speech");
    const bool ok = N::AUDIO::PLAY_PED_AMBIENT_SPEECH_NATIVE(ped, params);
    if (own) SL::clearRiskNote();
    return ok;
}

void STOP_CURRENT_PLAYING_AMBIENT_SPEECH(Ped ped, int p1) {
    if (enabled()) {
        if (!exists(ped)) { g_blocked.fetch_add(1); return; }
        rec(ped).speechStopFrame = g_frame;
    }
    g_passed.fetch_add(1);
    N::AUDIO::STOP_CURRENT_PLAYING_AMBIENT_SPEECH(ped, p1);
}

void STOP_CURRENT_PLAYING_SPEECH(Ped ped, int p1) {
    if (enabled()) {
        if (!exists(ped)) { g_blocked.fetch_add(1); return; }
        rec(ped).speechStopFrame = g_frame;
    }
    g_passed.fetch_add(1);
    N::AUDIO::STOP_CURRENT_PLAYING_SPEECH(ped, p1);
}

} // namespace shades::engine::fw
