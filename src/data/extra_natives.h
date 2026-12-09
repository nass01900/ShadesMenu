#pragma once

// Verified 64-bit native wrappers discovered in GTA6.dll (not present in ScriptHookVI v1.0 sdk/natives.h).
// Every wrapper checks shviIsNativeAvailable(hash) before invoking so it never crashes if a native is absent.

#include "scripthook_vi.h"
#include "native_caller.h"
#include "engine/script_ctx.h"

#include <cstdint>

namespace shades::xnat {

// ---- Native Hash Constants ----
namespace hash {
    // Streaming / Spawner / Player Model / 64-bit IMAPs
    inline constexpr uint64_t REQUEST_MODEL                               = 0x9DB903CF05D701C5ULL;
    inline constexpr uint64_t CHANGE_PLAYER_PED                           = 0x0AB768C90340657CULL;
    inline constexpr uint64_t REQUEST_IMAP                                = 0x85651925A68983A5ULL;
    inline constexpr uint64_t REMOVE_IMAP                                 = 0x4BFEB469A5C1A308ULL;
    inline constexpr uint64_t REMOVE_IMAP_2                               = 0x7B6347106A32EFADULL;

    // Pickups (DropFx)
    inline constexpr uint64_t CREATE_PICKUP                               = 0xC22A05A7045F73AFULL;
    inline constexpr uint64_t REMOVE_PICKUP                               = 0x5132D54DCD772753ULL;

    // Door System (InteractFx)
    inline constexpr uint64_t DOOR_SYSTEM_SET_STATE                       = 0x395269F19E3F424EULL;
    inline constexpr uint64_t DOOR_SYSTEM_CLEAR_STATE                     = 0xADC134C21B0AB75DULL;
    inline constexpr uint64_t DOOR_SYSTEM_IS_LOCKED                       = 0x3ADEA79DDF95AD81ULL;

    // Particle FX (PtfxFx — verified from GTA6.dll 0x1801691CC & 0x18016D943)
    inline constexpr uint64_t REQUEST_NAMED_PTFX_ASSET                    = 0x43F2B1700D4DCAC4ULL;
    inline constexpr uint64_t HAS_NAMED_PTFX_ASSET_LOADED                 = 0x6EC70A299A448D0DULL;
    inline constexpr uint64_t USE_PARTICLE_FX_ASSET                       = 0x3DCB22ED5EF24F80ULL;
    inline constexpr uint64_t START_PARTICLE_FX_LOOPED_ON_ENTITY_BONE     = 0x4F8D9BFB6F7973B3ULL;
    inline constexpr uint64_t START_PARTICLE_FX_NON_LOOPED_ON_ENTITY_BONE = 0x57CE79C1E5D77DA6ULL;
    inline constexpr uint64_t START_PARTICLE_FX_NON_LOOPED_AT_COORD       = 0xAEF262DAD70A4BA1ULL;
    inline constexpr uint64_t DOES_PARTICLE_FX_LOOPED_EXIST               = 0x9E1770D5622A500AULL;
    inline constexpr uint64_t SET_PARTICLE_FX_LOOPED_SCALE                = 0x672F6C48E561E3F2ULL;
    inline constexpr uint64_t SET_PARTICLE_FX_LOOPED_COLOUR               = 0x9E39EF33DC678603ULL;
    inline constexpr uint64_t STOP_PARTICLE_FX_LOOPED                     = 0xF774ECC4DD68F0C5ULL;
    inline constexpr uint64_t REMOVE_PARTICLE_FX                          = 0x863676D6BA6A670AULL;
    // Scene FX Volumes (BETA) — rage.tools vi-natives: looped-at-coord is medium confidence (same 11-cell layout as
    // the proven NON_LOOPED_AT_COORD), alpha / far clip / stop(handle, BOOL) are corroborated.
    inline constexpr uint64_t START_PTFX_LOOPED_AT_COORD                  = 0x98DF1D7AC33CD18CULL;
    inline constexpr uint64_t SET_PARTICLE_FX_LOOPED_ALPHA                = 0xDCB08FAB77879189ULL;
    inline constexpr uint64_t SET_PARTICLE_FX_LOOPED_FAR_CLIP_DIST        = 0x25F5285564FB2B8EULL;

