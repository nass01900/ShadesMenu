#include "features/esp_hud_fx.h"
#include "engine/feature_guard.h"
#include "data/entity_tables.h"
#include "data/shades_data.h"
#include "data/world_presets.h"
#include "engine/math_utils.h"
#include "engine/world_pools.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace shvi;
namespace N = shvi::natives;
using namespace shades::math;

namespace shades::features::esp_hud {

namespace {

static int         g_slowHudTick = 100;
static HudSnapshot g_slowHudCache{};

} // namespace

const char* resolveEntityDisplayName(Entity ent, int entType, uint64_t modelHash, data::AnimalRarity* outRarity) {
    if (outRarity) *outRarity = data::AnimalRarity::Normal;
    if (entType == 2) { // Vehicle
        if (const char* n = data::lookupVehicleByModel(modelHash)) return n;
        Hash disp = N::VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL(modelHash);
        if (const char* n = data::lookupVehicleByDisplay(disp)) return n;
        return "Vehicle";
    }
    if (entType == 1) { // Ped / Animal
        if (const auto* an = data::lookupAnimal(modelHash)) {
            if (outRarity) *outRarity = an->rarity;
            return an->name;
        }
        if (const char* n = data::lookupNpcByModel(modelHash)) return n;
        return N::PED::GET_IS_ANIMAL(ent) ? "Animal" : "NPC";
    }
    if (const char* n = data::lookupLootByModel(modelHash)) return n;
    return nullptr;
}

void buildHudSnapshot(const ShadesState& s, HudSnapshot& snap,
                      Ped player, Vehicle veh, Entity moveEnt,
                      bool inVeh, Vec3 pPos, float pHeadNow,
                      bool padConnected, bool poolsReady,
                      const ShviGuid* pedBuf, int pedN,
                      const ShviGuid* vehBuf, int vehN,
                      const ShviGuid* objBuf, int objN)
{
    // OOTB Game Blip Sprite HUD + OOTB Sprite ESP Mode (via TXD::kTxdBlip + GRAPHICS::DRAW_SPRITE_UV)
    if (FG_SCOPE(s.showLiveBlipSprite); s.showLiveBlipSprite || (s.espDrawModeIdx >= 1 && (s.espPeds || s.espVehicles || s.espItems || s.espWildlife))) {
        if (!N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) N::TXD::REQUEST_STREAMED_TXD(N::TXD::kTxdBlip, true);
        else {
            N::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER(4);
            if (FG_SCOPE(s.showLiveBlipSprite); s.showLiveBlipSprite) {
                N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipWantedStar, 0.965f, 0.045f, 0.024f, 0.042f, 0.0f, 122, 186, 164, 235);
            }
        }
    }

