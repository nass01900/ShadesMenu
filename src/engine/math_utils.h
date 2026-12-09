#pragma once

// Shared 3D vector math, camera direction, color, and screen-projection utilities.
// Consolidates duplicated helpers across ShadesMenu feature modules.

#include "natives.h"
#include <cmath>

namespace shades::math {

using shvi::Vec3;

constexpr float kPi      = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;
constexpr float kRad2Deg = 180.0f / kPi;

inline Vec3 vAdd(Vec3 a, Vec3 b)   { return Vec3{ a.x + b.x, a.y + b.y, a.z + b.z, 0.0f }; }
inline Vec3 vSub(Vec3 a, Vec3 b)   { return Vec3{ a.x - b.x, a.y - b.y, a.z - b.z, 0.0f }; }
inline Vec3 vMul(Vec3 a, float s)  { return Vec3{ a.x * s,   a.y * s,   a.z * s,   0.0f }; }
inline Vec3 vScale(Vec3 a, float s){ return vMul(a, s); }
inline float vLenSq(Vec3 a)        { return a.x * a.x + a.y * a.y + a.z * a.z; }
inline float vLen(Vec3 a)          { return std::sqrt(vLenSq(a)); }
inline float vDist(Vec3 a, Vec3 b) { return vLen(vSub(a, b)); }
inline Vec3 vNorm(Vec3 a)          { float l = vLen(a); return (l > 0.0001f) ? vMul(a, 1.0f / l) : Vec3{ 0.0f, 1.0f, 0.0f, 0.0f }; }

inline Vec3 forwardFromHeading(float hDeg) {
    float r = hDeg * kDeg2Rad;
    return Vec3{ -std::sin(r), std::cos(r), 0.0f, 0.0f };
}

inline void hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
    h = std::fmod(std::fabs(h), 1.0f);
    float c = v * s;
    float x = c * (1.0f - std::fabs(std::fmod(h * 6.0f, 2.0f) - 1.0f));
    float m = v - c;
    float rr = 0.0f, gg = 0.0f, bb = 0.0f;
    int hi = (int)(h * 6.0f) % 6;
    switch (hi) {
        case 0: rr = c; gg = x; bb = 0; break;
        case 1: rr = x; gg = c; bb = 0; break;
        case 2: rr = 0; gg = c; bb = x; break;
        case 3: rr = 0; gg = x; bb = c; break;
        case 4: rr = x; gg = 0; bb = c; break;
        default: rr = c; gg = 0; bb = x; break;
    }
    r = rr + m; g = gg + m; b = bb + m;
}

// GET_GAMEPLAY_CAM_ROT(2) returns RADIANS in GTA VI (pitch=x, yaw=z).
inline Vec3 camForward() {
    Vec3 rot = shvi::natives::CAMERA::GET_GAMEPLAY_CAM_ROT(2);
    float rx = rot.x, rz = rot.z, cx = std::cos(rx);
    return Vec3{ -std::sin(rz) * cx, std::cos(rz) * cx, std::sin(rx), 0.0f };
}

inline Vec3 camForwardVec() { return camForward(); }
inline Vec3 camForwardRad() { return camForward(); }

inline bool worldToScreenNorm(const float vp[16], Vec3 p, float& outNx, float& outNy) {
    float cx = vp[0] * p.x + vp[4] * p.y + vp[8]  * p.z + vp[12];
    float cy = vp[1] * p.x + vp[5] * p.y + vp[9]  * p.z + vp[13];
    float cw = vp[3] * p.x + vp[7] * p.y + vp[11] * p.z + vp[15];
    if (cw < 0.05f) return false;
    float nx = cx / cw;
    float ny = cy / cw;
    if (nx < -1.15f || nx > 1.15f || ny < -1.15f || ny > 1.15f) return false;
    outNx = nx * 0.5f + 0.5f;
    outNy = 0.5f - ny * 0.5f;
    return true;
}

} // namespace shades::math
