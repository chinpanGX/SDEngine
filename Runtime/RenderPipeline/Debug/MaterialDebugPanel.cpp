#include "pch.h"

#include "RenderPipeline/Debug/MaterialLightingDebugPanels.h"

#include <array>
#include <string>
#include <string_view>

#include "Core/DebugPanel.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"

// 「Material」パネル（FR-DBG-07）。Albedo、Normal、Smoothness、Metallic、Ambient Occlusion を、1 つの Enum で選ぶ。
// Scene View のデバッグ表示と同じ値を読み書きする。Lighting パネルの値（LightingOnly など）のときは None を表示する。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        DebugViewSettings* material_settings = nullptr;
        int32_t material_view_id = 0;
    }

    void SetMaterialDebugPanelSource(DebugViewSettings* settings, int32_t view_id)
    {
        material_settings = settings;
        material_view_id = view_id;
    }

    namespace
    {
        struct MaterialItem
        {
            std::string_view label;
            DebugViewMode mode;
        };

        constexpr std::array<MaterialItem, 6> MATERIAL_ITEMS{{{"None", DebugViewMode::None},
                                                              {"Albedo", DebugViewMode::Albedo},
                                                              {"Normal", DebugViewMode::Normal},
                                                              {"Smoothness", DebugViewMode::Smoothness},
                                                              {"Metallic", DebugViewMode::Metallic},
                                                              {"Ambient Occlusion", DebugViewMode::AmbientOcclusion}}};

        class MaterialDebugPanel final : public IDebugPanel
        {
          public:
            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("Material");
                std::array<std::string_view, MATERIAL_ITEMS.size()> labels{};
                for (size_t i = 0; i < MATERIAL_ITEMS.size(); ++i)
                {
                    labels[i] = MATERIAL_ITEMS[i].label;
                }
                builder.AddEnum("view", "MaterialDebugView", labels,
                                {.tooltip = "GBuffer の値を表示する。同時に選べるのは 1 つ"});
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                if (material_settings == nullptr)
                {
                    return;
                }
                const DebugViewMode current = material_settings->GetDebugViewMode(material_view_id);
                std::string_view label = "None";
                for (const MaterialItem& item : MATERIAL_ITEMS)
                {
                    if (item.mode == current)
                    {
                        label = item.label;
                    }
                }
                writer.Set("view", std::string(label));
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                if (widget_id != "view" || !value.is_string() || material_settings == nullptr)
                {
                    return false;
                }
                const std::string text = value.get<std::string>();
                for (const MaterialItem& item : MATERIAL_ITEMS)
                {
                    if (item.label == text)
                    {
                        material_settings->SetDebugViewMode(material_view_id, item.mode);
                        return true;
                    }
                }
                return false;
            }
        };

        SDENGINE_DEBUG_PANEL(MaterialDebugPanel);
    }
}
