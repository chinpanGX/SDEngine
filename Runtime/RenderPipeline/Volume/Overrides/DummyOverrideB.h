#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // DummyOverrideB の Enum のパラメータ用の列挙型（登録は DummyOverrideB.cpp）。
    enum class DummyBlendMode : int32_t
    {
        Add,
        Multiply,
        Screen,
    };

    // テスト用のダミーのオーバーライド（FR-VOL-03）。DummyOverrideA が持たない Enum、Texture、Curve、Vector2、Vector4
    // を持ち、 2 つ合わせて D-VOL-02 の 10 種類のパラメータをすべて持つ。描画には使わない。
    struct DummyOverrideB : VolumeComponent
    {
        EnumParameter<DummyBlendMode> mode{DummyBlendMode::Multiply};
        TextureParameter mask{};
        CurveParameter response;
        Vector2Parameter center{Vector2{0.5f, 0.5f}};
        Vector4Parameter tint{Vector4{1.0f, 0.0f, 0.5f, 0.25f}};
    };
}