    // Entity / Vehicle / Spooner / Scene Studio Asset Inspector helpers (verified from GTA6.dll / handlers.tsv)
    inline constexpr uint64_t GET_VEHICLE_PED_IS_IN                       = 0x27C85A0306D96E51ULL;
    inline constexpr uint64_t SET_ENTITY_ROTATION_EX                      = 0x394591B3F36240B7ULL;
    inline constexpr uint64_t IS_ENTITY_ATTACHED_TO_ENTITY                = 0x6B68FAC1EAB5C3ADULL;
    inline constexpr uint64_t SET_ENTITY_AS_MISSION_ENTITY                = 0xF7D1A79123E63D77ULL;
    inline constexpr uint64_t DELETE_ENTITY                               = 0x42E65B68B32C7387ULL;
    inline constexpr uint64_t SET_ENTITY_AS_NO_LONGER_NEEDED              = 0xE9D4698BB68E2D07ULL;
    inline constexpr uint64_t SET_ENTITY_ALPHA                            = 0xE2618458F20896D4ULL;
    inline constexpr uint64_t RESET_ENTITY_ALPHA                          = 0xB88626548BB4610BULL;
    inline constexpr uint64_t GET_ENTITY_ALPHA                            = 0xB050D415E44AFE9DULL;
    inline constexpr uint64_t SET_ENTITY_DYNAMIC                          = 0x09931CBB0403BB8CULL;
    inline constexpr uint64_t SET_ENTITY_HAS_GRAVITY                      = 0x5EF7C058F31248D7ULL;
    inline constexpr uint64_t SET_ENTITY_COLLISION                        = 0xF6BAC47309907DF6ULL;
    inline constexpr uint64_t SET_ENTITY_LOD_DIST                         = 0x58378840A04BF80FULL;
    inline constexpr uint64_t SET_ENTITY_PROOFS                           = 0x9076F4470511F663ULL;
    inline constexpr uint64_t SET_MATERIAL_FILL_LEVEL_FOR_ENTITY          = 0x4D610E569969AA00ULL;

    // Object / Prop Material, Tint, Burn, Physics & Fragment controls
    inline constexpr uint64_t SET_OBJECT_TINT_INDEX                       = 0xACDB2FCC68E25FFAULL;
    inline constexpr uint64_t SET_OBJECT_BURN_LEVEL                       = 0x2324453AD86839CCULL;
    inline constexpr uint64_t SET_OBJECT_KICKABLE                         = 0x2B67D96048FE825BULL;
    inline constexpr uint64_t SET_OBJECT_BREAK_SCALE                      = 0xE809A77600466002ULL;
    inline constexpr uint64_t BREAK_ALL_OBJECT_FRAGMENT_BONES             = 0xBE5AA4907B9D41DCULL;
    inline constexpr uint64_t FIX_OBJECT_FRAGMENT                         = 0xB83742EA063E97ECULL;
    inline constexpr uint64_t GET_OBJECT_FRAGMENT_DAMAGE_HEALTH           = 0x6472FA69490402F8ULL;

    // Camera / Idle Cinematic Lock
    inline constexpr uint64_t IS_CINEMATIC_IDLE_CAM_RENDERING             = 0x7A1B32DF74B52D9AULL;
    inline constexpr uint64_t IS_CINEMATIC_CAM_RENDERING                  = 0xCE552407408387F8ULL;
    inline constexpr uint64_t TRIGGER_CINEMATIC_CAM_EXIT                  = 0x2C3F3E766539A5C9ULL;
    inline constexpr uint64_t INVALIDATE_IDLE_CAM_VI                      = 0x9EFCFC119E5203FEULL;
    inline constexpr uint64_t FORCE_CINEMATIC_CAM_RENDERING               = 0xD505EC79F6B13A40ULL;

    // Ped Scenarios & Weapon Visibility
    inline constexpr uint64_t IS_PED_USING_SCENARIO_HASH                  = 0xA837DD93CB2953EEULL;
    inline constexpr uint64_t IS_PED_USING_ANY_SCENARIO                   = 0x7F07AEBCA854B5CFULL;
    inline constexpr uint64_t IS_PED_ACTIVE_IN_SCENARIO                   = 0x7D37D33C55ECA06BULL;
    inline constexpr uint64_t SET_PED_CURRENT_WEAPON_VISIBLE              = 0x0212658FF8DA5B33ULL;
    inline constexpr uint64_t GET_BEST_PED_WEAPON                         = 0x7477751D7B7C1671ULL;

