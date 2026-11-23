#include "RenderPipeline/PbrNeutralReference.h"

#include <algorithm>

namespace SDEngine::Tests
{
    // 写した元: https://github.com/KhronosGroup/ToneMapping の PBR_Neutral/pbrNeutral.glsl
    //   取得日 2026-11-23、そのファイルを最後に変えたコミット f5dc101149fc5c85c0f9852fe2ba438853e8a7d1（2024-03-15）。
    // シェーダ側（Runtime/Shaders/PbrNeutral.hlsli）も同じ元から写したが、こちらは別に書き起こした CPU の実装で、
    // 2 つを比べて写し間違いを見つける。
    Float3 PbrNeutralReference(Float3 color)
    {
        const float start_compression = 0.8f - 0.04f;
        const float desaturation = 0.15f;

        const float x = std::min(color.x, std::min(color.y, color.z));
        const float offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
        color.x -= offset;
        color.y -= offset;
        color.z -= offset;

        const float peak = std::max(color.x, std::max(color.y, color.z));
        if (peak < start_compression)
        {
            return color;
        }

        const float d = 1.0f - start_compression;
        const float new_peak = 1.0f - d * d / (peak + d - start_compression);
        const float scale = new_peak / peak;
        color.x *= scale;
        color.y *= scale;
        color.z *= scale;

        const float g = 1.0f - 1.0f / (desaturation * (peak - new_peak) + 1.0f);
        // mix(color, new_peak * (1, 1, 1), g)
        return {color.x * (1.0f - g) + new_peak * g, color.y * (1.0f - g) + new_peak * g,
                color.z * (1.0f - g) + new_peak * g};
    }
}
