#include "engine/rage_engine.h"
#include "engine/sig_scan.h"
#include "engine/world_pools.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <excpt.h>

namespace shades::engine::rage {

namespace {

// Verified RVAs in darner-image-b99f876b74d4a77f.dll
namespace rva {
    // Globals
    constexpr uintptr_t kLocalPlayerPed          = 0x0AB56E38;
    constexpr uintptr_t kCurrentVehicle          = 0x0AB760C8;
    constexpr uintptr_t kCamFovDeg               = 0x0A02CF90;
    constexpr uintptr_t kWaterHeightOffset       = 0x0A91D744;
    constexpr uintptr_t kPedDensity1             = 0x06DD5894;
    constexpr uintptr_t kPedDensity2             = 0x06DD58A0;
    constexpr uintptr_t kPedDensity3             = 0x06DD58B8;
    constexpr uintptr_t kPedDensity4             = 0x06DD5880;
    constexpr uintptr_t kPedDensity5             = 0x06DD5888;
    constexpr uintptr_t kPedDensity6             = 0x06DD588C;
    constexpr uintptr_t kVehDensity1             = 0x06DC9B8C;
    constexpr uintptr_t kVehDensity2             = 0x06DC9B98;
    constexpr uintptr_t kThermalFxFlag           = 0x08528160;
    constexpr uintptr_t kNightVisionFxFlag       = 0x07659800;
    constexpr uintptr_t kRelTempMgr              = 0x0A94B7A8;
    constexpr uintptr_t kUiScriptEventMgr        = 0x074FC240;
    constexpr uintptr_t kIsGamePaused            = 0x07446278;
    constexpr uintptr_t kInvInvalidTxId          = 0x0AB3CD80;
    constexpr uintptr_t kInvAddItemReqVtable     = 0x0670ED20;
    constexpr uintptr_t kInvAddEquipReqVtable    = 0x0655D180;
    constexpr uintptr_t kScriptStoreModId        = 0x09DD7BD0;
    constexpr uintptr_t kScriptStoreEntries      = 0x09DD7C48;
    constexpr uintptr_t kScriptStoreBuckets      = 0x09DD7C58;
    constexpr uintptr_t kScriptStoreBucketCount  = 0x09DD7C60;
    constexpr uintptr_t kMiBitmapPtr             = 0x076D5CC0;
    constexpr uintptr_t kMiTablePtr              = 0x076D5C98;
    constexpr uintptr_t kMiStride                = 0x076D5CA0;

    // Functions
    constexpr uintptr_t kResolveEntityByGuid     = 0x004372D0;
    constexpr uintptr_t kFwEntitySetMatrix       = 0x0506E300;
    constexpr uintptr_t kGetDrawDataExt          = 0x050705D0; // fwDrawData+0x18, extId=0x11 (Tint shader ext)
    constexpr uintptr_t kGlobalTintPaletteMax    = 0x08F235DC; // Global max tint index read by 0x14374B3B5
    constexpr uintptr_t kGetModelIdFromHash64    = 0x000BF810;
    constexpr uintptr_t kIsModelLoadedById       = 0x005F30E0;
    constexpr uintptr_t kSetEntityDamageProof    = 0x0157B6C0;
    constexpr uintptr_t kPedReplenishSilent      = 0x02B83C90;
    constexpr uintptr_t kPedReplenishArmor       = 0x00C65570;
    constexpr uintptr_t kGetPedStaminaComp       = 0x050DBE50;
    constexpr uintptr_t kPedReplenishStamina     = 0x02DB1080;
    constexpr uintptr_t kPedRefillSpecialBar     = 0x00991D00;
    constexpr uintptr_t kPedCleanDamage          = 0x0586CE30;
    constexpr uintptr_t kSetMaxWantedLevel       = 0x0582F080;
    constexpr uintptr_t kSetWantedLevel          = 0x02367480;
    constexpr uintptr_t kSetPedRelGroupHash      = 0x04BE0310;
    constexpr uintptr_t kSetPedHeightCm          = 0x03E95DF0;
    constexpr uintptr_t kGetPedMetabolismComp    = 0x04E726B0;
    constexpr uintptr_t kPedSetScaleMetab        = 0x029688F0;
    constexpr uintptr_t kPedSetMetabolismFull    = 0x04BDFE50;
    constexpr uintptr_t kSetPedMovementStyle     = 0x04BE1420;
    constexpr uintptr_t kResetPedMovementStyle   = 0x04BEE720;
    constexpr uintptr_t kGetPedSpeechEntDirect   = 0x04DD30B0;
    constexpr uintptr_t kGetComponentByHash      = 0x052CD000;
    constexpr uintptr_t kPlayAnimalVocalization  = 0x04123500;

    // Direct Ped Spawning
    constexpr uintptr_t kPedParamsCtor           = 0x009AC2E0;
    constexpr uintptr_t kCreatePedDirect         = 0x03B6A750;
    constexpr uintptr_t kSetPedRandomVariation   = 0x0128AC60;
    constexpr uintptr_t kAddPedToWorld           = 0x00CB5900;

    // Inventory & Weapons
    constexpr uintptr_t kGetPedInventory         = 0x050AB0D0;
    constexpr uintptr_t kGetPedInvAlt            = 0x004DD470;
    constexpr uintptr_t kGetPedAmmoComp          = 0x04EDB7B0;
    constexpr uintptr_t kInvAddWeapon            = 0x02EE4C60;
    constexpr uintptr_t kInvAddWeaponAmmo        = 0x02EE4FF0;
    constexpr uintptr_t kInvAddItemDirectSlot    = 0x02EC47E0;
    constexpr uintptr_t kInvAddItemDirect        = 0x01BDFAB0;
    constexpr uintptr_t kInvAddEquipItem         = 0x02ED5D60;
    constexpr uintptr_t kInvGetCurrencyBalance   = 0x00B1EF00;
    constexpr uintptr_t kEquipPedWeapon          = 0x04AA2E50;
    constexpr uintptr_t kRemoveAllPedWeapons     = 0x04AA54E0;
    constexpr uintptr_t kSetPedInfAmmo           = 0x01DB4130;
    constexpr uintptr_t kSetPedInfClip           = 0x02EE5150;
    constexpr uintptr_t kWepRefillInstantNative  = 0x04AA6150;
    constexpr uintptr_t kWepSetSoot              = 0x04A98D90;
    constexpr uintptr_t kWepSetDirt              = 0x04AA2480;
    constexpr uintptr_t kWepSetRust              = 0x04A98E70;
    constexpr uintptr_t kWepSetNeverDegrade      = 0x04AA24F0;
    constexpr uintptr_t kGetPedHeldWeaponObj     = 0x04A98E00;
    constexpr uintptr_t kWepGetAttachComp        = 0x04F39FD0;
    constexpr uintptr_t kWepCompListAdd          = 0x02551070;
    constexpr uintptr_t kWepCompListRemove       = 0x02551150;
    constexpr uintptr_t kWepCompApply            = 0x03B16CB0;

    // MetaPed / Wardrobe / Tattoos / Morphs
    constexpr uintptr_t kGetMetapedType              = 0x02799490;
    constexpr uintptr_t kIsPedProtagMale             = 0x04B31A90;
    constexpr uintptr_t kIsPedProtagFemale           = 0x04B31AF0;
    constexpr uintptr_t kBuildMetapedOutfitHandle12b = 0x01A678A0;
    constexpr uintptr_t kBuildMetapedHandle12b       = 0x01A67930;
    constexpr uintptr_t kStreamApplyMetapedOutfit    = 0x02797AE0;
    constexpr uintptr_t kRemoveShopItemByCat     = 0x03E99E20;
    constexpr uintptr_t kSetPedMetapedExpr       = 0x027AB8D0;
    constexpr uintptr_t kApplyPedMetapedExprs    = 0x027AB9E0;

    // Stats / Relationship / Temperament
    constexpr uintptr_t kStatIdIsValid           = 0x012D0610;
    constexpr uintptr_t kStatIdIsSet             = 0x0332F740;
    constexpr uintptr_t kStatIdGetInt            = 0x00CA3610;
    constexpr uintptr_t kStatIdSetInt            = 0x0332F990;
    constexpr uintptr_t kStatIdSetFloat          = 0x0332F9D0;
    constexpr uintptr_t kStatIdSetBool           = 0x0332FA20;
    constexpr uintptr_t kGetRelationshipScore    = 0x05F18490;
    constexpr uintptr_t kGetRelationshipTier     = 0x05F184E0;
    constexpr uintptr_t kSetRelationshipScore    = 0x02851BD0;
    constexpr uintptr_t kSetRelationshipTier     = 0x02853590;
    constexpr uintptr_t kSetRelationshipFrosty   = 0x02851F70;
    constexpr uintptr_t kSetRelationshipFrozen   = 0x02852000;
    constexpr uintptr_t kGetTemperamentScore     = 0x04516290;
    constexpr uintptr_t kSetTemperamentScore     = 0x0450FB70;
    constexpr uintptr_t kSetTemperamentLock      = 0x0450FBE0;

    // World / Map / Water / Scripts / Missions
    constexpr uintptr_t kSetMinimapFowEnabled    = 0x044EDEB0;
    constexpr uintptr_t kResetMinimapFow         = 0x044F1420;
    constexpr uintptr_t kSetWaterHeightOffset    = 0x04AA1D90;
    constexpr uintptr_t kSetWaterSeaState        = 0x04AA5B40;
    constexpr uintptr_t kOverrideLodScale        = 0x03E57BB0;
    constexpr uintptr_t kStrRequestSet           = 0x04FEFC40;
    constexpr uintptr_t kStreamHasObjectLoaded   = 0x04DA2360;
    constexpr uintptr_t kReleaseScriptByHash     = 0x029E79D0;
    constexpr uintptr_t kStartScriptByHash       = 0x029DE990;
    constexpr uintptr_t kTerminateScriptThread   = 0x044815E0;
    constexpr uintptr_t kGetActiveMissionHash    = 0x0289E1E0;
    constexpr uintptr_t kDispatchUiScriptEvent   = 0x01B96760;

