#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessEffects.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ChromaticAberration.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"
#include "RenderPipeline/PostProcess/Overrides/Vignette.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    BloomPlan MakeBloomPlan(const VolumeStack& stack, uint32_t width, uint32_t height)
    {
        BloomPlan plan;
        // Bloom が効いていなくても、Screen Space Lens Flare が効くなら、その元として段を作る
        // （URP 17.7.0 の Runtime/PostProcess.cs の bloomRequiredByFlares）。
        if (!stack.IsActive<Bloom>() && !stack.IsActive<ScreenSpaceLensFlare>())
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
            // Bloom が Lens Flare のためだけに動くときは、Lens Flare の Intensity を強さにする
            // （URP 17.7.0 の bloomIntensityOverride。Tint は Bloom のものを使う）。
            const float intensity =
                stack.IsActive<Bloom>() ? bloom.intensity.value : stack.Get<ScreenSpaceLensFlare>().intensity.value;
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

    LensFlarePlan MakeLensFlarePlan(const VolumeStack& stack, const BloomPlan& bloom, uint32_t width, uint32_t height)
    {
        LensFlarePlan plan;
        if (!stack.IsActive<ScreenSpaceLensFlare>() || bloom.levels == 0)
        {
            return plan;
        }
        const ScreenSpaceLensFlare& flare = stack.Get<ScreenSpaceLensFlare>();
        plan.active = true;
        // 描く大きさは、画面を Resolution（Half 2、Quarter 4、Eighth 8）で割ったもの。
        const uint32_t shift = static_cast<uint32_t>(flare.resolution.value) + 1;
        plan.width = std::max(width >> shift, 1u);
        plan.height = std::max(height >> shift, 1u);
        // 読む Bloom の段は、段の数と、Bloom の Max Iterations の半分で止める（URP と同じ）。
        const int max_iterations = static_cast<int>(std::lround(stack.Get<Bloom>().max_iterations.value));
        const int mip_max = std::clamp(static_cast<int>(bloom.levels) - 1, 0, std::max(max_iterations / 2, 0));
        plan.bloom_mip =
            static_cast<uint32_t>(std::clamp(static_cast<int>(std::lround(flare.bloom_mip.value)), 0, mip_max));

        // 以下の換算は、URP の LensFlareCommonSRP.cs と同じ（出典は Overrides/ScreenSpaceLensFlare.h）。
        LensFlareConstants& constants = plan.constants;
        const float flare_width = static_cast<float>(plan.width);
        const float flare_height = static_cast<float>(plan.height);
        constexpr float MIN_WARPED_SCALE = 1e-4f; // 0 で割らない
        constants.tint[0] = flare.tint_color.value.r;
        constants.tint[1] = flare.tint_color.value.g;
        constants.tint[2] = flare.tint_color.value.b;
        constants.first_intensity = flare.first_flare_intensity.value;
        constants.secondary_intensity = flare.secondary_flare_intensity.value;
        constants.warped_intensity = flare.warped_flare_intensity.value;
        constants.warped_scale[0] =
            flare_width / flare_height / std::max(flare.warped_flare_scale.value.x, MIN_WARPED_SCALE);
        constants.warped_scale[1] = 1.0f / std::max(flare.warped_flare_scale.value.y, MIN_WARPED_SCALE);
        constants.samples = static_cast<uint32_t>(std::clamp(std::lround(flare.samples.value), 1L, 3L));
        constants.sample_dimmer = flare.sample_dimmer.value;
        constants.vignette = std::pow(flare.vignette_effect.value, 0.25f);
        constants.starting_position = flare.starting_position.value;
        constants.scale = flare.scale.value;
        constants.streaks_intensity = flare.streaks_intensity.value;
        constants.chromatic_aberration = flare.chromatic_aberration_intensity.value / 20.0f;
        constants.streaks_threshold = flare.streaks_threshold.value;
        constants.streaks_length = flare.streaks_length.value * 10.0f * flare_width * 0.0005f;
        // ストリークの向き（度）を 90 で割り、整数部の偶奇で象限を分ける。
        const float orientation = flare.streaks_orientation.value / 90.0f;
        const float whole = std::floor(orientation);
        const float fraction = orientation - whole;
        const bool even = std::fmod(whole, 2.0f) == 0.0f;
        constants.anamorphism[0] = even ? -(1.0f - fraction) : -fraction;
        constants.anamorphism[1] = even ? fraction : -(1.0f - fraction);
        constants.ratio = static_cast<float>(1u << shift);
        constants.intensity = flare.intensity.value;
        if (constants.streaks_intensity > 0.0f)
        {
            // URP と同じ: 長い辺の log2 回（最低 1 回）、同じ大きさのまま伸ばす。
            const float longest = static_cast<float>(std::max(plan.width, plan.height));
            const uint32_t iterations = static_cast<uint32_t>(std::max(1.0f, std::floor(std::log2(longest))));
            plan.streak_iterations = std::min(iterations, LENS_FLARE_MAX_STREAK_DOWNSAMPLES);
        }
        return plan;
    }
}
