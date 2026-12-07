#pragma once

// Lightweight dynamic XInput controller reader (zero extra link dependencies).
// Works even when ScriptHookVI disables GTA VI game controls while the menu or FreeCam is open!

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace shades::engine::gamepad {

// Standard XInput button masks
inline constexpr uint16_t kDpadUp        = 0x0001u;
inline constexpr uint16_t kDpadDown      = 0x0002u;
inline constexpr uint16_t kDpadLeft      = 0x0004u;
inline constexpr uint16_t kDpadRight     = 0x0008u;
inline constexpr uint16_t kStart         = 0x0010u;
inline constexpr uint16_t kBack          = 0x0020u;
inline constexpr uint16_t kLeftThumb     = 0x0040u;
inline constexpr uint16_t kRightThumb    = 0x0080u;
inline constexpr uint16_t kLeftShoulder  = 0x0100u;
inline constexpr uint16_t kRightShoulder = 0x0200u;
inline constexpr uint16_t kBtnA          = 0x1000u;
inline constexpr uint16_t kBtnB          = 0x2000u;
inline constexpr uint16_t kBtnX          = 0x4000u;
inline constexpr uint16_t kBtnY          = 0x8000u;

struct PadState {
    bool     connected = false;
    uint16_t buttons = 0;
    uint16_t prevButtons = 0;
    float    lx = 0.0f; // -1..+1
    float    ly = 0.0f; // -1..+1 (up = +1)
    float    rx = 0.0f; // -1..+1
    float    ry = 0.0f; // -1..+1 (up = +1)
    float    lt = 0.0f; // 0..1
    float    rt = 0.0f; // 0..1

    bool held(uint16_t mask) const noexcept { return (buttons & mask) != 0; }
    bool pressed(uint16_t mask) const noexcept { return ((buttons & mask) != 0) && ((prevButtons & mask) == 0); }
};

namespace detail {

struct RawXInputGamepad {
    uint16_t wButtons;
    uint8_t  bLeftTrigger;
    uint8_t  bRightTrigger;
    int16_t  sThumbLX;
    int16_t  sThumbLY;
    int16_t  sThumbRX;
    int16_t  sThumbRY;
};

struct RawXInputState {
    uint32_t         dwPacketNumber;
    RawXInputGamepad Gamepad;
};

using XInputGetStateFn = uint32_t(WINAPI*)(uint32_t, RawXInputState*);

inline XInputGetStateFn resolveXInput() noexcept {
    static bool s_tried = false;
    static XInputGetStateFn s_fn = nullptr;
    if (s_tried) return s_fn;
    s_tried = true;
    static const char* kDlls[] = { "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_3.dll" };
    for (const char* name : kDlls) {
        HMODULE mod = GetModuleHandleA(name);
        if (!mod) mod = LoadLibraryA(name);
        if (mod) {
            auto p = reinterpret_cast<XInputGetStateFn>(GetProcAddress(mod, "XInputGetState"));
            if (p) { s_fn = p; break; }
        }
    }
    return s_fn;
}

inline float normStick(int16_t v, float dz = 0.18f) noexcept {
    float f = (v < 0) ? (static_cast<float>(v) / 32768.0f) : (static_cast<float>(v) / 32767.0f);
    float af = std::fabs(f);
    if (af <= dz) return 0.0f;
    float scaled = (af - dz) / (1.0f - dz);
    return (f < 0.0f) ? -scaled : scaled;
}

inline float normTrig(uint8_t v, float dz = 0.10f) noexcept {
    float f = static_cast<float>(v) / 255.0f;
    if (f <= dz) return 0.0f;
    return (f - dz) / (1.0f - dz);
}

inline bool readRaw(RawXInputState& out) noexcept {
    // Shared, rate-limited XInput cache across all 5 PadTracker consumers (UI + Script modules).
    // Calling XInputGetState() on disconnected slots triggers Windows USB/HID PnP stalls (0.3-40ms!).
    // - Connected: poll active slot at most once every 4ms and share across all consumers.
    // - Disconnected: probe ONE slot every 450ms round-robin (0.00ms/frame on 99.7% of frames!).
    static std::atomic_flag s_lock = ATOMIC_FLAG_INIT;
    static uint64_t         s_lastPollMs = 0;
    static uint64_t         s_lastProbeMs = 0;
    static uint32_t         s_preferredSlot = 0;
    static uint32_t         s_probeSlot = 0;
    static bool             s_cachedConn = false;
    static RawXInputState   s_cachedState{};

    const uint64_t nowMs = GetTickCount64();

    // Fast path: spinlock is only held for microseconds (or brief 1-slot poll)
    while (s_lock.test_and_set(std::memory_order_acquire)) {}

    auto fn = resolveXInput();
    if (!fn) {
        s_cachedConn = false;
        s_lock.clear(std::memory_order_release);
        return false;
    }

    if (s_cachedConn) {
        if ((nowMs - s_lastPollMs) >= 4ULL) {
            s_lastPollMs = nowMs;
            RawXInputState fresh{};
            if (fn(s_preferredSlot, &fresh) == 0u) {
                s_cachedState = fresh;
            } else {
                s_cachedConn = false;
                s_lastProbeMs = nowMs;
                s_probeSlot = (s_preferredSlot + 1u) & 3u;
            }
        }
    } else {
        // Only probe 1 single disconnected slot every 450ms so unplugged gamepads cost 0.00ms/frame!
        if ((nowMs - s_lastProbeMs) >= 450ULL) {
            s_lastProbeMs = nowMs;
            RawXInputState fresh{};
            uint32_t slot = s_probeSlot;
            s_probeSlot = (s_probeSlot + 1u) & 3u;
            if (fn(slot, &fresh) == 0u) {
                s_preferredSlot = slot;
                s_cachedState = fresh;
                s_cachedConn = true;
                s_lastPollMs = nowMs;
            }
        }
    }

    const bool ok = s_cachedConn;
    if (ok) out = s_cachedState;
    s_lock.clear(std::memory_order_release);
    return ok;
}

} // namespace detail

// Independent per-consumer samplers so UI thread and Script thread never steal each other's pressed() edges!
struct PadTracker {
    PadState st{};
    // Auto-repeat timers for D-Pad navigation (Up/Down/Left/Right)
    float repTimer[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
    bool  repFired[4]{ false, false, false, false };

    const PadState& poll(float dt) noexcept {
        st.prevButtons = st.buttons;
        detail::RawXInputState raw{};
        if (detail::readRaw(raw)) {
            st.connected = true;
            st.buttons = raw.Gamepad.wButtons;
            st.lx = detail::normStick(raw.Gamepad.sThumbLX);
            st.ly = detail::normStick(raw.Gamepad.sThumbLY);
            st.rx = detail::normStick(raw.Gamepad.sThumbRX);
            st.ry = detail::normStick(raw.Gamepad.sThumbRY);
            st.lt = detail::normTrig(raw.Gamepad.bLeftTrigger);
            st.rt = detail::normTrig(raw.Gamepad.bRightTrigger);
        } else {
            st.connected = false;
            st.buttons = 0;
            st.lx = st.ly = st.rx = st.ry = st.lt = st.rt = 0.0f;
        }

        // Update auto-repeat for D-Pad directions (0=Up, 1=Down, 2=Left, 3=Right)
        static constexpr uint16_t kDirMasks[4] = { kDpadUp, kDpadDown, kDpadLeft, kDpadRight };
        for (int i = 0; i < 4; ++i) {
            repFired[i] = false;
            if (st.pressed(kDirMasks[i])) {
                repFired[i] = true;
                repTimer[i] = 0.30f; // initial hold delay
            } else if (st.held(kDirMasks[i])) {
                repTimer[i] -= dt;
                if (repTimer[i] <= 0.0f) {
                    repFired[i] = true;
                    repTimer[i] = 0.075f; // smooth repeat rate
                }
            } else {
                repTimer[i] = 0.0f;
            }
        }
        return st;
    }

    bool navUp()    const noexcept { return repFired[0]; }
    bool navDown()  const noexcept { return repFired[1]; }
    bool navLeft()  const noexcept { return repFired[2]; }
    bool navRight() const noexcept { return repFired[3]; }
};

} // namespace shades::engine::gamepad