    // Collectibles & Discovery
    inline constexpr uint64_t DISCOVER_AREA_HELPER_A                      = 0xB2C37E9607C2C225ULL;
    inline constexpr uint64_t DISCOVER_AREA_HELPER_B                      = 0x2FF01EA5AB9E37DEULL;
    inline constexpr uint64_t DISCOVER_AREA_HELPER_C                      = 0x9D152BCB9D354824ULL;
    inline constexpr uint64_t COLLECTIBLE_UNLOCK_HELPER                   = 0x920468BD6B92B932ULL;
}

// ---- PTFX Wrappers (all guarded by ScriptCtxGuard so scrThread->m_handler is non-null!) ----
inline void requestNamedPtfxAsset(uint32_t assetHash) noexcept {
    if (!shviIsNativeAvailable(hash::REQUEST_NAMED_PTFX_ASSET)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::REQUEST_NAMED_PTFX_ASSET, assetHash);
}

inline bool hasNamedPtfxAssetLoaded(uint32_t assetHash) noexcept {
    if (!shviIsNativeAvailable(hash::HAS_NAMED_PTFX_ASSET_LOADED)) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return false;
    return shvi::invoke<bool>(hash::HAS_NAMED_PTFX_ASSET_LOADED, assetHash);
}

inline void useParticleFxAsset(uint32_t assetHash) noexcept {
    if (!shviIsNativeAvailable(hash::USE_PARTICLE_FX_ASSET)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::USE_PARTICLE_FX_ASSET, assetHash);
}

inline int startParticleFxLoopedOnEntityBone(
    uint32_t effectHash, shvi::Entity entity, int boneIdx,
    shvi::Vec3 offset, shvi::Vec3 rot, float scale,
    bool xAxis = false, bool yAxis = false, bool zAxis = false) noexcept
{
    if (!shviIsNativeAvailable(hash::START_PARTICLE_FX_LOOPED_ON_ENTITY_BONE)) return -1;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return -1;
    return shvi::invoke<int>(
        hash::START_PARTICLE_FX_LOOPED_ON_ENTITY_BONE,
        effectHash, entity, boneIdx, offset, rot, scale, xAxis, yAxis, zAxis, 0, 0);
}

inline bool startParticleFxNonLoopedOnEntityBone(
    uint32_t effectHash, shvi::Entity entity, int boneIdx,
    shvi::Vec3 offset, shvi::Vec3 rot, float scale,
    bool xAxis = false, bool yAxis = false, bool zAxis = false) noexcept
{
    if (!shviIsNativeAvailable(hash::START_PARTICLE_FX_NON_LOOPED_ON_ENTITY_BONE)) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return false;
    return shvi::invoke<bool>(
        hash::START_PARTICLE_FX_NON_LOOPED_ON_ENTITY_BONE,
        effectHash, entity, boneIdx, offset, rot, scale, xAxis, yAxis, zAxis, 0, 0);
}

inline bool startParticleFxNonLoopedAtCoord(
    uint32_t effectHash, shvi::Vec3 pos, shvi::Vec3 rot, float scale,
    bool xAxis = false, bool yAxis = false, bool zAxis = false) noexcept
{
    if (!shviIsNativeAvailable(hash::START_PARTICLE_FX_NON_LOOPED_AT_COORD)) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return false;
    return shvi::invoke<bool>(
        hash::START_PARTICLE_FX_NON_LOOPED_AT_COORD,
        effectHash, pos, rot, scale, xAxis, yAxis, zAxis, 0, 0);
}

inline bool doesParticleFxLoopedExist(int handle) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::DOES_PARTICLE_FX_LOOPED_EXIST)) return false;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return false;
    return shvi::invoke<bool>(hash::DOES_PARTICLE_FX_LOOPED_EXIST, handle);
}

inline void setParticleFxLoopedScale(int handle, float scale) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::SET_PARTICLE_FX_LOOPED_SCALE)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::SET_PARTICLE_FX_LOOPED_SCALE, handle, scale);
}

inline void setParticleFxLoopedColour(int handle, float r, float g, float b) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::SET_PARTICLE_FX_LOOPED_COLOUR)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::SET_PARTICLE_FX_LOOPED_COLOUR, handle, r, g, b);
}