    // Slow telemetry throttled to ~2-7 Hz for max FPS
    const bool menuOpenNow = g_menuOpen.load();
    const int slowInterval = menuOpenNow ? 8 : 20;
    if (++g_slowHudTick >= slowInterval) {
        g_slowHudTick = 0;
        g_slowHudCache.controllerConnected = padConnected || (N::PAD::GET_CONTROL_VALUE(0, 0x4D8FB4C1u) != 127 || N::PAD::GET_CONTROL_VALUE(0, 0xFDA83190u) != 127);
        g_slowHudCache.isOutside = N::INTERIOR::IS_COLLISION_MARKED_OUTSIDE(player);
        g_slowHudCache.clockH = N::CLOCK::GET_CLOCK_HOURS();
        g_slowHudCache.clockM = N::CLOCK::GET_CLOCK_MINUTES();
        g_slowHudCache.use24h = s.autoMatchUnits ? N::HUD::SHOULD_USE_24_HOUR_CLOCK() : true;
        g_slowHudCache.useMetric = s.autoMatchUnits ? N::HUD::SHOULD_USE_METRIC_MEASUREMENTS() : true;
        if (menuOpenNow) {
            g_slowHudCache.wantedScore = N::PLAYER::GET_WANTED_SCORE(player);
            g_slowHudCache.witnessesActive = N::PLAYER::ARE_WITNESSES_ACTIVE(player);
            g_slowHudCache.windSpeed = N::WEATHER::GET_WIND_SPEED();
            g_slowHudCache.rainLevel = N::WEATHER::GET_RAIN_LEVEL();
            g_slowHudCache.cityDensity = N::WORLD::GET_CITY_DENSITY();

            Hash stH = N::AUDIO::GET_PLAYER_RADIO_STATION();
            g_slowHudCache.radioActive = N::AUDIO::IS_RADIO_ACTIVE();
            g_slowHudCache.musicPlaying = N::AUDIO::AUDIO_IS_MUSIC_PLAYING();
            g_slowHudCache.trackElapsed = N::AUDIO::GET_TRACK_ELAPSED(stH);
            g_slowHudCache.trackDuration = N::AUDIO::GET_TRACK_DURATION(stH);
            g_slowHudCache.trackHash = N::AUDIO::GET_RADIO_TRACK_LABEL_HASH(stH);
            g_slowHudCache.radioStationName[0] = '\0';
            if (shades::sdata::isWorldReady()) {
                for (const auto& r : shades::sdata::radioStations()) {
                    if (r.hash == stH) {
                        std::snprintf(g_slowHudCache.radioStationName, sizeof(g_slowHudCache.radioStationName), "%s", r.displayName.c_str());
                        break;
                    }
                }
            }
            if (!g_slowHudCache.radioStationName[0]) {
                for (const auto& rp : data::kRadioPresets) {
                    if (rp.hash == stH) {
                        std::snprintf(g_slowHudCache.radioStationName, sizeof(g_slowHudCache.radioStationName), "%s", rp.label);
                        break;
                    }
                }
            }

            g_slowHudCache.poolPeds = shades::engine::pools::getLiveCount(0);
            g_slowHudCache.poolVehs = shades::engine::pools::getLiveCount(1);
            g_slowHudCache.poolObjs = shades::engine::pools::getLiveCount(2);
            g_slowHudCache.streamReqs = N::STREAMING::GET_NUMBER_OF_STREAMING_REQUESTS();
            g_slowHudCache.nativeCount = shviGetNativeCount();
        }
        g_slowHudCache.poolsReady = poolsReady;
        g_slowHudCache.scriptTicks = shviGetTickCount();
    }

    snap = g_slowHudCache;
    snap.espItems.clear();
    snap.radarDots.clear();
    snap.px = pPos.x; snap.py = pPos.y; snap.pz = pPos.z;
    snap.inVehicle = inVeh;
    float hRad = inVeh ? N::ENTITY::GET_ENTITY_HEADING(moveEnt) : pHeadNow;
    snap.headingDeg = std::fmod(hRad * (180.0f / kPi) + 360.0f, 360.0f);
    if (FG_SCOPE(s.showMiniHud); s.showMiniHud || menuOpenNow) {
        snap.speedMps = N::ENTITY::GET_ENTITY_SPEED(moveEnt);
        if (inVeh) {
            snap.vehEngHp = std::clamp(N::VEHICLE::GET_VEHICLE_ENGINE_HEALTH(veh) * 100.0f, 0.0f, 100.0f);
            snap.vehBodyHp = std::clamp(N::VEHICLE::GET_VEHICLE_BODY_HEALTH(veh) * 100.0f, 0.0f, 100.0f);
        } else {
            snap.hp = N::ENTITY::GET_ENTITY_HEALTH(player);
            snap.maxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(player);
            snap.armour = N::PED::GET_PED_ARMOUR(player);
            snap.stamina = N::PED::GET_PED_STAMINA(player);
            snap.maxStamina = N::PED::GET_PED_MAX_STAMINA(player);
        }
    }

