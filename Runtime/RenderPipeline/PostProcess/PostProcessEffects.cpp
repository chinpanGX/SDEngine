#include "pch.h"

#include "RenderPipeline/PostProcess/PostProcessEffects.h"

#include <algorithm>
#include <bit>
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
        // Screen Space Lens Flare は Bloom の段を読んで描く。そのため、Bloom が効いていなくても、
        // フレアが効くなら段を作る。
        if (!stack.IsActive<Bloom>() && !stack.IsActive<ScreenSpaceLensFlare>())
        {
            return plan;
        }
        const Bloom& bloom = stack.Get<Bloom>();
        const uint32_t shift = bloom.downscale.value == BloomDownscaleMode::Quarter ? 2 : 1;
        plan.base_width = std::max(width >> shift, 1u);
        plan.base_height = std::max(height >> shift, 1u);
        // 段は 1 つごとに半分になる。いちばん小さい段の長い辺が 4 から 7 画素になる数で止める。それより小さい段は、
        // 画面の全体にほぼ一様に乗るだけで、ぼけの形に効かない。数は、長い辺の 2 進の桁数から 2 を引いたもの
        // （log2 の切り捨てから 1 を引いた値と同じ）。段の数と寸法は、Unity の Bloom と同じになるように決めた。
        const uint32_t longest = std::max(plan.base_width, plan.base_height);
        const int iterations = static_cast<int>(std::bit_width(longest)) - 2;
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
            // 0.05 は、Unity の Chromatic Aberration と同じ項目の値で、同じずれの量にするための換算。
            constants.chromatic_aberration_intensity = stack.Get<ChromaticAberration>().intensity.value * 0.05f;
        }
        if (bloom_plan.levels > 0)
        {
            const Bloom& bloom = stack.Get<Bloom>();
            constants.flags |= UBER_FLAG_BLOOM;
            // Bloom が Lens Flare のためだけに動くときは、Bloom の Intensity が 0 なので、そのままではフレアも
            // 消える。Lens Flare の Intensity を強さにする（Tint は Bloom のものを使う）。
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
            // 3 は、Unity の Vignette と同じ項目の値で、同じ暗さにするための換算（smoothness の 5 倍はシェーダ側）。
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

    namespace
    {
        // ストリークの向き（度）から、1 タップの向き。成分の絶対値の和が 1 になる向きにする（長さ 1 ではない）。
        // 0 度で横、90 度で縦。ストリークは両向きに伸ばすので、180 度でくり返す。
        // 斜めのときに、横と縦のテクセルの数の和を変えないための形。
        void SetStreakDirection(float degrees, float (&direction)[2])
        {
            const float quarter_turns = degrees / 90.0f;
            const float m = quarter_turns - 2.0f * std::floor(quarter_turns / 2.0f); // 0 以上 2 未満
            if (m < 1.0f)
            {
                direction[0] = m - 1.0f;
                direction[1] = m;
            }
            else
            {
                direction[0] = 1.0f - m;
                direction[1] = m - 2.0f;
            }
        }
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
        const uint32_t resolution_shift = static_cast<uint32_t>(flare.resolution.value) + 1;
        plan.width = std::max(width >> resolution_shift, 1u);
        plan.height = std::max(height >> resolution_shift, 1u);
        const float flare_width = static_cast<float>(plan.width);
        const float flare_height = static_cast<float>(plan.height);

        // 読む Bloom の段。ある段の中で、Bloom の Max Iterations の半分までに切る。
        // Bloom Mip の値の意味を、Unity の Screen Space Lens Flare に合わせるための上限。
        const int bloom_iterations = static_cast<int>(std::lround(stack.Get<Bloom>().max_iterations.value));
        const int last_mip = std::clamp(static_cast<int>(bloom.levels) - 1, 0, std::max(bloom_iterations / 2, 0));
        const int wanted_mip = static_cast<int>(std::lround(flare.bloom_mip.value));
        plan.bloom_mip = static_cast<uint32_t>(std::clamp(wanted_mip, 0, last_mip));

        // 以下の倍率（0.25 乗、20、200）は、Unity の Screen Space Lens Flare と同じ項目の値で、
        // 同じ強さと長さにするための換算。
        LensFlareConstants& constants = plan.constants;
        constants.intensity = flare.intensity.value;
        constants.tint[0] = flare.tint_color.value.r;
        constants.tint[1] = flare.tint_color.value.g;
        constants.tint[2] = flare.tint_color.value.b;

        constants.samples = static_cast<uint32_t>(std::clamp(std::lround(flare.samples.value), 1L, 3L));
        constants.sample_dimmer = flare.sample_dimmer.value;
        constants.starting_position = flare.starting_position.value;
        constants.scale = flare.scale.value;
        constants.first_intensity = flare.first_flare_intensity.value;
        constants.secondary_intensity = flare.secondary_flare_intensity.value;
        constants.vignette = std::pow(flare.vignette_effect.value, 0.25f);
        constants.chromatic_aberration = flare.chromatic_aberration_intensity.value / 20.0f;

        // Warped は、シェーダで掛けるだけで済むように、値の逆数で渡す。x には縦横比を掛けて、輪を丸くする。
        constexpr float SMALLEST_WARPED_SCALE = 1e-4f; // 0 で割らない
        const Vector2 warped = flare.warped_flare_scale.value;
        constants.warped_intensity = flare.warped_flare_intensity.value;
        constants.warped_scale[0] = (flare_width / flare_height) / std::max(warped.x, SMALLEST_WARPED_SCALE);
        constants.warped_scale[1] = 1.0f / std::max(warped.y, SMALLEST_WARPED_SCALE);

        // ストリークの 1 タップの幅（テクセル）。Length が 1 のとき、描く幅の 200 分の 1。
        constants.streaks_intensity = flare.streaks_intensity.value;
        constants.streaks_threshold = flare.streaks_threshold.value;
        constants.streaks_length = flare.streaks_length.value * flare_width / 200.0f;
        SetStreakDirection(flare.streaks_orientation.value, constants.anamorphism);
        constants.ratio = static_cast<float>(1u << resolution_shift);
        if (constants.streaks_intensity > 0.0f)
        {
            // 伸ばす回数は、長い辺が 1 になるまで半分にできる回数（最低 1 回）。回ごとにタップの幅が広がるので、
            // この回数で、画面の幅に届く。
            const float longest = static_cast<float>(std::max(plan.width, plan.height));
            const uint32_t stretches = static_cast<uint32_t>(std::max(1.0f, std::floor(std::log2(longest))));
            plan.streak_iterations = std::min(stretches, LENS_FLARE_MAX_STREAK_DOWNSAMPLES);
        }
        return plan;
    }
}
