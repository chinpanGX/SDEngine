#pragma once

#include <array>
#include <cstdint>

namespace SDEngine::RenderGraph
{
    class PassTimingAverager;
}

namespace SDEngine::RenderPipeline
{
    // GI パネルの表示（FR-DBG-11）。GiOnly はライティングの IndirectDiffuseOnly に、ほかは DebugView のパスに渡す。
    enum class SurfaceCacheDebugView : uint32_t
    {
        Off,
        GiOnly,
        CellIndex,
        SampleCount,
        PatchAge,
    };

    // GI パネルの値。パネルは DeferredRenderer を知らないので、PostTaaDebugSettings と同じくグローバルな値を介す。
    struct SurfaceCacheDebugSettings
    {
        static constexpr uint32_t OCCUPANCY_HISTORY_LENGTH = 300;

        SurfaceCacheDebugView view = SurfaceCacheDebugView::Off;
        bool ray_visualization = false;
        int32_t selected_pixel_x = 0;
        int32_t selected_pixel_y = 0;
        // resetCache のボタンで立つ。DeferredRenderer が次のフレームで ConsumeSurfaceCacheReset を通して下ろす。
        bool reset_requested = false;
        // 使用率（0〜1）の履歴。古い順に occupancy_count 個。
        std::array<float, OCCUPANCY_HISTORY_LENGTH> occupancy_history{};
        uint32_t occupancy_count = 0;
        uint32_t used_patches = 0;
        uint32_t patch_capacity = 0;
    };

    class SurfaceCache;
    class SurfaceCacheResolver;

    [[nodiscard]] SurfaceCacheDebugSettings& GetSurfaceCacheDebugSettings();
    // Reset Cache の要求があれば下ろし、キャッシュと Resolve の時間累積の履歴を捨てる（FR-LGT-02）。
    // resolver は無ければ nullptr。要求があったら true を返す。
    bool ConsumeSurfaceCacheReset(SurfaceCache& cache, SurfaceCacheResolver* resolver) noexcept;
    // 読み戻したパッチの使用数を、使用率の履歴に足す。
    void PushSurfaceCacheDebugStatistics(uint32_t used_patches, uint32_t patch_capacity);
    // パスの時間（Allocate、Trace、Resolve）を読む先。nullptr なら 0 を表示する。
    void SetSurfaceCacheDebugPanelTimingSource(const RenderGraph::PassTimingAverager* averager);
}
