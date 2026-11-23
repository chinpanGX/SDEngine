#include "pch.h"

#include <array>
#include <string>
#include <string_view>

#include "Core/DebugPanel.h"
#include "RenderPipeline/Toon/ToonDebugView.h"

// 「Toon」パネル（FR-DBG-09）。トゥーンの式の項を、1 つの Enum で選んで表示する。SetWidget は ID（--debug-widget）と
// 表示名（エディタの選択肢）のどちらも受ける。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        class ToonDebugPanel final : public IDebugPanel
        {
          public:
            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("Toon");
                std::array<std::string_view, TOON_DEBUG_VIEW_ITEMS.size()> ids{};
                std::array<std::string_view, TOON_DEBUG_VIEW_ITEMS.size()> labels{};
                for (size_t i = 0; i < TOON_DEBUG_VIEW_ITEMS.size(); ++i)
                {
                    ids[i] = TOON_DEBUG_VIEW_ITEMS[i].id;
                    labels[i] = TOON_DEBUG_VIEW_ITEMS[i].label;
                }
                builder.AddEnum("view", "ToonDebugView", ids, labels,
                                {.tooltip = "MToon の式の項を、露出を通さずに表示する"});
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                const ToonDebugViewMode current = GetToonDebugSettings().view;
                for (const ToonDebugViewItem& item : TOON_DEBUG_VIEW_ITEMS)
                {
                    if (item.mode == current)
                    {
                        writer.Set("view", std::string(item.label));
                    }
                }
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                if (widget_id != "view" || !value.is_string())
                {
                    return false;
                }
                const std::string text = value.get<std::string>();
                for (const ToonDebugViewItem& item : TOON_DEBUG_VIEW_ITEMS)
                {
                    if (item.id == text || item.label == text)
                    {
                        GetToonDebugSettings().view = item.mode;
                        return true;
                    }
                }
                return false;
            }
        };

        SDENGINE_DEBUG_PANEL(ToonDebugPanel);
    }
}
