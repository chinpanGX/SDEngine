#include "RenderPipeline/LensDistortionReference.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Tests
{
    Float2 DistortUvReference(const LensDistortionValues& values)
    {
        constexpr float DEG_TO_RAD = 3.14159265358979f / 180.0f;
        const float scale_uv_x = (values.point[0] - 0.5f) * values.scale + 0.5f;
        const float scale_uv_y = (values.point[1] - 0.5f) * values.scale + 0.5f;
        const float rx = values.x_multiplier * (scale_uv_x - values.center[0]);
        const float ry = values.y_multiplier * (scale_uv_y - values.center[1]);
        const float ru = std::sqrt(rx * rx + ry * ry);
        if (ru < 1e-6f)
        {
            return Float2{scale_uv_x, scale_uv_y};
        }
        const float amount = values.intensity * 100.0f;
        const float theta = std::min(160.0f, 1.6f * std::max(std::abs(amount), 1.0f)) * DEG_TO_RAD;
        const float sigma = 2.0f * std::tan(theta * 0.5f);
        const float factor =
            values.intensity > 0.0f ? std::tan(ru * theta) / (ru * sigma) : (1.0f / theta) * std::atan(ru * sigma) / ru;
        return Float2{scale_uv_x + rx * (factor - 1.0f), scale_uv_y + ry * (factor - 1.0f)};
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
