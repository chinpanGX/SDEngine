#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // シーンに 1 つ持つ描画の設定（Unity の RenderSettings。クラス ID 104。FR-LGT-01）。
    // Sky の種類は Physically Based Sky だけなので持たない。
    struct RenderSettings
    {
        // Sun Source。ライトを持つ GameObject の fileID（EntityFileId）。0 は空。
        // 参照先が消えても値を残す。同じ GUID のエンティティが戻れば、また解決できる（D-DOC-107）。
        int64_t sun_file_id = 0;
        // SH9 の拡散の倍率（Unity の Environment Lighting の Intensity Multiplier）。
        float ambient_intensity = 1.0f;
        // 鏡面の IBL と Reflection Probe の倍率（Unity の Environment Reflections の Intensity Multiplier）。
        float reflection_intensity = 1.0f;

        friend bool operator==(const RenderSettings&, const RenderSettings&) = default;
    };

    // Unity と同じ範囲（Intensity Multiplier は 0〜8、Reflections の Intensity Multiplier は 0〜1）。
    inline constexpr float MAX_AMBIENT_INTENSITY = 8.0f;
    inline constexpr float MAX_REFLECTION_INTENSITY = 1.0f;
}