inline void stopParticleFxLooped(int handle) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::STOP_PARTICLE_FX_LOOPED)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::STOP_PARTICLE_FX_LOOPED, handle);
}

// Looped effect anchored in the world (fog volumes). Returns the looped handle, or <= 0 on failure.
inline int startParticleFxLoopedAtCoord(uint32_t effectHash, shvi::Vec3 pos, shvi::Vec3 rot, float scale) noexcept {
    if (effectHash == 0 || !shviIsNativeAvailable(hash::START_PTFX_LOOPED_AT_COORD)) return -1;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return -1;
    return shvi::invoke<int>(hash::START_PTFX_LOOPED_AT_COORD, effectHash, pos, rot, scale, false, false, false, false, 0);
}

// STOP_PARTICLE_FX_LOOPED with its second (BOOL) argument passed explicitly.
inline void stopParticleFxLoopedEx(int handle, bool p1 = false) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::STOP_PARTICLE_FX_LOOPED)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::STOP_PARTICLE_FX_LOOPED, handle, p1);
}

inline void setParticleFxLoopedAlpha(int handle, float alpha) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::SET_PARTICLE_FX_LOOPED_ALPHA)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::SET_PARTICLE_FX_LOOPED_ALPHA, handle, alpha);
}

inline void setParticleFxLoopedFarClipDist(int handle, float dist) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::SET_PARTICLE_FX_LOOPED_FAR_CLIP_DIST)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::SET_PARTICLE_FX_LOOPED_FAR_CLIP_DIST, handle, dist);
}

inline void removeParticleFx(int handle) noexcept {
    if (handle <= 0 || !shviIsNativeAvailable(hash::REMOVE_PARTICLE_FX)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::REMOVE_PARTICLE_FX, handle);
}

// ---- Vehicle / Entity / Spooner Wrappers ----
inline shvi::Entity getVehiclePedIsIn(shvi::Entity ped, bool lastVehicle = false) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::GET_VEHICLE_PED_IS_IN)) return {};
    return shvi::invoke<shvi::Entity>(hash::GET_VEHICLE_PED_IS_IN, ped, lastVehicle);
}

inline void setEntityRotationEx(shvi::Entity entity, shvi::Vec3 rot, bool p2 = false, bool p3 = false) noexcept {
    if (entity.valid() && shviIsNativeAvailable(hash::SET_ENTITY_ROTATION_EX))
        shvi::invoke<void>(hash::SET_ENTITY_ROTATION_EX, entity, rot, p2, p3);
}

inline bool isEntityAttachedToEntity(shvi::Entity e1, shvi::Entity e2) noexcept {
    if (!e1.valid() || !e2.valid() || !shviIsNativeAvailable(hash::IS_ENTITY_ATTACHED_TO_ENTITY)) return false;
    return shvi::invoke<bool>(hash::IS_ENTITY_ATTACHED_TO_ENTITY, e1, e2);
}

inline void setEntityAsMissionEntity(shvi::Entity entity, bool scriptHostObject = true, bool grabFromOtherScript = true) noexcept {
    if (!entity.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_AS_MISSION_ENTITY)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    shvi::invoke<void>(hash::SET_ENTITY_AS_MISSION_ENTITY, entity, scriptHostObject, grabFromOtherScript);
}

inline void deleteEntity(shvi::Entity& entity) noexcept {
    if (!entity.valid() || !shviIsNativeAvailable(hash::DELETE_ENTITY)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    ShviGuid g{ entity.lo, entity.hi };
    shvi::invoke<void>(hash::DELETE_ENTITY, &g);
    entity.lo = g.lo;
    entity.hi = g.hi;
}

inline void setEntityAsNoLongerNeeded(shvi::Entity& entity) noexcept {
    if (!entity.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_AS_NO_LONGER_NEEDED)) return;
    shades::engine::ScriptCtxGuard ctx;
    if (!ctx.active()) return;
    ShviGuid g{ entity.lo, entity.hi };
    shvi::invoke<void>(hash::SET_ENTITY_AS_NO_LONGER_NEEDED, &g);
    entity.lo = g.lo;
    entity.hi = g.hi;
}