    // Aimed Entity Inspector
    if (FG_SCOPE(s.showAimInspector); s.showAimInspector) {
        Entity aimed{};
        if (N::PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(0, &aimed) && aimed.valid() && N::ENTITY::DOES_ENTITY_EXIST(aimed)) {
            snap.hasAimedEntity = true;
            snap.aimedModelHash = N::ENTITY::GET_ENTITY_MODEL(aimed);
            snap.aimedType = N::ENTITY::GET_ENTITY_TYPE(aimed);
            snap.aimedHp = N::ENTITY::GET_ENTITY_HEALTH(aimed);
            snap.aimedMaxHp = N::ENTITY::GET_ENTITY_MAX_HEALTH(aimed);
            snap.aimedDist = vLen(vSub(N::ENTITY::GET_ENTITY_COORDS(aimed, true), pPos));
            snap.aimedSpeed = N::ENTITY::GET_ENTITY_SPEED(aimed);
            const char* nm = resolveEntityDisplayName(aimed, snap.aimedType, snap.aimedModelHash);
            std::snprintf(snap.aimedName, sizeof(snap.aimedName), "%s", nm ? nm : "Entity");
        }
    }

    // Proximity Keypad Check (within 25m)
    if (FG_SCOPE(s.keypadProximityHud); s.keypadProximityHud) {
        float bestD = 25.0f;
        for (const auto& kp : data::kKeypads) {
            float d = vLen(vSub({ kp.x, kp.y, kp.z, 0 }, pPos));
            if (d < bestD) {
                bestD = d; snap.hasNearKeypad = true; snap.nearKeypadDist = d;
                std::snprintf(snap.nearKeypadLabel, sizeof(snap.nearKeypadLabel), "%s", kp.label);
                std::snprintf(snap.nearKeypadCode, sizeof(snap.nearKeypadCode), "%s", kp.code);
            }
        }
    }

    // Tactical Radar Dots
    if (FG_SCOPE(s.showTacticalRadar); s.showTacticalRadar) {
        float ch = std::cos(hRad), sh = std::sin(hRad);
        auto addDot = [&](Vec3 ep, int kind) {
            float dx = ep.x - pPos.x, dy = ep.y - pPos.y;
            float rx = (dx * ch + dy * sh) / 65.0f;
            float ry = (-dx * sh + dy * ch) / 65.0f;
            if (rx * rx + ry * ry <= 1.0f) snap.radarDots.push_back({ rx, ry, kind });
        };
        for (int i = 0; i < pedN && snap.radarDots.size() < 48; ++i) {
            Ped p(pedBuf[i]);
            if (p != player && N::ENTITY::DOES_ENTITY_EXIST(p) && !N::ENTITY::IS_ENTITY_DEAD(p))
                addDot(N::ENTITY::GET_ENTITY_COORDS(p, true), N::PED::GET_IS_ANIMAL(p) ? 2 : 0);
        }
        for (int i = 0; i < vehN && snap.radarDots.size() < 72; ++i) {
            Vehicle v(vehBuf[i]);
            if (v != veh && N::ENTITY::DOES_ENTITY_EXIST(v))
                addDot(N::ENTITY::GET_ENTITY_COORDS(v, true), 1);
        }
    }