    // Vehicle Customs v2
    constexpr uintptr_t kVehicleRepairSilent     = 0x01D1B1C0;
    constexpr uintptr_t kGetVehSeatMgr           = 0x04EB3780;
    constexpr uintptr_t kVehClearExclDrivers     = 0x04119BC0;
    constexpr uintptr_t kVehSetDoorsLockedDirect = 0x04A9D2E0;
    constexpr uintptr_t kGetVehShaderEffect      = 0x04F56F90;
    constexpr uintptr_t kCommitVehColor          = 0x050B6BD0;
    constexpr uintptr_t kVehSetNeonChannels      = 0x04A9E430;
    constexpr uintptr_t kVehSetLiveryByte        = 0x04AA3BB0;
    constexpr uintptr_t kVehSetGripMult          = 0x04A9D6C0;
    constexpr uintptr_t kVehSetGravityEnabled    = 0x04A9D5B0;
    constexpr uintptr_t kGetVehFuelComp          = 0x050572A0;
    constexpr uintptr_t kVehRefillFuelTank       = 0x03D2E580;
    constexpr uintptr_t kVehSetAllFuelTanks      = 0x03D31940;
    constexpr uintptr_t kGetVehTrackerComp       = 0x04FC0920;
    constexpr uintptr_t kVehAddModItemNative     = 0x04ABE000;
    constexpr uintptr_t kVehRemoveModItemNative  = 0x04AA5360;
}

struct RageState {
    bool      checked = false;
    bool      ready   = false;
    uintptr_t base    = 0;
    size_t    size    = 0;
};

static RageState g_rage{};

inline bool isValidPtr(const void* p) {
    uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return (a >= 0x10000ULL && a <= 0x7FFFFFFEFFFFULL && (a & 3ULL) == 0);
}

inline uintptr_t fnAddr(uintptr_t off) {
    if (!g_rage.ready || off == 0 || off + 16 >= g_rage.size) return 0;
    return g_rage.base + off;
}

static bool ensureInit() {
    if (g_rage.checked) return g_rage.ready;
    g_rage.checked = true;
    const auto& mod = mainModule();
    if (!mod.base || mod.size < 0x0AC00000ULL) {
        shviLog("[ShadesMenu] DirectRAGE: main module too small or missing; direct layer disabled.");
        g_rage.ready = false;
        return false;
    }
    g_rage.base = mod.base;
    g_rage.size = mod.size;

    // Quick byte sanity check on 3 anchor functions to confirm exact binary build match
    bool ok1 = matchPatternAt(mod.base + rva::kSetEntityDamageProof, "48 85 C9");
    bool ok2 = matchPatternAt(mod.base + rva::kSetMinimapFowEnabled, "56");
    bool ok3 = matchPatternAt(mod.base + rva::kSetWaterHeightOffset, "C5 FA 11");
    // Even if prologue differs slightly on a patch, validate code range
    g_rage.ready = (ok1 || ok2 || ok3);
    char buf[192]{};
    std::snprintf(buf, sizeof(buf),
        "[ShadesMenu] DirectRAGE: ready=%d base=0x%llX size=0x%llX anchors=(%d,%d,%d)",
        g_rage.ready ? 1 : 0,
        static_cast<unsigned long long>(g_rage.base),
        static_cast<unsigned long long>(g_rage.size),
        ok1 ? 1 : 0, ok2 ? 1 : 0, ok3 ? 1 : 0);
    shviLog(buf);
    return g_rage.ready;
}

// Pure C-ABI SEH helper structures
struct StatId12 {
    uint32_t base;
    uint32_t perm;
    uint32_t prefix;
};

struct alignas(16) InvWeaponAddDesc {
    uint8_t bytes[0x90];
};

struct alignas(16) InvEmptyCb68 {
    uint8_t bytes[0x70];
};

struct alignas(16) InvAddItemReq {
    uintptr_t vtable;       // +0x00 (0x0670ED20)
    uint64_t  slotOrZero;   // +0x08 (MUST be 0 for 0x1BDFAB0!)
    uint32_t  reason;       // +0x10
    uint8_t   pad14[4];     // +0x14
    uint32_t  itemHash;     // +0x18
    uint32_t  quantity;     // +0x1C
    uint64_t  arr1Meta;     // +0x20 (cap/count=0)
    void*     arr1Ptr;      // +0x28
    uint64_t  arr2Meta;     // +0x30 (cap/count=0)
    void*     arr2Ptr;      // +0x38
};

// Verified from callers 0x1D3F216 & 0x2DC9391 of inv_add_equip_item (0x2ED5D60)
struct alignas(16) InvEquipBagReq {
    uintptr_t vtable;       // +0x00 (0x0655D180)
    uint64_t  zero08;       // +0x08 (0)
    uint32_t  reason;       // +0x10 (0xBC9403C8)
    uint8_t   pad14[4];     // +0x14 (0)
    uint32_t  itemHash;     // +0x18
    uint32_t  equipFlags;   // +0x1C (0x0001FFFF)
    uint64_t  arrMeta;      // +0x20 (0)
    void*     arrPtr;       // +0x28 (0)
};

// Verified from callers 0x4ABDB06 & 0x4AA4F51 of wep_comp_list_add/remove & wep_comp_apply
struct alignas(16) WepCompChangeList {
    uint32_t addCap;        // +0x000 = 0x28
    uint32_t addCount;      // +0x004 = 0
    uint8_t  addBuf[0x140]; // +0x008 .. +0x147
    uint32_t remCap;        // +0x148 = 0x28
    uint32_t remCount;      // +0x14C = 0
    uint8_t  remBuf[0x140]; // +0x150 .. +0x28F
};

struct ScriptHashEntry {
    uint32_t hash;
    int32_t  slotIdx;
    int32_t  nextIdx;
};

struct alignas(16) Mat34V {
    float r[4];
    float f[4];
    float u[4];
    float p[4];
};

// ============================================================================
// Pure SEH Workers (zero C++ destructors inside __try)
// ============================================================================

static bool sehCallVoidPtr(uintptr_t addr, void* a1) {
    if (!addr || !isValidPtr(a1)) return false;
    __try {
        reinterpret_cast<void(*)(void*)>(addr)(a1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallDamageProof(uintptr_t addr, void* ent, uint32_t bit, bool on) {
    if (!addr || !isValidPtr(ent)) return false;
    __try {
        reinterpret_cast<void(*)(void*, uint32_t, uint8_t)>(addr)(ent, bit, on ? 1u : 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallPedStamina(uintptr_t getComp, uintptr_t replenish, uint32_t entId) {
    if (!getComp || !replenish || !entId) return false;
    __try {
        void* comp = reinterpret_cast<void*(*)(uint32_t)>(getComp)(entId);
        if (!isValidPtr(comp)) return false;
        reinterpret_cast<void(*)(void*)>(replenish)(comp);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallU8(uintptr_t addr, uint8_t v) {
    if (!addr) return false;
    __try {
        reinterpret_cast<void(*)(uint8_t)>(addr)(v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallU32(uintptr_t addr, uint32_t v) {
    if (!addr) return false;
    __try {
        reinterpret_cast<void(*)(uint32_t)>(addr)(v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallPtrU32(uintptr_t addr, void* p, uint32_t v) {
    if (!addr || !isValidPtr(p)) return false;
    __try {
        reinterpret_cast<void(*)(void*, uint32_t)>(addr)(p, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallGuidU32(uintptr_t addr, ShviGuid g, uint32_t v) {
    if (!addr || (g.lo == 0 && g.hi == 0)) return false;
    __try {
        reinterpret_cast<void(*)(const ShviGuid*, uint32_t)>(addr)(&g, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallGuidFloat(uintptr_t addr, ShviGuid g, float v) {
    if (!addr || (g.lo == 0 && g.hi == 0)) return false;
    __try {
        reinterpret_cast<void(*)(const ShviGuid*, float)>(addr)(&g, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallGuidBool(uintptr_t addr, ShviGuid g, bool v) {
    if (!addr || (g.lo == 0 && g.hi == 0)) return false;
    __try {
        reinterpret_cast<void(*)(const ShviGuid*, uint8_t)>(addr)(&g, v ? 1u : 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallPtrFloat(uintptr_t addr, void* p, float v) {
    if (!addr || !isValidPtr(p)) return false;
    __try {
        reinterpret_cast<void(*)(void*, float)>(addr)(p, v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehCallFloat(uintptr_t addr, float v) {
    if (!addr) return false;
    __try {
        reinterpret_cast<void(*)(float)>(addr)(v);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void* sehResolveEntityByGuid(uintptr_t addr, ShviGuid g) {
    if (!addr || (g.lo == 0 && g.hi == 0)) return nullptr;
    __try {
        void* ent = reinterpret_cast<void*(*)(const ShviGuid*)>(addr)(&g);
        return isValidPtr(ent) ? ent : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static bool sehSetEntityMatrixScale(uintptr_t setMatFn, void* ent, float scaleXY, float scaleZ) {
    if (!setMatFn || !isValidPtr(ent)) return false;
    __try {
        alignas(16) uint8_t mat[64]{};
        std::memcpy(mat, reinterpret_cast<const uint8_t*>(ent) + 0x40, 64);
        // Verified from 0x142968980 / 0x142968AAC: fwEntity+0x5C stores (scaleXY - 1.0f), +0x6C stores (scaleZ - 1.0f)
        *reinterpret_cast<float*>(mat + 0x1C) = scaleXY - 1.0f;
        *reinterpret_cast<float*>(mat + 0x2C) = scaleZ  - 1.0f;
        reinterpret_cast<void(*)(void*, const void*, uint8_t, uint8_t, uint8_t)>(setMatFn)(ent, mat, 1u, 0u, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehGetEntityMatrixScale(void* ent, float* outXY, float* outZ) {
    if (!isValidPtr(ent) || !outXY || !outZ) return false;
    __try {
        float dXY = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(ent) + 0x5C);
        float dZ  = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(ent) + 0x6C);
        if (!std::isfinite(dXY) || !std::isfinite(dZ)) return false;
        *outXY = 1.0f + dXY;
        *outZ  = 1.0f + dZ;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehInspectEntityCaps(void* ent, uintptr_t getDrawExtFn, uintptr_t tintMaxAddr,
                                 uintptr_t getVehShaderFn, uintptr_t getMetabCompFn, EntityCaps* out) {
    if (!isValidPtr(ent) || !out) return false;
    *out = EntityCaps{};
    __try {
        const uint8_t* raw = reinterpret_cast<const uint8_t*>(ent);
        uint32_t w9c = *reinterpret_cast<const uint32_t*>(raw + 0x9C);
        uint8_t eType = static_cast<uint8_t>((w9c >> 17) & 0x1Fu);
        out->valid   = true;
        out->entType = eType;

        void* drawData = *reinterpret_cast<void* const*>(raw + 0x28);
        out->hasDrawData = isValidPtr(drawData);

        void* phInst = *reinterpret_cast<void* const*>(raw + 0x38);
        out->hasPhysics = isValidPtr(phInst);

        if (eType == 4u && out->hasDrawData && getDrawExtFn) {
            void* ext = reinterpret_cast<void*(*)(void*, uint32_t)>(getDrawExtFn)(
                reinterpret_cast<uint8_t*>(drawData) + 0x18, 0x11u);
            if (isValidPtr(ext)) {
                out->hasTintShader = true;
                uint32_t gMax = 32u;
                if (tintMaxAddr) {
                    uint32_t v = *reinterpret_cast<const uint32_t*>(tintMaxAddr);
                    if (v >= 2u && v <= 128u) gMax = v;
                }
                out->maxTintCount = static_cast<int>(gMax);
            } else {
                // CObject+0xB4 fallback tint palette works on objects with custom shader effects
                out->hasTintShader = true;
                out->maxTintCount = 16;
            }
        }
        if (eType == 2u && out->hasDrawData && getVehShaderFn) {
            // Verified from sehSetVehShaderRgb: kGetVehShaderEffect takes drawHandler (*(veh + 0x28)), NOT CVehicle*!
            void* se = reinterpret_cast<void*(*)(void*)>(getVehShaderFn)(drawData);
            out->hasVehShader = isValidPtr(se);
        }
        if (eType == 3u && getMetabCompFn && w9c != 0u) {
            void* mc = reinterpret_cast<void*(*)(uint32_t)>(getMetabCompFn)(w9c);
            out->hasMetabolism = isValidPtr(mc);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehSetMetabScale(uintptr_t getComp, uintptr_t setScale, uint32_t entId, float scale) {
    if (!getComp || !setScale || !entId) return false;
    __try {
        void* comp = reinterpret_cast<void*(*)(uint32_t)>(getComp)(entId);
        if (!isValidPtr(comp)) return false;
        reinterpret_cast<void(*)(void*, float)>(setScale)(comp, scale);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehSetWantedLevel(uintptr_t addr, void* ped, int lvl) {
    if (!addr || !isValidPtr(ped)) return false;
    __try {
        reinterpret_cast<void(*)(void*, int, int, int, uint8_t)>(addr)(ped, lvl, 0, 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehPlayAnimalVocal(uintptr_t getSpeech, uintptr_t getCompHash, uintptr_t playVocal,
                               uint32_t pedEntId, uint32_t vocalHash, uint32_t ctxHash) {
    if (!getSpeech || !getCompHash || !playVocal || !pedEntId) return false;
    __try {
        void* speechEnt = reinterpret_cast<void*(*)(uint32_t)>(getSpeech)(pedEntId);
        if (!isValidPtr(speechEnt)) return false;
        void* animalComp = reinterpret_cast<void*(*)(void*, uint32_t)>(getCompHash)(speechEnt, hashes::kAnimalSpeechComp);
        if (!isValidPtr(animalComp)) return false;
        reinterpret_cast<void(*)(void*, uint32_t, uint32_t)>(playVocal)(animalComp, vocalHash, ctxHash);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehProbeSpeechEnt(uintptr_t getSpeech, uint32_t pedEntId, uintptr_t modBase, size_t modSize, PedSpeechProbe* out) {
    if (!getSpeech || !pedEntId || !out) return false;
    __try {
        void* speechEnt = reinterpret_cast<void*(*)(uint32_t)>(getSpeech)(pedEntId);
        if (!isValidPtr(speechEnt)) return false;
        out->speechEntAddr = reinterpret_cast<uintptr_t>(speechEnt);
        uintptr_t vt = *reinterpret_cast<const uintptr_t*>(speechEnt);
        if (modBase && vt >= modBase && vt < modBase + modSize) {
            out->vtableRva = static_cast<uint32_t>(vt - modBase);
        }
        std::memcpy(out->dwords, speechEnt, sizeof(out->dwords));
        out->valid = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehGetModelId(uintptr_t addr, uint64_t hash64, uint32_t* outId) {
    if (!addr || !outId) return false;
    __try {
        uint32_t id = 0xFFFFFFFFu;
        void* mi = reinterpret_cast<void*(*)(uint64_t, uint32_t*, uint32_t)>(addr)(hash64, &id, 0u);
        if (mi != nullptr && id != 0xFFFFFFFFu && (id & 0x3FFFFFu) != 0x3FFFFFu) {
            *outId = id;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehIsModelLoaded(uintptr_t addr, uint32_t modelId) {
    if (!addr) return false;
    __try {
        return reinterpret_cast<uint8_t(*)(uint32_t)>(addr)(modelId) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void* sehCreateAndAddPed(uintptr_t ctorFn, uintptr_t createFn, uintptr_t varFn, uintptr_t addFn,
                                uint32_t modelId, const Mat34V* mat) {
    if (!ctorFn || !createFn || !addFn || !mat) return nullptr;
    __try {
        alignas(16) uint8_t params[512]{};
        uint32_t mid = modelId;
        reinterpret_cast<void*(*)(void*, const uint32_t*, const Mat34V*)>(ctorFn)(params, &mid, mat);
        *reinterpret_cast<uint16_t*>(params + 0x00) = 1;
        *reinterpret_cast<uint32_t*>(params + 0x04) = 7;
        params[0x08] = 6;
        *reinterpret_cast<uint32_t*>(params + 0x60) = 0x01010100u;
        params[0x64] = 1;
        params[0x6D] = 1;
        params[0x73] = 1;
        void* ped = reinterpret_cast<void*(*)(void*)>(createFn)(params);
        if (!isValidPtr(ped)) {
            std::memset(params, 0, sizeof(params));
            reinterpret_cast<void*(*)(void*, const uint32_t*, const Mat34V*)>(ctorFn)(params, &mid, mat);
            *reinterpret_cast<uint16_t*>(params + 0x00) = 1;
            *reinterpret_cast<uint32_t*>(params + 0x04) = 7;
            params[0x08] = 0x22u;
            *reinterpret_cast<uint32_t*>(params + 0x60) = 0x01010100u;
            params[0x64] = 1;
            params[0x6D] = 1;
            params[0x73] = 1;
            ped = reinterpret_cast<void*(*)(void*)>(createFn)(params);
        }
        if (!isValidPtr(ped)) return nullptr;
        if (varFn) {
            reinterpret_cast<void(*)(void*, uint32_t, uint8_t)>(varFn)(ped, 0u, 0u);
        }
        reinterpret_cast<void(*)(void*, uint8_t, uint8_t, void*, void*, uint8_t)>(addFn)(ped, 1u, 1u, nullptr, nullptr, 0u);
        return ped;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

static uint32_t readInvalidTxId(uintptr_t invalidTxAddr) {
    uint32_t inv = 0xFFFFFFFFu;
    if (invalidTxAddr) safeRead<uint32_t>(invalidTxAddr, inv);
    return inv;
}

static bool sehInvGiveWeapon(uintptr_t getInvFn, uintptr_t addWepFn, uintptr_t addAmmoFn,
                             uintptr_t addSlotFn, uintptr_t equipFn, uintptr_t invalidTxAddr,
                             void* ped, uint32_t entId, uint32_t weaponHash, int ammoCount, bool equipNow) {
    if (!getInvFn || !addWepFn || !isValidPtr(ped) || !entId || !weaponHash) return false;
    uint32_t invalidTx = readInvalidTxId(invalidTxAddr);
    __try {
        void* invBase = reinterpret_cast<void*(*)(uint32_t)>(getInvFn)(entId);
        if (!isValidPtr(invBase)) return false;

        // Verified from darner-image callers 0x192D31D, 0x1FB84E7, 0x4AA084B:
        // inv_add_weapon (0x2EE4C60) & inv_add_weapon_ammo (0x2EE4FF0) take CWeaponInventory = invBase + 0x190!
        void* wepInv = reinterpret_cast<uint8_t*>(invBase) + 0x190;

        InvWeaponAddDesc desc{};
        *reinterpret_cast<uint32_t*>(desc.bytes + 0x60) = weaponHash;
        *reinterpret_cast<uint32_t*>(desc.bytes + 0x68) = hashes::kReasonAddWeapon;
        *reinterpret_cast<uint32_t*>(desc.bytes + 0x70) = hashes::kReasonAddWeapon;
        *reinterpret_cast<int32_t*>(desc.bytes + 0x74)  = ammoCount;
        desc.bytes[0x80] = 1u;
        desc.bytes[0x81] = 0u;

        InvEmptyCb68 cb{};
        uint32_t txId = invalidTx;
        reinterpret_cast<void(*)(void*, uint32_t*, void*, void*)>(addWepFn)(wepInv, &txId, &desc, &cb);
        bool ok = (txId != invalidTx && txId != 0u);

        // Fallback for melee / thrown / tool items in the 142-weapon catalog that live in general inventory slots
        if (!ok && addSlotFn) {
            uint8_t flag = 0u;
            uint32_t slotTx = invalidTx;
            reinterpret_cast<void(*)(void*, uint32_t*, uint32_t, int64_t, uint32_t, uint8_t*)>(addSlotFn)(
                invBase, &slotTx, weaponHash, 1LL, hashes::kReasonAddWeapon, &flag);
            ok = (slotTx != invalidTx && slotTx != 0u);
        }

        if (addAmmoFn && ammoCount > 0) {
            uint32_t ammoTx = invalidTx;
            reinterpret_cast<void(*)(void*, uint32_t*, uint32_t, int64_t, uint32_t)>(addAmmoFn)(
                wepInv, &ammoTx, weaponHash, static_cast<int64_t>(ammoCount), hashes::kReasonAddWeapon);
        }
        if (equipNow && equipFn) {
            reinterpret_cast<void(*)(void*, uint32_t, uint8_t, uint32_t, uint8_t)>(equipFn)(
                ped, weaponHash, 1u, 0u, 0u);
        }
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehInvAddAmmo(uintptr_t getInvFn, uintptr_t addAmmoFn, uintptr_t invalidTxAddr,
                          uint32_t entId, uint32_t weaponHash, int ammoCount) {
    if (!getInvFn || !addAmmoFn || !entId || !weaponHash) return false;
    uint32_t invalidTx = readInvalidTxId(invalidTxAddr);
    __try {
        void* invBase = reinterpret_cast<void*(*)(uint32_t)>(getInvFn)(entId);
        if (!isValidPtr(invBase)) return false;
        void* wepInv = reinterpret_cast<uint8_t*>(invBase) + 0x190;
        uint32_t txId = invalidTx;
        reinterpret_cast<void(*)(void*, uint32_t*, uint32_t, int64_t, uint32_t)>(addAmmoFn)(
            wepInv, &txId, weaponHash, static_cast<int64_t>(ammoCount), hashes::kReasonAddWeapon);
        return (txId != invalidTx && txId != 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehInvEquipWeapon(uintptr_t equipFn, void* ped, uint32_t weaponHash, bool forceInHand) {
    if (!equipFn || !isValidPtr(ped) || !weaponHash) return false;
    __try {
        reinterpret_cast<void(*)(void*, uint32_t, uint8_t, uint32_t, uint8_t)>(equipFn)(
            ped, weaponHash, forceInHand ? 1u : 0u, 0u, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehInvAddItem(uintptr_t getInvAltFn, uintptr_t addSlotFn, uintptr_t addItemDirectFn,
                          uintptr_t reqVtable, uintptr_t invalidTxAddr,
                          uint32_t entId, uint32_t itemHash, uint32_t qty, uint32_t reason) {
    if (!getInvAltFn || (!addSlotFn && !addItemDirectFn) || !entId || !itemHash || qty == 0) return false;
    uint32_t invalidTx = readInvalidTxId(invalidTxAddr);
    __try {
        void* invAlt = reinterpret_cast<void*(*)(uint32_t)>(getInvAltFn)(entId);
        if (!isValidPtr(invAlt)) return false;

        // Primary path: inv_add_item_direct_slot (0x2EC47E0) — auto-resolves valid slot(s) via 0x8F8C70 & commits batch TX!
        if (addSlotFn) {
            uint8_t flag = 0u;
            uint32_t txId = invalidTx;
            reinterpret_cast<void(*)(void*, uint32_t*, uint32_t, int64_t, uint32_t, uint8_t*)>(addSlotFn)(
                invAlt, &txId, itemHash, static_cast<int64_t>(qty), reason, &flag);
            if (txId != invalidTx && txId != 0u) return true;
        }

        // Fallback path: inv_add_item_direct (0x1BDFAB0) with slotOrZero=0 & commit flag 0x02 (verified in 0x1BDFA40)!
        if (addItemDirectFn && reqVtable) {
            InvAddItemReq req{};
            req.vtable     = reqVtable;
            req.slotOrZero = 0ULL;
            req.reason     = reason;
            req.itemHash   = itemHash;
            req.quantity   = qty;
            uint32_t txId = invalidTx;
            reinterpret_cast<void(*)(void*, uint32_t*, const InvAddItemReq*, uint8_t)>(addItemDirectFn)(
                invAlt, &txId, &req, 0x02u);
            if (txId != invalidTx && txId != 0u) return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehInvEquipBag(uintptr_t getInvAltFn, uintptr_t addEquipFn, uintptr_t equipVtable,
                           uintptr_t invalidTxAddr, uint32_t entId, uint32_t bagItemHash) {
    if (!getInvAltFn || !addEquipFn || !equipVtable || !entId || !bagItemHash) return false;
    uint32_t invalidTx = readInvalidTxId(invalidTxAddr);
    __try {
        void* invAlt = reinterpret_cast<void*(*)(uint32_t)>(getInvAltFn)(entId);
        if (!isValidPtr(invAlt)) return false;
        // Exact ABI verified from callers 0x1D3F294 & 0x2DC9410:
        // vtable=0x0655D180, +0x08=0, +0x10=0xBC9403C8, +0x18=bagItemHash, +0x1C=0x1FFFF, arg4=0
        InvEquipBagReq req{};
        req.vtable     = equipVtable;
        req.zero08     = 0ULL;
        req.reason     = hashes::kReasonAddItem;
        req.itemHash   = bagItemHash;
        req.equipFlags = 0x0001FFFFu;
        uint32_t txId = invalidTx;
        reinterpret_cast<void(*)(void*, uint32_t*, const InvEquipBagReq*, uint8_t)>(addEquipFn)(
            invAlt, &txId, &req, 0u);
        return (txId != invalidTx && txId != 0u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static int64_t sehInvGetCurrency(uintptr_t getInvAltFn, uintptr_t getBalFn, uint32_t entId, uint32_t slotHash) {
    if (!getInvAltFn || !getBalFn || !entId) return -1;
    __try {
        void* invAlt = reinterpret_cast<void*(*)(uint32_t)>(getInvAltFn)(entId);
        if (!isValidPtr(invAlt)) return -1;
        return reinterpret_cast<int64_t(*)(void*, uint32_t, uint32_t)>(getBalFn)(
            invAlt, hashes::kCurrencyCash, slotHash);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

static bool sehWepFlagOnInvMgr(uintptr_t getInvFn, uintptr_t flagFn, uintptr_t getAmmoCompFn,
                               uint32_t entId, bool enabled, bool syncAmmoCompClipBit) {
    if (!getInvFn || !flagFn || !entId) return false;
    __try {
        void* invBase = reinterpret_cast<void*(*)(uint32_t)>(getInvFn)(entId);
        if (!isValidPtr(invBase)) return false;
        // Verified from callers 0x1FB84E7 & 0x4AA084B: set_ped_inf_ammo & set_ped_inf_clip take CWeaponInventory = invBase + 0x190!
        void* wepInv = reinterpret_cast<uint8_t*>(invBase) + 0x190;
        reinterpret_cast<void(*)(void*, uint8_t)>(flagFn)(wepInv, enabled ? 1u : 0u);
        if (syncAmmoCompClipBit && getAmmoCompFn) {
            void* ammoComp = reinterpret_cast<void*(*)(uint32_t)>(getAmmoCompFn)(entId);
            if (isValidPtr(ammoComp)) {
                uint32_t* flagsPtr = reinterpret_cast<uint32_t*>(reinterpret_cast<uint8_t*>(ammoComp) + 0x15D4);
                uint32_t v = *flagsPtr;
                if (enabled) v |= 0x800u;
                else         v &= ~0x800u;
                *flagsPtr = v;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehWepAttachment(uintptr_t getHeldObjFn, uintptr_t getAttachFn, uintptr_t listOpFn, uintptr_t applyFn,
                             ShviGuid pedGuid, uint32_t compHash) {
    if (!getHeldObjFn || !getAttachFn || !listOpFn || !applyFn || !compHash) return false;
    __try {
        void* wepObj = reinterpret_cast<void*(*)(const ShviGuid*)>(getHeldObjFn)(&pedGuid);
        if (!isValidPtr(wepObj)) return false;
        uint32_t wepEntId = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(wepObj) + 0x9C);
        void* attachComp = reinterpret_cast<void*(*)(uint32_t)>(getAttachFn)(wepEntId);
        if (!isValidPtr(attachComp)) return false;

        // Verified from callers 0x4ABDB06 (add) & 0x4AA4F51 (remove):
        // Build stack WepCompChangeList with addCap=0x28 (+0x00) and remCap=0x28 (+0x148),
        // push compHash via listOpFn(&list, compHash), then call wep_comp_apply(attachComp, &list)!
        WepCompChangeList list{};
        list.addCap = 0x28u;
        list.remCap = 0x28u;
        reinterpret_cast<void(*)(void*, uint32_t)>(listOpFn)(&list, compHash);
        reinterpret_cast<void(*)(void*, void*)>(applyFn)(attachComp, &list);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehIsPedProtag(uintptr_t fn, void* ped) {
    if (!fn || !isValidPtr(ped)) return false;
    __try {
        return reinterpret_cast<uint8_t(*)(void*)>(fn)(ped) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static uint32_t sehGetMetapedType(uintptr_t fn, uint64_t hash64) {
    if (!fn || !hash64) return 0u;
    __try {
        return reinterpret_cast<uint32_t(*)(uint64_t)>(fn)(hash64);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

static bool sehStreamAndApplyMetaped(uintptr_t buildItemFn, uintptr_t buildOutfitFn, uintptr_t streamApplyFn,
                                     void* ped, uint32_t itemHash, uint32_t mpType, uint32_t varHash, bool keepBase) {
    if (!streamApplyFn || (!buildItemFn && !buildOutfitFn) || !isValidPtr(ped) || !itemHash) return false;
    __try {
        alignas(16) uint8_t handle12[16]{};
        // Verified against darner-image callers (0x24b129e outfits, 0x2b8f034 & 0x384ff5e items/tattoos):
        // - 0x1A678A0 handles both outfits (type 0) and default-variation items (type 1)
        // - 0x1A67930 handles individual items & tattoos with optional variation hash
        // Both zero handle12[0..7] via 0x1451e8820 if the hash is invalid for this ped's mpType.
        if (!keepBase && varHash == 0u && buildOutfitFn) {
            reinterpret_cast<void(*)(uint8_t*, uint32_t, uint32_t)>(buildOutfitFn)(handle12, itemHash, mpType);
            if (*reinterpret_cast<const uint32_t*>(handle12) == 0u && buildItemFn) {
                std::memset(handle12, 0, sizeof(handle12));
                reinterpret_cast<void(*)(uint8_t*, uint32_t, uint32_t, uint32_t)>(buildItemFn)(
                    handle12, itemHash, mpType, varHash);
            }
        } else {
            if (buildItemFn) {
                reinterpret_cast<void(*)(uint8_t*, uint32_t, uint32_t, uint32_t)>(buildItemFn)(
                    handle12, itemHash, mpType, varHash);
            }
            if (*reinterpret_cast<const uint32_t*>(handle12) == 0u && buildOutfitFn) {
                std::memset(handle12, 0, sizeof(handle12));
                reinterpret_cast<void(*)(uint8_t*, uint32_t, uint32_t)>(buildOutfitFn)(handle12, itemHash, mpType);
            }
        }

        // Caller 0x384ff6b check: never submit an invalidated handle (dword[0] == 0) to the streamer!
        if (*reinterpret_cast<const uint32_t*>(handle12) == 0u) return false;
        handle12[0x0A] = 0x0Fu; // Full LOD mask (matches Rockstar callers 0x384ff67 & 0x1A67A44)

        // CRITICAL ABI REQUIREMENT verified in 0x140b46b78 (inside global MetaPed streamer mutex 0x147895a98):
        //   vmovaps xmm1, xmmword ptr [arg6]
        // Arg 6 MUST be a non-null 16-byte aligned float[4] zero vector! Passing nullptr faults while
        // holding the global MetaPed critical section, deadlocking/crashing the game on SEH unwind.
        alignas(16) uint8_t outHandle12[16]{};
        alignas(16) float   zeroVec4[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        reinterpret_cast<void(*)(uint8_t*, void*, uint8_t, const uint8_t*, uint8_t, const float*)>(streamApplyFn)(
            outHandle12, ped, 1u, handle12, 2u, zeroVec4);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehSetPedBodyMorph(uintptr_t setExprFn, void* ped, uint32_t exprHash, float value) {
    if (!setExprFn || !isValidPtr(ped) || !exprHash) return false;
    __try {
        // RAGE namespace-qualified 64-bit expression key: (nsPrefix << 32) | exprHash
        uint64_t keyA = (static_cast<uint64_t>(hashes::kMetapedExprNsPrefix) << 32) | static_cast<uint64_t>(exprHash);
        reinterpret_cast<void(*)(void*, uint64_t, float)>(setExprFn)(ped, keyA, value);
        // Also try raw 32-bit key in case the ped table stores unprefixed keys (hash lookup is no-op on miss)
        uint64_t keyB = static_cast<uint64_t>(exprHash);
        reinterpret_cast<void(*)(void*, uint64_t, float)>(setExprFn)(ped, keyB, value);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStatIsValid(uintptr_t fn, const StatId12* id) {
    if (!fn || !id) return false;
    __try {
        return reinterpret_cast<uint8_t(*)(const StatId12*)>(fn)(id) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStatGetInt(uintptr_t isValidFn, uintptr_t getIntFn, const StatId12* id, int* outVal) {
    if (!isValidFn || !getIntFn || !id || !outVal) return false;
    __try {
        if (reinterpret_cast<uint8_t(*)(const StatId12*)>(isValidFn)(id) == 0) return false;
        *outVal = reinterpret_cast<int(*)(const StatId12*)>(getIntFn)(id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStatSetInt(uintptr_t isValidFn, uintptr_t setIntFn, const StatId12* id, int val) {
    if (!isValidFn || !setIntFn || !id) return false;
    __try {
        if (reinterpret_cast<uint8_t(*)(const StatId12*)>(isValidFn)(id) == 0) return false;
        reinterpret_cast<void(*)(const StatId12*, int, uint64_t)>(setIntFn)(id, val, 1ULL);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStatSetFloat(uintptr_t isValidFn, uintptr_t setFloatFn, const StatId12* id, float val) {
    if (!isValidFn || !setFloatFn || !id) return false;
    __try {
        if (reinterpret_cast<uint8_t(*)(const StatId12*)>(isValidFn)(id) == 0) return false;
        reinterpret_cast<void(*)(const StatId12*, float, uint64_t)>(setFloatFn)(id, val, 1ULL);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStatSetBool(uintptr_t isValidFn, uintptr_t setBoolFn, const StatId12* id, bool val) {
    if (!isValidFn || !setBoolFn || !id) return false;
    __try {
        if (reinterpret_cast<uint8_t(*)(const StatId12*)>(isValidFn)(id) == 0) return false;
        reinterpret_cast<void(*)(const StatId12*, uint8_t, uint64_t)>(setBoolFn)(id, val ? 1u : 0u, 1ULL);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehSetVehShaderRgb(uintptr_t getFxFn, uintptr_t commitFn, void* veh, size_t rgbOff,
                               uint8_t r, uint8_t g, uint8_t b) {
    if (!getFxFn || !commitFn || !isValidPtr(veh)) return false;
    __try {
        void* drawHandler = *reinterpret_cast<void* const*>(reinterpret_cast<const uint8_t*>(veh) + 0x28);
        if (!isValidPtr(drawHandler)) return false;
        void* fx = reinterpret_cast<void*(*)(void*)>(getFxFn)(drawHandler);
        if (!isValidPtr(fx)) return false;
        float* col = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(fx) + rgbOff);
        col[0] = static_cast<float>(r) / 255.0f;
        col[1] = static_cast<float>(g) / 255.0f;
        col[2] = static_cast<float>(b) / 255.0f;
        reinterpret_cast<void(*)(void*)>(commitFn)(fx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehSetVehNeonChannels(uintptr_t fn, ShviGuid g, bool l, bool r, bool f, bool b) {
    if (!fn || (g.lo == 0 && g.hi == 0)) return false;
    __try {
        reinterpret_cast<void(*)(const ShviGuid*, uint8_t, uint8_t, uint8_t, uint8_t)>(fn)(
            &g, l ? 1u : 0u, r ? 1u : 0u, f ? 1u : 0u, b ? 1u : 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehClearExclDrivers(uintptr_t getSeatFn, uintptr_t clearFn, uint32_t vehEntId) {
    if (!getSeatFn || !clearFn || !vehEntId) return false;
    __try {
        void* seatMgr = reinterpret_cast<void*(*)(uint32_t)>(getSeatFn)(vehEntId);
        if (!isValidPtr(seatMgr)) return false;
        reinterpret_cast<void(*)(void*)>(clearFn)(seatMgr);
        // Also clear block-entry flag at +0x41 & seat lock at +0xF4C
        uint8_t* sm = reinterpret_cast<uint8_t*>(seatMgr);
        sm[0x41] = 0;
        *reinterpret_cast<uint32_t*>(sm + 0xF4C) = 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehRefillVehFuel(uintptr_t getFuelFn, uintptr_t setAllFn, uintptr_t refillOneFn, uint32_t vehEntId) {
    if (!getFuelFn || !vehEntId) return false;
    __try {
        void* fuelComp = reinterpret_cast<void*(*)(uint32_t)>(getFuelFn)(vehEntId);
        if (!isValidPtr(fuelComp)) return false;
        // Read tank count/array if present, or call refill directly
        if (refillOneFn) {
            reinterpret_cast<void(*)(void*)>(refillOneFn)(fuelComp);
        }
        if (setAllFn) {
            uint8_t* fc = reinterpret_cast<uint8_t*>(fuelComp);
            uint32_t count = *reinterpret_cast<uint32_t*>(fc + 0x0C);
            void* arr      = *reinterpret_cast<void**>(fc + 0x10);
            if (count > 0 && count <= 8 && isValidPtr(arr)) {
                reinterpret_cast<void(*)(uint32_t, void*, float)>(setAllFn)(count, arr, 100.0f);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehDisableVehTracker(uintptr_t getTrackerFn, uint32_t vehEntId) {
    if (!getTrackerFn || !vehEntId) return false;
    __try {
        void* comp = reinterpret_cast<void*(*)(uint32_t)>(getTrackerFn)(vehEntId);
        if (!isValidPtr(comp)) return false;
        uint8_t* c = reinterpret_cast<uint8_t*>(comp);
        // Verified offsets from rvas.json: veh_tracker_timer_off=0x160, veh_tracker_flags_off=0x168
        *reinterpret_cast<float*>(c + 0x160)    = 0.0f;
        *reinterpret_cast<uint32_t*>(c + 0x168) = 0u;
        uint32_t arrCnt = *reinterpret_cast<uint32_t*>(c + 0x14);
        uint8_t* arrPtr = *reinterpret_cast<uint8_t**>(c + 0x18);
        if (arrCnt > 0 && arrCnt <= 16 && isValidPtr(arrPtr)) {
            for (uint32_t i = 0; i < arrCnt; ++i) {
                *reinterpret_cast<uint32_t*>(arrPtr + static_cast<size_t>(i) * 0x30 + 0x24) = 0u;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehLookupScriptStrObjIdx(uintptr_t base, uint32_t scriptHash, uint32_t* outStrObjIdx) {
    if (!base || !scriptHash || !outStrObjIdx) return false;
    __try {
        uint32_t numBuckets = *reinterpret_cast<const uint32_t*>(base + rva::kScriptStoreBucketCount);
        const int32_t* buckets = *reinterpret_cast<const int32_t* const*>(base + rva::kScriptStoreBuckets);
        const ScriptHashEntry* entries = *reinterpret_cast<const ScriptHashEntry* const*>(base + rva::kScriptStoreEntries);
        uint32_t modId = *reinterpret_cast<const uint32_t*>(base + rva::kScriptStoreModId);
        if (numBuckets == 0u || !isValidPtr(buckets) || !isValidPtr(entries)) return false;

        int32_t cur = buckets[scriptHash % numBuckets];
        int guard = 0;
        while (cur >= 0 && guard++ < 64) {
            if (entries[cur].hash == scriptHash) {
                int32_t rawIdx = entries[cur].slotIdx;
                if (rawIdx < 0) return false;
                uint32_t slot = static_cast<uint32_t>(rawIdx) & 0x3FFFFFu;
                if (slot == 0x3FFFFFu) return false;
                *outStrObjIdx = (slot + modId) & 0x0FFFFFFFu;
                return (*outStrObjIdx != 0x0FFFFFFFu);
            }
            cur = entries[cur].nextIdx;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStrRequestSet(uintptr_t fn, uint32_t* ioReqHandle, uint32_t strObjIdx, uint32_t flags) {
    if (!fn || !ioReqHandle) return false;
    __try {
        reinterpret_cast<void(*)(uint32_t*, uint32_t, uint32_t)>(fn)(ioReqHandle, strObjIdx, flags);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool sehStreamHasObjectLoaded(uintptr_t fn, uint32_t strObjIdx) {
    if (!fn || strObjIdx == 0x0FFFFFFFu) return false;
    __try {
        uint32_t idx = strObjIdx;
        return reinterpret_cast<uint8_t(*)(const uint32_t*)>(fn)(&idx) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static uint32_t sehStartScript(uintptr_t fn, uint32_t scriptHash) {
    if (!fn || !scriptHash) return 0u;
    __try {
        // Verified from caller 0x2F5A225: arg2 MUST be a non-null 32-byte zeroed launch-params struct!
        alignas(16) uint8_t launchParams[32]{};
        return reinterpret_cast<uint32_t(*)(uint32_t, const void*)>(fn)(scriptHash, launchParams);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

static uint32_t sehGetActiveMission(uintptr_t fn) {
    if (!fn) return 0u;
    __try {
        return reinterpret_cast<uint32_t(*)()>(fn)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

static bool sehDispatchUiEvent(uintptr_t mgrAddr, uintptr_t fn,
                               uint32_t channelHash, uint32_t eventTypeHash, uint32_t paramHash) {
    if (!mgrAddr || !fn) return false;
    __try {
        void* mgr = *reinterpret_cast<void* const*>(mgrAddr);
        if (!isValidPtr(mgr)) {
            // Manager may be embedded directly at mgrAddr
            mgr = reinterpret_cast<void*>(mgrAddr);
        }
        struct UiEventPayload {
            uint32_t eventType;
            uint32_t param0;
            uint32_t param1;
            uint32_t param2;
            uint64_t pad[4];
        };
        UiEventPayload ev{};
        ev.eventType = eventTypeHash;
        ev.param0    = paramHash;
        reinterpret_cast<void(*)(void*, uint32_t, const UiEventPayload*)>(fn)(mgr, channelHash, &ev);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

} // namespace

// ============================================================================
// Public API Implementations
// ============================================================================

bool isReady() {
    return ensureInit();
}

void* getLocalPlayerPed() {
    if (!ensureInit()) return nullptr;
    uintptr_t ptr = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kLocalPlayerPed, ptr)) return nullptr;
    return isValidPtr(reinterpret_cast<void*>(ptr)) ? reinterpret_cast<void*>(ptr) : nullptr;
}

void* getCurrentVehicle() {
    if (!ensureInit()) return nullptr;
    uintptr_t ptr = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kCurrentVehicle, ptr)) return nullptr;
    return isValidPtr(reinterpret_cast<void*>(ptr)) ? reinterpret_cast<void*>(ptr) : nullptr;
}

uint32_t getEntityId(void* ent) {
    if (!isValidPtr(ent)) return 0u;
    uint32_t id = 0u;
    safeRead<uint32_t>(reinterpret_cast<uintptr_t>(ent) + 0x9C, id);
    return id;
}

uint64_t getEntityModelHash64(void* ent) {
    if (!ensureInit() || !isValidPtr(ent)) return 0ULL;
    uintptr_t arch = 0;
    if (!safeRead<uintptr_t>(reinterpret_cast<uintptr_t>(ent) + 0x20, arch) || !isValidPtr(reinterpret_cast<void*>(arch)))
        return 0ULL;
    // Direct archetype hash read (verified in darner-image 0x24b1284: mov rcx, [arch + 0x60])
    uint64_t directHash = 0ULL;
    if (safeRead<uint64_t>(arch + 0x60, directHash) && directHash != 0ULL) {
        return directHash;
    }
    uint32_t rawIdx = 0;
    if (!safeRead<uint32_t>(arch + 0x5C, rawIdx)) return 0ULL;
    uint32_t idx = rawIdx & 0x3FFFFFu;
    if (idx >= 0x3FFFFFu) return 0ULL;

    uintptr_t bitmap = 0, table = 0;
    uint32_t stride = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kMiBitmapPtr, bitmap) ||
        !safeRead<uintptr_t>(g_rage.base + rva::kMiTablePtr, table) ||
        !safeRead<uint32_t>(g_rage.base + rva::kMiStride, stride))
        return 0ULL;
    if (!isValidPtr(reinterpret_cast<void*>(bitmap)) || !isValidPtr(reinterpret_cast<void*>(table)) || stride < 8u || stride > 0x100u)
        return 0ULL;

    uint8_t bmByte = 0;
    if (!safeRead<uint8_t>(bitmap + (idx >> 3), bmByte)) return 0ULL;
    if (((bmByte >> (idx & 7u)) & 1u) == 0u) return 0ULL;

    uintptr_t miPtr = 0;
    if (!safeRead<uintptr_t>(table + static_cast<uint64_t>(idx) * stride, miPtr) || !isValidPtr(reinterpret_cast<void*>(miPtr)))
        return 0ULL;

    uint64_t hash64 = 0ULL;
    safeRead<uint64_t>(miPtr + 0x60, hash64);
    return hash64;
}

bool isGamePaused() {
    if (!ensureInit()) return false;
    uint8_t paused = 0;
    safeRead<uint8_t>(g_rage.base + rva::kIsGamePaused, paused);
    return paused != 0;
}

// ---- Core Direct Ped ----

bool setEntityDamageProof(void* ent, uint32_t proofBit, bool enable) {
    if (!ensureInit()) return false;
    return sehCallDamageProof(fnAddr(rva::kSetEntityDamageProof), ent, proofBit, enable);
}

bool setEntityAllProofs(void* ent, bool enable) {
    if (!ensureInit() || !isValidPtr(ent)) return false;
    bool any = false;
    for (uint32_t bit = 0; bit <= 7; ++bit) {
        any |= setEntityDamageProof(ent, bit, enable);
    }
    return any;
}

bool pedReplenishSilent(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kPedReplenishSilent), ped);
}

bool pedReplenishArmor(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kPedReplenishArmor), ped);
}

bool pedReplenishStamina(void* ped) {
    if (!ensureInit()) return false;
    return sehCallPedStamina(fnAddr(rva::kGetPedStaminaComp), fnAddr(rva::kPedReplenishStamina), getEntityId(ped));
}

bool pedRefillSpecialBar(uint8_t protagSlot) {
    if (!ensureInit()) return false;
    return sehCallU8(fnAddr(rva::kPedRefillSpecialBar), protagSlot);
}

bool pedCleanDamage(void* ped) {
    if (!ensureInit()) return false;
    uint32_t id = getEntityId(ped);
    if (!id) return false;
    return sehCallU32(fnAddr(rva::kPedCleanDamage), id);
}

bool setMaxWantedLevel(int maxLevel) {
    if (!ensureInit()) return false;
    if (maxLevel < 0) maxLevel = 0;
    if (maxLevel > 6) maxLevel = 6;
    return sehCallU32(fnAddr(rva::kSetMaxWantedLevel), static_cast<uint32_t>(maxLevel));
}

bool setWantedLevel(void* ped, int level) {
    if (!ensureInit()) return false;
    if (level < 0) level = 0;
    if (level > 6) level = 6;
    if (level == 6) setMaxWantedLevel(6);
    return sehSetWantedLevel(fnAddr(rva::kSetWantedLevel), ped, level);
}

bool setPedRelGroupHash(void* ped, uint32_t relHash) {
    if (!ensureInit()) return false;
    return sehCallPtrU32(fnAddr(rva::kSetPedRelGroupHash), ped, relHash);
}

bool setPedHeightCm(ShviGuid pedGuid, uint32_t heightCm) {
    if (!ensureInit()) return false;
    return sehCallGuidU32(fnAddr(rva::kSetPedHeightCm), pedGuid, heightCm);
}

bool setPedMetabolismScale(void* ped, float scale) {
    if (!ensureInit()) return false;
    return sehSetMetabScale(fnAddr(rva::kGetPedMetabolismComp), fnAddr(rva::kPedSetScaleMetab), getEntityId(ped), scale);
}

void* resolveEntityPtr(ShviGuid guid) {
    if (!ensureInit()) return nullptr;
    return sehResolveEntityByGuid(fnAddr(rva::kResolveEntityByGuid), guid);
}

bool setEntityScaleNative(ShviGuid entGuid, float scaleXY, float scaleZ, bool isPed) {
    if (!ensureInit()) return false;
    if (!std::isfinite(scaleXY) || !std::isfinite(scaleZ)) return false;
    if (scaleXY < 0.15f) scaleXY = 0.15f;
    if (scaleXY > 5.00f) scaleXY = 5.00f;
    if (scaleZ  < 0.15f) scaleZ  = 0.15f;
    if (scaleZ  > 5.00f) scaleZ  = 5.00f;

    void* ent = resolveEntityPtr(entGuid);
    if (!isValidPtr(ent)) return false;

    bool ok = false;
    if (isPed && std::fabs(scaleXY - scaleZ) < 0.015f) {
        // Primary path for uniform NPCs/Animals: GTA VI's native Metabolism/Skeleton scale (updates skeleton + capsule + matrix!)
        ok = sehSetMetabScale(fnAddr(rva::kGetPedMetabolismComp), fnAddr(rva::kPedSetScaleMetab), getEntityId(ent), scaleXY);
    }
    // Always apply fwEntity::SetMatrix (0x0506E300) for Vehicles, Props, non-uniform Peds, or Animals without MetabolismComp!
    if (!ok || !isPed || std::fabs(scaleXY - scaleZ) >= 0.015f) {
        ok = sehSetEntityMatrixScale(fnAddr(rva::kFwEntitySetMatrix), ent, scaleXY, scaleZ) || ok;
    }
    return ok;
}

bool getEntityScaleNative(ShviGuid entGuid, float& outScaleXY, float& outScaleZ) {
    outScaleXY = 1.0f;
    outScaleZ  = 1.0f;
    if (!ensureInit()) return false;
    void* ent = resolveEntityPtr(entGuid);
    if (!isValidPtr(ent)) return false;
    return sehGetEntityMatrixScale(ent, &outScaleXY, &outScaleZ);
}

bool inspectEntityCapabilities(ShviGuid entGuid, EntityCaps& outCaps) {
    outCaps = EntityCaps{};
    if (!ensureInit()) return false;
    void* ent = resolveEntityPtr(entGuid);
    if (!isValidPtr(ent)) return false;
    return sehInspectEntityCaps(
        ent,
        fnAddr(rva::kGetDrawDataExt),
        g_rage.base + rva::kGlobalTintPaletteMax,
        fnAddr(rva::kGetVehShaderEffect),
        fnAddr(rva::kGetPedMetabolismComp),
        &outCaps);
}

bool setPedMetabolismFull(void* ped, float val) {
    if (!ensureInit()) return false;
    return sehCallPtrFloat(fnAddr(rva::kPedSetMetabolismFull), ped, val);
}

bool setPedMovementStyle(void* ped, uint32_t styleHash) {
    if (!ensureInit()) return false;
    return sehCallPtrU32(fnAddr(rva::kSetPedMovementStyle), ped, styleHash);
}

bool resetPedMovementStyle(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kResetPedMovementStyle), ped);
}

bool playAnimalVocalization(void* ped, uint32_t vocalHash, uint32_t ctxHash) {
    if (!ensureInit()) return false;
    return sehPlayAnimalVocal(
        fnAddr(rva::kGetPedSpeechEntDirect),
        fnAddr(rva::kGetComponentByHash),
        fnAddr(rva::kPlayAnimalVocalization),
        getEntityId(ped), vocalHash, ctxHash);
}

bool probePedSpeechEntity(void* ped, PedSpeechProbe& out) {
    out = PedSpeechProbe{};
    if (!ensureInit() || !ped) return false;
    return sehProbeSpeechEnt(
        fnAddr(rva::kGetPedSpeechEntDirect),
        getEntityId(ped),
        g_rage.base, g_rage.size, &out);
}

void formatPedSpeechProbe(const PedSpeechProbe& p, char* outBuf, size_t outCap) {
    if (!outBuf || outCap == 0) return;
    if (!p.valid) {
        std::snprintf(outBuf, outCap, "speechEnt=null");
        return;
    }
    int pos = std::snprintf(outBuf, outCap, "ent=0x%llX vt=+0x%X",
        static_cast<unsigned long long>(p.speechEntAddr), p.vtableRva);
    // Emit non-trivial 32-bit hash-like fields (skip vtable at 0x00..0x04 and obvious small ints/zeroes)
    int emitted = 0;
    for (int i = 2; i < 96 && emitted < 14 && pos > 0 && static_cast<size_t>(pos + 24) < outCap; ++i) {
        uint32_t v = p.dwords[i];
        if (v < 0x10000u || v == 0xFFFFFFFFu || v == 0x3F800000u || v == 0xBF800000u) continue;
        // Skip upper half of canonical user-mode 64-bit pointer (0x00000001..0x00007FFF) when paired with aligned low dword
        if ((i & 1) == 1 && v <= 0x00007FFFu) continue;
        int n = std::snprintf(outBuf + pos, outCap - static_cast<size_t>(pos), " +0x%X=0x%08X", i * 4, v);
        if (n <= 0) break;
        pos += n;
        ++emitted;
    }
}

// ---- Direct Ped Spawning ----

bool getModelIdFromHash64(uint64_t hash64, uint32_t& outModelId) {
    if (!ensureInit()) return false;
    return sehGetModelId(fnAddr(rva::kGetModelIdFromHash64), hash64, &outModelId);
}

bool isModelLoadedById(uint32_t modelId) {
    if (!ensureInit()) return false;
    return sehIsModelLoaded(fnAddr(rva::kIsModelLoadedById), modelId);
}

void* createAndAddPedDirect(uint64_t modelHash64, float x, float y, float z, float headingDeg, ShviGuid* outGuid) {
    if (!ensureInit()) return nullptr;
    uint32_t modelId = 0xFFFFFFFFu;
    if (!getModelIdFromHash64(modelHash64, modelId)) return nullptr;
    if (!isModelLoadedById(modelId)) return nullptr;

    float rad = headingDeg * 0.0174532925f;
    float c = std::cos(rad);
    float s = std::sin(rad);
    Mat34V mat{};
    mat.r[0] =  c; mat.r[1] = s; mat.r[2] = 0.0f; mat.r[3] = 0.0f;
    mat.f[0] = -s; mat.f[1] = c; mat.f[2] = 0.0f; mat.f[3] = 0.0f;
    mat.u[0] = 0.0f; mat.u[1] = 0.0f; mat.u[2] = 1.0f; mat.u[3] = 0.0f;
    mat.p[0] = x; mat.p[1] = y; mat.p[2] = z; mat.p[3] = 1.0f;

    void* ped = sehCreateAndAddPed(
        fnAddr(rva::kPedParamsCtor),
        fnAddr(rva::kCreatePedDirect),
        fnAddr(rva::kSetPedRandomVariation),
        fnAddr(rva::kAddPedToWorld),
        modelId, &mat);

    if (ped && outGuid) {
        pools::buildEntityGuid(reinterpret_cast<uintptr_t>(ped), *outGuid);
    }
    return ped;
}

// ---- Inventory, Weapons & Currency ----

bool invGiveWeapon(void* ped, uint32_t weaponHash, int ammoCount, bool equipNow) {
    if (!ensureInit()) return false;
    return sehInvGiveWeapon(
        fnAddr(rva::kGetPedInventory),
        fnAddr(rva::kInvAddWeapon),
        fnAddr(rva::kInvAddWeaponAmmo),
        fnAddr(rva::kInvAddItemDirectSlot),
        fnAddr(rva::kEquipPedWeapon),
        g_rage.base + rva::kInvInvalidTxId,
        ped, getEntityId(ped), weaponHash, ammoCount, equipNow);
}

bool invAddWeaponAmmo(void* ped, uint32_t weaponHash, int ammoCount) {
    if (!ensureInit()) return false;
    return sehInvAddAmmo(
        fnAddr(rva::kGetPedInventory),
        fnAddr(rva::kInvAddWeaponAmmo),
        g_rage.base + rva::kInvInvalidTxId,
        getEntityId(ped), weaponHash, ammoCount);
}

bool invEquipWeapon(void* ped, uint32_t weaponHash, bool forceInHand) {
    if (!ensureInit()) return false;
    return sehInvEquipWeapon(fnAddr(rva::kEquipPedWeapon), ped, weaponHash, forceInHand);
}

bool invRemoveAllWeapons(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kRemoveAllPedWeapons), ped);
}

bool invAddItem(void* ped, uint32_t itemHash, uint32_t qty, uint32_t slotHash, uint32_t reason) {
    (void)slotHash;
    if (!ensureInit()) return false;
    return sehInvAddItem(
        fnAddr(rva::kGetPedInvAlt),
        fnAddr(rva::kInvAddItemDirectSlot),
        fnAddr(rva::kInvAddItemDirect),
        g_rage.base + rva::kInvAddItemReqVtable,
        g_rage.base + rva::kInvInvalidTxId,
        getEntityId(ped), itemHash, qty, reason);
}

bool invEquipCarryBag(void* ped, uint32_t bagItemHash) {
    if (!ensureInit() || !isValidPtr(ped) || !bagItemHash) return false;
    // 1) Add carry bag item to inventory (if not already owned)
    bool added = invAddItem(ped, bagItemHash, 1u, 0u, hashes::kReasonAddItem);
    // 2) Equip via verified inv_add_equip_item (0x2ED5D60, vtable 0x0655D180, flags 0x1FFFF)
    bool equipped = sehInvEquipBag(
        fnAddr(rva::kGetPedInvAlt),
        fnAddr(rva::kInvAddEquipItem),
        g_rage.base + rva::kInvAddEquipReqVtable,
        g_rage.base + rva::kInvInvalidTxId,
        getEntityId(ped), bagItemHash);
    // 3) Also stream the matching 3D MetaPed visual mesh onto the ped so the bag is immediately visible in 3D!
    bool fem = isPedFemale(ped);
    uint32_t mpVis = 0u;
    if (bagItemHash == hashes::kBagBackpack) {
        mpVis = fem ? hashes::kMpBagBackpackF : hashes::kMpBagBackpackM;
    } else if (bagItemHash == hashes::kBagDuffel) {
        mpVis = fem ? hashes::kMpBagDuffelF0 : hashes::kMpBagDuffelM0;
    } else if (bagItemHash == hashes::kBagStash) {
        mpVis = fem ? hashes::kMpBagDuffelF1 : hashes::kMpBagDuffelM1;
    } else if (bagItemHash == hashes::kBagExplosives) {
        mpVis = fem ? hashes::kMpBagDuffelF2 : hashes::kMpBagDuffelM2;
    } else if (bagItemHash == hashes::kBagTote) {
        mpVis = fem ? hashes::kMpBagDuffelF3 : hashes::kMpBagDuffelM3;
    } else if (bagItemHash == hashes::kBagBriefcase || bagItemHash == hashes::kBagCooler || bagItemHash == hashes::kBagCrate) {
        mpVis = hashes::kMpBagLoot0;
    }
    bool vis = (mpVis != 0u) ? streamAndApplyMetapedItem(ped, mpVis, 0u, true) : false;
    return equipped || vis || added;
}

int64_t invGetCurrencyBalance(void* ped, uint32_t slotHash) {
    if (!ensureInit()) return -1;
    return sehInvGetCurrency(fnAddr(rva::kGetPedInvAlt), fnAddr(rva::kInvGetCurrencyBalance), getEntityId(ped), slotHash);
}

bool invAddCash(void* ped, uint32_t amount, uint32_t slotHash) {
    if (!ensureInit() || amount == 0) return false;
    return invAddItem(ped, hashes::kCurrencyCash, amount, slotHash, hashes::kReasonAddItem);
}

bool wepSetInfAmmo(void* ped, bool enabled) {
    if (!ensureInit()) return false;
    return sehWepFlagOnInvMgr(fnAddr(rva::kGetPedInventory), fnAddr(rva::kSetPedInfAmmo), 0, getEntityId(ped), enabled, false);
}

bool wepSetInfClip(void* ped, bool enabled) {
    if (!ensureInit()) return false;
    return sehWepFlagOnInvMgr(
        fnAddr(rva::kGetPedInventory),
        fnAddr(rva::kSetPedInfClip),
        fnAddr(rva::kGetPedAmmoComp),
        getEntityId(ped), enabled, true);
}

bool wepRefillClipInstant(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kWepRefillInstantNative), ped);
}

bool wepCleanWear(ShviGuid pedGuid) {
    if (!ensureInit()) return false;
    bool a = sehCallGuidFloat(fnAddr(rva::kWepSetSoot), pedGuid, 0.0f);
    bool b = sehCallGuidFloat(fnAddr(rva::kWepSetDirt), pedGuid, 0.0f);
    bool c = sehCallGuidFloat(fnAddr(rva::kWepSetRust), pedGuid, 0.0f);
    return a || b || c;
}

bool wepSetNeverDegrade(ShviGuid pedGuid, bool enabled) {
    if (!ensureInit()) return false;
    return sehCallGuidBool(fnAddr(rva::kWepSetNeverDegrade), pedGuid, enabled);
}

bool wepAddAttachment(void* ped, ShviGuid pedGuid, uint32_t compHash) {
    (void)ped;
    if (!ensureInit()) return false;
    return sehWepAttachment(
        fnAddr(rva::kGetPedHeldWeaponObj),
        fnAddr(rva::kWepGetAttachComp),
        fnAddr(rva::kWepCompListAdd),
        fnAddr(rva::kWepCompApply),
        pedGuid, compHash);
}

bool wepRemoveAttachment(void* ped, ShviGuid pedGuid, uint32_t compHash) {
    (void)ped;
    if (!ensureInit()) return false;
    return sehWepAttachment(
        fnAddr(rva::kGetPedHeldWeaponObj),
        fnAddr(rva::kWepGetAttachComp),
        fnAddr(rva::kWepCompListRemove),
        fnAddr(rva::kWepCompApply),
        pedGuid, compHash);
}

// ---- MetaPed Wardrobe, Tattoos, Outfits & Morphs ----

uint32_t getMetapedType(uint64_t pedModelHash64) {
    if (!ensureInit()) return 0u;
    return sehGetMetapedType(fnAddr(rva::kGetMetapedType), pedModelHash64);
}

bool isPedFemale(void* ped) {
    if (!ensureInit() || !isValidPtr(ped)) return false;
    if (sehIsPedProtag(fnAddr(rva::kIsPedProtagFemale), ped)) return true;
    if (sehIsPedProtag(fnAddr(rva::kIsPedProtagMale), ped))   return false;
    uint64_t mh = getEntityModelHash64(ped);
    if (mh == hashes::kProtagModelLucia) return true;
    if (mh == hashes::kProtagModelJason) return false;
    return getMetapedType(mh) == 1u;
}

bool streamAndApplyMetapedItem(void* ped, uint32_t itemHash, uint32_t varHash, bool keepBase) {
    if (!ensureInit() || !isValidPtr(ped) || !itemHash) return false;
    uint64_t model64 = getEntityModelHash64(ped);
    uint32_t mpType = getMetapedType(model64);
    return sehStreamAndApplyMetaped(
        fnAddr(rva::kBuildMetapedHandle12b),
        fnAddr(rva::kBuildMetapedOutfitHandle12b),
        fnAddr(rva::kStreamApplyMetapedOutfit),
        ped, itemHash, mpType, varHash, keepBase);
}

bool removeMetapedCategory(ShviGuid pedGuid, uint32_t catHash) {
    if (!ensureInit() || !catHash) return false;
    return sehCallGuidU32(fnAddr(rva::kRemoveShopItemByCat), pedGuid, catHash);
}

bool setPedBodyMorph(void* ped, uint32_t exprHash, float value) {
    if (!ensureInit()) return false;
    return sehSetPedBodyMorph(fnAddr(rva::kSetPedMetapedExpr), ped, exprHash, value);
}

bool applyPedBodyMorphs(void* ped) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kApplyPedMetapedExprs), ped);
}

// ---- Stats, Relationship & Temperament ----

bool statIsValid(uint32_t baseHash, uint32_t prefixHash) {
    if (!ensureInit()) return false;
    StatId12 id{ baseHash, 0u, prefixHash };
    return sehStatIsValid(fnAddr(rva::kStatIdIsValid), &id);
}

bool statGetInt(uint32_t baseHash, uint32_t prefixHash, int& outVal) {
    if (!ensureInit()) return false;
    StatId12 id{ baseHash, 0u, prefixHash };
    return sehStatGetInt(fnAddr(rva::kStatIdIsValid), fnAddr(rva::kStatIdGetInt), &id, &outVal);
}

bool statSetInt(uint32_t baseHash, uint32_t prefixHash, int val) {
    if (!ensureInit()) return false;
    StatId12 id{ baseHash, 0u, prefixHash };
    return sehStatSetInt(fnAddr(rva::kStatIdIsValid), fnAddr(rva::kStatIdSetInt), &id, val);
}

bool statSetFloat(uint32_t baseHash, uint32_t prefixHash, float val) {
    if (!ensureInit()) return false;
    StatId12 id{ baseHash, 0u, prefixHash };
    return sehStatSetFloat(fnAddr(rva::kStatIdIsValid), fnAddr(rva::kStatIdSetFloat), &id, val);
}

bool statSetBool(uint32_t baseHash, uint32_t prefixHash, bool val) {
    if (!ensureInit()) return false;
    StatId12 id{ baseHash, 0u, prefixHash };
    return sehStatSetBool(fnAddr(rva::kStatIdIsValid), fnAddr(rva::kStatIdSetBool), &id, val);
}

float getRelationshipScore() {
    if (!ensureInit()) return 0.0f;
    uintptr_t fn = fnAddr(rva::kGetRelationshipScore);
    if (!fn) return 0.0f;
    __try {
        return reinterpret_cast<float(*)()>(fn)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

int getRelationshipTier() {
    if (!ensureInit()) return 0;
    uintptr_t fn = fnAddr(rva::kGetRelationshipTier);
    if (!fn) return 0;
    __try {
        return reinterpret_cast<int(*)()>(fn)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool setRelationshipScore(int score) {
    if (!ensureInit()) return false;
    uintptr_t fn = fnAddr(rva::kSetRelationshipScore);
    if (!fn) return false;
    __try {
        reinterpret_cast<void(*)(int, uint32_t)>(fn)(score, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool setRelationshipTier(int tier) {
    if (!ensureInit()) return false;
    return sehCallU32(fnAddr(rva::kSetRelationshipTier), static_cast<uint32_t>(tier));
}

bool setRelationshipFrosty(bool on) {
    if (!ensureInit()) return false;
    if (on) {
        uintptr_t fn = fnAddr(rva::kSetRelationshipFrosty);
        if (!fn) return false;
        __try { reinterpret_cast<void(*)()>(fn)(); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    uintptr_t mgr = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kRelTempMgr, mgr) || !isValidPtr(reinterpret_cast<void*>(mgr)))
        return false;
    return safeWrite<uint8_t>(mgr + 0x190, 0u);
}

bool setRelationshipFrozen(bool on) {
    if (!ensureInit()) return false;
    if (on) {
        uintptr_t fn = fnAddr(rva::kSetRelationshipFrozen);
        if (!fn) return false;
        __try { reinterpret_cast<void(*)()>(fn)(); return true; }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    uintptr_t mgr = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kRelTempMgr, mgr) || !isValidPtr(reinterpret_cast<void*>(mgr)))
        return false;
    return safeWrite<uint8_t>(mgr + 0x191, 0u);
}

bool getRelationshipFlags(bool& outFrosty, bool& outFrozen) {
    outFrosty = false; outFrozen = false;
    if (!ensureInit()) return false;
    uintptr_t mgr = 0;
    if (!safeRead<uintptr_t>(g_rage.base + rva::kRelTempMgr, mgr) || !isValidPtr(reinterpret_cast<void*>(mgr)))
        return false;
    uint8_t f0 = 0, f1 = 0;
    safeRead<uint8_t>(mgr + 0x190, f0);
    safeRead<uint8_t>(mgr + 0x191, f1);
    outFrosty = (f0 != 0);
    outFrozen = (f1 != 0);
    return true;
}

float getTemperamentScore(uint32_t charKey) {
    if (!ensureInit()) return 0.0f;
    uintptr_t fn = fnAddr(rva::kGetTemperamentScore);
    if (!fn) return 0.0f;
    __try {
        return reinterpret_cast<float(*)(uint32_t)>(fn)(charKey);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0.0f;
    }
}

bool setTemperamentScore(uint32_t charKey, float score) {
    if (!ensureInit()) return false;
    uintptr_t fn = fnAddr(rva::kSetTemperamentScore);
    if (!fn) return false;
    __try {
        reinterpret_cast<void(*)(uint32_t, float)>(fn)(charKey, score);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool setTemperamentLock(uint32_t charKey, int lockVal) {
    if (!ensureInit()) return false;
    uintptr_t fn = fnAddr(rva::kSetTemperamentLock);
    if (!fn) return false;
    __try {
        reinterpret_cast<void(*)(uint32_t, int)>(fn)(charKey, lockVal);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- World, Map FOW, Water, Density, FOV, LOD & Missions ----

bool setMinimapFowEnabled(bool enabled) {
    if (!ensureInit()) return false;
    uintptr_t fn = fnAddr(rva::kSetMinimapFowEnabled);
    if (!fn) return false;
    __try {
        reinterpret_cast<void(*)(uint8_t, uint32_t)>(fn)(enabled ? 1u : 0u, 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool resetMinimapFow() {
    if (!ensureInit()) return false;
    return sehCallU32(fnAddr(rva::kResetMinimapFow), 0u);
}

bool setWaterHeightOffset(float offsetMeters) {
    if (!ensureInit()) return false;
    if (offsetMeters < -100.0f) offsetMeters = -100.0f;
    if (offsetMeters >  120.0f) offsetMeters =  120.0f;
    return sehCallFloat(fnAddr(rva::kSetWaterHeightOffset), offsetMeters);
}

float getWaterHeightOffset() {
    if (!ensureInit()) return 0.0f;
    float v = 0.0f;
    safeRead<float>(g_rage.base + rva::kWaterHeightOffset, v);
    return v;
}

bool setWaterSeaState(int seaState) {
    if (!ensureInit()) return false;
    if (seaState < -1) seaState = -1;
    if (seaState > 12) seaState = 12;
    return sehCallU32(fnAddr(rva::kSetWaterSeaState), static_cast<uint32_t>(seaState));
}

bool setPedDensityMult(float mult) {
    if (!ensureInit()) return false;
    if (mult < 0.0f) mult = 0.0f;
    if (mult > 4.0f) mult = 4.0f;
    bool ok = true;
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity1, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity2, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity3, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity4, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity5, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kPedDensity6, mult);
    return ok;
}

bool setVehDensityMult(float mult) {
    if (!ensureInit()) return false;
    if (mult < 0.0f) mult = 0.0f;
    if (mult > 4.0f) mult = 4.0f;
    bool ok = true;
    ok &= safeWrite<float>(g_rage.base + rva::kVehDensity1, mult);
    ok &= safeWrite<float>(g_rage.base + rva::kVehDensity2, mult);
    return ok;
}

bool setCamFovDeg(float fovDeg) {
    if (!ensureInit()) return false;
    if (fovDeg < 20.0f) fovDeg = 20.0f;
    if (fovDeg > 115.0f) fovDeg = 115.0f;
    return safeWrite<float>(g_rage.base + rva::kCamFovDeg, fovDeg);
}

float getCamFovDeg() {
    if (!ensureInit()) return 50.0f;
    float v = 50.0f;
    safeRead<float>(g_rage.base + rva::kCamFovDeg, v);
    return v;
}

bool overrideLodScaleThisFrame(float scale) {
    if (!ensureInit()) return false;
    if (scale < 0.25f) scale = 0.25f;
    if (scale > 5.0f)  scale = 5.0f;
    return sehCallFloat(fnAddr(rva::kOverrideLodScale), scale);
}

bool setThermalFxFlag(bool enabled) {
    if (!ensureInit()) return false;
    return safeWrite<uint8_t>(g_rage.base + rva::kThermalFxFlag, enabled ? 1u : 0u);
}

bool setNightVisionFxFlag(bool enabled) {
    if (!ensureInit()) return false;
    return safeWrite<uint8_t>(g_rage.base + rva::kNightVisionFxFlag, enabled ? 1u : 0u);
}

bool requestScriptStreamByHash(uint32_t scriptHash, uint32_t& ioReqHandle, uint32_t& outStrObjIdx) {
    outStrObjIdx = 0x0FFFFFFFu;
    if (!ensureInit() || !scriptHash) return false;
    if (!sehLookupScriptStrObjIdx(g_rage.base, scriptHash, &outStrObjIdx)) return false;
    if (sehStreamHasObjectLoaded(fnAddr(rva::kStreamHasObjectLoaded), outStrObjIdx)) {
        return true;
    }
    return sehStrRequestSet(fnAddr(rva::kStrRequestSet), &ioReqHandle, outStrObjIdx, 0x28u);
}

bool isScriptStreamLoaded(uint32_t strObjIdx) {
    if (!ensureInit() || strObjIdx == 0x0FFFFFFFu) return false;
    return sehStreamHasObjectLoaded(fnAddr(rva::kStreamHasObjectLoaded), strObjIdx);
}

void releaseScriptStreamHandle(uint32_t& ioReqHandle) {
    if (!ensureInit() || ioReqHandle == 0x0FFFFFFFu) return;
    sehStrRequestSet(fnAddr(rva::kStrRequestSet), &ioReqHandle, 0x0FFFFFFFu, 0u);
    ioReqHandle = 0x0FFFFFFFu;
}

uint32_t startScriptByHash(uint32_t scriptHash) {
    if (!ensureInit()) return 0u;
    return sehStartScript(fnAddr(rva::kStartScriptByHash), scriptHash);
}

bool terminateScriptThread(uint32_t threadId) {
    if (!ensureInit() || !threadId) return false;
    return sehCallU32(fnAddr(rva::kTerminateScriptThread), threadId);
}

uint32_t getActiveMissionHash() {
    if (!ensureInit()) return 0u;
    return sehGetActiveMission(fnAddr(rva::kGetActiveMissionHash));
}

bool dispatchUiScriptEvent(uint32_t channelHash, uint32_t eventTypeHash, uint32_t paramHash) {
    if (!ensureInit()) return false;
    return sehDispatchUiEvent(
        g_rage.base + rva::kUiScriptEventMgr,
        fnAddr(rva::kDispatchUiScriptEvent),
        channelHash, eventTypeHash, paramHash);
}

// ---- Vehicle Customs v2 ----

bool vehicleRepairSilent(void* veh) {
    if (!ensureInit()) return false;
    return sehCallVoidPtr(fnAddr(rva::kVehicleRepairSilent), veh);
}

bool vehClearExclusiveDrivers(void* veh) {
    if (!ensureInit()) return false;
    return sehClearExclDrivers(fnAddr(rva::kGetVehSeatMgr), fnAddr(rva::kVehClearExclDrivers), getEntityId(veh));
}

bool vehSetDoorsLockedDirect(void* veh, uint32_t lockState) {
    if (!ensureInit()) return false;
    return sehCallPtrU32(fnAddr(rva::kVehSetDoorsLockedDirect), veh, lockState);
}

bool vehSetPrimaryRgb(void* veh, uint8_t r, uint8_t g, uint8_t b) {
    if (!ensureInit()) return false;
    return sehSetVehShaderRgb(fnAddr(rva::kGetVehShaderEffect), fnAddr(rva::kCommitVehColor), veh, 0x154, r, g, b);
}

bool vehSetSecondaryRgb(void* veh, uint8_t r, uint8_t g, uint8_t b) {
    if (!ensureInit()) return false;
    return sehSetVehShaderRgb(fnAddr(rva::kGetVehShaderEffect), fnAddr(rva::kCommitVehColor), veh, 0x134, r, g, b);
}

bool vehSetNeonRgb(void* veh, uint8_t r, uint8_t g, uint8_t b) {
    if (!ensureInit()) return false;
    return sehSetVehShaderRgb(fnAddr(rva::kGetVehShaderEffect), fnAddr(rva::kCommitVehColor), veh, 0x124, r, g, b);
}

bool vehSetNeonChannels(ShviGuid vehGuid, bool left, bool right, bool front, bool back) {
    if (!ensureInit()) return false;
    return sehSetVehNeonChannels(fnAddr(rva::kVehSetNeonChannels), vehGuid, left, right, front, back);
}

bool vehSetLiveryByte(ShviGuid vehGuid, int liveryIdx) {
    if (!ensureInit()) return false;
    return sehCallGuidU32(fnAddr(rva::kVehSetLiveryByte), vehGuid, static_cast<uint32_t>(liveryIdx));
}

bool vehSetGripMult(ShviGuid vehGuid, float mult) {
    if (!ensureInit()) return false;
    return sehCallGuidFloat(fnAddr(rva::kVehSetGripMult), vehGuid, mult);
}

bool vehSetGravityEnabled(ShviGuid vehGuid, bool enabled) {
    if (!ensureInit()) return false;
    return sehCallGuidBool(fnAddr(rva::kVehSetGravityEnabled), vehGuid, enabled);
}

bool vehRefillAllFuel(void* veh) {
    if (!ensureInit()) return false;
    return sehRefillVehFuel(
        fnAddr(rva::kGetVehFuelComp),
        fnAddr(rva::kVehSetAllFuelTanks),
        fnAddr(rva::kVehRefillFuelTank),
        getEntityId(veh));
}

bool vehDisableTracker(void* veh) {
    if (!ensureInit()) return false;
    return sehDisableVehTracker(fnAddr(rva::kGetVehTrackerComp), getEntityId(veh));
}

bool vehAddModItem(ShviGuid vehGuid, uint32_t itemHash) {
    if (!ensureInit()) return false;
    return sehCallGuidU32(fnAddr(rva::kVehAddModItemNative), vehGuid, itemHash);
}

bool vehRemoveModItem(ShviGuid vehGuid, uint32_t itemHash) {
    if (!ensureInit()) return false;
    return sehCallGuidU32(fnAddr(rva::kVehRemoveModItemNative), vehGuid, itemHash);
}

} // namespace shades::engine::rage
