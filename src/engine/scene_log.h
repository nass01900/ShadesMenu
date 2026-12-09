#pragma once

// Scene Editor playtest log (ShadesScene.log, next to ScriptHookVI.log).
//
// Three layers, cheapest first:
//   crumb()  - in-memory ring of the last 128 steps (no file I/O, safe to call every tick).
//              Only dumped to the file when an exception / crash is reported.
//   event()  - one timestamped line written straight to disk (unbuffered), so it survives a hard crash.
//   crash reporting - a vectored exception handler + unhandled-exception filter that write the
//              faulting address (module+offset), registers, a call stack and the breadcrumb ring.
//
// Thread-safe. Never touches g_mutex.

#include <cstdint>

namespace shades::engine::scene_log {

enum class Role : int { Other = 0, Script = 1, Render = 2 };

// Opens the log, writes a session header and installs the crash handlers. Call once from the script thread.
void init(const char* version);
// Removes the crash handlers and closes the log.
void shutdown();

// Marks the calling thread's role so crash reports can say which thread died.
void setThreadRole(Role r);

// Call at the start of every script tick / render frame. Feeds the hang watchdog, which writes a
// HANG report (stuck thread's location + stack) if a tick stays inside a phase for > 2.5s.
void beat(Role r);

// Breadcrumb (ring only). `tag` MUST be a string literal / static string.
void crumb(const char* tag, int a = 0, int b = 0);

// One line to disk (printf-style) and to the ring.
void event(const char* tag, const char* fmt, ...);

// Current phase of the script / render thread (string literal). Shown in crash reports.
void setPhase(Role r, const char* phase);

struct PhaseScope {
    PhaseScope(Role r, const char* phase);
    ~PhaseScope();
    Role        role;
    const char* prev;
};

// Called by CrashShield when it swallows a fault, so it lands in the scene log too.
void reportCaughtFault(const char* slotName, unsigned long code, uintptr_t addr);

// Writes the breadcrumb ring to the file (used for F10 bug marks).
void dumpRing(const char* reason);

// Formats addr as "module+0xOFFSET" into out.
void formatAddr(uintptr_t addr, char* out, size_t cap);

// Depth counter for deliberate memory probes (safeRead etc.) — exceptions raised while > 0 are expected
// and are not reported.
extern thread_local int t_probeDepth;

struct ProbeScope {
    ProbeScope() { ++t_probeDepth; }
    ~ProbeScope() { --t_probeDepth; }
};

// Last-resort crash recovery: when a NULL-pointer fault in game code is about to kill the process, abort
// just that game function (return 0 to its caller) instead. Capped per site and per session.
void setCrashRecovery(bool on);
// Number of crashes blocked since the last call (for a toast).
uint32_t takeRecoveredCount();
// Total crashes blocked this session (monotonic; never reset by takeRecoveredCount).
uint32_t recoveredTotal();
// Re-installs our top-level crash filter if something replaced it (call occasionally).
void keepFilterOnTop();

// Risk note: set right before a game call that can freeze/crash the game for some inputs, clear right after.
// If the game freezes (hang watchdog) or crashes while it is set, the item is written to
// ShadesFreezeBlacklist.txt and isBlacklisted() returns true for it from then on (also next sessions).
void setRiskNote(const char* kind, uint32_t id, const char* label);
void clearRiskNote();
bool hasRiskNote();
bool isBlacklisted(const char* kind, uint32_t id);
// Current phase string of a thread role (nullptr if none).
const char* currentPhase(Role r);

struct RiskScope {
    RiskScope(const char* kind, uint32_t id, const char* label) { setRiskNote(kind, id, label); }
    ~RiskScope() { clearRiskNote(); }
};

// Absolute path of the log file (empty until init()).
const char* path();

} // namespace shades::engine::scene_log
