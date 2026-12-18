#include "pch.h"
#include "Core/DebugPanel.h"

#include <algorithm>

#include "Core/Assert.h"

namespace SDEngine
{
    template class SDENGINE_API AutoRegistry<DebugPanelEntry>;

    std::string_view ToString(DebugWidgetKind kind)
    {
        switch (kind)
        {
        case DebugWidgetKind::Enum:
            return "enum";
        case DebugWidgetKind::Bool:
            return "bool";
        case DebugWidgetKind::Int:
            return "int";
        case DebugWidgetKind::Float:
            return "float";
        case DebugWidgetKind::Button:
            return "button";
        case DebugWidgetKind::ReadOnlyValue:
            return "readonly";
        case DebugWidgetKind::Table:
            return "table";
        case DebugWidgetKind::LineGraph:
            return "lineGraph";
        case DebugWidgetKind::RenderGraphMatrix:
            return "renderGraphMatrix";
        }
        return "";
    }

    void DebugPanelBuilder::SetName(std::string_view name)
    {
        this->definition.name = std::string(name);
    }

    DebugWidgetDefinition& DebugPanelBuilder::Add(std::string_view widget_id, DebugWidgetKind kind,
                                                  DebugWidgetMeta meta)
    {
        Check(!widget_id.empty(), "デバッグパネルのウィジェットの名前が空");
        const bool duplicated = std::ranges::any_of(
            this->definition.widgets, [&](const DebugWidgetDefinition& widget) { return widget.name == widget_id; });
        Check(!duplicated, "デバッグパネルのウィジェットの名前が重なっている");
        DebugWidgetDefinition& widget = this->definition.widgets.emplace_back();
        widget.name = std::string(widget_id);
        widget.kind = kind;
        widget.meta = std::move(meta);
        return widget;
    }

    void DebugPanelBuilder::AddEnum(std::string_view widget_id, std::string_view enum_name,
                                    std::span<const std::string_view> values, DebugWidgetMeta meta)
    {
        DebugWidgetDefinition& widget = this->Add(widget_id, DebugWidgetKind::Enum, std::move(meta));
        widget.ftype = "enum";
        widget.enum_name = std::string(enum_name);
        for (const std::string_view value : values)
        {
            widget.enum_values.emplace_back(value);
        }
    }

    void DebugPanelBuilder::AddEnum(std::string_view widget_id, std::string_view enum_name,
                                    std::span<const std::string_view> ids, std::span<const std::string_view> labels,
                                    DebugWidgetMeta meta)
    {
        this->AddEnum(widget_id, enum_name, labels, std::move(meta));
        DebugWidgetDefinition& widget = this->definition.widgets.back();
        for (const std::string_view id : ids)
        {
            widget.enum_ids.emplace_back(id);
        }
    }

