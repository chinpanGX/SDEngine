#include "RenderPipeline/LensDistortionReference.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Tests
{
    namespace
    {
        // Devernay と Faugeras 2001 の FOV モデル。画角 fov のレンズで、歪みの無い半径から歪んだ半径へ。
        float DistortRadius(float undistorted, float fov)
        {
            return std::atan(2.0f * undistorted * std::tan(0.5f * fov)) / fov;
        }

        // 上の式を逆に解いたもの。歪んだ半径から歪みの無い半径へ。
        float UndistortRadius(float distorted, float fov)
        {
            return std::tan(distorted * fov) / (2.0f * std::tan(0.5f * fov));
        }

        // Intensity の 1% を 1.6 度の画角にし、1.6 度から 160 度で切る（LensDistortion.hlsli と同じ換算）。
        float FovFromIntensity(float intensity)
        {
            constexpr float RADIANS_PER_DEGREE = 3.14159265358979f / 180.0f;
            return std::clamp(160.0f * std::abs(intensity), 1.6f, 160.0f) * RADIANS_PER_DEGREE;
        }
    }

    Float2 DistortUvReference(const LensDistortionValues& values)
    {
        const float u = 0.5f + (values.point[0] - 0.5f) * values.scale;
        const float v = 0.5f + (values.point[1] - 0.5f) * values.scale;
        const float dx = (u - values.center[0]) * values.x_multiplier;
        const float dy = (v - values.center[1]) * values.y_multiplier;
        const float radius = std::hypot(dx, dy);
        if (radius < 1e-6f)
        {
            return Float2{u, v};
        }
        const float fov = FovFromIntensity(values.intensity);
        const float new_radius = values.intensity > 0.0f ? UndistortRadius(radius, fov) : DistortRadius(radius, fov);
        const float move = (new_radius - radius) / radius;
        return Float2{u + dx * move, v + dy * move};
    }

    std::vector<LensDistortionValues> MakeDistortionTestPoints()
    {
        std::vector<LensDistortionValues> points;
        for (const float intensity : {-1.0f, -0.5f, -0.1f, 0.1f, 0.5f, 1.0f})
        {
            for (const float scale : {1.0f, 0.5f, 1.5f})
            {
                for (int y = 0; y <= 4; ++y)
                {
                    for (int x = 0; x <= 4; ++x)
                    {
                        LensDistortionValues values;
                        values.point[0] = static_cast<float>(x) * 0.25f;
                        values.point[1] = static_cast<float>(y) * 0.25f;
                        values.intensity = intensity;
                        values.scale = scale;
                        values.x_multiplier = scale == 1.5f ? 0.5f : 1.0f;
                        values.center[0] = scale == 0.5f ? 0.4f : 0.5f;
                        points.push_back(values);
                    }
                }
            }
        }
        return points;
    }
}
