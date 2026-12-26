#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

namespace w2s {

struct Box2D {
    float x0;
    float y0;
    float x1;
    float y1;
};

// Projects a camera-relative 3D point (OpenGL column-major modelview & projection)
// into OpenGL bottom-left pixel coordinates. Returns false if behind the near plane.
inline bool ProjectPoint(
    float rx, float ry, float rz,
    const float modelView[16],
    const float projection[16],
    const int viewport[4],
    float& outX, float& outY)
{
    const float ex = modelView[0] * rx + modelView[4] * ry + modelView[8]  * rz + modelView[12];
    const float ey = modelView[1] * rx + modelView[5] * ry + modelView[9]  * rz + modelView[13];
    const float ez = modelView[2] * rx + modelView[6] * ry + modelView[10] * rz + modelView[14];
    const float ew = modelView[3] * rx + modelView[7] * ry + modelView[11] * rz + modelView[15];

    const float px = projection[0] * ex + projection[4] * ey + projection[8]  * ez + projection[12] * ew;
    const float py = projection[1] * ex + projection[5] * ey + projection[9]  * ez + projection[13] * ew;
    const float pw = projection[3] * ex + projection[7] * ey + projection[11] * ez + projection[15] * ew;

    if (!std::isfinite(pw) || pw <= 0.001f) {
        return false;
    }

    const float invW = 1.0f / pw;
    const float ndcX = px * invW;
    const float ndcY = py * invW;

    if (!std::isfinite(ndcX) || !std::isfinite(ndcY)) {
        return false;
    }

    outX = static_cast<float>(viewport[0]) + static_cast<float>(viewport[2]) * (ndcX * 0.5f + 0.5f);
    outY = static_cast<float>(viewport[1]) + static_cast<float>(viewport[3]) * (ndcY * 0.5f + 0.5f);
    return true;
}

// Projects an axis-aligned entity bounding box (feet at rx, ry, rz) to a 2D screen rectangle.
inline bool ProjectEntityBox(
    float rx, float ry, float rz,
    float width, float height,
    const float modelView[16],
    const float projection[16],
    const int viewport[4],
    Box2D& outBox)
{
    if (viewport[2] <= 0 || viewport[3] <= 0) return false;
    const float hw = width * 0.5f;

    const float xs[2] = { rx - hw, rx + hw };
    const float ys[2] = { ry,      ry + height };
    const float zs[2] = { rz - hw, rz + hw };

    float minX = (std::numeric_limits<float>::max)();
    float minY = (std::numeric_limits<float>::max)();
    float maxX = std::numeric_limits<float>::lowest();
    float maxY = std::numeric_limits<float>::lowest();

    int visibleCorners = 0;
    for (int ix = 0; ix < 2; ++ix) {
        for (int iy = 0; iy < 2; ++iy) {
            for (int iz = 0; iz < 2; ++iz) {
                float sx = 0.0f, sy = 0.0f;
                if (ProjectPoint(xs[ix], ys[iy], zs[iz], modelView, projection, viewport, sx, sy)) {
                    minX = (std::min)(minX, sx);
                    minY = (std::min)(minY, sy);
                    maxX = (std::max)(maxX, sx);
                    maxY = (std::max)(maxY, sy);
                    ++visibleCorners;
                }
            }
        }
    }

    if (visibleCorners < 8) return false;
    if (maxX < 0.0f || minX > static_cast<float>(viewport[2]) ||
        maxY < 0.0f || minY > static_cast<float>(viewport[3])) {
        return false;
    }

    outBox = { minX, minY, maxX, maxY };
    return true;
}

} // namespace w2s
