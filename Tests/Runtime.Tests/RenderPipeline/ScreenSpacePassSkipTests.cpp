#include <array>
#include <functional>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/ScreenSpace/DepthPyramidPass.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// SSAO と SSR の Volume の値から、効果が無いときに深度のピラミッドを作らないこと。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // グローバルの Volume 1 つで VolumeStack を作る。
    class ScreenSpaceStackFixture
    {
      public:
        explicit ScreenSpaceStackFixture(const std::function<void(VolumeProfile&)>& configure)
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

    // SSAO の Intensity と SSR の Mode を決めた Volume。
    ScreenSpaceStackFixture MakeFixture(float ao_intensity, ScreenSpaceReflectionMode ssr_mode)
    {
        return ScreenSpaceStackFixture([ao_intensity, ssr_mode](VolumeProfile& profile) {
            Set(profile.Add<ScreenSpaceAmbientOcclusion>().intensity, ao_intensity);
            Set(profile.Add<ScreenSpaceReflection>().mode, ssr_mode);
        });
    }
}

TEST_CASE("ScreenSpacePassSkip: SSAO の Intensity が 0 で SSR が Disabled なら、深度のピラミッドを作らない")
{
    const auto fixture = MakeFixture(0.0f, ScreenSpaceReflectionMode::Disabled);
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceAmbientOcclusion>());
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceReflection>());
    CHECK_FALSE(NeedsDepthPyramid(fixture.Stack()));
}

TEST_CASE("ScreenSpacePassSkip: SSAO だけが効いていれば、深度のピラミッドを作る")
{
    const auto fixture = MakeFixture(0.5f, ScreenSpaceReflectionMode::Disabled);
    CHECK(fixture.Stack().IsActive<ScreenSpaceAmbientOcclusion>());
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceReflection>());
    CHECK(NeedsDepthPyramid(fixture.Stack()));
}

TEST_CASE("ScreenSpacePassSkip: SSR だけが効いていれば、深度のピラミッドを作る")
{
    const auto fixture = MakeFixture(0.0f, ScreenSpaceReflectionMode::OpaquesOnly);
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceAmbientOcclusion>());
    CHECK(fixture.Stack().IsActive<ScreenSpaceReflection>());
    CHECK(NeedsDepthPyramid(fixture.Stack()));
}

TEST_CASE("ScreenSpacePassSkip: SSR の Reflection Strength が 0 なら、SSR は効かない")
{
    const ScreenSpaceStackFixture fixture([](VolumeProfile& profile) {
        Set(profile.Add<ScreenSpaceAmbientOcclusion>().intensity, 0.0f);
        ScreenSpaceReflection& ssr = profile.Add<ScreenSpaceReflection>();
        Set(ssr.mode, ScreenSpaceReflectionMode::OpaquesOnly);
        Set(ssr.reflection_strength, 0.0f);
    });
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceReflection>());
    CHECK_FALSE(NeedsDepthPyramid(fixture.Stack()));
}

TEST_CASE("ScreenSpacePassSkip: どの Volume も SSAO と SSR を上書きしていなければ、既定の値でも効かない")
{
    const ScreenSpaceStackFixture fixture([](VolumeProfile&) {});
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceAmbientOcclusion>());
    CHECK_FALSE(fixture.Stack().IsActive<ScreenSpaceReflection>());
    CHECK_FALSE(NeedsDepthPyramid(fixture.Stack()));
}
