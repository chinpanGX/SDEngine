#include <functional>

#include <doctest/doctest.h>

#include "RenderPipeline/PostProcess/Overrides/Bloom.h"
#include "RenderPipeline/PostProcess/Overrides/ChromaticAberration.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"
#include "RenderPipeline/PostProcess/Overrides/Vignette.h"
#include "RenderPipeline/PostProcess/PostProcessEffects.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// FR-PP-02: Bloom・レンズ系の効果は、値が 0 のとき効かない。効くときだけ旗と段が立つ。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // 設定の関数で Profile を作り、Global の Volume 1 つでブレンドした VolumeStack を作る。
    class LensStackFixture
    {
      public:
        explicit LensStackFixture(const std::function<void(VolumeProfile&)>& configure)
        {
            configure(this->profile);
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            input.weight = 1.0f;
            const std::array<VolumeInput, 1> volumes{input};
            this->manager.Update(this->stack, volumes, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        }

        const VolumeStack& Stack() const
        {
            return this->stack;
        }

      private:
        VolumeProfile profile;
        VolumeManager manager;
        VolumeStack stack;
    };

    template <typename T, typename P> void Set(P& parameter, T value)
    {
        parameter.value = value;
        parameter.override_state = true;
    }
}

TEST_CASE("LensEffectsActive: 強さが 0 のとき、5 つの効果は効かない (FR-PP-02)")
{
    const LensStackFixture fixture([](VolumeProfile& profile) {
        profile.Add<Bloom>();
        profile.Add<Vignette>();
        profile.Add<ChromaticAberration>();
        profile.Add<LensDistortion>();
        profile.Add<FilmGrain>();
    });
    const VolumeStack& stack = fixture.Stack();
    CHECK_FALSE(stack.IsActive<Bloom>());
    CHECK_FALSE(stack.IsActive<Vignette>());
    CHECK_FALSE(stack.IsActive<ChromaticAberration>());
    CHECK_FALSE(stack.IsActive<LensDistortion>());
    CHECK_FALSE(stack.IsActive<FilmGrain>());

    CHECK(MakeBloomPlan(stack, 1920, 1080).levels == 0);
    UberConstants uber;
    FillUberEffects(stack, MakeBloomPlan(stack, 1920, 1080), uber);
    CHECK(uber.flags == 0);
    FinalConstants final_constants;
    FillFinalEffects(stack, 3, final_constants);
    CHECK(final_constants.grain_intensity == 0.0f);
}

TEST_CASE("LensEffectsActive: 強さがあるとき、旗と値が立つ (FR-PP-02)")
{
    const LensStackFixture fixture([](VolumeProfile& profile) {
        Set(profile.Add<Bloom>().intensity, 1.5f);
        Vignette& vignette = profile.Add<Vignette>();
        Set(vignette.intensity, 0.4f);
        Set(vignette.rounded, true);
        Set(profile.Add<ChromaticAberration>().intensity, 0.3f);
        Set(profile.Add<LensDistortion>().intensity, 0.5f);
        FilmGrain& grain = profile.Add<FilmGrain>();
        Set(grain.intensity, 0.6f);
        Set(grain.response, 0.25f);
    });
    const VolumeStack& stack = fixture.Stack();
    const BloomPlan plan = MakeBloomPlan(stack, 1920, 1080);
    UberConstants uber;
    FillUberEffects(stack, plan, uber);
    CHECK((uber.flags & UBER_FLAG_BLOOM) != 0);
    CHECK((uber.flags & UBER_FLAG_VIGNETTE) != 0);
    CHECK((uber.flags & UBER_FLAG_VIGNETTE_ROUNDED) != 0);
    CHECK((uber.flags & UBER_FLAG_CHROMATIC_ABERRATION) != 0);
    CHECK((uber.flags & UBER_FLAG_LENS_DISTORTION) != 0);
    CHECK((uber.flags & UBER_FLAG_BLOOM_DIRT) == 0); // Dirt のテクスチャが無い
    CHECK(uber.vignette_intensity == doctest::Approx(0.4f * 3.0f));
    CHECK(uber.chromatic_aberration_intensity == doctest::Approx(0.3f * 0.05f));
    CHECK(uber.lens_intensity == doctest::Approx(0.5f));
    CHECK(uber.bloom_tint[0] == doctest::Approx(1.5f)); // Tint が白なので Intensity と同じ

    FinalConstants final_constants;
    FillFinalEffects(stack, 7, final_constants);
    CHECK(final_constants.grain_intensity == doctest::Approx(0.6f));
    CHECK(final_constants.grain_response == doctest::Approx(0.25f));
    FinalConstants other;
    FillFinalEffects(stack, 8, other);
    CHECK((other.grain_offset[0] != final_constants.grain_offset[0] ||
           other.grain_offset[1] != final_constants.grain_offset[1])); // フレームごとにずれる
}

