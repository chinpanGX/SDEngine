#include "pch.h"
#include "Core/DebugPanel.h"

namespace SDEngine
{
    namespace
    {
        nlohmann::json WriteMeta(const DebugWidgetMeta& meta)
        {
            nlohmann::json json = nlohmann::json::object();
            if (meta.min)
            {
                json["min"] = *meta.min;
            }
            if (meta.max)
            {
                json["max"] = *meta.max;
            }
            if (meta.step)
            {
                json["step"] = *meta.step;
            }
            if (!meta.unit.empty())
            {
                json["unit"] = meta.unit;
            }
            if (!meta.tooltip.empty())
            {
                json["tooltip"] = meta.tooltip;
            }
            return json;
        }

        nlohmann::json WriteWidget(const DebugWidgetDefinition& widget)
        {
            nlohmann::json json = nlohmann::json::object();
            json["name"] = widget.name;
            // enum、bool、int、float は、型情報と同じ ftype だけで表す。ほかは Debugger 専用の widget を書く。
            const bool is_value = widget.kind == DebugWidgetKind::Enum || widget.kind == DebugWidgetKind::Bool ||
                                  widget.kind == DebugWidgetKind::Int || widget.kind == DebugWidgetKind::Float;
            if (!is_value)
            {
                json["widget"] = std::string(ToString(widget.kind));
            }
            if (!widget.ftype.empty())
            {
                json["ftype"] = widget.ftype;
            }
            if (widget.kind == DebugWidgetKind::Enum)
            {
                json["enum"] = widget.enum_name;
                json["enumValues"] = widget.enum_values;
                if (!widget.enum_ids.empty())
                {
                    json["enumIds"] = widget.enum_ids;
                }
            }
            if (const nlohmann::json meta = WriteMeta(widget.meta); !meta.empty())
            {
                json["meta"] = meta;
            }
            if (widget.meta.visible_if)
            {
                json["visibleIf"] = *widget.meta.visible_if;
            }
            if (widget.kind == DebugWidgetKind::Table)
            {
                nlohmann::json columns = nlohmann::json::array();
                for (const DebugTableColumn& column : widget.columns)
                {
                    columns.push_back({{"name", column.name}, {"ftype", column.ftype}});
                }
                json["columns"] = std::move(columns);
            }
            if (widget.kind == DebugWidgetKind::LineGraph)
            {
                json["length"] = widget.length;
            }
            return json;
        }
    }

    nlohmann::json WriteDebugPanelDefinition(const DebugPanelDefinition& definition)
    {
        nlohmann::json widgets = nlohmann::json::array();
        for (const DebugWidgetDefinition& widget : definition.widgets)
        {
            widgets.push_back(WriteWidget(widget));
        }
        return {{"name", definition.name}, {"widgets", std::move(widgets)}};
    }

    nlohmann::json WriteDebugPanelDefinition(std::string_view name)
    {
        for (const DebugPanelEntry& entry : AutoRegistry<DebugPanelEntry>::GetEntries())
        {
            if (entry.name == name)
            {
                DebugPanelBuilder builder;
                entry.create()->Describe(builder);
                return WriteDebugPanelDefinition(builder.GetDefinition());
            }
        }
        return nullptr;
    }

    nlohmann::json WriteDebugPanelDefinitions(DebugPanels& panels)
    {
        nlohmann::json array = nlohmann::json::array();
        for (const DebugPanelDefinition& definition : panels.GetDefinitions())
        {
            array.push_back(WriteDebugPanelDefinition(definition));
        }
        return array;
    }
}
