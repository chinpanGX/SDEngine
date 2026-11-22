#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Inspector の Volume の確認に使う、テスト用のダミーのオーバーライド（FR-INS-06 の最小の形。D-PH-17）。
    // Float と Bool のパラメータを 1 つずつ持つ。すぐ後ろの要件（FR-VOL-03）が DummyOverrideB を足して、9 種類の
    // パラメータに広げる。本物のオーバーライドを足したあとも、Add Override に出し続ける（D-PH-15）。
    // 描画には使わない。
    struct DummyOverrideA : VolumeComponent
    {
        FloatParameter strength{1.0f};
        BoolParameter flag{false};
    };
}
