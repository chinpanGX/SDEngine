#include <algorithm>
#include <array>
#include <ranges>
#include <utility>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumePasses.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// FR-VOL-04: 効果が 0 のオーバーライドのパスは、RenderGraph に登録しない。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    // DummyOverrideA を持つ Global の Profile を 1 つ VolumeManager に渡してブレンドする。
    class VolumeStackFixture
    {
      public:
        void SetDummyFloat(float value)
        {
            DummyOverrideA& component = this->profile.Has<DummyOverrideA>() ? this->profile.Get<DummyOverrideA>()
                                                                            : this->profile.Add<DummyOverrideA>();
            component.strength.value = value;
            component.strength.override_state = true;
        }

        const VolumeStack& Evaluate()
        {
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            input.weight = 1.0f;
            const std::array<VolumeInput, 1> volumes{input};
            this->manager.Update(this->stack, volumes, Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
            return this->stack;
        }

      private:
        VolumeProfile profile;
        VolumeManager manager;
        VolumeStack stack;
    };

    bool HasDummyPass(const RenderGraph::RenderGraphSnapshot& snapshot)
    {
        return std::ranges::any_of(snapshot.passes, [](const auto& pass) { return pass.name == "DummyOverridePass"; });
    }

    // テスト専用のパスを足して Compile し、足せたかと、スナップショットのパスの数（名前が一致するもの）を返す。
    std::pair<bool, size_t> BuildFrame(const VolumeStack& stack)
    {
        RenderGraph::RenderGraph graph;
        const bool added = AddVolumePass<DummyOverrideA>(
            graph, stack, "DummyOverridePass",
            [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [](RenderGraph::RenderGraphContext&) {});
        graph.Compile();
        const RenderGraph::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
        const size_t count = static_cast<size_t>(
            std::ranges::count_if(snapshot.passes, [](const auto& pass) { return pass.name == "DummyOverridePass"; }));
        CHECK(HasDummyPass(snapshot) == (count > 0));
        return {added, count};
    }
}

TEST_CASE("VolumeStack::IsActive follows the blended value of the override")
{
    VolumeStackFixture fixture;
    fixture.SetDummyFloat(0.0f);
    CHECK_FALSE(fixture.Evaluate().IsActive<DummyOverrideA>());
    fixture.SetDummyFloat(0.5f);
    CHECK(fixture.Evaluate().IsActive<DummyOverrideA>());
}

TEST_CASE("a pass of an inactive override is not registered in the render graph")
{
    VolumeStackFixture fixture;
    fixture.SetDummyFloat(0.0f);
    const auto [added, count] = BuildFrame(fixture.Evaluate());
    CHECK_FALSE(added);
    CHECK(count == 0);
}

TEST_CASE("a pass of an active override is registered in the render graph")
{
    VolumeStackFixture fixture;
    fixture.SetDummyFloat(0.5f);
    const auto [added, count] = BuildFrame(fixture.Evaluate());
    CHECK(added);
    CHECK(count == 1);
}