    // DX12 ESP Projection + OOTB Sprite ESP
    if (FG_SCOPE(s.espPeds); s.espPeds || s.espVehicles || s.espItems || s.espWildlife) {
        float vp[16]{};
        if (shviGetRenderViewProj(vp)) {
            if (FG_SCOPE(s.espPeds); s.espPeds || s.espWildlife) {
                for (int i = 0; i < pedN && snap.espItems.size() < 64; ++i) {
                    Ped p(pedBuf[i]);
                    if (p == player || !N::ENTITY::DOES_ENTITY_EXIST(p) || N::ENTITY::IS_ENTITY_DEAD(p)) continue;
                    uint64_t mh = N::ENTITY::GET_ENTITY_MODEL(p);
                    data::AnimalRarity rar = data::AnimalRarity::Normal;
                    bool isAn = N::PED::GET_IS_ANIMAL(p) || (data::lookupAnimal(mh) != nullptr);
                    if (isAn && !s.espWildlife) continue;
                    if (!isAn && !s.espPeds) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(p, true);
                    float d = vLen(vSub(ep, pPos));
                    if (d > s.espMaxDist) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d;
                        const char* nm = resolveEntityDisplayName(p, 1, mh, &rar);
                        ei.kind = isAn ? (rar != data::AnimalRarity::Normal ? 3 : 2) : 0;
                        if (rar == data::AnimalRarity::Legendary) std::snprintf(ei.label, sizeof(ei.label), "[LEG] %s", nm ? nm : "Animal");
                        else if (rar == data::AnimalRarity::Mutated) std::snprintf(ei.label, sizeof(ei.label), "[MUT] %s", nm ? nm : "Animal");
                        else std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "NPC");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            uint32_t tex = isAn ? N::TXD::kBlipTarget : N::TXD::kBlipHeart;
                            int cr = (ei.kind == 3) ? 255 : (isAn ? 80 : 122);
                            int cg = (ei.kind == 3) ? 210 : (isAn ? 220 : 186);
                            int cb = (ei.kind == 3) ? 40 : (isAn ? 164 : 164);
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, tex, nx, ny, 0.012f, 0.021f, 0.0f, cr, cg, cb, 220);
                        }
                    }
                }
            }
            if (FG_SCOPE(s.espVehicles); s.espVehicles) {
                for (int i = 0; i < vehN && snap.espItems.size() < 96; ++i) {
                    Vehicle v(vehBuf[i]);
                    if (v == veh || !N::ENTITY::DOES_ENTITY_EXIST(v)) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(v, true);
                    float d = vLen(vSub(ep, pPos));
                    if (d > s.espMaxDist) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d; ei.kind = 1;
                        const char* nm = resolveEntityDisplayName(v, 2, N::ENTITY::GET_ENTITY_MODEL(v));
                        std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "Vehicle");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipCar, nx, ny, 0.013f, 0.022f, 0.0f, 56, 189, 248, 220);
                        }
                    }
                }
            }
            if (FG_SCOPE(s.espItems); s.espItems) {
                for (int i = 0; i < objN && snap.espItems.size() < 120; ++i) {
                    Object o(objBuf[i]);
                    if (!N::ENTITY::DOES_ENTITY_EXIST(o) || N::ENTITY::IS_ENTITY_FULLY_LOOTED(o)) continue;
                    const char* nm = data::lookupLootByModel(N::ENTITY::GET_ENTITY_MODEL(o));
                    if (FG_SCOPE(s.espNamedLootOnly); s.espNamedLootOnly && !nm) continue;
                    Vec3 ep = N::ENTITY::GET_ENTITY_COORDS(o, false);
                    float d = vLen(vSub(ep, pPos));
                    if (d > std::min(80.0f, s.espMaxDist)) continue;
                    float nx = 0, ny = 0;
                    if (worldToScreenNorm(vp, ep, nx, ny)) {
                        EspItem ei; ei.sx = nx; ei.sy = ny; ei.dist = d; ei.kind = 4;
                        std::snprintf(ei.label, sizeof(ei.label), "%s", nm ? nm : "Item");
                        snap.espItems.push_back(ei);
                        if (s.espDrawModeIdx >= 1 && N::TXD::HAS_STREAMED_TXD_LOADED(N::TXD::kTxdBlip)) {
                            N::GRAPHICS::DRAW_SPRITE_UV(N::TXD::kTxdBlip, N::TXD::kBlipChest, nx, ny, 0.012f, 0.021f, 0.0f, 250, 204, 21, 220);
                        }
                    }
                }
            }
        }
    }
}

} // namespace shades::features::esp_hud
