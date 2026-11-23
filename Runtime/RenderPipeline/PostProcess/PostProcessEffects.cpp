#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessEffects.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ChromaticAberration.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"
#include "RenderPipeline/PostProcess/Overrides/Vignette.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    BloomPlan MakeBloomPlan(const VolumeStack& stack, uint32_t width, uint32_t height)
    {
        BloomPlan plan;
        if (!stack.IsActive<Bloom>())
        {
            return plan;
        }
        const Bloom& bloom = stack.Get<Bloom>();
        const uint32_t shift = bloom.downscale.value == BloomDownscaleMode::Quarter ? 2 : 1;
        plan.base_width = std::max(width >> shift, 1u);
        plan.base_height = std::max(height >> shift, 1u);
        // URP と同じ: 長い辺の log2 から 1 を引いた段の数を、Max Iterations で止める。
        const float longest = static_cast<float>(std::max(plan.base_width, plan.base_height));
        const int iterations = static_cast<int>(std::floor(std::log2(longest) - 1.0f));
        const int max_iterations = static_cast<int>(std::lround(bloom.max_iterations.value));
        plan.levels = static_cast<uint32_t>(std::clamp(iterations, 1, std::max(max_iterations, 1)));
        plan.threshold = bloom.threshold.value;
        plan.clamp = bloom.clamp.value;
        plan.scatter = bloom.scatter.value;
        plan.high_quality = bloom.high_quality_filtering.value;
        return plan;
    }

    void FillUberEffects(const VolumeStack& stack, const BloomPlan& bloom_plan, UberConstants& constants)
    {
        constants.flags = 0;
        if (stack.IsActive<LensDistortion>())
        {
            const LensDistortion& lens = stack.Get<LensDistortion>();
            constants.flags |= UBER_FLAG_LENS_DISTORTION;
            constants.lens_intensity = lens.intensity.value;
            constants.lens_x_multiplier = lens.x_multiplier.value;
            constants.lens_y_multiplier = lens.y_multiplier.value;
            constants.lens_center[0] = lens.center.value.x;
            constants.lens_center[1] = lens.center.value.y;
            constants.lens_scale = lens.scale.value;
        }
        if (stack.IsActive<ChromaticAberration>())
        {
            constants.flags |= UBER_FLAG_CHROMATIC_ABERRATION;
            // URP の PostProcessPass と同じく、Inspector の強さに 0.05 を掛けてシェーダへ渡す。
            constants.chromatic_aberration_intensity = stack.Get<ChromaticAberration>().intensity.value * 0.05f;
        }
        if (bloom_plan.levels > 0)
        {
            const Bloom& bloom = stack.Get<Bloom>();
            constants.flags |= UBER_FLAG_BLOOM;
            const float intensity = bloom.intensity.value;
            constants.bloom_tint[0] = bloom.tint.value.r * intensity;
            constants.bloom_tint[1] = bloom.tint.value.g * intensity;
            constants.bloom_tint[2] = bloom.tint.value.b * intensity;
            // Dirt は、テクスチャが指定されていて強さがあるときだけ。テクスチャの番号は呼び出し側が入れる。
            if (bloom.dirt_intensity.value > 0.0f && bloom.dirt_texture.value != AssetRef{})
            {
                constants.flags |= UBER_FLAG_BLOOM_DIRT;
                constants.dirt_intensity = bloom.dirt_intensity.value;
            }
        }
        if (stack.IsActive<Vignette>())
        {
            const Vignette& vignette = stack.Get<Vignette>();
            constants.flags |= UBER_FLAG_VIGNETTE;
            if (vignette.rounded.value)
            {
                constants.flags |= UBER_FLAG_VIGNETTE_ROUNDED;
            }
            constants.vignette_color[0] = vignette.color.value.r;
            constants.vignette_color[1] = vignette.color.value.g;
            constants.vignette_color[2] = vignette.color.value.b;
            constants.vignette_center[0] = vignette.center.value.x;
            constants.vignette_center[1] = vignette.center.value.y;
            // URP の PostProcessPass と同じく、Inspector の強さに 3 を掛けてシェーダへ渡す（smoothness の 5
            // 倍はシェーダ側）。
            constants.vignette_intensity = vignette.intensity.value * 3.0f;
            constants.vignette_smoothness = vignette.smoothness.value;
        }
    }

    void ApplyDirtTexture(UberConstants& constants, uint32_t dirt_index)
    {
        constants.dirt_index = dirt_index;
        if (dirt_index == 0)
        {
            constants.flags &= ~UBER_FLAG_BLOOM_DIRT;
        }
    }

    void FillFinalEffects(const VolumeStack& stack, uint32_t frame, FinalConstants& constants)
    {
        constants.grain_intensity = 0.0f;
        if (!stack.IsActive<FilmGrain>())
        {
            return;
        }
        const FilmGrain& grain = stack.Get<FilmGrain>();
        constants.grain_intensity = grain.intensity.value;
        constants.grain_response = grain.response.value;
        // 黄金比に近い無理数の刻みで、フレームごとにノイズの UV の起点をずらす。
        const float f = static_cast<float>(frame);
        constants.grain_offset[0] = std::fmod(f * 0.61803399f, 1.0f);
        constants.grain_offset[1] = std::fmod(f * 0.75487767f, 1.0f);
    }
}
