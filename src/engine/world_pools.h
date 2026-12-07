#pragma once

#include "scripthook_vi.h"
#include "engine/sig_scan.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <excpt.h>

namespace shades::engine::pools {

namespace detail {

// Verified directly from GTA6.dll (CharSwapFx::ReadPedPool, FunFx::ResolveGuidInPools, CharSwapFx::s_sites)
constexpr uintptr_t kRvaLockObj      = 0xAAD44E0;
constexpr uintptr_t kRvaLockFn       = 0x0004B40;
constexpr uintptr_t kRvaUnlockFn     = 0x4D9DAB0;
constexpr uintptr_t kRvaGuidBuilder  = 0x02A6520;

// Direct entity pool pointer RVAs in game_scarlett_master.exe
constexpr uintptr_t kRvaPedPoolA     = 0xABBE7D8; // CharSwapFx::kPedPoolRva
constexpr uintptr_t kRvaPedPoolB     = 0xABB6918; // FunFx Ped pool
constexpr uintptr_t kRvaVehPool      = 0xABBE8C8; // FunFx / WorldEsp Vehicle pool
constexpr uintptr_t kRvaObjPool      = 0xABBE7E0; // FunFx Object pool

inline constexpr const char* kPatLock        = "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48 8B 19";
inline constexpr const char* kPatUnlock      = "48 8B 01 FF 49 10 75 2A 49 B8 00 00 00 00 FF FF FF FF";
inline constexpr const char* kPatGuidBuilder = "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF";

struct PoolHeader {
    uintptr_t storage   = 0;
    uintptr_t flags     = 0;
    uint32_t  itemSize  = 0;
    uint32_t  capacity  = 0;
    uint32_t  liveCount = 0;
    uint32_t  tag       = 0;
};

struct PoolSites {
    bool      checked   = false;
    bool      ok        = false;
    bool      logged    = false;
    uintptr_t lockObj   = 0;
    uintptr_t lockFn    = 0;
    uintptr_t unlockFn  = 0;
    uintptr_t guidFn    = 0;
};

inline PoolSites& sites() {
    static PoolSites s;
    return s;
}

inline bool readPoolHeader(uintptr_t poolPtrRva, PoolHeader& out) {
    out = {};
    uintptr_t base = mainModule().base;
    if (!base) return false;
    uintptr_t poolPtr = 0;
    if (!safeRead<uintptr_t>(base + poolPtrRva, poolPtr)) return false;
    if (poolPtr < 0x10000ULL || poolPtr > 0x7FFFFFFEFFFFULL || (poolPtr & 3ULL) != 0) return false;

    if (!safeRead<uintptr_t>(poolPtr + 0x00, out.storage))   return false;
    if (!safeRead<uint32_t>(poolPtr + 0x08,  out.itemSize))  return false;
    if (!safeRead<uint32_t>(poolPtr + 0x0C,  out.capacity))  return false;
    if (!safeRead<uint32_t>(poolPtr + 0x10,  out.liveCount)) return false;
    if (!safeRead<uintptr_t>(poolPtr + 0x28, out.flags))     return false;
    if (!safeRead<uint32_t>(poolPtr + 0x30,  out.tag))       return false;

    if (out.storage < 0x10000ULL || out.storage > 0x7FFFFFFEFFFFULL) return false;
    if (out.flags   < 0x10000ULL || out.flags   > 0x7FFFFFFEFFFFULL) return false;
    if (out.itemSize == 0 || out.itemSize > 0x20000u) return false;
    if (out.capacity == 0 || out.capacity > 0x40000u) return false;
    if (out.liveCount > out.capacity) return false;
    if (out.tag == 0) return false;
    return true;
}

inline void ensureInit() {
    auto& st = sites();
    if (st.checked) return;
    uintptr_t base = mainModule().base;
    if (!base) return;
    st.checked = true;

    auto findSite = [&](uintptr_t rva, const char* pat) -> uintptr_t {
        if (matchPatternAt(base + rva, pat)) return base + rva;
        return scanText(pat);
    };

    st.lockObj  = base + kRvaLockObj;
    st.lockFn   = findSite(kRvaLockFn, kPatLock);
    st.unlockFn = findSite(kRvaUnlockFn, kPatUnlock);
    st.guidFn   = findSite(kRvaGuidBuilder, kPatGuidBuilder);
    st.ok       = (st.lockFn != 0 && st.unlockFn != 0 && st.guidFn != 0);

    if (!st.logged) {
        st.logged = true;
        PoolHeader pA{}, pB{}, vH{}, oH{};
        bool okA = readPoolHeader(kRvaPedPoolA, pA);
        bool okB = readPoolHeader(kRvaPedPoolB, pB);
        bool okV = readPoolHeader(kRvaVehPool,  vH);
        bool okO = readPoolHeader(kRvaObjPool,  oH);
        char buf[224]{};
        std::snprintf(buf, sizeof(buf),
            "[ShadesMenu] DirectPools: ok=%d guidFn=0x%llX | PedA=%u/%u PedB=%u/%u Veh=%u/%u Obj=%u/%u",
            st.ok ? 1 : 0,
            static_cast<unsigned long long>(st.guidFn ? (st.guidFn - base) : 0),
            okA ? pA.liveCount : 0u, okA ? pA.capacity : 0u,
            okB ? pB.liveCount : 0u, okB ? pB.capacity : 0u,
            okV ? vH.liveCount : 0u, okV ? vH.capacity : 0u,
            okO ? oH.liveCount : 0u, okO ? oH.capacity : 0u);
        shviLog(buf);
    }
}

// Pure SEH worker (no C++ objects with destructors) so any transient pool race is safely caught.
inline int walkPoolLockedSeh(const PoolHeader& ph, uint8_t wantType,
                             uintptr_t lockObj, uintptr_t lockFn, uintptr_t unlockFn, uintptr_t guidFn,
                             ShviGuid* out, int curCount, int cap) {
    using LockFn = void(*)(void*);
    using GuidFn = void(*)(void*, ShviGuid*, uint32_t);
    int written = curCount;
    volatile bool locked = false;
    __try {
        reinterpret_cast<LockFn>(lockFn)(reinterpret_cast<void*>(lockObj));
        locked = true;

        const uint32_t* flags = reinterpret_cast<const uint32_t*>(ph.flags);
        const uint8_t*  base  = reinterpret_cast<const uint8_t*>(ph.storage);
        const uint32_t  tag   = ph.tag;
        const uint32_t  capSlots = ph.capacity;
        const uint32_t  maxLive  = ph.liveCount;
        const uint64_t  stride   = static_cast<uint64_t>(ph.itemSize);

        uint32_t seenLive = 0;
        for (uint32_t i = 0; i < capSlots && written < cap && seenLive < maxLive; ++i) {
            if ((flags[i] & tag) != tag) continue;
            ++seenLive;

            const uint8_t* entPtr = base + static_cast<uint64_t>(i) * stride;
            if (wantType != 0) {
                uint32_t w9c = *reinterpret_cast<const uint32_t*>(entPtr + 0x9C);
                uint32_t eType = (w9c >> 17) & 0x1Fu;
                if (eType != wantType) continue;
            }

            ShviGuid g{ 0, 0 };
            reinterpret_cast<GuidFn>(guidFn)(const_cast<uint8_t*>(entPtr), &g, 2u);
            if (g.lo == 0 && g.hi == 0) continue;

            // Deduplicate if merging multiple pools
            bool dup = false;
            for (int k = 0; k < written; ++k) {
                if (out[k].lo == g.lo && out[k].hi == g.hi) { dup = true; break; }
            }
            if (!dup) out[written++] = g;
        }

        reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
        locked = false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (locked) {
            __try {
                reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
    }
    return written;
}

inline int walkPoolPtrsSeh(const PoolHeader& ph, uint8_t wantType, uintptr_t* outPtrs, int curCount, int cap) {
    int written = curCount;
    __try {
        const uint32_t* flags = reinterpret_cast<const uint32_t*>(ph.flags);
        const uint8_t*  base  = reinterpret_cast<const uint8_t*>(ph.storage);
        const uint32_t  tag   = ph.tag;
        const uint32_t  capSlots = ph.capacity;
        const uint32_t  maxLive  = ph.liveCount;
        const uint64_t  stride   = static_cast<uint64_t>(ph.itemSize);

        uint32_t seenLive = 0;
        for (uint32_t i = 0; i < capSlots && written < cap && seenLive < maxLive; ++i) {
            if ((flags[i] & tag) != tag) continue;
            ++seenLive;
            const uint8_t* entPtr = base + static_cast<uint64_t>(i) * stride;
            if (wantType != 0) {
                uint32_t w9c = *reinterpret_cast<const uint32_t*>(entPtr + 0x9C);
                uint32_t eType = (w9c >> 17) & 0x1Fu;
                if (eType != wantType) continue;
            }
            uintptr_t p = reinterpret_cast<uintptr_t>(entPtr);
            bool dup = false;
            for (int k = 0; k < written; ++k) {
                if (outPtrs[k] == p) { dup = true; break; }
            }
            if (!dup) outPtrs[written++] = p;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return written;
}

inline bool buildGuidForPtrSeh(uintptr_t entPtr, uintptr_t lockObj, uintptr_t lockFn,
                               uintptr_t unlockFn, uintptr_t guidFn, ShviGuid& outGuid) {
    outGuid = { 0, 0 };
    if (entPtr < 0x10000ULL || entPtr > 0x7FFFFFFEFFFFULL || (entPtr & 3ULL) != 0) return false;
    using LockFn = void(*)(void*);
    using GuidFn = void(*)(void*, ShviGuid*, uint32_t);
    volatile bool locked = false;
    __try {
        reinterpret_cast<LockFn>(lockFn)(reinterpret_cast<void*>(lockObj));
        locked = true;
        reinterpret_cast<GuidFn>(guidFn)(reinterpret_cast<void*>(entPtr), &outGuid, 2u);
        reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
        locked = false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (locked) {
            __try {
                reinterpret_cast<LockFn>(unlockFn)(reinterpret_cast<void*>(lockObj));
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        outGuid = { 0, 0 };
    }
    return (outGuid.lo != 0 || outGuid.hi != 0);
}

} // namespace detail

inline bool isReady() {
    detail::ensureInit();
    return detail::sites().ok || (shviIsWorldPoolReady() != 0);
}

// Convert a raw entity pointer (CPed*, CVehicle*, CObject*) to a valid script ShviGuid.
inline bool buildEntityGuid(uintptr_t entPtr, ShviGuid& outGuid) {
    detail::ensureInit();
    const auto& st = detail::sites();
    if (!st.ok) return false;
    return detail::buildGuidForPtrSeh(entPtr, st.lockObj, st.lockFn, st.unlockFn, st.guidFn, outGuid);
}

// Raw CPed* pointer snapshot (used by CharSwap so it detects newly created peds even before GUID registration!).
inline int getAllPedPtrs(uintptr_t* outPtrs, int cap) {
    if (!outPtrs || cap <= 0) return 0;
    detail::ensureInit();
    int n = 0;
    detail::PoolHeader ph{};
    if (detail::readPoolHeader(detail::kRvaPedPoolA, ph) && ph.liveCount > 0) {
        n = detail::walkPoolPtrsSeh(ph, 3, outPtrs, n, cap);
    }
    if (detail::readPoolHeader(detail::kRvaPedPoolB, ph) && ph.liveCount > 0) {
        n = detail::walkPoolPtrsSeh(ph, 3, outPtrs, n, cap);
    }
    return n;
}

// Raw CVehicle* pointer snapshot (zero GUID allocations).
inline int getAllVehPtrs(uintptr_t* outPtrs, int cap) {
    if (!outPtrs || cap <= 0) return 0;
    detail::ensureInit();
    detail::PoolHeader ph{};
    if (detail::readPoolHeader(detail::kRvaVehPool, ph) && ph.liveCount > 0) {
        return detail::walkPoolPtrsSeh(ph, 2, outPtrs, 0, cap);
    }
    return 0;
}

inline int getAllPeds(ShviGuid* out, int cap) {
    if (!out || cap <= 0) return 0;
    detail::ensureInit();
    const auto& st = detail::sites();
    int n = 0;
    if (st.ok) {
        detail::PoolHeader ph{};
        if (detail::readPoolHeader(detail::kRvaPedPoolA, ph) && ph.liveCount > 0) {
            n = detail::walkPoolLockedSeh(ph, 3, st.lockObj, st.lockFn, st.unlockFn, st.guidFn, out, n, cap);
        }
        if (detail::readPoolHeader(detail::kRvaPedPoolB, ph) && ph.liveCount > 0) {
            n = detail::walkPoolLockedSeh(ph, 3, st.lockObj, st.lockFn, st.unlockFn, st.guidFn, out, n, cap);
        }
    }
    if (n == 0 && shviIsWorldPoolReady() != 0) {
        n = worldGetAllPeds(out, cap);
    }
    return n;
}

inline int getAllVehicles(ShviGuid* out, int cap) {
    if (!out || cap <= 0) return 0;
    detail::ensureInit();
    const auto& st = detail::sites();
    int n = 0;
    if (st.ok) {
        detail::PoolHeader ph{};
        if (detail::readPoolHeader(detail::kRvaVehPool, ph) && ph.liveCount > 0) {
            n = detail::walkPoolLockedSeh(ph, 2, st.lockObj, st.lockFn, st.unlockFn, st.guidFn, out, n, cap);
        }
    }
    if (n == 0 && shviIsWorldPoolReady() != 0) {
        n = worldGetAllVehicles(out, cap);
    }
    return n;
}

inline int getAllObjects(ShviGuid* out, int cap) {
    if (!out || cap <= 0) return 0;
    detail::ensureInit();
    const auto& st = detail::sites();
    int n = 0;
    if (st.ok) {
        detail::PoolHeader ph{};
        if (detail::readPoolHeader(detail::kRvaObjPool, ph) && ph.liveCount > 0) {
            n = detail::walkPoolLockedSeh(ph, 4, st.lockObj, st.lockFn, st.unlockFn, st.guidFn, out, n, cap);
        }
    }
    if (n == 0 && shviIsWorldPoolReady() != 0) {
        n = worldGetAllObjects(out, cap);
    }
    return n;
}

// Zero-GUID raw entity info read directly from GTA VI's entity pools (NEVER mints fwScriptGuid entries!).
struct RawEntityInfo {
    uintptr_t ptr = 0;
    uint64_t  modelHash64 = 0;
    float     x = 0.0f, y = 0.0f, z = 0.0f;
    float     dist = 0.0f;
    uint8_t   entType = 0; // 2=Veh, 3=Ped, 4=Obj
};

namespace detail {

// Verified from GET_ENTITY_COORDS (+0x3501D6 -> +0x4DC3790) & GET_ENTITY_MODEL (+0xC51659 -> +0x4E929D0):
//   ent + 0x70: float fx, fy, fz; int16_t sx, sy -> worldX = fx + sx * 32.0f, worldY = fy + sy * 32.0f, worldZ = fz
//   ent + 0x20: archPtr -> idx = (*(uint32_t*)(arch + 0x5C)) & 0x3FFFFF
//   base + 0x76D5CC0 (bitmap), base + 0x76D5C98 (table), base + 0x76D5CA0 (stride) -> *(uint64_t*)(mi + 0x60)
constexpr uintptr_t kRvaMiBitmapPtr = 0x76D5CC0;
constexpr uintptr_t kRvaMiTablePtr  = 0x76D5C98;
constexpr uintptr_t kRvaMiStride    = 0x76D5CA0;

inline int scanRawPoolNearSeh(const PoolHeader& ph, uint8_t wantType, uintptr_t modBase,
                              float ax, float ay, float az, float bx, float by, float bz,
                              float maxDistSq, RawEntityInfo* out, int curCount, int cap) {
    int written = curCount;
    __try {
        const uint8_t* miBitmap = *reinterpret_cast<const uint8_t* const*>(modBase + kRvaMiBitmapPtr);
        const uint8_t* miTable  = *reinterpret_cast<const uint8_t* const*>(modBase + kRvaMiTablePtr);
        const uint32_t miStride = *reinterpret_cast<const uint32_t*>(modBase + kRvaMiStride);
        const bool miOk = (reinterpret_cast<uintptr_t>(miBitmap) >= 0x10000ULL &&
                           reinterpret_cast<uintptr_t>(miTable)  >= 0x10000ULL &&
                           miStride >= 8u && miStride <= 0x100u);

        const uint32_t* flags    = reinterpret_cast<const uint32_t*>(ph.flags);
        const uint8_t*  base     = reinterpret_cast<const uint8_t*>(ph.storage);
        const uint32_t  tag      = ph.tag;
        const uint32_t  capSlots = ph.capacity;
        const uint32_t  maxLive  = ph.liveCount;
        const uint64_t  stride   = static_cast<uint64_t>(ph.itemSize);

        uint32_t seenLive = 0;
        for (uint32_t i = 0; i < capSlots && written < cap && seenLive < maxLive; ++i) {
            if ((flags[i] & tag) != tag) continue;
            ++seenLive;
            const uint8_t* entPtr = base + static_cast<uint64_t>(i) * stride;
            uint32_t w9c = *reinterpret_cast<const uint32_t*>(entPtr + 0x9C);
            uint32_t eType = (w9c >> 17) & 0x1Fu;
            if (wantType != 0 && eType != wantType) continue;

            float fx = *reinterpret_cast<const float*>(entPtr + 0x70);
            float fy = *reinterpret_cast<const float*>(entPtr + 0x74);
            float fz = *reinterpret_cast<const float*>(entPtr + 0x78);
            int16_t sx = *reinterpret_cast<const int16_t*>(entPtr + 0x7C);
            int16_t sy = *reinterpret_cast<const int16_t*>(entPtr + 0x7E);
            float wx = fx + static_cast<float>(sx) * 32.0f;
            float wy = fy + static_cast<float>(sy) * 32.0f;
            float wz = fz;
            if (!(wx > -20000.0f && wx < 20000.0f && wy > -20000.0f && wy < 20000.0f && wz > -2000.0f && wz < 5000.0f)) continue;

            float d1x = wx - ax, d1y = wy - ay, d1z = wz - az;
            float d1Sq = d1x * d1x + d1y * d1y + d1z * d1z;
            float d2x = wx - bx, d2y = wy - by, d2z = wz - bz;
            float d2Sq = d2x * d2x + d2y * d2y + d2z * d2z;
            float bestSq = (d1Sq < d2Sq) ? d1Sq : d2Sq;
            if (bestSq > maxDistSq) continue;

            uint64_t key64 = 0;
            if (miOk) {
                uintptr_t arch = *reinterpret_cast<const uintptr_t*>(entPtr + 0x20);
                if (arch >= 0x10000ULL && arch <= 0x7FFFFFFEFFFFULL) {
                    uint32_t idx = (*reinterpret_cast<const uint32_t*>(arch + 0x5C)) & 0x3FFFFFu;
                    if (idx < 0x3FFFFFu && ((miBitmap[idx >> 3] >> (idx & 7u)) & 1u) != 0u) {
                        uintptr_t miPtr = *reinterpret_cast<const uintptr_t*>(miTable + static_cast<uint64_t>(idx) * miStride);
                        if (miPtr >= 0x10000ULL && miPtr <= 0x7FFFFFFEFFFFULL) {
                            key64 = *reinterpret_cast<const uint64_t*>(miPtr + 0x60);
                        }
                    }
                }
            }
            if (key64 == 0ULL) continue;

            RawEntityInfo& r = out[written++];
            r.ptr = reinterpret_cast<uintptr_t>(entPtr);
            r.modelHash64 = key64;
            r.x = wx; r.y = wy; r.z = wz;
            r.dist = bestSq; // caller takes sqrt
            r.entType = static_cast<uint8_t>(eType);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return written;
}

// Model-filtered Zero-GUID raw pool scan (Peds, Vehicles, OR Objects):
// Filters on exact model hash BEFORE writing to `out`, NEVER mints fwScriptGuid entries,
// and walks ALL pool slots (PedA 600 + PedB 600, Veh 700, Obj 27,500) in <0.05ms!
inline int scanRawPoolByModelSeh(const PoolHeader& ph, uint8_t wantType, uintptr_t modBase,
                                 uint64_t wantKey64, uint32_t wantHash32,
                                 float cx, float cy, float cz, float maxDistSq,
                                 RawEntityInfo* out, int curCount, int cap) {
    int written = curCount;
    __try {
        const uint8_t* miBitmap = *reinterpret_cast<const uint8_t* const*>(modBase + kRvaMiBitmapPtr);
        const uint8_t* miTable  = *reinterpret_cast<const uint8_t* const*>(modBase + kRvaMiTablePtr);
        const uint32_t miStride = *reinterpret_cast<const uint32_t*>(modBase + kRvaMiStride);
        if (reinterpret_cast<uintptr_t>(miBitmap) < 0x10000ULL ||
            reinterpret_cast<uintptr_t>(miTable)  < 0x10000ULL ||
            miStride < 8u || miStride > 0x100u) {
            return written;
        }

        const uint32_t* flags    = reinterpret_cast<const uint32_t*>(ph.flags);
        const uint8_t*  base     = reinterpret_cast<const uint8_t*>(ph.storage);
        const uint32_t  tag      = ph.tag;
        const uint32_t  capSlots = ph.capacity;
        const uint32_t  maxLive  = ph.liveCount;
        const uint64_t  stride   = static_cast<uint64_t>(ph.itemSize);

        uint32_t seenLive = 0;
        for (uint32_t i = 0; i < capSlots && written < cap && seenLive < maxLive; ++i) {
            if ((flags[i] & tag) != tag) continue;
            ++seenLive;
            const uint8_t* entPtr = base + static_cast<uint64_t>(i) * stride;
            uint32_t w9c = *reinterpret_cast<const uint32_t*>(entPtr + 0x9C);
            uint32_t eType = (w9c >> 17) & 0x1Fu;
            if (wantType != 0 && eType != wantType) continue;

            uintptr_t arch = *reinterpret_cast<const uintptr_t*>(entPtr + 0x20);
            if (arch < 0x10000ULL || arch > 0x7FFFFFFEFFFFULL) continue;
            uint32_t idx = (*reinterpret_cast<const uint32_t*>(arch + 0x5C)) & 0x3FFFFFu;
            if (idx >= 0x3FFFFFu || ((miBitmap[idx >> 3] >> (idx & 7u)) & 1u) == 0u) continue;
            uintptr_t miPtr = *reinterpret_cast<const uintptr_t*>(miTable + static_cast<uint64_t>(idx) * miStride);
            if (miPtr < 0x10000ULL || miPtr > 0x7FFFFFFEFFFFULL) continue;
            uint64_t key64 = *reinterpret_cast<const uint64_t*>(miPtr + 0x60);
            if (key64 == 0ULL) continue;
            bool hit64 = (wantKey64 != 0ULL && key64 == wantKey64);
            bool hit32 = (wantHash32 != 0u && static_cast<uint32_t>(key64) == wantHash32);
            if (!hit64 && !hit32) continue;

            float fx = *reinterpret_cast<const float*>(entPtr + 0x70);
            float fy = *reinterpret_cast<const float*>(entPtr + 0x74);
            float fz = *reinterpret_cast<const float*>(entPtr + 0x78);
            int16_t sx = *reinterpret_cast<const int16_t*>(entPtr + 0x7C);
            int16_t sy = *reinterpret_cast<const int16_t*>(entPtr + 0x7E);
            float wx = fx + static_cast<float>(sx) * 32.0f;
            float wy = fy + static_cast<float>(sy) * 32.0f;
            float wz = fz;
            if (!(wx > -20000.0f && wx < 20000.0f && wy > -20000.0f && wy < 20000.0f && wz > -2000.0f && wz < 5000.0f)) continue;

            float dx = wx - cx, dy = wy - cy, dz = wz - cz;
            float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > maxDistSq) continue;

            uintptr_t p = reinterpret_cast<uintptr_t>(entPtr);
            bool dup = false;
            for (int k = 0; k < written; ++k) {
                if (out[k].ptr == p) { dup = true; break; }
            }
            if (dup) continue;

            RawEntityInfo& r = out[written++];
            r.ptr = p;
            r.modelHash64 = key64;
            r.x = wx; r.y = wy; r.z = wz;
            r.dist = d2;
            r.entType = static_cast<uint8_t>(eType);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return written;
}

} // namespace detail

// Scans ONLY entities in poolKind (0=Peds(A+B), 1=Vehicles, 2=Objects) matching (wantKey64 / wantHash32) within maxDist.
inline int scanRawEntitiesByModel(int poolKind, uint64_t wantKey64, uint32_t wantHash32,
                                  float cx, float cy, float cz, float maxDist,
                                  RawEntityInfo* out, int cap) {
    if (!out || cap <= 0 || (wantKey64 == 0ULL && wantHash32 == 0u)) return 0;
    uintptr_t modBase = mainModule().base;
    if (!modBase) return 0;
    detail::ensureInit();
    float maxSq = maxDist * maxDist;
    detail::PoolHeader ph{};
    int n = 0;
    if (poolKind == 0) {
        if (detail::readPoolHeader(detail::kRvaPedPoolA, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolByModelSeh(ph, 3, modBase, wantKey64, wantHash32, cx, cy, cz, maxSq, out, n, cap);
        if (detail::readPoolHeader(detail::kRvaPedPoolB, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolByModelSeh(ph, 3, modBase, wantKey64, wantHash32, cx, cy, cz, maxSq, out, n, cap);
    } else if (poolKind == 1) {
        if (detail::readPoolHeader(detail::kRvaVehPool, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolByModelSeh(ph, 2, modBase, wantKey64, wantHash32, cx, cy, cz, maxSq, out, n, cap);
    } else if (poolKind == 2) {
        if (detail::readPoolHeader(detail::kRvaObjPool, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolByModelSeh(ph, 4, modBase, wantKey64, wantHash32, cx, cy, cz, maxSq, out, n, cap);
    }
    return n;
}

inline int scanRawObjectsByModel(uint64_t wantKey64, uint32_t wantHash32,
                                 float cx, float cy, float cz, float maxDist,
                                 RawEntityInfo* out, int cap) {
    return scanRawEntitiesByModel(2, wantKey64, wantHash32, cx, cy, cz, maxDist, out, cap);
}

// Scans ALL entities in poolKind (0=Peds, 1=Vehicles, 2=Objects) within maxDist of either anchor A or B.
// Uses pure raw memory reads (ZERO fwScriptGuid allocations -> impossible to overflow GTA VI's script GUID pool!).
inline int scanRawEntitiesNear(int poolKind, float ax, float ay, float az, float bx, float by, float bz,
                               float maxDist, RawEntityInfo* out, int cap) {
    if (!out || cap <= 0) return 0;
    uintptr_t modBase = mainModule().base;
    if (!modBase) return 0;
    detail::ensureInit();
    float maxSq = maxDist * maxDist;
    detail::PoolHeader ph{};
    int n = 0;
    if (poolKind == 0) {
        if (detail::readPoolHeader(detail::kRvaPedPoolA, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolNearSeh(ph, 3, modBase, ax, ay, az, bx, by, bz, maxSq, out, n, cap);
        if (detail::readPoolHeader(detail::kRvaPedPoolB, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolNearSeh(ph, 3, modBase, ax, ay, az, bx, by, bz, maxSq, out, n, cap);
    } else if (poolKind == 1) {
        if (detail::readPoolHeader(detail::kRvaVehPool, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolNearSeh(ph, 2, modBase, ax, ay, az, bx, by, bz, maxSq, out, n, cap);
    } else if (poolKind == 2) {
        if (detail::readPoolHeader(detail::kRvaObjPool, ph) && ph.liveCount > 0)
            n = detail::scanRawPoolNearSeh(ph, 4, modBase, ax, ay, az, bx, by, bz, maxSq, out, n, cap);
    }
    return n;
}

// Live counts: kind 0 = Peds, 1 = Vehicles, 2 = Objects
inline int getLiveCount(int kind) {
    detail::ensureInit();
    detail::PoolHeader ph{};
    if (kind == 0) {
        int a = detail::readPoolHeader(detail::kRvaPedPoolA, ph) ? static_cast<int>(ph.liveCount) : 0;
        int b = detail::readPoolHeader(detail::kRvaPedPoolB, ph) ? static_cast<int>(ph.liveCount) : 0;
        int m = (a > b) ? a : b;
        return (m > 0) ? m : shviGetPoolLiveCount(3);
    }
    if (kind == 1) {
        if (detail::readPoolHeader(detail::kRvaVehPool, ph) && ph.liveCount > 0) return static_cast<int>(ph.liveCount);
        return shviGetPoolLiveCount(2);
    }
    if (kind == 2) {
        if (detail::readPoolHeader(detail::kRvaObjPool, ph) && ph.liveCount > 0) return static_cast<int>(ph.liveCount);
        return shviGetPoolLiveCount(4);
    }
    return 0;
}

} // namespace shades::engine::pools
