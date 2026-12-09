#include "engine/feature_guard.h"
#include "engine/crash_shield.h"
#include "state.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>

namespace shades::engine::feature_guard {

thread_local const bool* t_crumb = nullptr;
thread_local const bool* t_faultCrumb = nullptr;

namespace {

namespace CS = shades::engine::crash_shield;

constexpr int      kSlots          = static_cast<int>(CS::Slot::Count);
constexpr uint64_t kReblameGapMs   = 3000;   // a second fault this soon after a blame is not blamed again
constexpr uint32_t kMaxBlamesPerRun = 12;    // never switch off more than this many options per session

std::atomic<const void*> g_localState{ nullptr };
std::atomic<long>        g_pendingOffset{ -1 };
std::atomic<int>         g_pendingSlot{ -1 };
std::atomic<uint64_t>    g_lastBlameMs[kSlots]{};
std::atomic<uint32_t>    g_blames{ 0 };

std::mutex                             g_listMx;
std::vector<long>                      g_disabled;       // offsets of options switched off after a crash
std::unordered_map<uint32_t, int>      g_actionFaults;   // ActionId -> faults this session
std::vector<uint32_t>                  g_blockedActions;

long offsetInState(const bool* p) noexcept {
    if (!p) return -1;
    const auto addr = reinterpret_cast<uintptr_t>(p);
    const uintptr_t bases[2] = {
        reinterpret_cast<uintptr_t>(g_localState.load(std::memory_order_relaxed)),
        reinterpret_cast<uintptr_t>(&g_state),
    };
    for (uintptr_t b : bases) {
        if (b && addr >= b && addr < b + sizeof(ShadesState)) return static_cast<long>(addr - b);
    }
    return -1;
}

} // namespace

void setLocalState(const void* localState) noexcept {
    g_localState.store(localState, std::memory_order_relaxed);
}

bool onSlotFault(int slotIdx) noexcept {
    // Actions are guarded one by one in the action loop; the UI never marks options.
    if (slotIdx < 0 || slotIdx >= kSlots) return false;
    if (slotIdx == static_cast<int>(CS::Slot::Actions) || slotIdx == static_cast<int>(CS::Slot::UiRender)) return false;
    const bool* c = t_faultCrumb;   // captured by the exception filter, before unwinding
    t_faultCrumb = nullptr;
    const long off = offsetInState(c);
    if (off < 0 || !*c) return false;   // the last option looked at is off, so it was not running
    const uint64_t now = GetTickCount64();
    const uint64_t last = g_lastBlameMs[slotIdx].load(std::memory_order_relaxed);
    if (last != 0 && now - last < kReblameGapMs) return false;   // don't cascade through innocent options
    if (g_blames.load(std::memory_order_relaxed) >= kMaxBlamesPerRun) return false;
    g_lastBlameMs[slotIdx].store(now, std::memory_order_relaxed);
    g_blames.fetch_add(1u, std::memory_order_relaxed);
    g_pendingSlot.store(slotIdx, std::memory_order_relaxed);
    g_pendingOffset.store(off, std::memory_order_release);
    return true;
}

bool takeCulprit(long& outOffset, int& outSlot) noexcept {
    const long off = g_pendingOffset.exchange(-1, std::memory_order_acquire);
    if (off < 0 || off >= static_cast<long>(sizeof(ShadesState))) return false;
    outOffset = off;
    outSlot = g_pendingSlot.load(std::memory_order_relaxed);
    return true;
}

void recordDisabled(long offset) {
    std::lock_guard<std::mutex> lk(g_listMx);
    if (std::find(g_disabled.begin(), g_disabled.end(), offset) == g_disabled.end()) g_disabled.push_back(offset);
}

bool actionBlocked(uint32_t actionId) noexcept {
    std::lock_guard<std::mutex> lk(g_listMx);
    return std::find(g_blockedActions.begin(), g_blockedActions.end(), actionId) != g_blockedActions.end();
}

int noteActionFault(uint32_t actionId) noexcept {
    std::lock_guard<std::mutex> lk(g_listMx);
    const int n = ++g_actionFaults[actionId];
    if (n >= 2 && std::find(g_blockedActions.begin(), g_blockedActions.end(), actionId) == g_blockedActions.end()) {
        g_blockedActions.push_back(actionId);
    }
    return n;
}

std::vector<long> disabledOffsets() {
    std::lock_guard<std::mutex> lk(g_listMx);
    return g_disabled;
}

std::vector<uint32_t> blockedActions() {
    std::lock_guard<std::mutex> lk(g_listMx);
    return g_blockedActions;
}

uint32_t optionsTurnedOff() noexcept {
    std::lock_guard<std::mutex> lk(g_listMx);
    return static_cast<uint32_t>(g_disabled.size() + g_blockedActions.size());
}

void resetAll() {
    {
        std::lock_guard<std::mutex> lk(g_listMx);
        g_disabled.clear();
        g_actionFaults.clear();
        g_blockedActions.clear();
    }
    g_pendingOffset.store(-1, std::memory_order_relaxed);
    g_blames.store(0u, std::memory_order_relaxed);
    for (auto& t : g_lastBlameMs) t.store(0u, std::memory_order_relaxed);
}

} // namespace shades::engine::feature_guard