    void DebugPanelBuilder::AddBool(std::string_view widget_id, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::Bool, std::move(meta)).ftype = "bool";
    }

    void DebugPanelBuilder::AddInt(std::string_view widget_id, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::Int, std::move(meta)).ftype = "int";
    }

    void DebugPanelBuilder::AddFloat(std::string_view widget_id, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::Float, std::move(meta)).ftype = "float";
    }

    void DebugPanelBuilder::AddButton(std::string_view widget_id, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::Button, std::move(meta));
    }

    void DebugPanelBuilder::AddReadOnlyValue(std::string_view widget_id, std::string_view ftype, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::ReadOnlyValue, std::move(meta)).ftype = std::string(ftype);
    }

    void DebugPanelBuilder::AddTable(std::string_view widget_id, std::vector<DebugTableColumn> columns,
                                     DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::Table, std::move(meta)).columns = std::move(columns);
    }

    void DebugPanelBuilder::AddLineGraph(std::string_view widget_id, uint32_t length, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::LineGraph, std::move(meta)).length = length;
    }

    void DebugPanelBuilder::AddRenderGraphMatrix(std::string_view widget_id, DebugWidgetMeta meta)
    {
        this->Add(widget_id, DebugWidgetKind::RenderGraphMatrix, std::move(meta));
    }

    const DebugPanelDefinition& DebugPanelBuilder::GetDefinition() const
    {
        return this->definition;
    }

    // sink へ渡すときは JSON のオブジェクトを作らない（std::map は作るだけで確保する）。
    DebugValueWriter::DebugValueWriter(IDebugValueSink& sink, bool can_allocate)
        : values(nullptr), sink(&sink), can_allocate(can_allocate)
    {
    }

    bool DebugValueWriter::CanAllocate() const
    {
        return this->can_allocate;
    }

    bool DebugValueWriter::WritesToSink() const
    {
        return this->sink != nullptr;
    }

    void DebugValueWriter::Set(std::string_view widget_id, nlohmann::json value)
    {
        if (this->sink != nullptr)
        {
            this->sink->WriteValue(widget_id, value);
            return;
        }
        this->values[std::string(widget_id)] = std::move(value);
    }

    void DebugValueWriter::SetText(std::string_view widget_id, std::string_view text)
    {
        if (this->sink != nullptr)
        {
            this->sink->WriteText(widget_id, text);
            return;
        }
        this->values[std::string(widget_id)] = std::string(text);
    }

    void DebugValueWriter::SetLineGraph(std::string_view widget_id, std::span<const float> points)
    {
        if (this->sink != nullptr)
        {
            this->sink->WriteLineGraph(widget_id, points);
            return;
        }
        nlohmann::json array = nlohmann::json::array();
        for (const float point : points)
        {
            array.push_back(point);
        }
        this->values[std::string(widget_id)] = std::move(array);
    }

    void DebugValueWriter::BeginTable(std::string_view widget_id)
    {
        if (this->sink != nullptr)
        {
            this->sink->BeginTable(widget_id);
            return;
        }
        // nlohmann::json のオブジェクトは std::map なので、ほかの値を足しても要素の場所は変わらない。
        this->table = &(this->values[std::string(widget_id)] = nlohmann::json::array());
        this->row = nlohmann::json::array();
    }

    void DebugValueWriter::AddCell(nlohmann::json value)
    {
        if (this->sink != nullptr)
        {
            this->sink->WriteCell(value);
            return;
        }
        this->row.push_back(std::move(value));
    }

    void DebugValueWriter::AddTextCell(std::string_view text)
    {
        if (this->sink != nullptr)
        {
            this->sink->WriteTextCell(text);
            return;
        }
        this->row.push_back(std::string(text));
    }

    void DebugValueWriter::EndRow()
    {
        if (this->sink != nullptr)
        {
            this->sink->EndRow();
            return;
        }
        if (this->table != nullptr)
        {
            this->table->push_back(std::move(this->row));
            this->row = nlohmann::json::array();
        }
    }

    const nlohmann::json& DebugValueWriter::GetValues() const
    {
        return this->values;
    }

    DebugPanels::DebugPanels() : DebugPanels(AutoRegistry<DebugPanelEntry>::GetEntries())
    {
    }

    DebugPanels::DebugPanels(std::span<const DebugPanelEntry> entries)
    {
        // パネルの順は名前の順（自己登録の一覧と同じ）。渡された順によらず並べ直す。
        std::vector<const DebugPanelEntry*> sorted;
        for (const DebugPanelEntry& entry : entries)
        {
            sorted.push_back(&entry);
        }
        std::ranges::stable_sort(sorted, {},
                                 [](const DebugPanelEntry* entry) { return std::string_view(entry->name); });
        for (const DebugPanelEntry* entry : sorted)
        {
            Slot& slot = this->slots.emplace_back();
            slot.create = entry->create;
            slot.panel = entry->create();
            Check(slot.panel != nullptr, "デバッグパネルを作れなかった");
        }
    }

    int32_t DebugPanels::GetRevision() const
    {
        return this->revision.load();
    }

    void DebugPanels::MarkChanged()
    {
        this->revision.fetch_add(1);
        this->dirty = true;
    }

    uint32_t DebugPanels::GetValueRevision() const
    {
        return this->value_revision;
    }

    void DebugPanels::MarkValuesChanged()
    {
        ++this->value_revision;
    }

    uint32_t DebugPanels::GetPanelCount() const
    {
        return static_cast<uint32_t>(this->slots.size());
    }

    IDebugPanel* DebugPanels::Find(std::string_view name)
    {
        this->Describe();
        for (Slot& slot : this->slots)
        {
            if (slot.definition.name == name)
            {
                return slot.panel.get();
            }
        }
        return this->FindInstance(name);
    }

    IDebugPanel* DebugPanels::FindInstance(std::string_view name)
    {
        const size_t at = name.find('@');
        if (at == std::string_view::npos || at == 0 || at + 1 == name.size())
        {
            return nullptr;
        }
        for (Slot& instance : this->instances)
        {
            if (instance.definition.name == name)
            {
                return instance.panel.get();
            }
        }
        const std::string_view base_name = name.substr(0, at);
        for (const Slot& slot : this->slots)
        {
            if (slot.definition.name != base_name)
            {
                continue;
            }
            Slot& instance = this->instances.emplace_back();
            instance.create = slot.create;
            instance.panel = slot.create();
            Check(instance.panel != nullptr, "デバッグパネルを作れなかった");
            // 候補の数などを Describe で覚えるパネルがあるため、作ったら 1 回 Describe する。
            DebugPanelBuilder builder;
            instance.panel->Describe(builder);
            instance.definition = builder.GetDefinition();
            instance.definition.name = std::string(name);
            return instance.panel.get();
        }
        return nullptr;
    }

    std::span<const DebugPanelDefinition> DebugPanels::GetDefinitions()
    {
        this->Describe();
        return this->definitions;
    }

    void DebugPanels::Describe()
    {
        if (!this->dirty)
        {
            return;
        }
        this->definitions.clear();
        for (Slot& slot : this->slots)
        {
            DebugPanelBuilder builder;
            slot.panel->Describe(builder);
            slot.definition = builder.GetDefinition();
            this->definitions.push_back(slot.definition);
        }
        for (Slot& instance : this->instances)
        {
            std::string name = std::move(instance.definition.name);
            DebugPanelBuilder builder;
            instance.panel->Describe(builder);
            instance.definition = builder.GetDefinition();
            instance.definition.name = std::move(name);
        }
        this->dirty = false;
    }

    bool ApplyDebugSetWidget(DebugPanels& panels, std::string_view panel_name, std::string_view widget_id,
                             const nlohmann::json& value)
    {
        IDebugPanel* panel = panels.Find(panel_name);
        if (panel == nullptr || !panel->SetWidget(widget_id, value))
        {
            return false;
        }
        panels.MarkValuesChanged();
        return true;
    }

    bool ApplyDebugInvoke(DebugPanels& panels, std::string_view panel_name, std::string_view widget_id)
    {
        IDebugPanel* panel = panels.Find(panel_name);
        if (panel == nullptr || !panel->Invoke(widget_id))
        {
            return false;
        }
        panels.MarkValuesChanged();
        return true;
    }
}