// ---- Individual Asset Material, Visual, Physics & Fragment Controls ----
inline void setObjectTintIndex(shvi::Entity obj, int tintIdx) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::SET_OBJECT_TINT_INDEX)) return;
    shvi::invoke<void>(hash::SET_OBJECT_TINT_INDEX, obj, tintIdx);
}

inline void setMaterialFillLevel(shvi::Entity ent, int p1, int p2, float level) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_MATERIAL_FILL_LEVEL_FOR_ENTITY)) return;
    shvi::invoke<void>(hash::SET_MATERIAL_FILL_LEVEL_FOR_ENTITY, ent, p1, p2, level);
}

inline void setObjectBurnLevel(shvi::Entity obj, float level, bool affectChildren = true) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::SET_OBJECT_BURN_LEVEL)) return;
    shvi::invoke<void>(hash::SET_OBJECT_BURN_LEVEL, obj, level, affectChildren);
}

inline void setObjectKickable(shvi::Entity obj, bool kickable) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::SET_OBJECT_KICKABLE)) return;
    shvi::invoke<void>(hash::SET_OBJECT_KICKABLE, obj, kickable);
}

inline void setObjectBreakScale(shvi::Entity obj, float scale) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::SET_OBJECT_BREAK_SCALE)) return;
    shvi::invoke<void>(hash::SET_OBJECT_BREAK_SCALE, obj, scale);
}

inline void breakAllObjectFragmentBones(shvi::Entity obj) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::BREAK_ALL_OBJECT_FRAGMENT_BONES)) return;
    shvi::invoke<void>(hash::BREAK_ALL_OBJECT_FRAGMENT_BONES, obj);
}

inline void fixObjectFragment(shvi::Entity obj) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::FIX_OBJECT_FRAGMENT)) return;
    shvi::invoke<void>(hash::FIX_OBJECT_FRAGMENT, obj);
}

inline float getObjectFragmentDamageHealth(shvi::Entity obj, bool p1 = false, bool p2 = false) noexcept {
    if (!obj.valid() || !shviIsNativeAvailable(hash::GET_OBJECT_FRAGMENT_DAMAGE_HEALTH)) return -1.0f;
    return shvi::invoke<float>(hash::GET_OBJECT_FRAGMENT_DAMAGE_HEALTH, obj, p1, p2);
}

inline void setEntityAlpha(shvi::Entity ent, int alpha, bool skin = false) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_ALPHA)) return;
    shvi::invoke<void>(hash::SET_ENTITY_ALPHA, ent, alpha, skin);
}

inline void resetEntityAlpha(shvi::Entity ent) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::RESET_ENTITY_ALPHA)) return;
    shvi::invoke<void>(hash::RESET_ENTITY_ALPHA, ent);
}

inline int getEntityAlpha(shvi::Entity ent) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::GET_ENTITY_ALPHA)) return 255;
    return shvi::invoke<int>(hash::GET_ENTITY_ALPHA, ent);
}

inline void setEntityDynamic(shvi::Entity ent, bool toggle) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_DYNAMIC)) return;
    shvi::invoke<void>(hash::SET_ENTITY_DYNAMIC, ent, toggle);
}

inline void setEntityHasGravity(shvi::Entity ent, bool toggle) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_HAS_GRAVITY)) return;
    shvi::invoke<void>(hash::SET_ENTITY_HAS_GRAVITY, ent, toggle);
}

inline void setEntityCollision(shvi::Entity ent, bool toggle, bool keepPhysics = true, bool p3 = false) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_COLLISION)) return;
    shvi::invoke<void>(hash::SET_ENTITY_COLLISION, ent, toggle, keepPhysics, p3);
}

inline void setEntityLodDist(shvi::Entity ent, int dist) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_LOD_DIST)) return;
    shvi::invoke<void>(hash::SET_ENTITY_LOD_DIST, ent, dist);
}

inline void setEntityProofs(shvi::Entity ent, int bitmask, bool toggle) noexcept {
    if (!ent.valid() || !shviIsNativeAvailable(hash::SET_ENTITY_PROOFS)) return;
    shvi::invoke<void>(hash::SET_ENTITY_PROOFS, ent, bitmask, toggle);
}

// ---- Idle Cinematic Camera Prevention ----
inline bool isCinematicIdleCamRendering() noexcept {
    if (!shviIsNativeAvailable(hash::IS_CINEMATIC_IDLE_CAM_RENDERING)) return false;
    return shvi::invoke<bool>(hash::IS_CINEMATIC_IDLE_CAM_RENDERING);
}

