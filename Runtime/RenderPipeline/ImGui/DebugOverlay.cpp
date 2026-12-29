#include "pch.h"

#include "RenderPipeline/ImGui/DebugOverlay.h"

#include <algorithm>
#include <charconv>

#include <imgui.h>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // Windows の仮想キーコード。
        constexpr int32_t KEY_BACKSPACE = 0x08;
        constexpr size_t MAX_PENDING_INPUT = 4096;
        constexpr size_t NO_PANEL = static_cast<size_t>(-1);
        // 表示中の値を読み直す間隔（秒）。エディタへ値を送る頻度（5〜10 Hz）の遅い側に合わせる。
        constexpr float REFRESH_INTERVAL_SECONDS = 0.2f;
        constexpr float WINDOW_WIDTH = 360.0f;
        constexpr float WINDOW_CASCADE = 24.0f;

        ImGuiKey ToImGuiKey(int32_t key)
        {
            switch (key)
            {
            case 0x08:
                return ImGuiKey_Backspace;
            case 0x09:
                return ImGuiKey_Tab;
            case 0x0D:
                return ImGuiKey_Enter;
            case 0x1B:
                return ImGuiKey_Escape;
            case 0x20:
                return ImGuiKey_Space;
            case 0x21:
                return ImGuiKey_PageUp;
            case 0x22:
                return ImGuiKey_PageDown;
            case 0x23:
                return ImGuiKey_End;
            case 0x24:
                return ImGuiKey_Home;
            case 0x25:
                return ImGuiKey_LeftArrow;
            case 0x26:
                return ImGuiKey_UpArrow;
            case 0x27:
                return ImGuiKey_RightArrow;
            case 0x28:
                return ImGuiKey_DownArrow;
            case 0x2E:
                return ImGuiKey_Delete;
            default:
                if (key >= '0' && key <= '9')
                {
                    return static_cast<ImGuiKey>(ImGuiKey_0 + (key - '0'));
                }
                if (key >= 'A' && key <= 'Z')
                {
                    return static_cast<ImGuiKey>(ImGuiKey_A + (key - 'A'));
                }
                return ImGuiKey_None;
            }
        }

        int ToImGuiButton(MouseButton button)
        {
            switch (button)
            {
            case MouseButton::Right:
                return ImGuiMouseButton_Right;
            case MouseButton::Middle:
                return ImGuiMouseButton_Middle;
            default:
                return ImGuiMouseButton_Left;
            }
        }

        bool IsKeyboard(const InputEvent& event)
        {
            // キーボードから来た文字は、番号が 0。日本語入力から来た文字と変換中の文字は、キーボードとみなさない。
            // オーバーレイがキーを取ったときに窓が確定させた文字を、ゲームの欄に届けるため。
            return event.type == InputEventType::KeyDown || event.type == InputEventType::KeyUp ||
                   event.type == InputEventType::KeyRepeat ||
                   (event.type == InputEventType::Text && event.generation == 0);
        }

        bool IsMouse(const InputEvent& event)
        {
            return event.type == InputEventType::MouseDown || event.type == InputEventType::MouseUp ||
                   event.type == InputEventType::MouseMove || event.type == InputEventType::MouseWheel;
        }

        bool IsInteractive(DebugWidgetKind kind)
        {
            return kind == DebugWidgetKind::Enum || kind == DebugWidgetKind::Bool || kind == DebugWidgetKind::Int ||
                   kind == DebugWidgetKind::Float || kind == DebugWidgetKind::Button;
        }

        // 表示したときにフォーカスを置くパネル（操作できる要素を持つ最初のもの）。キーボードだけで操作を始められる。
        size_t FindFocusPanel(const DebugOverlayLayout& layout)
        {
            for (size_t i = 0; i < layout.panels.size(); ++i)
            {
                const auto& elements = layout.panels[i].elements;
                if (std::ranges::any_of(elements, [](const DebugOverlayElement& e) { return IsInteractive(e.kind); }))
                {
                    return i;
                }
            }
            return NO_PANEL;
        }

        // セルと読み取り専用の値の文字。数と真偽は、決まった大きさのバッファに書いてから out に写す
        // （out の容量が足りていれば確保しない）。
        void FormatCell(const nlohmann::json& value, std::string& out)
        {
            // double の最大値を小数 3 桁の固定小数点で書いても収まる長さ。
            char buffer[320];
            if (value.is_string())
            {
                out = value.get_ref<const std::string&>();
            }
            else if (value.is_number_float())
            {
                const auto result =
                    std::to_chars(buffer, buffer + sizeof(buffer), value.get<double>(), std::chars_format::fixed, 3);
                out.assign(buffer, result.ptr);
            }
            else if (value.is_number_unsigned())
            {
                out.assign(buffer, std::to_chars(buffer, buffer + sizeof(buffer), value.get<uint64_t>()).ptr);
            }
            else if (value.is_number_integer())
            {
                out.assign(buffer, std::to_chars(buffer, buffer + sizeof(buffer), value.get<int64_t>()).ptr);
            }
            else if (value.is_boolean())
            {
                out = value.get<bool>() ? "true" : "false";
            }
            else
            {
                out = value.dump();
            }
        }

        // Enum の表示名を、項目の添字にする。無ければ -1。
        int32_t FindEnumIndex(const DebugOverlayElement& element, std::string_view text)
        {
            const auto found = std::ranges::find(element.enum_values, text);
            return found == element.enum_values.end()
                       ? -1
                       : static_cast<int32_t>(std::distance(element.enum_values.begin(), found));
        }

        // Enum の値（SetWidget と同じ ID か表示名、または添字）を、項目の添字にする。無ければ -1。
        int32_t FindEnumIndex(const DebugOverlayElement& element, const nlohmann::json& value)
        {
            if (value.is_number_integer())
            {
                const int32_t index = value.get<int32_t>();
                return index >= 0 && static_cast<size_t>(index) < element.enum_values.size() ? index : -1;
            }
            return value.is_string() ? FindEnumIndex(element, std::string_view(value.get_ref<const std::string&>()))
                                     : -1;
        }

        void ReadTable(const DebugOverlayElement& element, const nlohmann::json& value, DebugOverlay::CachedValue& out);

        void ReadValue(const DebugOverlayElement& element, const nlohmann::json& value, DebugOverlay::CachedValue& out)
        {
            out.has_value = true;
            switch (element.kind)
            {
            case DebugWidgetKind::Bool:
                out.flag = value.is_boolean() && value.get<bool>();
                break;
            case DebugWidgetKind::Int:
                out.integer = value.is_number() ? value.get<int32_t>() : 0;
                break;
            case DebugWidgetKind::Float:
                out.number = value.is_number() ? value.get<float>() : 0.0f;
                break;
            case DebugWidgetKind::Enum:
                out.enum_index = FindEnumIndex(element, value);
                break;
            case DebugWidgetKind::LineGraph:
                out.points.clear();
                if (value.is_array())
                {
                    for (const nlohmann::json& point : value)
                    {
                        out.points.push_back(point.is_number() ? point.get<float>() : 0.0f);
                    }
                }
                break;
            case DebugWidgetKind::Table:
                ReadTable(element, value, out);
                break;
            case DebugWidgetKind::Button:
                break;
            default:
                FormatCell(value, out.text);
                break;
            }
        }

        // 行は、列の並びの配列か、列の名前をキーにしたオブジェクト。
        void ReadTable(const DebugOverlayElement& element, const nlohmann::json& value, DebugOverlay::CachedValue& out)
        {
            const size_t column_count = std::max<size_t>(1, element.columns.size());
            out.cells.clear();
            out.row_count = 0;
            if (!value.is_array())
            {
                return;
            }
            for (const nlohmann::json& row : value)
            {
                for (size_t c = 0; c < column_count; ++c)
                {
                    const nlohmann::json* cell = nullptr;
                    if (row.is_array() && c < row.size())
                    {
                        cell = &row[c];
                    }
                    else if (row.is_object() && c < element.columns.size() && row.contains(element.columns[c].name))
                    {
                        cell = &row[element.columns[c].name];
                    }
                    std::string& text = out.cells.emplace_back();
                    if (cell != nullptr)
                    {
                        FormatCell(*cell, text);
                    }
                }
                ++out.row_count;
            }
        }

        // パネル 1 つの値を、JSON にためずに CachedValue へ写す。文字と点は、前の容量を使い回す。
        class ValueSink final : public IDebugValueSink
        {
          public:
            ValueSink(const DebugOverlayPanel& panel, std::vector<DebugOverlay::CachedValue>& values)
                : panel(panel), values(values)
            {
            }

            void WriteValue(std::string_view widget_id, const nlohmann::json& value) override
            {
                if (DebugOverlay::CachedValue* out = this->Find(widget_id))
                {
                    ReadValue(*this->element, value, *out);
                }
            }

            void WriteText(std::string_view widget_id, std::string_view text) override
            {
                DebugOverlay::CachedValue* out = this->Find(widget_id);
                if (out == nullptr)
                {
                    return;
                }
                out->has_value = true;
                if (this->element->kind == DebugWidgetKind::Enum)
                {
                    out->enum_index = FindEnumIndex(*this->element, text);
                }
                else
                {
                    out->text.assign(text);
                }
            }

            void WriteLineGraph(std::string_view widget_id, std::span<const float> points) override
            {
                if (DebugOverlay::CachedValue* out = this->Find(widget_id))
                {
                    out->has_value = true;
                    out->points.assign(points.begin(), points.end());
                }
            }

            void BeginTable(std::string_view widget_id) override
            {
                this->table = this->Find(widget_id);
                this->column = 0;
                if (this->table != nullptr)
                {
                    this->column_count = std::max<size_t>(1, this->element->columns.size());
                    this->table->has_value = true;
                    this->table->row_count = 0;
                }
            }

            void WriteCell(const nlohmann::json& value) override
            {
                if (std::string* cell = this->NextCell())
                {
                    FormatCell(value, *cell);
                }
            }

            void WriteTextCell(std::string_view text) override
            {
                if (std::string* cell = this->NextCell())
                {
                    cell->assign(text);
                }
            }

            // 足りない列は空にし、列の数を超えたセルは捨てる（JSON の行の読み方と同じ）。
            void EndRow() override
            {
                if (this->table == nullptr)
                {
                    return;
                }
                while (std::string* cell = this->NextCell())
                {
                    cell->clear();
                }
                this->column = 0;
                ++this->table->row_count;
            }

          private:
            DebugOverlay::CachedValue* Find(std::string_view widget_id)
            {
                for (size_t e = 0; e < this->panel.elements.size(); ++e)
                {
                    if (this->panel.elements[e].name == widget_id)
                    {
                        this->element = &this->panel.elements[e];
                        return &this->values[e];
                    }
                }
                return nullptr;
            }

            // 今の行の次のセル。行が増えたときだけ cells を伸ばす（減っても縮めず、row_count までを描く）。
            std::string* NextCell()
            {
                if (this->table == nullptr || this->column >= this->column_count)
                {
                    return nullptr;
                }
                const size_t index = this->table->row_count * this->column_count + this->column++;
                if (index >= this->table->cells.size())
                {
                    this->table->cells.resize(index + 1);
                }
                return &this->table->cells[index];
            }

            const DebugOverlayPanel& panel;
            std::vector<DebugOverlay::CachedValue>& values;
            // Find が最後に見つけた要素。
            const DebugOverlayElement* element = nullptr;
            DebugOverlay::CachedValue* table = nullptr;
            size_t column_count = 1;
            size_t column = 0;
        };
    }

    DebugOverlay::DebugOverlay(DebugPanels& panels) : panels(panels)
    {
        this->pending_input.reserve(256);
    }

    bool DebugOverlay::IsVisible() const
    {
        return this->visible;
    }

    void DebugOverlay::SetVisible(bool shown)
    {
        if (this->visible == shown)
        {
            return;
        }
        this->visible = shown;
        this->pending_input.clear();
        this->focus_requested = shown;
        // 隠すときは、押したままのキーとボタンを ImGui の側で離す。
        this->release_requested = !shown;
        this->refresh_requested = true;
        if (!shown)
        {
            this->want_keyboard = false;
            this->want_mouse = false;
        }
    }

    bool DebugOverlay::WantsKeyboard() const
    {
        return this->want_keyboard;
    }

    bool DebugOverlay::FilterInput(std::span<const InputEvent> events, std::vector<InputEvent>& play)
    {
        play.clear();
        bool toggled = false;
        for (const InputEvent& event : events)
        {
            if (event.type == InputEventType::KeyDown && event.key == KEY_BACKSPACE && event.ctrl && !event.alt)
            {
                this->SetVisible(!this->visible);
                toggled = true;
                continue;
            }
            if (this->visible && (IsKeyboard(event) || IsMouse(event) || event.type == InputEventType::Reset ||
                                  event.type == InputEventType::FocusLost))
            {
                if (this->pending_input.size() >= MAX_PENDING_INPUT)
                {
                    // ImGui のフレームが来ない（SDR でない、Game View を描かない）あいだにたまり続けないように捨てる。
                    this->pending_input.clear();
                }
                this->pending_input.push_back(event);
            }
            const bool captured = (IsKeyboard(event) && this->want_keyboard) || (IsMouse(event) && this->want_mouse);
            if (!captured)
            {
                play.push_back(event);
            }
        }
        return toggled;
    }

    void DebugOverlay::BeforeFrame(uint32_t width, uint32_t height)
    {
        static_cast<void>(width);
        static_cast<void>(height);
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        if (this->release_requested)
        {
            io.AddFocusEvent(false);
            this->release_requested = false;
        }
        for (const InputEvent& event : this->pending_input)
        {
            switch (event.type)
            {
            case InputEventType::MouseMove:
                io.AddMousePosEvent(event.x, event.y);
                break;
            case InputEventType::MouseDown:
            case InputEventType::MouseUp:
                io.AddMousePosEvent(event.x, event.y);
                io.AddMouseButtonEvent(ToImGuiButton(event.button), event.type == InputEventType::MouseDown);
                break;
            case InputEventType::MouseWheel:
                io.AddMouseWheelEvent(0.0f, event.wheel);
                break;
            case InputEventType::KeyDown:
            case InputEventType::KeyUp: {
                io.AddKeyEvent(ImGuiMod_Ctrl, event.ctrl);
                io.AddKeyEvent(ImGuiMod_Shift, event.shift);
                io.AddKeyEvent(ImGuiMod_Alt, event.alt);
                const ImGuiKey key = ToImGuiKey(event.key);
                if (key != ImGuiKey_None)
                {
                    io.AddKeyEvent(key, event.type == InputEventType::KeyDown);
                }
                break;
            }
            case InputEventType::Reset:
            case InputEventType::FocusLost:
                io.AddFocusEvent(false);
                break;
            default:
                break;
            }
        }
        this->pending_input.clear();
    }

    void DebugOverlay::Draw(const RenderScene& scene, uint32_t width, uint32_t height)
    {
        static_cast<void>(scene);
        static_cast<void>(width);
        static_cast<void>(height);
        this->DrawWindows();
    }

    void DebugOverlay::DrawWindows()
    {
        if (!this->visible)
        {
            return;
        }
        if (UpdateDebugOverlayLayout(this->layout, this->panels))
        {
            this->values.assign(this->layout.panels.size(), {});
            for (size_t p = 0; p < this->layout.panels.size(); ++p)
            {
                this->values[p].resize(this->layout.panels[p].elements.size());
            }
            this->refresh_requested = true;
        }
        if (const uint32_t value_revision = this->panels.GetValueRevision();
            this->refresh_requested || value_revision != this->read_value_revision)
        {
            this->Refresh(true);
            this->refresh_requested = false;
            this->read_value_revision = value_revision;
            this->since_refresh_seconds = 0.0f;
        }
        else if (this->since_refresh_seconds += ImGui::GetIO().DeltaTime;
                 this->since_refresh_seconds >= REFRESH_INTERVAL_SECONDS)
        {
            // 毎フレーム通る経路なので、確保しない書き方の値だけを読み直す。
            this->Refresh(false);
            this->since_refresh_seconds = 0.0f;
        }
        const size_t focus_panel = this->focus_requested ? FindFocusPanel(this->layout) : NO_PANEL;
        this->focus_requested = false;
        for (size_t p = 0; p < this->layout.panels.size(); ++p)
        {
            const DebugOverlayPanel& panel = this->layout.panels[p];
            const float offset = WINDOW_CASCADE * static_cast<float>(p);
            ImGui::SetNextWindowPos(ImVec2(16.0f + offset, 48.0f + offset), ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize(ImVec2(WINDOW_WIDTH, 0.0f), ImGuiCond_FirstUseEver);
            if (p == focus_panel)
            {
                ImGui::SetNextWindowFocus();
            }
            // 表示したときのフォーカスは focus_panel だけに置く（後から出たウィンドウに取られないように）。
            if (ImGui::Begin(panel.name.c_str(), nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
            {
                for (size_t e = 0; e < panel.elements.size(); ++e)
                {
                    this->DrawElement(panel.elements[e], this->values[p][e]);
                }
            }
            ImGui::End();
        }
        const ImGuiIO& io = ImGui::GetIO();
        this->want_keyboard = io.WantCaptureKeyboard;
        this->want_mouse = io.WantCaptureMouse;
    }

    void DebugOverlay::Refresh(bool can_allocate)
    {
        for (size_t p = 0; p < this->layout.panels.size(); ++p)
        {
            const DebugOverlayPanel& panel = this->layout.panels[p];
            IDebugPanel* source = this->panels.Find(panel.name);
            if (source == nullptr)
            {
                continue;
            }
            ValueSink sink(panel, this->values[p]);
            DebugValueWriter writer(sink, can_allocate);
            source->WriteValues(writer);
        }
    }

    void DebugOverlay::DrawElement(const DebugOverlayElement& element, CachedValue& value)
    {
        const char* label = element.label.c_str();
        bool changed = false;
        switch (element.kind)
        {
        case DebugWidgetKind::Enum: {
            int index = value.enum_index;
            if (ImGui::Combo(label, &index, element.enum_items.c_str()) && index >= 0 &&
                static_cast<size_t>(index) < element.enum_values.size())
            {
                changed = ApplyDebugSetWidget(this->panels, element.panel, element.name,
                                              nlohmann::json(element.enum_values[static_cast<size_t>(index)]));
            }
            break;
        }
        case DebugWidgetKind::Bool: {
            bool flag = value.flag;
            if (ImGui::Checkbox(label, &flag))
            {
                changed = ApplyDebugSetWidget(this->panels, element.panel, element.name, nlohmann::json(flag));
            }
            break;
        }
        case DebugWidgetKind::Int: {
            int number = value.integer;
            const bool edited = element.meta.min && element.meta.max
                                    ? ImGui::SliderInt(label, &number, static_cast<int>(*element.meta.min),
                                                       static_cast<int>(*element.meta.max))
                                    : ImGui::DragInt(label, &number, element.meta.step.value_or(1.0f));
            if (edited)
            {
                changed = ApplyDebugSetWidget(this->panels, element.panel, element.name, nlohmann::json(number));
            }
            break;
        }
        case DebugWidgetKind::Float: {
            float number = value.number;
            const bool edited = element.meta.min && element.meta.max
                                    ? ImGui::SliderFloat(label, &number, *element.meta.min, *element.meta.max)
                                    : ImGui::DragFloat(label, &number, element.meta.step.value_or(0.01f));
            if (edited)
            {
                changed = ApplyDebugSetWidget(this->panels, element.panel, element.name, nlohmann::json(number));
            }
            break;
        }
        case DebugWidgetKind::Button:
            if (ImGui::Button(label))
            {
                changed = ApplyDebugInvoke(this->panels, element.panel, element.name);
            }
            break;
        case DebugWidgetKind::ReadOnlyValue:
            ImGui::LabelText(label, "%s", value.text.c_str());
            break;
        case DebugWidgetKind::LineGraph:
            ImGui::PlotLines(label, value.points.data(), static_cast<int>(value.points.size()));
            break;
        case DebugWidgetKind::Table: {
            const int column_count = static_cast<int>(std::max<size_t>(1, element.columns.size()));
            ImGui::TextUnformatted(element.name.c_str());
            if (ImGui::BeginTable(label, column_count, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg))
            {
                for (const DebugTableColumn& column : element.columns)
                {
                    ImGui::TableSetupColumn(column.name.c_str());
                }
                ImGui::TableHeadersRow();
                const size_t cell_count = value.row_count * static_cast<size_t>(column_count);
                for (size_t i = 0; i < cell_count && i < value.cells.size(); ++i)
                {
                    if (i % static_cast<size_t>(column_count) == 0)
                    {
                        ImGui::TableNextRow();
                    }
                    ImGui::TableSetColumnIndex(static_cast<int>(i % static_cast<size_t>(column_count)));
                    ImGui::TextUnformatted(value.cells[i].c_str());
                }
                ImGui::EndTable();
            }
            break;
        }
        case DebugWidgetKind::RenderGraphMatrix:
            // shortcut: パスとリソースの R/W/RW の表は描かず、値があれば文字で出すだけ,
            // 登録の値に行列が載ったら（いまはエディタが Render Graph Viewer の通信で受け取る）表にする。
            ImGui::LabelText(label, "%s", value.has_value ? value.text.c_str() : "(Render Graph Viewer)");
            break;
        }
        if (changed)
        {
            // 変えた値を、次のフレームで読み直す（エディタへ送る値と同じものを見せる）。
            this->refresh_requested = true;
        }
    }
}
