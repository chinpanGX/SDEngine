#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Inspector と Volume の確認に使う、テスト用のダミーのオーバーライド（FR-INS-06 の最小の形を、FR-VOL-03
    // で広げた。D-PH-17）。 DummyOverrideB と合わせて、D-VOL-02 の 9
    // 種類のパラメータ（Float、ClampedFloat、MinFloat、Color、Bool、Enum、 Texture、Curve、Vector2）をすべて持つ。A は
    // Float、Bool、ClampedFloat、MinFloat、Color。 本物のオーバーライドを足したあとも、Release でも Add Override
    // に出し続ける（D-PH-15）。描画には使わない。
    struct DummyOverrideA : VolumeComponent
    {
        FloatParameter strength{1.0f};
        BoolParameter flag{false};
        ClampedFloatParameter amount{0.5f, 0.0f, 1.0f};
        MinFloatParameter floor_value{0.25f, 0.0f};
        ColorParameter tint{Color{1.0f, 1.0f, 1.0f, 1.0f}, true, true};

        // パスを足すかどうかのテスト用の条件（FR-VOL-04）。URP の Bloom の intensity > 0 と同じ形で、パラメータは
        // strength だけを見る（flag は使わない）。
        [[nodiscard]] bool IsActive() const override
        {
            return this->active && this->strength.value > 0.0f;
        }
    };
}
