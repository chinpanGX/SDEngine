#include "pch.h"
#include "Scene/UI/UiLayoutMath.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        struct AxisPlacement
        {
            float min = 0.0f;
            float size = 0.0f;
            float position = 0.0f;
        };

        AxisPlacement PlaceAxis(float parent_min, float parent_size, float anchor_min, float anchor_max,
                                float anchored_position, float size_delta, float pivot) noexcept
        {
            const float low = parent_min + parent_size * anchor_min;
            const float high = parent_min + parent_size * anchor_max;
            const float size = (high - low) + size_delta;
            return {-pivot * size, size, low + (high - low) * pivot + anchored_position};
        }
    }

    UiRectPlacement ComputeUiRect(const UiRect& parent, const RectTransform& value) noexcept
    {
        const AxisPlacement x = PlaceAxis(parent.min.x, parent.size.x, value.anchor_min.x, value.anchor_max.x,
                                          value.anchored_position.x, value.size_delta.x, value.pivot.x);
        const AxisPlacement y = PlaceAxis(parent.min.y, parent.size.y, value.anchor_min.y, value.anchor_max.y,
                                          value.anchored_position.y, value.size_delta.y, value.pivot.y);
        return {UiRect{{x.min, y.min}, {x.size, y.size}}, {x.position, y.position}};
    }

    float ComputeCanvasScale(const CanvasScaler* scaler, UiScreenSize screen) noexcept
    {
        if (scaler == nullptr || !scaler->enabled || scaler->ui_scale_mode != CanvasScaleMode::ScaleWithScreenSize)
        {
            return 1.0f;
        }
        const Vector2 reference = scaler->reference_resolution;
        // NaN は比較が偽になるので、ここで外れる。
        const bool is_reference_valid =
            reference.x > 0.0f && reference.y > 0.0f && std::isfinite(reference.x) && std::isfinite(reference.y);
        if (!is_reference_valid || screen.width == 0 || screen.height == 0)
        {
            return 1.0f;
        }
        // NaN は 0 にする（比較が偽になる）。
        const float match = scaler->match_width_or_height > 0.0f ? std::min(scaler->match_width_or_height, 1.0f) : 0.0f;
        // 幅と高さの倍率を、対数で混ぜる（Unity の Match Width Or Height と同じ）。線形だと、横長と縦長で偏る。
        const float log_width = std::log2(static_cast<float>(screen.width) / reference.x);
        const float log_height = std::log2(static_cast<float>(screen.height) / reference.y);
        const float scale = std::exp2(log_width + (log_height - log_width) * match);
        // 極端に小さい Reference Resolution で桁があふれたときも、あとの割り算を有限に保つ。
        return std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
    }
}
