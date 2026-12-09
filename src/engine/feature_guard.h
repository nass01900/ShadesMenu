#pragma once
// ============================================================================
// Feature Guard: per-option crash isolation
//
// Every on/off option check in the feature code is written as
//     if (FG_SCOPE(s.someFlag); s.someFlag) { ... }
// which records "this option is running now" in a per-thread breadcrumb for
// exactly as long as that if-statement runs (two pointer stores, no locks).
// When Crash Shield catches a fault in a guarded slot, the breadcrumb captured
// at the moment of the fault names the option whose code was running. Instead
// of pausing the whole module, that one option is switched off at the start of
// the next tick and the module keeps working. Code outside any option block
// blames nobody (the module gets the normal strike instead).
//
// Menu actions get the same treatment: an action that faults twice is
// blocked for the session. "Reset Quarantined Modules" clears everything.
// ============================================================================
#include <cstdint>
#include <vector>

namespace shades::engine::feature_guard {

extern thread_local const bool* t_crumb;
extern thread_local const bool* t_faultCrumb;   // t_crumb as it was when the last fault was raised

// Breadcrumb for the lifetime of one if-statement; restores the outer option's crumb afterwards.
class Scope {
public:
    explicit Scope(const bool& flag) noexcept : prev_(t_crumb) { t_crumb = &flag; }
    template <class T> explicit Scope(const T&) = delete;   // bool option flags only
    ~Scope() { t_crumb = prev_; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    const bool* prev_;
};

// Called from Crash Shield's exception filter, before the stack unwinds (Scopes restore on unwind).
inline void noteFaultCrumb() noexcept { t_faultCrumb = t_crumb; }

// Marks a flag as the option currently running and returns its value.
inline bool mark(const bool& flag) noexcept { t_crumb = &flag; return flag; }
// Only real bool option flags may be marked (a converted temporary would be a dangling crumb).
template <class T> bool mark(const T&) = delete;

inline const bool* saveCrumb() noexcept { return t_crumb; }
inline void restoreCrumb(const bool* c) noexcept { t_crumb = c; }
inline void clearCrumb() noexcept { t_crumb = nullptr; }

// The script tick's working copy of ShadesState (offsets are taken relative to it or g_state).
void setLocalState(const void* localState) noexcept;

// Called by Crash Shield right after it caught a fault in slot `slotIdx`, on the faulting
// thread. Returns true when an option was blamed (it will be turned off next tick).
bool onSlotFault(int slotIdx) noexcept;

// Script thread, start of tick: the blamed option's byte offset inside ShadesState.
bool takeCulprit(long& outOffset, int& outSlot) noexcept;
void recordDisabled(long offset);

// Menu actions
bool actionBlocked(uint32_t actionId) noexcept;
int  noteActionFault(uint32_t actionId) noexcept;   // returns the fault count; blocks at 2

// Bookkeeping for the Safety page (thread-safe copies)
std::vector<long>     disabledOffsets();
std::vector<uint32_t> blockedActions();
uint32_t              optionsTurnedOff() noexcept;
void resetAll();

} // namespace shades::engine::feature_guard

#define FG_ON(flag) (::shades::engine::feature_guard::mark(flag))
#define FG_SCOPE(flag) ::shades::engine::feature_guard::Scope _fg_scope{flag}
