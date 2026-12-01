#include "pch.h"

#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <string>
#include <string_view>

#include "Core/DebugPanel.h"
#include "RenderGraph/PassTimingAverager.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheResolver.h"

// 「GI」パネル（FR-DBG-11）。SCGI のパッチの値の表示、レイの可視化、パッチの表の使用率とパスの時間を出す。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        const RenderGraph::PassTimingAverager* timing_source = nullptr;
    }

    SurfaceCacheDebugSettings& GetSurfaceCacheDebugSettings()
    {
        static SurfaceCacheDebugSettings settings;
        return settings;
    }

    bool ConsumeSurfaceCacheReset(SurfaceCache& cache, SurfaceCacheResolver* resolver) noexcept
    {
        SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
        if (!settings.reset_requested)
        {
            return false;
        }
        settings.reset_requested = false;
        cache.ResetCache();
        if (resolver != nullptr)
        {
            resolver->InvalidateHistory();
        }
        return true;
    }

    void PushSurfaceCacheDebugStatistics(uint32_t used_patches, uint32_t patch_capacity)
    {
        SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
        settings.used_patches = used_patches;
        settings.patch_capacity = patch_capacity;
        const float occupancy =
            patch_capacity == 0 ? 0.0f : static_cast<float>(used_patches) / static_cast<float>(patch_capacity);
        auto& history = settings.occupancy_history;
        if (settings.occupancy_count == history.size())
        {
            // LineGraph は古い順の並びを丸ごと送るので、環状にせず詰め直す（300 個なので毎フレームでも軽い）。
            std::shift_left(history.begin(), history.end(), 1);
            history.back() = occupancy;
            return;
        }
        history[settings.occupancy_count++] = occupancy;
    }

    void SetSurfaceCacheDebugPanelTimingSource(const RenderGraph::PassTimingAverager* averager)
    {
        timing_source = averager;
    }

    namespace
    {
        struct SurfaceCacheViewItem
        {
            std::string_view id;
            std::string_view label;
            SurfaceCacheDebugView view;
            std::string_view description;
        };

        constexpr std::array<SurfaceCacheViewItem, 5> VIEW_ITEMS{{
            {"Off", "Off", SurfaceCacheDebugView::Off, "表示しない"},
            {"GiOnly", "GI Only", SurfaceCacheDebugView::GiOnly,
             "間接拡散光（SCGI）だけを、露出とトーンマップを通して表示する"},
            {"CellIndex", "Cell Index", SurfaceCacheDebugView::CellIndex,
             "パッチのキーのハッシュの下位 24 bit を RGB にする。同じ色は同じパッチ"},
            {"SampleCount", "Sample Count", SurfaceCacheDebugView::SampleCount,
             "パッチに貯めたサンプルの数。0 が黒、64 以上が白"},
            {"PatchAge", "Patch Age", SurfaceCacheDebugView::PatchAge,
             "パッチを作ってからのフレーム数。0 が青、300 以上が赤"},
        }};

        // 名前が一致するパスの平均の和。Resolve は複数のパスに分かれているので足す。
        float SumPassMilliseconds(std::span<const std::string_view> names)
        {
            if (timing_source == nullptr)
            {
                return 0.0f;
            }
            float sum = 0.0f;
            for (const RenderGraph::PassTimingAverage& average : timing_source->GetAverages())
            {
                if (std::ranges::find(names, std::string_view(average.name)) != names.end())
                {
                    sum += static_cast<float>(average.average_milliseconds);
                }
            }
            return sum;
        }

        class SurfaceCacheDebugPanel final : public IDebugPanel
        {
          public:
            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("GI");
                std::array<std::string_view, VIEW_ITEMS.size()> ids{};
                std::array<std::string_view, VIEW_ITEMS.size()> labels{};
                for (size_t i = 0; i < VIEW_ITEMS.size(); ++i)
                {
                    ids[i] = VIEW_ITEMS[i].id;
                    labels[i] = VIEW_ITEMS[i].label;
                }
                builder.AddEnum(
                    "debugView", "SurfaceCacheDebugView", ids, labels,
                    {.tooltip = "SCGI の中身を表示する。GI Only は間接拡散光だけ、ほかはパッチの値を色で出す"});
                builder.AddBool("rayVisualization", {.tooltip = "選んだ画素から出したレイを線で重ねる"});
                builder.AddInt("selectedPixelX", {.tooltip = "レイを出す画素の X（Scene View のクリックで書く）"});
                builder.AddInt("selectedPixelY", {.tooltip = "レイを出す画素の Y（Scene View のクリックで書く）"});
                builder.AddButton("resetCache", {.tooltip = "パッチの表を空にする"});
                builder.AddReadOnlyValue("description", "string", {.tooltip = "選んだ表示の読み方"});
                builder.AddLineGraph("hashOccupancy", SurfaceCacheDebugSettings::OCCUPANCY_HISTORY_LENGTH,
                                     {.tooltip = "パッチの表の使用率（0〜1）の履歴"});
                builder.AddReadOnlyValue("patches", "string", {.tooltip = "使っているパッチの数 / 表の容量"});
                builder.AddReadOnlyValue("allocateMs", "float", {.unit = "ms", .tooltip = "Allocate の GPU 時間"});
                builder.AddReadOnlyValue("traceMs", "float", {.unit = "ms", .tooltip = "Trace の GPU 時間"});
                builder.AddReadOnlyValue(
                    "resolveMs", "float",
                    {.unit = "ms", .tooltip = "Resolve（集め、Resolve、A-Trous、Temporal、Upsample）の GPU 時間の和"});
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                const SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
                for (const SurfaceCacheViewItem& item : VIEW_ITEMS)
                {
                    if (item.view == settings.view)
                    {
                        writer.Set("debugView", std::string(item.label));
                        writer.Set("description", std::string(item.description));
                    }
                }
                writer.Set("rayVisualization", settings.ray_visualization);
                writer.Set("selectedPixelX", settings.selected_pixel_x);
                writer.Set("selectedPixelY", settings.selected_pixel_y);
                writer.SetLineGraph("hashOccupancy", std::span<const float>(settings.occupancy_history.data(),
                                                                            settings.occupancy_count));
                writer.Set("patches", std::format("{} / {}", settings.used_patches, settings.patch_capacity));
                constexpr std::array<std::string_view, 1> ALLOCATE{"SurfaceCacheAllocate"};
                constexpr std::array<std::string_view, 1> TRACE{"SurfaceCacheTrace"};
                constexpr std::array<std::string_view, 5> RESOLVE{"SurfaceCacheGatherSamples", "SurfaceCacheResolve",
                                                                  "SurfaceCacheATrous", "SurfaceCacheTemporal",
                                                                  "SurfaceCacheUpsample"};
                writer.Set("allocateMs", SumPassMilliseconds(ALLOCATE));
                writer.Set("traceMs", SumPassMilliseconds(TRACE));
                writer.Set("resolveMs", SumPassMilliseconds(RESOLVE));
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
                if (widget_id == "rayVisualization")
                {
                    if (!value.is_boolean())
                    {
                        return false;
                    }
                    settings.ray_visualization = value.get<bool>();
                    return true;
                }
                if (widget_id == "resetCache")
                {
                    // Lighting ウィンドウの Reset Cache は DebugSetWidget で押す（D-EDT-16）。true
                    // のときだけ押したとみなす。
                    if (!value.is_boolean())
                    {
                        return false;
                    }
                    settings.reset_requested = settings.reset_requested || value.get<bool>();
                    return true;
                }
                if (widget_id == "selectedPixelX" || widget_id == "selectedPixelY")
                {
                    if (!value.is_number_integer())
                    {
                        return false;
                    }
                    int32_t& target =
                        widget_id == "selectedPixelX" ? settings.selected_pixel_x : settings.selected_pixel_y;
                    target = value.get<int32_t>();
                    return true;
                }
                if (widget_id != "debugView" || !value.is_string())
                {
                    return false;
                }
                // ID（--debug-widget）と表示名（エディタ）のどちらも受け付ける。
                const std::string text = value.get<std::string>();
                for (const SurfaceCacheViewItem& item : VIEW_ITEMS)
                {
                    if (item.id == text || item.label == text)
                    {
                        settings.view = item.view;
                        return true;
                    }
                }
                return false;
            }

            bool Invoke(std::string_view widget_id) override
            {
                if (widget_id != "resetCache")
                {
                    return false;
                }
                GetSurfaceCacheDebugSettings().reset_requested = true;
                return true;
            }
        };

        SDENGINE_DEBUG_PANEL(SurfaceCacheDebugPanel);
    }
}
