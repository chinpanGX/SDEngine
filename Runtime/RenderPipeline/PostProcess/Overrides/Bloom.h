#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Bloom の最初の縮小の倍率（URP の Downscale）。値は宣言の順に 0 から明示する。
    enum class BloomDownscaleMode : int32_t
    {
        Half = 0,
        Quarter = 1,
    };

    // Bloom のぼかし方（URP の Filter）。値は宣言の順に 0 から明示する。
    enum class BloomFilterMode : int32_t
    {
        Gaussian = 0,
        Dual = 1,
        Kawase = 2,
    };

    // URP の Bloom。項目、既定値、範囲の出典は Unity 6.7 の URP のドキュメント。
    // URP 6.7 に Skip Iterations は無い。
    // 段の数の上限（Max Iterations）は、整数のパラメータの型がまだ無いので、実数で持って丸める。
    struct Bloom : VolumeComponent
    {
        MinFloatParameter threshold{0.9f, 0.0f};
        MinFloatParameter intensity{0.0f, 0.0f};
        ClampedFloatParameter scatter{0.7f, 0.0f, 1.0f};
        ColorParameter tint{Color{1.0f, 1.0f, 1.0f, 1.0f}, false, false};
        MinFloatParameter clamp{65472.0f, 0.0f}; // HDR で使える最大値（half の上限に近い値）
        BoolParameter high_quality_filtering{false};
        // shortcut: 名前を URP に合わせて持つだけで、描画はいつも Gaussian。Dual と Kawase を作るときに読む。
        EnumParameter<BloomFilterMode> filter{BloomFilterMode::Gaussian};
        EnumParameter<BloomDownscaleMode> downscale{BloomDownscaleMode::Half};
        ClampedFloatParameter max_iterations{6.0f, 1.0f, 10.0f};
        TextureParameter dirt_texture{};
        MinFloatParameter dirt_intensity{0.0f, 0.0f};

        // URP と同じ: Intensity が 0 より大きいときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
