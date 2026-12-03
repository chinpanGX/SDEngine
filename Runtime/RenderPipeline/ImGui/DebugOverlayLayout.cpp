#include "pch.h"

#include "RenderPipeline/ImGui/DebugOverlayLayout.h"

#include <format>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        DebugOverlayElement MakeElement(const DebugPanelDefinition& panel, const DebugWidgetDefinition& widget)
        {
            DebugOverlayElement element;
            element.panel = panel.name;
            element.name = widget.name;
            element.kind = widget.kind;
            element.label = std::format("{}##{}/{}", widget.name, panel.name, widget.name);
            element.meta = widget.meta;
            element.columns = widget.columns;
            element.length = widget.length;
            if (widget.kind == DebugWidgetKind::Enum)
            {
                for (const std::string& value : widget.enum_values)
                {
                    element.enum_items += value;
                    element.enum_items.push_back('\0');
                }
                element.enum_items.push_back('\0');
                // SetWidget が受け取る値は、ID があれば ID、無ければ表示名（DebugSetWidget と同じ）。
                element.enum_values = widget.enum_ids.empty() ? widget.enum_values : widget.enum_ids;
            }
            return element;
        }
    }

    DebugOverlayLayout BuildDebugOverlayLayout(std::span<const DebugPanelDefinition> definitions, int32_t revision)
    {
        DebugOverlayLayout layout;
        layout.revision = revision;
        layout.panels.reserve(definitions.size());
        for (const DebugPanelDefinition& definition : definitions)
        {
            DebugOverlayPanel& panel = layout.panels.emplace_back();
            panel.name = definition.name;
            panel.elements.reserve(definition.widgets.size());
            for (const DebugWidgetDefinition& widget : definition.widgets)
            {
                panel.elements.push_back(MakeElement(definition, widget));
            }
        }
        return layout;
    }

    bool UpdateDebugOverlayLayout(DebugOverlayLayout& layout, DebugPanels& panels)
    {
        if (layout.revision == panels.GetRevision())
        {
            return false;
        }
        layout = BuildDebugOverlayLayout(panels.GetDefinitions(), panels.GetRevision());
        return true;
    }

    nlohmann::json WriteDebugOverlayElements(const DebugOverlayLayout& layout)
    {
        nlohmann::json elements = nlohmann::json::array();
        for (const DebugOverlayPanel& panel : layout.panels)
        {
            for (const DebugOverlayElement& element : panel.elements)
            {
                elements.push_back(
                    {{"panel", element.panel}, {"name", element.name}, {"kind", ToString(element.kind)}});
            }
        }
        return elements;
    }
}
