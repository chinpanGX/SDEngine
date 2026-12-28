#include <cmath>
#include <cstring>
#include <algorithm>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"
#include "Core/Log.h"
#include "RenderPipeline/PostProcess/Overrides/ColorCurves.h"
#include "RenderPipeline/PostProcess/Overrides/LiftGammaGain.h"
#include "RenderPipeline/PostProcess/Overrides/ShadowsMidtonesHighlights.h"
#include "RenderPipeline/Volume/AnimationCurve.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

#include "RenderPipeline/ColorGradingTestUtilities.h"

// Color Grading の 6 つの効果の LUT を GPU で焼いた値と、CPU の参照の比較。

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // カーブの行へ、AnimationCurve で求めた値を 128 の幅で焼く。
    void SetRow(ColorGradingParameters& p, uint32_t row, const AnimationCurve& curve)
    {
        for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
        {
            p.curves[row][i] = curve.Evaluate(static_cast<float>(i) / (COLOR_GRADING_CURVE_WIDTH - 1));
        }
    }

    struct EffectCase
    {
        const char* name;
        ColorGradingParameters parameters;
    };

    std::vector<EffectCase> MakeCases()
    {
        std::vector<EffectCase> cases;
        auto add = [&cases](const char* name, uint32_t flag) -> ColorGradingParameters& {
            cases.push_back({name, {}});
            cases.back().parameters.tonemapping_mode = 2;
            cases.back().parameters.effect_flags = flag;
            return cases.back().parameters;
        };

        auto& mixer = add("Channel Mixer", ColorGradingEffect::CHANNEL_MIXER);
        const float m[9] = {0.8f, 0.3f, -0.1f, 0.1f, 0.9f, 0.0f, -0.2f, 0.1f, 1.1f};
        std::copy(m, m + 9, mixer.channel_mixer);

        auto& lgg = add("Lift Gamma Gain", ColorGradingEffect::LIFT_GAMMA_GAIN);
        lgg.lift[0] = 0.04f;
        lgg.lift[2] = -0.02f;
        lgg.inv_gamma[0] = 1.2f;
        lgg.inv_gamma[1] = 0.9f;
        lgg.gain[0] = 1.15f;
        lgg.gain[2] = 0.85f;

        // Lift で負になる値がある。負の値は、大きさをべき乗して、符号を戻す。
        auto& lgg_negative = add("Lift Gamma Gain with negative lift", ColorGradingEffect::LIFT_GAMMA_GAIN);
        lgg_negative.lift[0] = -0.1f;
        lgg_negative.lift[1] = -0.05f;
        lgg_negative.lift[2] = -0.2f;
        lgg_negative.inv_gamma[0] = 0.7f;
        lgg_negative.inv_gamma[1] = 1.4f;
        lgg_negative.inv_gamma[2] = 0.5f;

        auto& smh = add("Shadows Midtones Highlights", ColorGradingEffect::SHADOWS_MIDTONES_HIGHLIGHTS);
        smh.smh_shadows[0] = 1.3f;
        smh.smh_midtones[1] = 0.8f;
        smh.smh_highlights[2] = 1.2f;

        // highlights の範囲（0 から 0.3）が、shadows の範囲（0.4 から 0.8）より暗い側にある。輝度が 0.3 から 0.4 では
        // 両方の重みが 1 で、midtones の重みが -1 になる。
        auto& smh_overlap =
            add("Shadows Midtones Highlights with overlapping ranges", ColorGradingEffect::SHADOWS_MIDTONES_HIGHLIGHTS);
        smh_overlap.smh_shadows[0] = 1.3f;
        smh_overlap.smh_midtones[1] = 0.8f;
        smh_overlap.smh_highlights[2] = 1.2f;
        smh_overlap.smh_limits[0] = 0.4f;
        smh_overlap.smh_limits[1] = 0.8f;
        smh_overlap.smh_limits[2] = 0.0f;
        smh_overlap.smh_limits[3] = 0.3f;

        // 範囲の上限と下限が同じ。重みが、その輝度で 0 と 1 に切り替わる。
        auto& smh_step =
            add("Shadows Midtones Highlights with zero-width ranges", ColorGradingEffect::SHADOWS_MIDTONES_HIGHLIGHTS);
        smh_step.smh_shadows[0] = 1.3f;
        smh_step.smh_midtones[1] = 0.8f;
        smh_step.smh_highlights[2] = 1.2f;
        smh_step.smh_limits[0] = 0.3f;
        smh_step.smh_limits[1] = 0.3f;
        smh_step.smh_limits[2] = 0.55f;
        smh_step.smh_limits[3] = 0.55f;

        auto& split = add("Split Toning", ColorGradingEffect::SPLIT_TONING);
        split.split_shadows[0] = 0.3f;
        split.split_shadows[2] = 0.7f;
        split.split_highlights[0] = 0.8f;
        split.split_highlights[2] = 0.35f;
        split.split_balance = 0.25f;

        auto& hsv = add("HSV curves", ColorGradingEffect::HSV_CURVES);
        SetRow(hsv, 4, AnimationCurve({{0.0f, 0.5f, 0, 0}, {0.5f, 0.6f, 0, 0}, {1.0f, 0.5f, 0, 0}}));
        SetRow(hsv, 5, AnimationCurve({{0.0f, 0.5f, 0, 0}, {0.3f, 0.7f, 0, 0}, {1.0f, 0.5f, 0, 0}}));
        SetRow(hsv, 6, AnimationCurve({{0.0f, 0.5f, 0, 0}, {1.0f, 0.4f, 0, 0}}));
        SetRow(hsv, 7, AnimationCurve({{0.0f, 0.5f, 0, 0}, {0.5f, 0.65f, 0, 0}, {1.0f, 0.5f, 0, 0}}));

        // カーブの値が 0 から 1 の外に出る。値は、収めずにそのまま使う。
        auto& hsv_wide = add("HSV curves outside 0 to 1", ColorGradingEffect::HSV_CURVES);
        SetRow(hsv_wide, 4, AnimationCurve({{0.0f, 0.5f, 0, 0}, {0.5f, 1.2f, 0, 0}, {1.0f, 0.5f, 0, 0}}));
        SetRow(hsv_wide, 5, AnimationCurve({{0.0f, 0.5f, 0, 0}, {0.3f, 1.3f, 0, 0}, {1.0f, 0.5f, 0, 0}}));
        SetRow(hsv_wide, 6, AnimationCurve({{0.0f, 0.5f, 0, 0}, {1.0f, -0.1f, 0, 0}}));
        SetRow(hsv_wide, 7, AnimationCurve({{0.0f, -0.2f, 0, 0}, {0.3f, 0.5f, 0, 0}, {1.0f, 0.5f, 0, 0}}));

        auto& yrgb = add("YRGB curves", ColorGradingEffect::YRGB_CURVES);
        SetRow(yrgb, 0, AnimationCurve({{0.0f, 0.05f, 1, 1}, {1.0f, 0.95f, 1, 1}}));
        SetRow(yrgb, 1, AnimationCurve({{0.0f, 0.0f, 1, 1}, {0.5f, 0.6f, 1, 1}, {1.0f, 1.0f, 1, 1}}));
        SetRow(yrgb, 3, AnimationCurve({{0.0f, 0.1f, 1, 1}, {1.0f, 0.9f, 1, 1}}));
        return cases;
    }
}

