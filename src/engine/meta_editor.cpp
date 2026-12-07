#include "engine/meta_editor.h"
#include "engine/rage_engine.h"
#include "engine/sig_scan.h"
#include "engine/world_pools.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <excpt.h>
#include <unordered_map>
#include <unordered_set>

namespace shades::engine::meta {

namespace {

namespace rva {
    constexpr uintptr_t kGetVehPhysComp  = 0x04DB7A10; // void* (uint32_t entId)
    constexpr uintptr_t kSetVehGravity   = 0x011D9480; // void  (void* physComp, float gravity)
    constexpr uintptr_t kGetVehTransComp = 0x05056860; // void* (uint32_t entId)
    constexpr uintptr_t kGetPedWepMgr    = 0x051CADA0; // void* (uint32_t entId)
    constexpr uintptr_t kGetActiveWeapon = 0x052CE3C0; // void* (void* mgrPlus1410, int slot)
}

struct MetaInit {
    bool      checked = false;
    bool      ready   = false;
    uintptr_t base    = 0;
    size_t    size    = 0;
};

static MetaInit g_meta{};

struct PhysStockSnap {
    float gripMult    = 1.0f;
    float topSpeedMod = 1.0f;
};

struct TransStockSnap {
    float transSpeedMult = 1.0f;
};

struct HandlingStockSnap {
    float flatMaxVel = 40.0f;
};

static std::unordered_map<uintptr_t, PhysStockSnap>     g_physStock;
static std::unordered_map<uintptr_t, TransStockSnap>    g_transStock;
static std::unordered_map<uintptr_t, HandlingStockSnap> g_handlingStock;

inline bool validPtr(uintptr_t a) {
    return (a >= 0x10000ULL && a <= 0x7FFFFFFEFFFFULL && (a & 3ULL) == 0);
}

inline uintptr_t fnAddr(uintptr_t off) {
    if (!g_meta.ready || off == 0 || off + 16 >= g_meta.size) return 0;
    return g_meta.base + off;
}

static bool ensureInit() {
    if (g_meta.checked) return g_meta.ready;
    const auto& gm = mainModule();
    if (gm.base == 0 || gm.size == 0) return false;
    g_meta.checked = true;
    g_meta.base  = gm.base;
    g_meta.size  = gm.size;
    g_meta.ready = true;
    return true;
}

static bool isSaneFloat(float v, float lo, float hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}

// Pure C-ABI SEH helpers (no C++ destructors on stack)
static int sehReadVeh(uintptr_t fnPhys, uintptr_t fnTrans, uint32_t entId, VehLiveHandling* out) {
    __try {
        using FnComp = void*(__fastcall*)(uint32_t);
        void* phys = reinterpret_cast<FnComp>(fnPhys)(entId);
        void* trans = reinterpret_cast<FnComp>(fnTrans)(entId);
        if (!validPtr(reinterpret_cast<uintptr_t>(phys))) return 0;
        out->physComp = reinterpret_cast<uintptr_t>(phys);
        out->gripMult = *reinterpret_cast<float*>(out->physComp + 0x444);
        out->topSpeedMod = *reinterpret_cast<float*>(out->physComp + 0x460);
        if (validPtr(reinterpret_cast<uintptr_t>(trans))) {
            out->transComp = reinterpret_cast<uintptr_t>(trans);
            out->transSpeedMult = *reinterpret_cast<float*>(out->transComp + 0x8C);
            uintptr_t hd = *reinterpret_cast<uintptr_t*>(out->transComp + 0x18);
            if (validPtr(hd)) {
                out->handlingData = hd;
                out->flatMaxVel = *reinterpret_cast<float*>(hd + 0x9C);
            }
        }
        out->valid = true;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static int sehWriteVeh(uintptr_t physComp, uintptr_t transComp, uintptr_t handlingData,
                       uintptr_t fnSetGrav, float grip, float topMod, float transSpd,
                       float flatVel, bool writeFlatVel, float gravity) {
    __try {
        if (validPtr(physComp)) {
            *reinterpret_cast<float*>(physComp + 0x444) = grip;
            *reinterpret_cast<float*>(physComp + 0x460) = topMod;
            if (fnSetGrav) {
                using FnGrav = void(__fastcall*)(void*, float);
                reinterpret_cast<FnGrav>(fnSetGrav)(reinterpret_cast<void*>(physComp), gravity);
            }
        }
        if (validPtr(transComp)) {
            *reinterpret_cast<float*>(transComp + 0x8C) = transSpd;
        }
        if (writeFlatVel && validPtr(handlingData)) {
            *reinterpret_cast<float*>(handlingData + 0x9C) = flatVel;
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

static int sehReadWeapon(uintptr_t fnMgr, uintptr_t fnActive, uint32_t entId, WepLiveInfo* out) {
    __try {
        using FnMgr = void*(__fastcall*)(uint32_t);
        using FnAct = void*(__fastcall*)(void*, int);
        void* mgr = reinterpret_cast<FnMgr>(fnMgr)(entId);
        if (!validPtr(reinterpret_cast<uintptr_t>(mgr))) return 0;
        void* wep = reinterpret_cast<FnAct>(fnActive)(static_cast<uint8_t*>(mgr) + 0x1410, 0);
        if (!validPtr(reinterpret_cast<uintptr_t>(wep))) return 0;
        out->weaponPtr = reinterpret_cast<uintptr_t>(wep);
        uintptr_t info = *reinterpret_cast<uintptr_t*>(out->weaponPtr + 0x28);
        if (validPtr(info)) out->weaponInfoPtr = info;
        out->valid = true;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

} // namespace

bool isReady() {
    return ensureInit();
}

bool readVehLiveHandling(void* vehPtr, VehLiveHandling& out) {
    out = VehLiveHandling{};
    if (!ensureInit() || !vehPtr) return false;
    uint32_t entId = rage::getEntityId(vehPtr);
    if (!entId) return false;
    uintptr_t fnP = fnAddr(rva::kGetVehPhysComp);
    uintptr_t fnT = fnAddr(rva::kGetVehTransComp);
    if (!fnP || !fnT) return false;
    return sehReadVeh(fnP, fnT, entId, &out) != 0 && out.valid;
}

bool writeVehLiveHandling(void* vehPtr, float gripMult, float topSpeedMod,
                          float transSpeedMult, float flatMaxVelOverride, float gravity) {
    VehLiveHandling cur{};
    if (!readVehLiveHandling(vehPtr, cur)) return false;

    auto sanitize = [](float v, float lo, float hi, float def) {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
    };
    gripMult       = sanitize(gripMult, 0.05f, 10.0f, 1.0f);
    topSpeedMod    = sanitize(topSpeedMod, 0.05f, 10.0f, 1.0f);
    transSpeedMult = sanitize(transSpeedMult, 0.05f, 10.0f, 1.0f);
    gravity        = sanitize(gravity, -50.0f, 100.0f, 9.8f);
    if (!std::isfinite(flatMaxVelOverride)) flatMaxVelOverride = 0.0f;
    else if (flatMaxVelOverride > 1.0f) flatMaxVelOverride = std::clamp(flatMaxVelOverride, 5.0f, 300.0f);

    // Snapshot original stock bytes before the very first mutation
    if (cur.physComp && g_physStock.find(cur.physComp) == g_physStock.end()) {
        PhysStockSnap snap;
        snap.gripMult    = isSaneFloat(cur.gripMult, 0.05f, 10.0f) ? cur.gripMult : 1.0f;
        snap.topSpeedMod = isSaneFloat(cur.topSpeedMod, 0.05f, 10.0f) ? cur.topSpeedMod : 1.0f;
        g_physStock[cur.physComp] = snap;
    }
    if (cur.transComp && g_transStock.find(cur.transComp) == g_transStock.end()) {
        TransStockSnap snap;
        snap.transSpeedMult = isSaneFloat(cur.transSpeedMult, 0.05f, 10.0f) ? cur.transSpeedMult : 1.0f;
        g_transStock[cur.transComp] = snap;
    }
    if (cur.handlingData && flatMaxVelOverride > 1.0f && g_handlingStock.find(cur.handlingData) == g_handlingStock.end()) {
        HandlingStockSnap snap;
        snap.flatMaxVel = isSaneFloat(cur.flatMaxVel, 5.0f, 300.0f) ? cur.flatMaxVel : 40.0f;
        g_handlingStock[cur.handlingData] = snap;
    }

    bool writeFlat = (flatMaxVelOverride > 1.0f);
    if (!writeFlat && cur.handlingData) {
        auto it = g_handlingStock.find(cur.handlingData);
        if (it != g_handlingStock.end()) {
            flatMaxVelOverride = it->second.flatMaxVel;
            writeFlat = true;
        }
    }

    uintptr_t fnGrav = fnAddr(rva::kSetVehGravity);
    return sehWriteVeh(cur.physComp, cur.transComp, cur.handlingData, fnGrav,
                       gripMult, topSpeedMod, transSpeedMult,
                       flatMaxVelOverride, writeFlat, gravity) != 0;
}

bool resetVehHandlingToStock(void* vehPtr) {
    VehLiveHandling cur{};
    if (!readVehLiveHandling(vehPtr, cur)) return false;

    float grip = 1.0f, topMod = 1.0f, transSpd = 1.0f, flatVel = 0.0f;
    bool restoreFlat = false;

    auto ip = g_physStock.find(cur.physComp);
    if (ip != g_physStock.end()) {
        grip = ip->second.gripMult;
        topMod = ip->second.topSpeedMod;
        g_physStock.erase(ip);
    }
    auto it = g_transStock.find(cur.transComp);
    if (it != g_transStock.end()) {
        transSpd = it->second.transSpeedMult;
        g_transStock.erase(it);
    }
    auto ih = g_handlingStock.find(cur.handlingData);
    if (ih != g_handlingStock.end()) {
        flatVel = ih->second.flatMaxVel;
        restoreFlat = true;
        g_handlingStock.erase(ih);
    }

    uintptr_t fnGrav = fnAddr(rva::kSetVehGravity);
    return sehWriteVeh(cur.physComp, cur.transComp, cur.handlingData, fnGrav,
                       grip, topMod, transSpd, flatVel, restoreFlat, 9.8f) != 0;
}

bool readActiveWeaponInfo(void* pedPtr, WepLiveInfo& out) {
    out = WepLiveInfo{};
    if (!ensureInit() || !pedPtr) return false;
    uint32_t entId = rage::getEntityId(pedPtr);
    if (!entId) return false;
    uintptr_t fnM = fnAddr(rva::kGetPedWepMgr);
    uintptr_t fnA = fnAddr(rva::kGetActiveWeapon);
    if (!fnM || !fnA) return false;
    return sehReadWeapon(fnM, fnA, entId, &out) != 0 && out.valid;
}

void resetAllToStock() {
    // Only restore vehicles that are STILL LIVE in the vehicle pool (never write to freed/recycled slots!)
    std::unordered_set<uintptr_t> livePhys, liveTrans, liveHandling;
    uintptr_t vehPtrs[512]{};
    int nVeh = pools::getAllVehPtrs(vehPtrs, 512);
    for (int i = 0; i < nVeh; ++i) {
        VehLiveHandling cur{};
        if (readVehLiveHandling(reinterpret_cast<void*>(vehPtrs[i]), cur)) {
            if (cur.physComp)     livePhys.insert(cur.physComp);
            if (cur.transComp)    liveTrans.insert(cur.transComp);
            if (cur.handlingData) liveHandling.insert(cur.handlingData);
        }
    }
    if (void* curV = rage::getCurrentVehicle()) {
        VehLiveHandling cur{};
        if (readVehLiveHandling(curV, cur)) {
            if (cur.physComp)     livePhys.insert(cur.physComp);
            if (cur.transComp)    liveTrans.insert(cur.transComp);
            if (cur.handlingData) liveHandling.insert(cur.handlingData);
        }
    }

    uintptr_t fnGrav = fnAddr(rva::kSetVehGravity);
    for (const auto& kv : g_physStock) {
        if (livePhys.count(kv.first))
            sehWriteVeh(kv.first, 0, 0, fnGrav, kv.second.gripMult, kv.second.topSpeedMod, 1.0f, 0.0f, false, 9.8f);
    }
    for (const auto& kv : g_transStock) {
        if (liveTrans.count(kv.first))
            sehWriteVeh(0, kv.first, 0, 0, 1.0f, 1.0f, kv.second.transSpeedMult, 0.0f, false, 9.8f);
    }
    for (const auto& kv : g_handlingStock) {
        if (liveHandling.count(kv.first))
            sehWriteVeh(0, 0, kv.first, 0, 1.0f, 1.0f, 1.0f, kv.second.flatMaxVel, true, 9.8f);
    }
    g_physStock.clear();
    g_transStock.clear();
    g_handlingStock.clear();
}

} // namespace shades::engine::meta
