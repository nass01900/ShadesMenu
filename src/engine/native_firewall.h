#pragma once

// Native Firewall — one gate for every game call that can freeze or crash the game when misused.
//
// Drop-in wrappers with the SAME names and parameters as the natives they guard:
//     N::PED::TASK_START_SCENARIO_IN_PLACE(ped, h)  ->  FW::TASK_START_SCENARIO_IN_PLACE(ped, h)
// so call sites only change their namespace. Rules enforced here (playtests on 2026-12-08 found each one):
//   1. Target entity must exist (no task/speech calls on deleted entities).
//   2. No task START within kTaskGapTicks / kTaskGapMs after a hard CLEAR_PED_TASKS_IMMEDIATELY on the same ped
//      (game AI worker threads are still tearing the old task down -> crash/freeze). Such starts are DEFERRED,
//      not dropped: they run automatically once the gap has passed (latest request per ped wins).
//   3. No ambient speech PLAY within kSpeechGapTicks after a STOP on the same ped (audio slot race -> freeze).
//      These are blocked (return false) so callers fall back to their normal "busy" handling.
//   4. Scenario / animation hashes that froze or crashed the game before (ShadesFreezeBlacklist.txt) are refused.
//   5. Every scenario / animation start is registered as a risk note, so a freeze or crash right after it gets
//      that item blacklisted automatically.
// Blocked / deferred calls are logged to ShadesScene.log as FIREWALL lines (rate-limited).
// Script thread only.

#include "native_caller.h"
#include "natives.h"

#include <cstdint>

namespace shades::engine::fw {

using shvi::Hash;
using shvi::Ped;

constexpr int       kTaskGapTicks   = 6;
constexpr uint64_t  kTaskGapMs      = 120;
constexpr int       kSpeechGapTicks = 2;   // blocks PLAY in the same or next frame after STOP

// Call once at the start of every script tick (advances the frame counter, runs deferred calls).
void tick();

void setEnabled(bool on);
bool enabled();

struct Stats {
    uint32_t passed;       // calls that went straight through
    uint32_t deferred;     // starts delayed until safe (and then executed)
    uint32_t blocked;      // calls refused (entity gone / speech too soon / dropped deferrals)
    uint32_t blacklisted;  // calls refused because the item froze/crashed the game before
};
Stats stats();

// ---- Guarded natives (same signatures as natives.h) ----
void CLEAR_PED_TASKS(Ped ped, bool p1 = false);
void CLEAR_PED_TASKS_IMMEDIATELY(Ped ped);
void TASK_START_SCENARIO_IN_PLACE(Ped ped, Hash scenarioHash, int durationMs = -1, bool playEnter = true,
                                  int p4 = 0, float heading = -1.0f, bool p6 = false);
void TASK_PLAY_ANIM(Ped ped, Hash dictHash, Hash clipHash, float blendInSec = 0.25f, float blendOutSec = 0.25f,
                    int durationMs = -1, uint64_t animFlags = 0, float startPhase = 0.0f, float rate = 1.0f);
bool PLAY_PED_AMBIENT_SPEECH_NATIVE(Ped ped, const shvi::natives::AUDIO::AmbientSpeechParams* params);
void STOP_CURRENT_PLAYING_AMBIENT_SPEECH(Ped ped, int p1 = 0);
void STOP_CURRENT_PLAYING_SPEECH(Ped ped, int p1 = 0);

} // namespace shades::engine::fw

namespace FW = shades::engine::fw;
