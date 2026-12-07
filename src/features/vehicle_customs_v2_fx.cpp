#include "features/vehicle_customs_v2_fx.h"
#include "engine/rage_engine.h"
#include "natives.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace shvi;
namespace N = shvi::natives;
namespace R = shades::engine::rage;

namespace shades::features::vehicle_customs_v2 {

struct VehModCatDef {
    const char* name;
    uint32_t    hash;
};

static const VehModCatDef kModCategories[] = {
    { "Spoiler",          0x8CB81681u },
    { "Front Bumper",     0xE7A4B1F5u },
    { "Rear Bumper",      0x8D48FD33u },
    { "Skirts",           0xA0E3AB7Fu },
    { "Exhaust",          0x80116E55u },
    { "Hood / Bonnet",    0x659DA09Bu },
    { "Trunk / Boot",     0xB55E9119u },
    { "Roof",             0xBC96A7E5u },
    { "Grill",            0xF7DF3BD4u },
    { "Splitter",         0x473DDC0Cu },
    { "Wings / Fenders",  0xEF9F3DC2u },
    { "Left Wing",        0x15C4CA9Bu },
    { "Right Wing",       0x32418394u },
    { "Doors",            0x87C4912Bu },
    { "Snorkel",          0x661831ADu },
    { "Plaques",          0xA49E0F7Du },
    { "Alarm",            0x02C719ADu },
    { "Livery",           0x805D8F10u },
    { "Sticker",          0x22C10B34u },
    { "Rims",             0x5FBD8E4Du },
    { "Wheels",           0x975AC445u },
    { "Tyres",            0x85BE39BEu },
    { "Windows / Tint",   0xBF7DCC43u },
    { "Engine",           0x1324C9DAu },
    { "Brakes",           0x3A25339Au },
    { "Suspension",       0xE6DE018Fu },
    { "Transmission",     0x03BC4FB4u },
    { "Chassis",          0xD418625Eu },
    { "Seats",            0xF977AF0Du },
    { "Speakers",         0x172FEB5Au },
    { "Wing Mirrors",     0x170C3D78u },
    { "Aerials",          0xEE6777A4u },
    { "Tracker",          0x8C570222u },
    { "Immobilizer",      0x6FBC4A1Bu }
};

const std::vector<const char*>& modCategoryLabels() {
    static std::vector<const char*> k;
    if (k.empty()) {
        for (const auto& c : kModCategories) k.push_back(c.name);
    }
    return k;
}

namespace {

static float g_hue = 0.0f;
static float g_rainbowAccum = 0.0f;
static int   g_maintTick = 0;
static float g_prevGripMult = 1.0f;
static bool  g_prevNeonL = false, g_prevNeonR = false, g_prevNeonF = false, g_prevNeonB = false;

static void hsvToRgb(float h, uint8_t& r, uint8_t& g, uint8_t& b) {
    h = std::fmod(h, 1.0f);
    if (h < 0.0f) h += 1.0f;
    float s = h * 6.0f;
    int   i = static_cast<int>(s) % 6;
    float f = s - std::floor(s);
    float rf = 0, gf = 0, bf = 0;
    switch (i) {
        case 0: rf = 1.0f; gf = f;       bf = 0.0f; break;
        case 1: rf = 1.0f - f; gf = 1.0f; bf = 0.0f; break;
        case 2: rf = 0.0f; gf = 1.0f;    bf = f; break;
        case 3: rf = 0.0f; gf = 1.0f - f; bf = 1.0f; break;
        case 4: rf = f;    gf = 0.0f;    bf = 1.0f; break;
        default: rf = 1.0f; gf = 0.0f;   bf = 1.0f - f; break;
    }
    r = static_cast<uint8_t>(rf * 255.0f);
    g = static_cast<uint8_t>(gf * 255.0f);
    b = static_cast<uint8_t>(bf * 255.0f);
}

} // namespace

void tick(ShadesState& s, Vehicle veh, bool inVeh, float ft) {
    if (!inVeh) return;
    void* curVeh = R::getCurrentVehicle();
    if (!curVeh) return;

    // 30 Hz smooth direct shader Rainbow Paint & Rainbow Neon
    if (s.v2VehRainbowDirect || s.v2VehRainbowSec || s.v2VehRainbowNeon) {
        g_rainbowAccum += ft;
        if (g_rainbowAccum >= 0.033f) {
            g_hue = std::fmod(g_hue + g_rainbowAccum * 0.22f * std::max(0.2f, s.vehRainbowSpeed), 1.0f);
            g_rainbowAccum = 0.0f;
            uint8_t r = 0, g = 0, b = 0;
            hsvToRgb(g_hue, r, g, b);
            if (s.v2VehRainbowDirect) R::vehSetPrimaryRgb(curVeh, r, g, b);
            if (s.v2VehRainbowSec) {
                uint8_t r2 = 0, g2 = 0, b2 = 0;
                hsvToRgb(g_hue + 0.5f, r2, g2, b2);
                R::vehSetSecondaryRgb(curVeh, r2, g2, b2);
            }
            if (s.v2VehRainbowNeon) {
                R::vehSetNeonRgb(curVeh, r, g, b);
            }
        }
    }

    // Apply per-channel neon toggle changes immediately
    if (s.v2NeonLeft != g_prevNeonL || s.v2NeonRight != g_prevNeonR ||
        s.v2NeonFront != g_prevNeonF || s.v2NeonBack != g_prevNeonB)
    {
        g_prevNeonL = s.v2NeonLeft; g_prevNeonR = s.v2NeonRight;
        g_prevNeonF = s.v2NeonFront; g_prevNeonB = s.v2NeonBack;
        R::vehSetNeonChannels(ShviGuid{ veh.lo, veh.hi }, s.v2NeonLeft, s.v2NeonRight, s.v2NeonFront, s.v2NeonBack);
        R::vehSetNeonRgb(curVeh, (uint8_t)s.v2NeonR, (uint8_t)s.v2NeonG, (uint8_t)s.v2NeonB);
    }

    // Direct Tire Grip Multiplier
    if (std::fabs(s.v2VehGripMult - g_prevGripMult) > 0.02f || std::fabs(s.v2VehGripMult - 1.0f) > 0.02f) {
        R::vehSetGripMult(ShviGuid{ veh.lo, veh.hi }, std::clamp(s.v2VehGripMult, 0.2f, 5.0f));
        g_prevGripMult = s.v2VehGripMult;
    }

    // Periodic maintenance (every ~30 ticks): Direct Infinite Fuel, Auto-Disable Tracker, Auto-Unlock Exclusive
    if (++g_maintTick >= 30) {
        g_maintTick = 0;
        if (s.v2VehInfFuelDirect || s.vehInfFuel) R::vehRefillAllFuel(curVeh);
        if (s.v2AutoDisableTracker)               R::vehDisableTracker(curVeh);
        if (s.v2AutoUnlockExclusive) {
            R::vehClearExclusiveDrivers(curVeh);
            R::vehSetDoorsLockedDirect(curVeh, 1u);
        }
    }
}

bool handleAction(ActionId act, ShadesState& s, Vehicle veh, bool inVeh) {
    void* curVeh = R::getCurrentVehicle();
    if (!inVeh || !curVeh) {
        switch (act) {
            case ActionId::V2VehApplyPriRgb:
            case ActionId::V2VehApplySecRgb:
            case ActionId::V2VehApplyNeon:
            case ActionId::V2VehApplyLivery:
            case ActionId::V2VehRefillFuel:
            case ActionId::V2VehDisableTracker:
            case ActionId::V2VehUnlockExclusive:
            case ActionId::V2VehRemoveModCat:
                pushToast("Enter a vehicle first");
                return true;
            default:
                return false;
        }
    }

    switch (act) {
        case ActionId::V2VehApplyPriRgb: {
            bool ok = R::vehSetPrimaryRgb(curVeh,
                (uint8_t)std::clamp(s.v2VehPriR, 0, 255),
                (uint8_t)std::clamp(s.v2VehPriG, 0, 255),
                (uint8_t)std::clamp(s.v2VehPriB, 0, 255));
            pushToast(ok ? "Applied Direct Primary RGB Paint!" : "Primary shader RGB unavailable on this vehicle");
            return true;
        }
        case ActionId::V2VehApplySecRgb: {
            bool ok = R::vehSetSecondaryRgb(curVeh,
                (uint8_t)std::clamp(s.v2VehSecR, 0, 255),
                (uint8_t)std::clamp(s.v2VehSecG, 0, 255),
                (uint8_t)std::clamp(s.v2VehSecB, 0, 255));
            pushToast(ok ? "Applied Direct Secondary RGB Paint!" : "Secondary shader RGB unavailable");
            return true;
        }
        case ActionId::V2VehApplyNeon: {
            bool any = s.v2NeonLeft || s.v2NeonRight || s.v2NeonFront || s.v2NeonBack;
            if (!any) {
                s.v2NeonLeft = s.v2NeonRight = s.v2NeonFront = s.v2NeonBack = true;
                std::lock_guard<std::mutex> lk(g_mutex);
                g_state.v2NeonLeft = g_state.v2NeonRight = g_state.v2NeonFront = g_state.v2NeonBack = true;
            }
            R::vehSetNeonChannels(ShviGuid{ veh.lo, veh.hi }, s.v2NeonLeft, s.v2NeonRight, s.v2NeonFront, s.v2NeonBack);
            R::vehSetNeonRgb(curVeh,
                (uint8_t)std::clamp(s.v2NeonR, 0, 255),
                (uint8_t)std::clamp(s.v2NeonG, 0, 255),
                (uint8_t)std::clamp(s.v2NeonB, 0, 255));
            pushToast("Applied Underglow Neon Channels & RGB!");
            return true;
        }
        case ActionId::V2VehApplyLivery: {
            int liv = std::clamp(s.v2VehLiveryIdx, -1, 31);
            bool ok = R::vehSetLiveryByte(ShviGuid{ veh.lo, veh.hi }, liv);
            pushToast(ok ? ("Applied Vehicle Livery #" + std::to_string(liv)) : "Vehicle livery not supported");
            return true;
        }
        case ActionId::V2VehRefillFuel: {
            bool ok = R::vehRefillAllFuel(curVeh);
            pushToast(ok ? "Refilled all vehicle fuel tanks to 100%!" : "Fuel component not present on vehicle");
            return true;
        }
        case ActionId::V2VehDisableTracker: {
            bool ok = R::vehDisableTracker(curVeh);
            R::vehRemoveModItem(ShviGuid{ veh.lo, veh.hi }, 0x8C570222u); // Tracker category hash
            pushToast(ok ? "Vehicle GPS Tracker Disabled!" : "Cleared tracker mod slot");
            return true;
        }
        case ActionId::V2VehUnlockExclusive: {
            R::vehClearExclusiveDrivers(curVeh);
            R::vehSetDoorsLockedDirect(curVeh, 1u);
            N::VEHICLE::SET_VEHICLE_DOORS_LOCKED(veh, 1);
            pushToast("Mission-locked / exclusive vehicle unlocked!");
            return true;
        }
        case ActionId::V2VehRemoveModCat: {
            constexpr int n = (int)(sizeof(kModCategories) / sizeof(kModCategories[0]));
            const auto& cat = kModCategories[std::clamp(s.v2VehModCatIdx, 0, n - 1)];
            bool ok = R::vehRemoveModItem(ShviGuid{ veh.lo, veh.hi }, cat.hash);
            pushToast(std::string(ok ? "Removed Mod Category: " : "Remove attempted: ") + cat.name);
            return true;
        }
        default:
            return false;
    }
}

void shutdown() {
    g_prevGripMult = 1.0f;
}

} // namespace shades::features::vehicle_customs_v2
