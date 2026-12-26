#pragma once

#include <algorithm>
#include <cmath>

namespace aim_math {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kRad2Deg = 180.0f / kPi;

inline float WrapAngle180(float deg) {
    deg = std::fmod(deg + 180.0f, 360.0f);
    if (deg < 0.0f) deg += 360.0f;
    return deg - 180.0f;
}

inline void ComputeMinecraftAngles(
    double srcX, double srcY, double srcZ,
    double dstX, double dstY, double dstZ,
    float& outYaw, float& outPitch)
{
    const double dx = dstX - srcX;
    const double dy = dstY - srcY;
    const double dz = dstZ - srcZ;
    const double horiz = std::sqrt(dx * dx + dz * dz);

    outYaw = static_cast<float>(std::atan2(-dx, dz) * kRad2Deg);
    outPitch = static_cast<float>(-std::atan2(dy, horiz) * kRad2Deg);
    outPitch = (std::max)(-89.9f, (std::min)(89.9f, outPitch));
}

inline float AngularDistanceDeg(float curYaw, float curPitch, float tgtYaw, float tgtPitch) {
    const float dyaw = WrapAngle180(tgtYaw - curYaw);
    const float dpitch = tgtPitch - curPitch;
    return std::sqrt(dyaw * dyaw + dpitch * dpitch);
}

inline void StepSmoothAngles(
    float curYaw, float curPitch,
    float tgtYaw, float tgtPitch,
    float smooth,
    float& outYaw, float& outPitch)
{
    if (smooth <= 1.05f) {
        outYaw = tgtYaw;
        outPitch = tgtPitch;
        return;
    }
    const float dyaw = WrapAngle180(tgtYaw - curYaw);
    const float dpitch = tgtPitch - curPitch;
    outYaw = curYaw + dyaw / smooth;
    outPitch = (std::max)(-89.9f, (std::min)(89.9f, curPitch + dpitch / smooth));
}

inline bool RayIntersectsAABB(
    double ox, double oy, double oz,
    float yawDeg, float pitchDeg,
    double minX, double minY, double minZ,
    double maxX, double maxY, double maxZ,
    double maxDist,
    double& outDist)
{
    constexpr double kDeg2Rad = 3.14159265358979323846 / 180.0;
    const double yr = static_cast<double>(yawDeg) * kDeg2Rad;
    const double pr = static_cast<double>(pitchDeg) * kDeg2Rad;
    const double cp = std::cos(pr);
    const double dx = -std::sin(yr) * cp;
    const double dy = -std::sin(pr);
    const double dz = std::cos(yr) * cp;

    double tmin = 0.0;
    double tmax = maxDist;

    auto slab = [&](double o, double d, double bmin, double bmax) -> bool {
        if (std::abs(d) < 1e-9) {
            return o >= bmin && o <= bmax;
        }
        double t1 = (bmin - o) / d;
        double t2 = (bmax - o) / d;
        if (t1 > t2) std::swap(t1, t2);
        tmin = (std::max)(tmin, t1);
        tmax = (std::min)(tmax, t2);
        return tmin <= tmax;
    };

    if (!slab(ox, dx, minX, maxX)) return false;
    if (!slab(oy, dy, minY, maxY)) return false;
    if (!slab(oz, dz, minZ, maxZ)) return false;
    if (tmin < 0.0 || tmin > maxDist) return false;
    outDist = tmin;
    return true;
}

} // namespace aim_math
