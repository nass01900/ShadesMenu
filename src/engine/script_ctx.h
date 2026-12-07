#pragma once

// Verified RAGE ScriptCtx::Guard for GTA VI (game_scarlett_master.exe).
// Natives such as USE_PARTICLE_FX_ASSET, START_PARTICLE_FX_LOOPED_ON_ENTITY_BONE,
// START_PARTICLE_FX_NON_LOOPED_AT_COORD, and REQUEST_NAMED_PTFX_ASSET dereference
// scrThread::GetActiveThread()->m_handler (CGameScriptHandler*), which is NULL on
// ScriptHookVI's synthetic script fiber — causing native faults on 0x3DCB22ED5EF24F80
// and 0x4F8D9BFB6F7973B3.
//
// ScriptCtxGuard temporarily pushes game script domain (2) and activates a valid live
// donor GtaThread* (with a non-null CGameScriptHandler*) for the duration of the scope,
// then cleanly pops both on destruction. Re-entrant via thread_local depth counter.

#include "engine/sig_scan.h"
#include "scripthook_vi.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace shades::engine {

class ScriptCtxGuard {
public:
    ScriptCtxGuard() noexcept {
        if (s_depth > 0) {
            ++s_depth;
            m_nested = true;
            m_active = true;
            return;
        }

        const auto& mod = mainModule();
        const uintptr_t base = mod.base;
        if (!base) return;

        constexpr uintptr_t kPushDomainRva   = 0x0644B10;
        constexpr uintptr_t kPopDomainRva    = 0x0644920;
        constexpr uintptr_t kPushThreadRva   = 0x0066080;
        constexpr uintptr_t kPopThreadRva    = 0x0065FD0;

        const uintptr_t pushDomFn = base + kPushDomainRva;
        const uintptr_t popDomFn  = base + kPopDomainRva;
        const uintptr_t pushThrFn = base + kPushThreadRva;
        const uintptr_t popThrFn  = base + kPopThreadRva;

        if (!isInMainText(pushDomFn) || !isInMainText(popDomFn) ||
            !isInMainText(pushThrFn) || !isInMainText(popThrFn)) {
            return;
        }

        const uintptr_t donor = findDonorGtaThread(base);
        if (!donor) return;

        if (!s_loggedReady) {
            s_loggedReady = true;
            char buf[128]{};
            std::snprintf(buf, sizeof(buf), "[ShadesMenu] ScriptCtx ready: donor=0x%llX",
                static_cast<unsigned long long>(donor));
            shviLog(buf);
        }

        std::memset(m_domGuard, 0, sizeof(m_domGuard));
        *reinterpret_cast<uint32_t*>(m_domGuard + 0) = 4u;
        *reinterpret_cast<int32_t*>(m_domGuard + 4)  = -1;
        std::memset(m_savedCtx, 0, sizeof(m_savedCtx));

        using PushDomainFn = void(*)(void*, int);
        using PushThreadFn = void(*)(uintptr_t, uintptr_t, void*, bool, int);

        reinterpret_cast<PushDomainFn>(pushDomFn)(m_domGuard, 2);
        reinterpret_cast<PushThreadFn>(pushThrFn)(donor, 0, m_savedCtx, true, 0);

        m_popDomFn = popDomFn;
        m_popThrFn = popThrFn;
        m_active   = true;
        ++s_depth;
    }

    ~ScriptCtxGuard() noexcept {
        if (!m_active) return;
        --s_depth;
        if (m_nested) return;

        using PopThreadFn = void(*)(void*);
        using PopDomainFn = void(*)(void*);

        reinterpret_cast<PopThreadFn>(m_popThrFn)(m_savedCtx);
        reinterpret_cast<PopDomainFn>(m_popDomFn)(m_domGuard);
    }

    ScriptCtxGuard(const ScriptCtxGuard&) = delete;
    ScriptCtxGuard& operator=(const ScriptCtxGuard&) = delete;

    bool active() const noexcept { return m_active; }

private:
    static bool isValidDonor(uintptr_t t, uintptr_t expectedVtbl) noexcept {
        if (t < 0x10000ULL) return false;
        uintptr_t vtbl = 0;
        uint8_t   state = 0;
        uint32_t  scriptHash = 0;
        uintptr_t handler = 0;
        if (!safeRead<uintptr_t>(t + 0x000, vtbl) || vtbl != expectedVtbl) return false;
        if (!safeRead<uint8_t>(t + 0x344, state) || state != 2u) return false;
        if (!safeRead<uint32_t>(t + 0x348, scriptHash) || scriptHash == 0u) return false;
        if (!safeRead<uintptr_t>(t + 0x270, handler) || handler < 0x10000ULL) return false;
        uintptr_t handlerVtbl = 0;
        if (!safeRead<uintptr_t>(handler, handlerVtbl) || handlerVtbl < 0x10000ULL) return false;
        return true;
    }

    static uintptr_t findDonorGtaThread(uintptr_t base) noexcept {
        constexpr uintptr_t kThreadArrPtrRva = 0x9DF7858;
        constexpr uintptr_t kThreadCountRva  = 0x9DF7860;
        constexpr uintptr_t kGtaThreadVtbl   = 0x6308290;

        const uintptr_t expectedVtbl = base + kGtaThreadVtbl;

        // Fast-path: revalidate cached donor first (0 allocations, 4 reads)
        if (s_cachedDonor && isValidDonor(s_cachedDonor, expectedVtbl)) {
            return s_cachedDonor;
        }
        s_cachedDonor = 0;

        uintptr_t arrPtr = 0;
        uint16_t  count  = 0;
        if (!safeRead<uintptr_t>(base + kThreadArrPtrRva, arrPtr) || arrPtr < 0x10000ULL) return 0;
        if (!safeRead<uint16_t>(base + kThreadCountRva, count) || count == 0 || count > 1024u) return 0;

        for (uint16_t i = 0; i < count; ++i) {
            uintptr_t t = 0;
            if (!safeRead<uintptr_t>(arrPtr + static_cast<uintptr_t>(i) * 8ULL, t)) continue;
            if (isValidDonor(t, expectedVtbl)) {
                s_cachedDonor = t;
                return t;
            }
        }
        return 0;
    }

    alignas(16) uint8_t m_domGuard[0x20]{};
    alignas(16) uint8_t m_savedCtx[0x80]{};
    uintptr_t m_popDomFn = 0;
    uintptr_t m_popThrFn = 0;
    bool      m_active   = false;
    bool      m_nested   = false;

    static inline thread_local int s_depth = 0;
    static inline uintptr_t        s_cachedDonor = 0;
    static inline bool             s_loggedReady = false;
};

} // namespace shades::engine