TEST_CASE("color grading effects match the CPU reference")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    auto lut = ColorGradingLut::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                       gpu.GetShaderPath(""));
    REQUIRE(lut.has_value());

    uint64_t hash = 1000;
    for (const EffectCase& effect : MakeCases())
    {
        SUBCASE(effect.name)
        {
            const auto texels =
                SDEngine::Tests::BakeColorGradingLutAndReadBack(gpu, **lut, effect.parameters, ++hash, true);
            SDEngine::Tests::CheckColorGradingAgainstReference(texels, effect.parameters, effect.name, true);

            // 効果が効いていること（効果なしの LUT と、はっきり違う）。
            ColorGradingParameters none;
            none.tonemapping_mode = effect.parameters.tonemapping_mode;
            const auto base = SDEngine::Tests::BakeColorGradingLutAndReadBack(gpu, **lut, none, ++hash, true);
            float largest_difference = 0.0f;
            for (size_t i = 0; i < texels.size(); ++i)
            {
                largest_difference = std::max(largest_difference, std::abs(texels[i] - base[i]));
            }
            CHECK(largest_difference > 0.02f);
        }
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("baked curve rows match AnimationCurve::Evaluate")
{
    const AnimationCurve curve({{0.0f, 0.0f, 0, 0}, {0.4f, 0.8f, 0, 0}, {1.0f, 1.0f, 0, 0}});
    ColorGradingParameters p;
    SetRow(p, 0, curve);
    for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
    {
        CHECK(p.curves[0][i] == doctest::Approx(curve.Evaluate(static_cast<float>(i) / 127.0f)));
    }
    uint32_t words[COLOR_GRADING_EFFECT_WORDS];
    PackColorGradingEffects(p, words);
    float packed = 0.0f;
    std::memcpy(&packed, &words[COLOR_GRADING_EFFECT_HEADER_WORDS + 64], sizeof(packed));
    CHECK(packed == doctest::Approx(p.curves[0][64]));
}

namespace
{
    // Global の Volume を priority の順に並べて、ブレンド済みの Volume スタックを作る。
    void BuildStack(VolumeStack& stack, const VolumeProfile* a, float weight_a, const VolumeProfile* b, float weight_b)
    {
        VolumeInput inputs[2];
        inputs[0].profile = a;
        inputs[0].weight = weight_a;
        inputs[0].priority = 0.0f;
        inputs[0].registration_order = 0;
        inputs[1].profile = b;
        inputs[1].weight = weight_b;
        inputs[1].priority = 1.0f;
        inputs[1].registration_order = 1;
        VolumeManager manager;
        manager.Update(stack, std::span<const VolumeInput>(inputs, b != nullptr ? 2 : 1), Vector3{0.0f, 0.0f, 0.0f},
                       LayerMask{});
    }
}

// URP の ColorUtils.PrepareLiftGammaGain と PrepareShadowsMidtonesHighlights の値（手で計算した値）。
TEST_CASE("LGG and SMH parameters follow the URP preparation")
{
    VolumeProfile profile;
    auto& lgg = profile.Add<LiftGammaGain>();
    lgg.lift.value = {1.0f, 0.0f, 0.0f, 0.0f};
    lgg.lift.override_state = true;
    lgg.gamma.value = {1.0f, 1.0f, 1.0f, -0.5f};
    lgg.gamma.override_state = true;
    lgg.gain.value = {1.0f, 1.0f, 1.0f, 0.1f};
    lgg.gain.override_state = true;
    auto& smh = profile.Add<ShadowsMidtonesHighlights>();
    smh.shadows.value = {1.0f, 1.0f, 1.0f, 0.25f};
    smh.shadows.override_state = true;
    smh.midtones.value = {1.0f, 1.0f, 1.0f, -0.5f};
    smh.midtones.override_state = true;
    VolumeStack stack;
    BuildStack(stack, &profile, 1.0f, nullptr, 0.0f);
    const ColorGradingParameters p = MakeColorGradingParameters(stack);

    const float lum = 0.15f * 0.2126729f;
    CHECK(p.lift[0] == doctest::Approx(0.15f - lum));
    CHECK(p.lift[1] == doctest::Approx(-lum));
    CHECK(p.inv_gamma[0] == doctest::Approx(2.0f));
    CHECK(p.gain[2] == doctest::Approx(1.1f));
    CHECK(p.smh_shadows[0] == doctest::Approx(2.0f));
    CHECK(p.smh_midtones[1] == doctest::Approx(0.5f));
    CHECK(p.smh_highlights[2] == doctest::Approx(1.0f));
}

// Curve は t > 0 で置き換わる。URP のように焼いたカーブを lerp したときとの LUT の差を測って記録する。
TEST_CASE("curve replace blend versus baked-curve lerp is measured")
{
    VolumeProfile low;
    auto& low_curves = low.Add<ColorCurves>();
    low_curves.master.value = Curve{{{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}}, 2, 2};
    low_curves.master.override_state = true;
    VolumeProfile high;
    auto& high_curves = high.Add<ColorCurves>();
    high_curves.master.value =
        Curve{{{0.0f, 0.2f, 0.0f, 0.0f}, {0.5f, 0.7f, 1.0f, 1.0f}, {1.0f, 0.9f, 0.0f, 0.0f}}, 2, 2};
    high_curves.master.override_state = true;

    VolumeStack stack_low;
    BuildStack(stack_low, &low, 1.0f, nullptr, 0.0f);
    VolumeStack stack_high;
    BuildStack(stack_high, &high, 1.0f, nullptr, 0.0f);
    VolumeStack stack_blend;
    BuildStack(stack_blend, &low, 1.0f, &high, 0.5f);
    const ColorGradingParameters p_low = MakeColorGradingParameters(stack_low);
    const ColorGradingParameters p_high = MakeColorGradingParameters(stack_high);
    const ColorGradingParameters replaced = MakeColorGradingParameters(stack_blend);
    ColorGradingParameters lerped = replaced;
    for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
    {
        lerped.curves[0][i] = p_low.curves[0][i] + (p_high.curves[0][i] - p_low.curves[0][i]) * 0.5f;
    }
    // 置き換え（t > 0 で high）になっている。
    for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
    {
        CHECK(replaced.curves[0][i] == doctest::Approx(p_high.curves[0][i]));
    }

    constexpr uint32_t SIZE = 17;
    float worst = 0.0f;
    for (uint32_t z = 0; z < SIZE; ++z)
    {
        for (uint32_t y = 0; y < SIZE; ++y)
        {
            for (uint32_t x = 0; x < SIZE; ++x)
            {
                const Float3 c{static_cast<float>(x) / (SIZE - 1), static_cast<float>(y) / (SIZE - 1),
                               static_cast<float>(z) / (SIZE - 1)};
                const Float3 a = SDEngine::Tests::ColorGradingReference(replaced, c);
                const Float3 b = SDEngine::Tests::ColorGradingReference(lerped, c);
                worst = std::max({worst, std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)});
            }
        }
    }
    SDEngine::LogInfo("Tests", "Curve ブレンド差（t=0.5、置き換えと焼いたカーブの lerp の LUT の最大差）: " +
                                   std::to_string(worst) + "（" + std::to_string(worst * 255.0f) + "/255）");
    CHECK(worst > 0.0f);
}
