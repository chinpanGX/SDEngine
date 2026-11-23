#include "pch.h"

#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include "Core/DebugPanel.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"

// 「Lighting」パネル（FR-DBG-07）。ライティングのみと CSM の分割を、1 つの Enum で選ぶ。
// Scene View のデバッグ表示と同じ値を読み書きする。Material パネルの値のときは None を表示する。
// dropped_light_count（クラスタの上限を超えて捨てたライトの数）を読み取り専用で出す。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        DebugViewSettings* lighting_settings = nullptr;
        int32_t lighting_view_id = 0;
        std::function<LightingStats()> lighting_stats_getter;
    }

    void SetLightingDebugPanelSource(DebugViewSettings* settings, int32_t view_id,
                                     std::function<LightingStats()> lighting_stats)
    {
        lighting_settings = settings;
        lighting_view_id = view_id;
        lighting_stats_getter = std::move(lighting_stats);
    }

    namespace
    {
        struct LightingItem
        {
            std::string_view label;
            DebugViewMode mode;
        };

        // 表示名と CSM の 4 色は、URP のデバッグ表示（Lighting Debug Mode、Shadow Cascades）に合わせたつもりだが、
        // URP のソースで確かめていない（版と取得日の記録なし。確かめたらここに書く）。
        constexpr std::array<LightingItem, 3> LIGHTING_ITEMS{{{"None", DebugViewMode::None},
                                                              {"Lighting Only", DebugViewMode::LightingOnly},
                                                              {"Shadow Cascades", DebugViewMode::ShadowCascades}}};

        class LightingDebugPanel final : public IDebugPanel
        {
          public:
            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("Lighting");
                std::array<std::string_view, LIGHTING_ITEMS.size()> labels{};
                for (size_t i = 0; i < LIGHTING_ITEMS.size(); ++i)
                {
                    labels[i] = LIGHTING_ITEMS[i].label;
                }
                builder.AddEnum("view", "LightingDebugView", labels,
                                {.tooltip = "ライティングだけ、または CSM の分割を表示する。同時に選べるのは 1 つ"});
                builder.AddReadOnlyValue("dropped_light_count", "int",
                                         {.tooltip = "クラスタの上限を超えて捨てた、ライトとクラスタの組の数"});
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                if (lighting_settings != nullptr)
                {
                    const DebugViewMode current = lighting_settings->GetDebugViewMode(lighting_view_id);
                    std::string_view label = "None";
                    for (const LightingItem& item : LIGHTING_ITEMS)
                    {
                        if (item.mode == current)
                        {
                            label = item.label;
                        }
                    }
                    writer.Set("view", std::string(label));
                }
                if (lighting_stats_getter)
                {
                    const LightingStats stats = lighting_stats_getter();
                    if (stats.is_valid)
                    {
                        writer.Set("dropped_light_count", stats.dropped_light_count);
                    }
                }
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                if (widget_id != "view" || !value.is_string() || lighting_settings == nullptr)
                {
                    return false;
                }
                const std::string text = value.get<std::string>();
                for (const LightingItem& item : LIGHTING_ITEMS)
                {
                    if (item.label == text)
                    {
                        lighting_settings->SetDebugViewMode(lighting_view_id, item.mode);
                        return true;
                    }
                }
                return false;
            }
        };

        SDENGINE_DEBUG_PANEL(LightingDebugPanel);
    }
}
