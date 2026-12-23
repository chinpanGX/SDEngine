#include "Runtime/DebugWidgetArguments.h"

#include <format>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"

namespace SDEngine
{
    Result<CommandLineOptions, std::string> ApplyDebugWidgets(CommandLineOptions options)
    {
        if (options.debug_widgets.empty())
        {
            return options;
        }
        DebugPanels panels;
        for (const CommandLineOptions::DebugWidgetArgument& widget : options.debug_widgets)
        {
            IDebugPanel* panel = panels.Find(widget.panel);
            if (panel == nullptr)
            {
                return std::unexpected(std::format("--debug-widget のパネルが無い: {}", widget.panel));
            }
            nlohmann::json json = nlohmann::json::parse(widget.value, nullptr, false);
            if (json.is_discarded())
            {
                json = widget.value;
            }
            if (!panel->SetWidget(widget.widget, json))
            {
                return std::unexpected(std::format("--debug-widget の値を受け付けない: {}/{}={}", widget.panel,
                                                   widget.widget, widget.value));
            }
        }
        return options;
    }
}
