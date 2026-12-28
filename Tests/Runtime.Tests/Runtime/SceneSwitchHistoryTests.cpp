#include <array>
#include <cstdint>
#include <memory>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/GpuTestContext.h"
#include "Common/TemporaryDirectory.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/DeferredRenderer.h"
#include "RenderPipeline/PostProcess/ExposureState.h"
#include "RenderPipeline/PostProcess/PostProcessViewState.h"
#include "RenderPipeline/ViewRenderState.h"
#include "Runtime/App/SceneSwitchHistory.h"
#include "Runtime/App/SceneView.h"

// 窓のビューの描画の履歴を、シーンの切り替えで捨てる。
namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::App::DiscardHistoryAfterSwitch;
    using SDEngine::App::SceneView;
    using SDEngine::RenderPipeline::TemporalHistory;

    // 窓と同じ SceneView を、GPU のデバイスで作る。
    struct ViewFixture
    {
        ViewFixture()
        {
            Rhi::CreateDefaultSamplers(this->gpu.GetDevice(), this->gpu.GetHeap());
            auto created = Rhi::FrameResources::Create(this->gpu.GetDevice());
            REQUIRE(created.has_value());
            this->frames = std::move(*created);
            this->view = std::make_unique<SceneView>(this->gpu.GetDevice(), this->gpu.GetHeap(), *this->frames,
                                                     this->registry, this->directory.GetPath());
            for (TemporalHistory* history : {&this->view->main_history, &this->view->game_history})
            {
                history->valid = true;
                history->frame_index = 5;
            }
        }

        void AddRenderer()
        {
            auto deferred = SDEngine::RenderPipeline::DeferredRenderer::Create(
                this->gpu.GetDevice(), this->gpu.GetHeap(), *this->frames, Rhi::Format::Rgba8Unorm);
            REQUIRE(deferred.has_value());
            this->view->deferred = std::move(*deferred);
            auto state = this->view->deferred->CreateViewRenderState(Rhi::Format::Rgba8Unorm);
            REQUIRE(state.has_value());
            this->view->game_view_state = std::move(*state);
        }

        void CheckHistories(bool is_valid, uint32_t frame_index) const
        {
            for (const TemporalHistory* history : {&this->view->main_history, &this->view->game_history})
            {
                CHECK(history->valid == is_valid);
                CHECK(history->frame_index == frame_index);
            }
        }

        SDEngine::Tests::GpuTestContext gpu;
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<SceneView> view;
    };
}

TEST_CASE("scene switch history: every view is discarded once")
{
    ViewFixture fixture;
    fixture.AddRenderer();
    SceneView& view = *fixture.view;
    const auto is_reset_requested = [&view]() {
        return std::array<bool, 2>{view.deferred->GetExposureState()->IsResetRequested(),
                                   view.game_view_state->post_state->exposure_state->IsResetRequested()};
    };
    uint32_t seen = 0;

    CHECK_FALSE(DiscardHistoryAfterSwitch(view, 0, seen));
    fixture.CheckHistories(true, 5);
    CHECK(is_reset_requested() == std::array<bool, 2>{false, false});

    CHECK(DiscardHistoryAfterSwitch(view, 1, seen));
    fixture.CheckHistories(false, 0);
    CHECK(is_reset_requested() == std::array<bool, 2>{true, true});

    // 同じ回数では、もう捨てない。
    view.main_history.valid = true;
    view.game_history.valid = true;
    CHECK_FALSE(DiscardHistoryAfterSwitch(view, 1, seen));
    fixture.CheckHistories(true, 0);

    CHECK(DiscardHistoryAfterSwitch(view, 2, seen));
    fixture.CheckHistories(false, 0);
    CHECK(seen == 2);
}

TEST_CASE("scene switch history: a view without a renderer is accepted")
{
    ViewFixture fixture;
    uint32_t seen = 0;
    CHECK(DiscardHistoryAfterSwitch(*fixture.view, 1, seen));
    fixture.CheckHistories(false, 0);
}