TEST_CASE(
    "LensEffectsActive: Lens Distortion の倍率が両方 0 なら効かず、Film Grain の Custom はテクスチャが要る (FR-PP-02)")
{
    const LensStackFixture fixture([](VolumeProfile& profile) {
        LensDistortion& lens = profile.Add<LensDistortion>();
        Set(lens.intensity, 0.5f);
        Set(lens.x_multiplier, 0.0f);
        Set(lens.y_multiplier, 0.0f);
        FilmGrain& grain = profile.Add<FilmGrain>();
        Set(grain.intensity, 0.5f);
        Set(grain.type, FilmGrainLookup::Custom);
    });
    CHECK_FALSE(fixture.Stack().IsActive<LensDistortion>());
    CHECK_FALSE(fixture.Stack().IsActive<FilmGrain>());
}

TEST_CASE("LensEffectsActive: Dirt が引けない（SRV が 0）とき、Dirt の旗は立たない (FR-PP-02)")
{
    UberConstants uber;
    uber.flags = UBER_FLAG_BLOOM | UBER_FLAG_BLOOM_DIRT;
    ApplyDirtTexture(uber, 0);
    CHECK((uber.flags & UBER_FLAG_BLOOM_DIRT) == 0);
    CHECK((uber.flags & UBER_FLAG_BLOOM) != 0);
    ApplyDirtTexture(uber, 5);
    CHECK(uber.dirt_index == 5);
    uber.flags |= UBER_FLAG_BLOOM_DIRT;
    ApplyDirtTexture(uber, 5);
    CHECK((uber.flags & UBER_FLAG_BLOOM_DIRT) != 0);
}

TEST_CASE("LensEffectsActive: Bloom の段の数は URP と同じ求め方で、Max Iterations が上限 (FR-PP-02)")
{
    const LensStackFixture fixture([](VolumeProfile& profile) { Set(profile.Add<Bloom>().intensity, 1.0f); });
    // Half: 1920x1080 → 960 の log2 から 1 を引いた 8 を、Max Iterations の 6 で止める。64x64 → 32 から 4。
    CHECK(MakeBloomPlan(fixture.Stack(), 1920, 1080).levels == 6);
    CHECK(MakeBloomPlan(fixture.Stack(), 1920, 1080).base_width == 960);
    CHECK(MakeBloomPlan(fixture.Stack(), 64, 64).levels == 4);

    const LensStackFixture limited([](VolumeProfile& profile) {
        Bloom& bloom = profile.Add<Bloom>();
        Set(bloom.intensity, 1.0f);
        Set(bloom.max_iterations, 3.0f);
        Set(bloom.downscale, BloomDownscaleMode::Quarter);
    });
    const BloomPlan plan = MakeBloomPlan(limited.Stack(), 1920, 1080);
    CHECK(plan.levels == 3);
    CHECK(plan.base_width == 480);
    CHECK(plan.base_height == 270);
}
