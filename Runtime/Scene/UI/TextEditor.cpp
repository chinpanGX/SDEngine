#include "pch.h"

#include "Scene/UI/TextEditor.h"

#include "Core/StringConversion.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr uint32_t MAX_HISTORY_COUNT = 100;

        [[nodiscard]] uint32_t GetLength(std::string_view text) noexcept
        {
            return static_cast<uint32_t>(text.size());
        }

        [[nodiscard]] uint32_t RoundUpToCharacter(std::string_view text, uint32_t offset)
        {
            // 前の字の頭から 1 字進むと、区切りの上なら同じ位置に、字の途中ならその字の終わりに着く。
            return offset == 0 ? 0 : FindNextCharacter(text, FindPreviousCharacter(text, offset));
        }

        // 打つ途中の「-」や「.」だけの並びも通す。
        [[nodiscard]] bool IsNumberPrefix(std::string_view text, InputContentType type) noexcept
        {
            if (text.starts_with('-'))
            {
                text.remove_prefix(1);
            }
            bool can_have_point = type == InputContentType::Decimal;
            for (const char character : text)
            {
                if (character == '.' && can_have_point)
                {
                    can_have_point = false;
                }
                else if (character < '0' || character > '9')
                {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] std::string NormalizeInput(std::string_view input, InputLineType line_type)
        {
            std::string result;
            result.reserve(input.size());
            char previous = '\0';
            for (const char character : input)
            {
                const bool is_newline = character == '\r' || (character == '\n' && previous != '\r');
                previous = character;
                if (is_newline && line_type == InputLineType::MultiLine)
                {
                    result += '\n';
                }
                const uint8_t byte = static_cast<uint8_t>(character);
                if (byte >= 0x20 && byte != 0x7F)
                {
                    result += character;
                }
            }
            return result;
        }

        [[nodiscard]] std::string FilterInput(std::string_view input, std::string_view head, std::string_view tail,
                                              const TextEditRules& rules)
        {
            const bool has_limit = rules.character_limit > 0;
            uint64_t unit_count = has_limit ? ToWide(head).size() + ToWide(tail).size() : 0;
            std::string accepted;
            for (uint32_t begin = 0, end = 0; begin < GetLength(input); begin = end)
            {
                end = FindCodePointEnd(input, begin);
                const std::string_view piece = input.substr(begin, end - begin);
                if (rules.content_type == InputContentType::Integer || rules.content_type == InputContentType::Decimal)
                {
                    std::string candidate(head);
                    candidate.append(accepted).append(piece).append(tail);
                    if (!IsNumberPrefix(candidate, rules.content_type))
                    {
                        continue;
                    }
                }
                if (has_limit)
                {
                    unit_count += ToWide(piece).size();
                    if (unit_count > static_cast<uint64_t>(rules.character_limit))
                    {
                        break;
                    }
                }
                accepted += piece;
            }
            return accepted;
        }
    }

    void TextEditor::Reset(std::string new_text)
    {
        this->text = std::move(new_text);
        this->history.clear();
        this->applied_count = 0;
        const uint32_t end = GetLength(this->text);
        this->Select(end, end);
    }

    void TextEditor::SetRules(const TextEditRules& new_rules) noexcept
    {
        this->rules = new_rules;
    }

    const std::string& TextEditor::GetText() const noexcept
    {
        return this->text;
    }

    Asset::TextCaretPosition TextEditor::GetCaret() const noexcept
    {
        return this->caret;
    }

    TextRange TextEditor::GetSelection() const noexcept
    {
        return {std::min(this->anchor.offset, this->caret.offset), std::max(this->anchor.offset, this->caret.offset)};
    }

    void TextEditor::Insert(std::string_view input)
    {
        if (this->rules.read_only)
        {
            return;
        }
        const TextRange selection = this->GetSelection();
        const std::string_view current = this->text;
        const std::string accepted =
            FilterInput(NormalizeInput(input, this->rules.line_type), current.substr(0, selection.begin),
                        current.substr(selection.end), this->rules);
        if (!accepted.empty())
        {
            this->Replace(selection, accepted);
        }
    }

    void TextEditor::DeleteBackward()
    {
        TextRange range = this->GetSelection();
        if (range.begin == range.end)
        {
            range.begin = FindPreviousCharacter(this->text, range.end);
        }
        this->Replace(range, {});
    }

    void TextEditor::DeleteForward()
    {
        TextRange range = this->GetSelection();
        if (range.begin == range.end)
        {
            range.end = FindNextCharacter(this->text, range.begin);
        }
        this->Replace(range, {});
    }

    void TextEditor::MoveLeft(bool extend)
    {
        const TextRange selection = this->GetSelection();
        const bool collapses = !extend && selection.begin != selection.end;
        this->MoveTo({collapses ? selection.begin : FindPreviousCharacter(this->text, this->caret.offset)}, extend);
    }

    void TextEditor::MoveRight(bool extend)
    {
        const TextRange selection = this->GetSelection();
        const bool collapses = !extend && selection.begin != selection.end;
        this->MoveTo({collapses ? selection.end : FindNextCharacter(this->text, this->caret.offset)}, extend);
    }

    void TextEditor::MoveVertical(const Asset::TextCaretMap& map, int32_t direction, bool extend)
    {
        const bool is_up = direction < 0;
        const Asset::TextCaretPosition edge = {is_up ? 0 : GetLength(this->text)};
        if (!this->CanUse(map))
        {
            this->MoveTo(edge, extend);
            return;
        }

        Asset::TextCaretPosition origin = this->caret;
        std::optional<float> x = this->column_x;
        if (!extend && this->anchor.offset != this->caret.offset)
        {
            const bool anchor_is_first = this->anchor.offset < this->caret.offset;
            origin = anchor_is_first == is_up ? this->anchor : this->caret;
            x.reset();
        }
        if (!x)
        {
            x = Asset::GetCaretRect(map, origin).x;
        }

        const uint32_t line = Asset::FindCaretLine(map, origin);
        const uint32_t edge_line = is_up ? 0 : static_cast<uint32_t>(map.lines.size()) - 1;
        this->MoveTo(line == edge_line ? edge : Asset::FindNearestCaretInLine(map, is_up ? line - 1 : line + 1, *x),
                     extend);
        // MoveTo は列を忘れるので、移ったあとに覚え直す。
        this->column_x = x;
    }

    void TextEditor::MoveToLineStart(const Asset::TextCaretMap& map, bool extend)
    {
        if (!this->CanUse(map))
        {
            this->MoveTo({0}, extend);
            return;
        }
        this->MoveTo({map.stops[map.lines[this->FindFixedLine(map)].first].offset}, extend);
    }

    void TextEditor::MoveToLineEnd(const Asset::TextCaretMap& map, bool extend)
    {
        if (!this->CanUse(map))
        {
            this->MoveTo({GetLength(this->text)}, extend);
            return;
        }
        const uint32_t line = this->FindFixedLine(map);
        this->MoveTo(Asset::FindNearestCaretInLine(map, line, map.stops[map.lines[line].last].x), extend);
    }

    void TextEditor::MoveTo(Asset::TextCaretPosition position, bool extend)
    {
        const uint32_t offset = RoundUpToCharacter(this->text, position.offset);
        this->caret = {offset, position.at_line_end && offset == position.offset};
        if (!extend)
        {
            this->anchor = this->caret;
        }
        this->column_x.reset();
    }

    void TextEditor::SelectAll()
    {
        this->Select(GetLength(this->text), 0);
    }

    void TextEditor::SelectWord(uint32_t offset)
    {
        const TextRange word = this->rules.content_type == InputContentType::Password
                                   ? TextRange{0, GetLength(this->text)}
                                   : FindWord(this->text, offset);
        this->Select(word.begin, word.end);
    }

    std::string TextEditor::Copy() const
    {
        if (this->rules.content_type == InputContentType::Password)
        {
            return {};
        }
        const TextRange selection = this->GetSelection();
        return this->text.substr(selection.begin, selection.end - selection.begin);
    }

    std::string TextEditor::Cut()
    {
        if (this->rules.read_only)
        {
            return {};
        }
        std::string copied = this->Copy();
        if (!copied.empty())
        {
            this->Replace(this->GetSelection(), {});
        }
        return copied;
    }

    void TextEditor::Undo()
    {
        if (this->rules.read_only || this->applied_count == 0)
        {
            return;
        }
        --this->applied_count;
        this->Restore(this->history[this->applied_count].before);
    }

    void TextEditor::Redo()
    {
        if (this->rules.read_only || this->applied_count == static_cast<uint32_t>(this->history.size()))
        {
            return;
        }
        this->Restore(this->history[this->applied_count].after);
        ++this->applied_count;
    }

    bool TextEditor::CanUse(const Asset::TextCaretMap& map) const noexcept
    {
        return !map.lines.empty() && !map.stops.empty() && map.stops.back().offset == GetLength(this->text);
    }

    uint32_t TextEditor::FindFixedLine(const Asset::TextCaretMap& map) const noexcept
    {
        // 選択が無いときは、折り返しのどちら側にいるかを、見えているカーソルに合わせる。
        const bool has_selection = this->anchor.offset != this->caret.offset;
        return Asset::FindCaretLine(map, has_selection ? this->anchor : this->caret);
    }

    TextEditor::Snapshot TextEditor::TakeSnapshot() const
    {
        return {this->text, this->anchor.offset, this->caret.offset};
    }

    void TextEditor::Restore(const Snapshot& snapshot)
    {
        this->text = snapshot.text;
        this->Select(snapshot.anchor, snapshot.caret);
    }

    void TextEditor::Select(uint32_t new_anchor, uint32_t new_caret) noexcept
    {
        this->anchor = {new_anchor};
        this->caret = {new_caret};
        this->column_x.reset();
    }

    void TextEditor::Replace(TextRange range, std::string_view replacement)
    {
        if (this->rules.read_only || (range.begin == range.end && replacement.empty()))
        {
            return;
        }
        Snapshot before = this->TakeSnapshot();
        this->text.replace(range.begin, range.end - range.begin, replacement);
        // 前後の字と結合して字の途中になることがあるので、MoveTo で区切りに直す。
        this->MoveTo({range.begin + GetLength(replacement)}, false);
        if (this->text == before.text)
        {
            return;
        }
        this->history.resize(this->applied_count);
        this->history.push_back({std::move(before), this->TakeSnapshot()});
        if (this->history.size() > MAX_HISTORY_COUNT)
        {
            this->history.erase(this->history.begin());
        }
        this->applied_count = static_cast<uint32_t>(this->history.size());
    }
}
