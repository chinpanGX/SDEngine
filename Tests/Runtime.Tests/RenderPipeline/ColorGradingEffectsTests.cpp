#include <cmath>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "RenderPipeline/PostProcess/ColorGradingLut.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"
#include "RenderPipeline/Volume/AnimationCurve.h"

#include "RenderPipeline/ColorGradingTestUtilities.h"

// Color Grading の 6 つの効果の LUT を GPU で焼いた値と、CPU の参照の比較（FR-PP-04 の受け入れ条件 1）。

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

        auto& smh = add("Shadows Midtones Highlights", ColorGradingEffect::SHADOWS_MIDTONES_HIGHLIGHTS);
        smh.smh_shadows[0] = 1.3f;
        smh.smh_midtones[1] = 0.8f;
        smh.smh_highlights[2] = 1.2f;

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