inline bool isCinematicCamRendering() noexcept {
    if (!shviIsNativeAvailable(hash::IS_CINEMATIC_CAM_RENDERING)) return false;
    return shvi::invoke<bool>(hash::IS_CINEMATIC_CAM_RENDERING);
}

inline void triggerCinematicCamExit() noexcept {
    if (!shviIsNativeAvailable(hash::TRIGGER_CINEMATIC_CAM_EXIT)) return;
    shvi::invoke<void>(hash::TRIGGER_CINEMATIC_CAM_EXIT);
}

inline void invalidateIdleCamVi() noexcept {
    if (!shviIsNativeAvailable(hash::INVALIDATE_IDLE_CAM_VI)) return;
    shvi::invoke<void>(hash::INVALIDATE_IDLE_CAM_VI);
}

inline void forceCinematicCamRendering(bool toggle, bool p1 = false) noexcept {
    if (!shviIsNativeAvailable(hash::FORCE_CINEMATIC_CAM_RENDERING)) return;
    shvi::invoke<void>(hash::FORCE_CINEMATIC_CAM_RENDERING, toggle, p1);
}

// ---- Scenario Probes & Weapon Visibility ----
inline bool isPedUsingScenarioHash(shvi::Ped ped, uint32_t scenHash) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::IS_PED_USING_SCENARIO_HASH)) return false;
    return shvi::invoke<bool>(hash::IS_PED_USING_SCENARIO_HASH, ped, scenHash);
}

inline bool isPedUsingAnyScenario(shvi::Ped ped, bool p1 = false) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::IS_PED_USING_ANY_SCENARIO)) return false;
    return shvi::invoke<bool>(hash::IS_PED_USING_ANY_SCENARIO, ped, p1);
}

inline bool isPedActiveInScenario(shvi::Ped ped, bool p1 = false) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::IS_PED_ACTIVE_IN_SCENARIO)) return false;
    return shvi::invoke<bool>(hash::IS_PED_ACTIVE_IN_SCENARIO, ped, p1);
}

inline void setPedCurrentWeaponVisible(shvi::Ped ped, bool vis, bool deselect = false, bool p3 = true) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::SET_PED_CURRENT_WEAPON_VISIBLE)) return;
    shvi::invoke<void>(hash::SET_PED_CURRENT_WEAPON_VISIBLE, ped, vis, deselect, p3);
}

inline uint32_t getBestPedWeapon(shvi::Ped ped) noexcept {
    if (!ped.valid() || !shviIsNativeAvailable(hash::GET_BEST_PED_WEAPON)) return 0u;
    return shvi::invoke<uint32_t>(hash::GET_BEST_PED_WEAPON, ped, 0, 0);
}

// ---- Model & IMAP Streaming ----
inline void requestModel(uint32_t modelHash) noexcept {
    if (modelHash != 0 && shviIsNativeAvailable(hash::REQUEST_MODEL))
        shvi::invoke<void>(hash::REQUEST_MODEL, modelHash);
}

inline void requestImap(uint64_t imapHash64) noexcept {
    if (imapHash64 != 0ULL && shviIsNativeAvailable(hash::REQUEST_IMAP)) {
        shades::engine::ScriptCtxGuard ctx;
        if (!ctx.active()) return;
        shvi::invoke<void>(hash::REQUEST_IMAP, imapHash64);
    }
}

inline void removeImap(uint64_t imapHash64) noexcept {
    if (imapHash64 != 0ULL && shviIsNativeAvailable(hash::REMOVE_IMAP)) {
        shades::engine::ScriptCtxGuard ctx;
        if (!ctx.active()) return;
        shvi::invoke<void>(hash::REMOVE_IMAP, imapHash64);
    }
}

// ---- Door System ----
inline void doorSystemSetState(const void* doorHandlePtr, bool locked, int p2, int p3, int p4) noexcept {
    if (doorHandlePtr && shviIsNativeAvailable(hash::DOOR_SYSTEM_SET_STATE))
        shvi::invoke<void>(hash::DOOR_SYSTEM_SET_STATE, doorHandlePtr, locked, p2, p3, p4);
}

} // namespace shades::xnat
