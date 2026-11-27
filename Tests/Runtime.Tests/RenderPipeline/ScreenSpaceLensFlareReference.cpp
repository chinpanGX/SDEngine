#include "RenderPipeline/ScreenSpaceLensFlareReference.h"

#include <cmath>

namespace SDEngine::Tests
{
    float LensFlareSampleScale(float index, float starting_position, float scale)
    {
        return std::pow(std::abs(index + starting_position), scale);
    }

    Float2 LensFlareGhostPosition(Float2 light_uv, float scale)
    {
        return Float2{0.5f + (light_uv.x - 0.5f) * scale, 0.5f + (light_uv.y - 0.5f) * scale};
    }

    std::vector<LensFlareGhostValues> MakeLensFlareGhostTestPoints()
    {
        std::vector<LensFlareGhostValues> points;
        for (const Float2 light : {Float2{0.5f, 0.5f}, Float2{0.45f, 0.55f}, Float2{0.6f, 0.4f}})
        {
            for (int index = 0; index < 3; ++index)
            {
                for (const float direction : {1.0f, -1.0f})
                {
                    points.push_back({light, static_cast<float>(index), 1.25f, 1.5f, direction});
                }
            }
        }
        return points;
    }
}
