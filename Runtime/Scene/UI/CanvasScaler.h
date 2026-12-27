#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 並びと保存の値は、Unity の CanvasScaler.ScaleMode に合わせる。
    enum class CanvasScaleMode : int32_t
    {
        ConstantPixelSize = 0,
        ScaleWithScreenSize = 1,
    };

    // Canvas の UI の単位と px の比を決める。Canvas と同じエンティティに付ける。
    struct CanvasScaler
    {
        bool enabled = true;
        // ConstantPixelSize は、UI の 1 単位を 1 px にする。
        CanvasScaleMode ui_scale_mode = CanvasScaleMode::ConstantPixelSize;
        // ScaleWithScreenSize のとき、UI を作った画面の大きさ。
        Vector2 reference_resolution{1920.0f, 1080.0f};
        // 0 は幅、1 は高さに合わせる。あいだは対数で混ぜる。
        float match_width_or_height = 0.0f;
    };
}
