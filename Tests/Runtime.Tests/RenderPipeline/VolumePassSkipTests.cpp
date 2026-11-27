#include <algorithm>
#include <span>

#include <doctest/doctest.h>

#include "RenderGraph/RenderGraph.h"
#include "RenderGraph/RenderGraphSnapshot.h"
#include "RenderPipeline/Volume/Overrides/DummyOverrideA.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumePasses.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// 無効な効果のパス省略（FR-VOL-04、D-VOL-08）。テスト専用のパスを AddVolumePass で足し、CaptureSnapshot() に
// 名前があるかで確かめる（カリングされたパスも載るので、名前が無ければ登録されていない）。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr const char* DUMMY_PASS_NAME = "DummyOverridePass";

    // DummyOverrideA を持つ Global の Profile を 1 つ VolumeManager に渡してブレンドする。
    struct VolumeStackFixture
    {
        VolumeProfile profile;
        VolumeManager manager;
        VolumeStack stack;

        VolumeStackFixture()
        {
            this->profile.Add<DummyOverrideA>().strength.override_state = true;
        }

        void SetDummyFloat(float value)
        {
            this->profile.Get<DummyOverrideA>().strength.value = value;
        }

        const VolumeStack& Evaluate()
        {
            VolumeInput input;
            input.mode = VolumeMode::Global;
            input.profile = &this->profile;
            input.weight = 1.0f;
            this->manager.Update(this->stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f}, {});
            return this->stack;
        }
    };

    struct PassResult
    {
        bool added = false;
        std::ptrdiff_t count = 0;
    };

    // ダミーの効果を strength にして 1 フレームを組み立て、テスト専用のパスがスナップショットにいくつあるかを返す。
    PassResult BuildFrame(float strength)
    {
        VolumeStackFixture fixture;
        fixture.SetDummyFloat(strength);
        const VolumeStack& stack = fixture.Evaluate();

        RenderGraph::RenderGraph graph;
        PassResult result;
        result.added = AddVolumePass<DummyOverrideA>(
            graph, stack, DUMMY_PASS_NAME,
            [](RenderGraph::RenderGraphBuilder& builder) { builder.AllowPassCulling(false); },
            [](RenderGraph::RenderGraphContext&) {});
        graph.Compile();
        const RenderGraph::RenderGraphSnapshot snapshot = graph.CaptureSnapshot();
        result.count =
            std::ranges::count_if(snapshot.passes, [](const auto& pass) { return pass.name == DUMMY_PASS_NAME; });
        return result;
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

// 受け入れ条件 1。
TEST_CASE("a pass of an inactive override is not registered in the render graph")
{
    const PassResult result = BuildFrame(0.0f);
    CHECK_FALSE(result.added);
    CHECK(result.count == 0);
}

TEST_CASE("a pass of an active override is registered in the render graph")
{
    const PassResult result = BuildFrame(0.5f);
    CHECK(result.added);
    CHECK(result.count == 1);
}
