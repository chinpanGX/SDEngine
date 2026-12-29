#include <cstdint>
#include <ostream>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Common/TestCaretMaps.h"
#include "Scene/UI/TextEditor.h"

namespace
{
    using SDEngine::TextRange;
    using SDEngine::Asset::TextCaretMap;
    using SDEngine::Scene::InputContentType;
    using SDEngine::Scene::InputLineType;
    using SDEngine::Scene::TextEditor;
    using SDEngine::Scene::TextEditRules;

    constexpr std::string_view DAKUTEN = "\u3099";
    // 「か」と結合用の濁点。合成済みの「が」とは違う並び。
    constexpr std::string_view COMBINED_GA = "か\u3099";
    static_assert(COMBINED_GA.size() == 6);
    constexpr std::string_view JAPANESE = "今日は良い天気です。";

    struct State
    {
        std::string text;
        uint32_t anchor = 0;
        uint32_t caret = 0;
        bool at_line_end = false;
        [[nodiscard]] bool operator==(const State&) const = default;
    };

    std::ostream& operator<<(std::ostream& stream, const State& state)
    {
        return stream << '"' << state.text << "\" " << state.anchor << "->" << state.caret
                      << (state.at_line_end ? " (line end)" : "");
    }

    [[nodiscard]] State At(std::string_view text, uint32_t caret, bool at_line_end = false)
    {
        return {std::string(text), caret, caret, at_line_end};
    }

    [[nodiscard]] State Selected(std::string_view text, uint32_t anchor, uint32_t caret)
    {
        return {std::string(text), anchor, caret, false};
    }

    [[nodiscard]] State StateOf(const TextEditor& editor)
    {
        const TextRange selection = editor.GetSelection();
        const uint32_t caret = editor.GetCaret().offset;
        CHECK(selection.begin <= selection.end);
        CHECK((caret == selection.begin || caret == selection.end));
        const uint32_t anchor = caret == selection.begin ? selection.end : selection.begin;
        return {editor.GetText(), anchor, caret, editor.GetCaret().at_line_end};
    }

    [[nodiscard]] TextEditor MakeSelected(std::string_view text, uint32_t anchor, uint32_t caret,
                                          const TextEditRules& rules = {})
    {
        TextEditor editor;
        editor.Reset(std::string(text));
        editor.SetRules(rules);
        editor.MoveTo({anchor}, false);
        editor.MoveTo({caret}, true);
        return editor;
    }

    [[nodiscard]] TextEditor MakeAt(std::string_view text, uint32_t caret, const TextEditRules& rules = {})
    {
        return MakeSelected(text, caret, caret, rules);
    }

    [[nodiscard]] TextEditor MakeEmpty(const TextEditRules& rules)
    {
        return MakeAt("", 0, rules);
    }
}

TEST_CASE("text editor: insert at the caret")
{
    TextEditor editor = MakeAt("ab", 1);
    editor.Insert("う");
    CHECK(StateOf(editor) == At("aうb", 4));
}

TEST_CASE("text editor: insert replaces the selection")
{
    TextEditor editor = MakeSelected("abcd", 1, 3);
    editor.Insert("X");
    CHECK(StateOf(editor) == At("aXd", 2));
}

TEST_CASE("text editor: backspace and delete")
{
    TextEditor editor = MakeAt("abcd", 2);
    editor.DeleteBackward();
    CHECK(StateOf(editor) == At("acd", 1));
    editor.DeleteForward();
    CHECK(StateOf(editor) == At("ad", 1));
}

TEST_CASE("text editor: deletion removes the selection only")
{
    TextEditor backward = MakeSelected("abcd", 1, 3);
    backward.DeleteBackward();
    CHECK(StateOf(backward) == At("ad", 1));

    TextEditor forward = MakeSelected("abcd", 1, 3);
    forward.DeleteForward();
    CHECK(StateOf(forward) == At("ad", 1));
}

TEST_CASE("text editor: move and extend")
{
    TextEditor editor = MakeAt("abc", 3);
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At("abc", 2));
    editor.MoveLeft(true);
    CHECK(StateOf(editor) == Selected("abc", 2, 1));
    editor.MoveLeft(true);
    CHECK(StateOf(editor) == Selected("abc", 2, 0));
    editor.MoveRight(false);
    CHECK(StateOf(editor) == At("abc", 2));

    editor.MoveLeft(true);
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At("abc", 1));
}

TEST_CASE("text editor: every move extends the selection")
{
    constexpr std::string_view TEXT = "abc\nde";
    const TextCaretMap map = TestCaretMaps::Newline();

    TextEditor right = MakeAt(TEXT, 1);
    right.MoveRight(true);
    CHECK(StateOf(right) == Selected(TEXT, 1, 2));

    TextEditor vertical = MakeAt(TEXT, 1);
    vertical.MoveVertical(map, 1, true);
    CHECK(StateOf(vertical) == Selected(TEXT, 1, 5));
    vertical.MoveVertical(map, -1, true);
    CHECK(StateOf(vertical) == At(TEXT, 1));

    TextEditor home = MakeAt(TEXT, 5);
    home.MoveToLineStart(map, true);
    CHECK(StateOf(home) == Selected(TEXT, 5, 4));

    TextEditor end = MakeAt(TEXT, 5);
    end.MoveToLineEnd(map, true);
    CHECK(StateOf(end) == Selected(TEXT, 5, 6));
}

TEST_CASE("text editor: move to")
{
    TextEditor editor = MakeAt("abcd", 4);
    editor.MoveTo({1}, false);
    CHECK(StateOf(editor) == At("abcd", 1));
    editor.MoveTo({3}, true);
    CHECK(StateOf(editor) == Selected("abcd", 1, 3));
    editor.MoveTo({0}, true);
    CHECK(StateOf(editor) == Selected("abcd", 1, 0));
    editor.MoveTo({2}, false);
    CHECK(StateOf(editor) == At("abcd", 2));
    editor.MoveTo({2, true}, false);
    CHECK(StateOf(editor) == At("abcd", 2, true));
}

TEST_CASE("text editor: move to rounds the offset")
{
    TextEditor past_end = MakeAt("ab", 0);
    past_end.MoveTo({9}, false);
    CHECK(StateOf(past_end) == At("ab", 2));

    TextEditor inside = MakeAt("𠮷b", 0);
    inside.MoveTo({1, true}, false);
    CHECK(StateOf(inside) == At("𠮷b", 4));

    TextEditor last_word = MakeAt("hello world", 0);
    last_word.SelectWord(99);
    CHECK(StateOf(last_word) == Selected("hello world", 6, 11));

    TextEditor inside_word = MakeAt("今日は良い", 0);
    inside_word.SelectWord(10);
    CHECK(StateOf(inside_word) == Selected("今日は良い", 9, 15));
}

TEST_CASE("text editor: ends of the text")
{
    TextEditor editor = MakeAt("ab", 0);
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At("ab", 0));
    editor.DeleteBackward();
    CHECK(StateOf(editor) == At("ab", 0));
    editor.MoveTo({2}, false);
    editor.MoveRight(false);
    CHECK(StateOf(editor) == At("ab", 2));
    editor.DeleteForward();
    CHECK(StateOf(editor) == At("ab", 2));
}

TEST_CASE("text editor: vertical move keeps the column")
{
    const TextCaretMap map = TestCaretMaps::Newline();
    TextEditor editor = MakeAt("abc\nde", 3);
    editor.MoveVertical(map, 1, false);
    CHECK(StateOf(editor) == At("abc\nde", 6));
    editor.MoveVertical(map, -1, false);
    CHECK(StateOf(editor) == At("abc\nde", 3));
}

TEST_CASE("text editor: vertical move forgets the column")
{
    TextCaretMap map = TestCaretMaps::Newline();
    TextEditor moved = MakeAt("abc\nde", 3);
    moved.MoveVertical(map, 1, false);
    CHECK(StateOf(moved) == At("abc\nde", 6));
    moved.MoveLeft(false);
    CHECK(StateOf(moved) == At("abc\nde", 5));
    moved.MoveVertical(map, -1, false);
    CHECK(StateOf(moved) == At("abc\nde", 1));

    TextEditor edited = MakeAt("abc\nde", 3);
    edited.MoveVertical(map, 1, false);
    CHECK(StateOf(edited) == At("abc\nde", 6));
    edited.DeleteBackward();
    CHECK(StateOf(edited) == At("abc\nd", 5));
    map.stops.pop_back();
    --map.lines[1].last;
    edited.MoveVertical(map, -1, false);
    CHECK(StateOf(edited) == At("abc\nd", 1));
}

TEST_CASE("text editor: vertical move between two stops")
{
    TextEditor editor = MakeAt("a\nbc", 1);
    editor.MoveVertical(TestCaretMaps::Between(), 1, false);
    CHECK(StateOf(editor) == At("a\nbc", 4));
}

TEST_CASE("text editor: vertical move at the edges")
{
    const TextCaretMap map = TestCaretMaps::Newline();
    TextEditor top = MakeAt("abc\nde", 2);
    top.MoveVertical(map, -1, false);
    CHECK(StateOf(top) == At("abc\nde", 0));

    TextEditor bottom = MakeAt("abc\nde", 5);
    bottom.MoveVertical(map, 1, false);
    CHECK(StateOf(bottom) == At("abc\nde", 6));

    TextEditor wrapped = MakeAt("abcd", 4);
    wrapped.MoveVertical(TestCaretMaps::Wrapped(), -1, false);
    CHECK(StateOf(wrapped) == At("abcd", 2, true));
}

TEST_CASE("text editor: vertical move starts at the selection edge")
{
    struct Case
    {
        uint32_t anchor;
        uint32_t caret;
        int32_t direction;
        uint32_t expected;
    };
    constexpr std::string_view TEXT = "abc\nde";
    const TextCaretMap map = TestCaretMaps::Newline();
    for (const Case& item : {Case{1, 5, 1, 6}, Case{1, 5, -1, 0}, Case{5, 1, 1, 6}, Case{5, 1, -1, 0}, Case{0, 1, 1, 5},
                             Case{5, 6, -1, 1}})
    {
        CAPTURE(item.anchor);
        CAPTURE(item.caret);
        CAPTURE(item.direction);
        TextEditor editor = MakeSelected(TEXT, item.anchor, item.caret);
        editor.MoveVertical(map, item.direction, false);
        CHECK(StateOf(editor) == At(TEXT, item.expected));
    }
}

TEST_CASE("text editor: home and end start at the fixed side")
{
    constexpr std::string_view TEXT = "abc\nde";
    const TextCaretMap map = TestCaretMaps::Newline();

    TextEditor end = MakeSelected(TEXT, 1, 5);
    end.MoveToLineEnd(map, false);
    CHECK(StateOf(end) == At(TEXT, 3));

    TextEditor home = MakeSelected(TEXT, 1, 5);
    home.MoveToLineStart(map, false);
    CHECK(StateOf(home) == At(TEXT, 0));

    TextEditor extended = MakeSelected(TEXT, 1, 5);
    extended.MoveToLineEnd(map, true);
    CHECK(StateOf(extended) == Selected(TEXT, 1, 3));

    TextEditor backward_end = MakeSelected(TEXT, 5, 1);
    backward_end.MoveToLineEnd(map, false);
    CHECK(StateOf(backward_end) == At(TEXT, 6));

    TextEditor backward_home = MakeSelected(TEXT, 5, 1);
    backward_home.MoveToLineStart(map, false);
    CHECK(StateOf(backward_home) == At(TEXT, 4));
}

TEST_CASE("text editor: map without lines")
{
    constexpr std::string_view TEXT = "abc\nde";
    const TextCaretMap map;

    TextEditor home = MakeAt(TEXT, 4);
    home.MoveToLineStart(map, false);
    CHECK(StateOf(home) == At(TEXT, 0));

    TextEditor end = MakeAt(TEXT, 4);
    end.MoveToLineEnd(map, false);
    CHECK(StateOf(end) == At(TEXT, 6));

    TextEditor up = MakeAt(TEXT, 4);
    up.MoveVertical(map, -1, false);
    CHECK(StateOf(up) == At(TEXT, 0));

    TextEditor down = MakeAt(TEXT, 4);
    down.MoveVertical(map, 1, false);
    CHECK(StateOf(down) == At(TEXT, 6));

    TextEditor extended = MakeAt(TEXT, 4);
    extended.MoveToLineEnd(map, true);
    CHECK(StateOf(extended) == Selected(TEXT, 4, 6));
}

TEST_CASE("text editor: map of an older text")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    TextEditor inserted = MakeAt("abcd", 4);
    inserted.Insert("e");

    TextEditor home = inserted;
    home.MoveToLineStart(map, false);
    CHECK(StateOf(home) == At("abcde", 0));

    TextEditor end = inserted;
    end.MoveToLineEnd(map, false);
    CHECK(StateOf(end) == At("abcde", 5));

    TextEditor up = inserted;
    up.MoveVertical(map, -1, false);
    CHECK(StateOf(up) == At("abcde", 0));

    TextEditor down = inserted;
    down.MoveVertical(map, 1, false);
    CHECK(StateOf(down) == At("abcde", 5));

    TextEditor shorter_end = MakeAt("ab", 0);
    shorter_end.MoveToLineEnd(map, false);
    CHECK(StateOf(shorter_end) == At("ab", 2));

    TextEditor shorter_down = MakeAt("ab", 0);
    shorter_down.MoveVertical(map, 1, false);
    CHECK(StateOf(shorter_down) == At("ab", 2));
}

TEST_CASE("text editor: home and end use the visual line")
{
    const TextCaretMap map = TestCaretMaps::Wrapped();
    TextEditor editor = MakeAt("abcd", 0);
    editor.MoveToLineEnd(map, false);
    CHECK(StateOf(editor) == At("abcd", 2, true));
    editor.MoveRight(false);
    CHECK(StateOf(editor) == At("abcd", 3));
    editor.MoveToLineStart(map, false);
    CHECK(StateOf(editor) == At("abcd", 2));
}

TEST_CASE("text editor: select all and word")
{
    TextEditor editor = MakeAt(JAPANESE, 0);
    editor.SelectAll();
    CHECK(StateOf(editor) == Selected(JAPANESE, 30, 0));
    editor.SelectWord(9);
    CHECK(StateOf(editor) == Selected(JAPANESE, 9, 15));
    editor.SelectWord(30);
    CHECK(StateOf(editor) == Selected(JAPANESE, 27, 30));
}

TEST_CASE("text editor: extend after select all and word")
{
    TextEditor all = MakeAt(JAPANESE, 0);
    all.SelectAll();
    all.MoveRight(true);
    CHECK(StateOf(all) == Selected(JAPANESE, 30, 3));

    TextEditor word = MakeAt(JAPANESE, 0);
    word.SelectWord(9);
    word.MoveLeft(true);
    CHECK(StateOf(word) == Selected(JAPANESE, 9, 12));
}

TEST_CASE("text editor: copy cut and paste")
{
    TextEditor editor = MakeSelected("abcd", 1, 3);
    CHECK(editor.Copy() == "bc");
    CHECK(StateOf(editor) == Selected("abcd", 1, 3));
    const std::string cut = editor.Cut();
    CHECK(cut == "bc");
    CHECK(StateOf(editor) == At("ad", 1));
    editor.MoveTo({2}, false);
    editor.Insert(cut);
    CHECK(StateOf(editor) == At("adbc", 4));
}

TEST_CASE("text editor: surrogate pair is one character")
{
    TextEditor editor = MakeAt("a𠮷b", 6);
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At("a𠮷b", 5));
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At("a𠮷b", 1));
    editor.DeleteBackward();
    CHECK(StateOf(editor) == At("𠮷b", 0));

    TextEditor forward = MakeAt("a𠮷b", 1);
    forward.DeleteForward();
    CHECK(StateOf(forward) == At("ab", 1));
}

TEST_CASE("text editor: combining mark is one character")
{
    const std::string text = "x" + std::string(COMBINED_GA) + "y";
    TextEditor editor = MakeAt(text, 8);
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At(text, 7));
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At(text, 1));
    editor.MoveTo({7}, false);
    editor.DeleteBackward();
    CHECK(StateOf(editor) == At("xy", 1));
}

TEST_CASE("text editor: combining mark joins the previous character")
{
    TextEditor editor = MakeAt("か", 3);
    editor.Insert(DAKUTEN);
    CHECK(StateOf(editor) == At(COMBINED_GA, 6));
    editor.MoveLeft(false);
    CHECK(StateOf(editor) == At(COMBINED_GA, 0));

    TextEditor before_mark = MakeAt(DAKUTEN, 0);
    before_mark.Insert("か");
    CHECK(StateOf(before_mark) == At(COMBINED_GA, 6));
}

TEST_CASE("text editor: deletion joins the characters")
{
    constexpr std::string_view TEXT = "か\n\u3099";
    const TextEditRules rules = {.line_type = InputLineType::MultiLine};

    TextEditor backward = MakeAt(TEXT, 4, rules);
    backward.DeleteBackward();
    TextEditor forward = MakeAt(TEXT, 3, rules);
    forward.DeleteForward();
    TextEditor cut = MakeSelected(TEXT, 3, 4, rules);
    CHECK(cut.Cut() == "\n");

    for (TextEditor* editor : {&backward, &forward, &cut})
    {
        CHECK(StateOf(*editor) == At(COMBINED_GA, 6));
        editor->MoveLeft(false);
        CHECK(StateOf(*editor) == At(COMBINED_GA, 0));
    }
}

TEST_CASE("text editor: integer accepts only integers")
{
    const TextEditRules rules = {.content_type = InputContentType::Integer};
    TextEditor pasted = MakeEmpty(rules);
    pasted.Insert("12a3");
    CHECK(StateOf(pasted) == At("123", 3));

    TextEditor sign = MakeAt("5", 0, rules);
    sign.Insert("-");
    CHECK(StateOf(sign) == At("-5", 1));

    TextEditor before_sign = MakeAt("-5", 0, rules);
    before_sign.Insert("1");
    CHECK(StateOf(before_sign) == At("-5", 0));

    TextEditor point = MakeEmpty(rules);
    point.Insert("1.5");
    CHECK(StateOf(point) == At("15", 2));

    TextEditor full_width = MakeEmpty(rules);
    full_width.Insert("１２");
    CHECK(StateOf(full_width) == At("", 0));
}

TEST_CASE("text editor: decimal accepts one point")
{
    const TextEditRules rules = {.content_type = InputContentType::Decimal};
    TextEditor points = MakeEmpty(rules);
    points.Insert("-1.2.3");
    CHECK(StateOf(points) == At("-1.23", 5));

    TextEditor leading_point = MakeEmpty(rules);
    leading_point.Insert(".5");
    CHECK(StateOf(leading_point) == At(".5", 2));

    TextEditor exponent = MakeEmpty(rules);
    exponent.Insert("1e3");
    CHECK(StateOf(exponent) == At("13", 2));
}

TEST_CASE("text editor: rejected text keeps the selection")
{
    TextEditor editor = MakeAt("13", 1, {.content_type = InputContentType::Integer});
    editor.Insert("2");
    editor.MoveTo({1}, false);
    editor.MoveTo({3}, true);
    editor.Insert("x");
    CHECK(StateOf(editor) == Selected("123", 1, 3));
    editor.Undo();
    CHECK(StateOf(editor) == At("13", 1));
}

TEST_CASE("text editor: character limit")
{
    const TextEditRules rules = {.character_limit = 3};
    TextEditor appended = MakeAt("ab", 2, rules);
    appended.Insert("cde");
    CHECK(StateOf(appended) == At("abc", 3));

    TextEditor replaced = MakeSelected("abc", 0, 2, rules);
    replaced.Insert("XYZ");
    CHECK(StateOf(replaced) == At("XYc", 2));

    const std::string long_text(1000, 'a');
    TextEditor unlimited = MakeEmpty({});
    unlimited.Insert(long_text);
    CHECK(StateOf(unlimited) == At(long_text, 1000));
}

TEST_CASE("text editor: character limit counts utf-16 units")
{
    TextEditor editor = MakeEmpty({.character_limit = 3});
    editor.Insert("𠮷" + std::string(COMBINED_GA) + "x");
    CHECK(StateOf(editor) == At("𠮷か", 7));

    TextEditor full = MakeAt("か", 3, {.character_limit = 1});
    full.Insert(DAKUTEN);
    CHECK(StateOf(full) == At("か", 3));
}

TEST_CASE("text editor: surrogate pair needs two units")
{
    const TextEditRules rules = {.character_limit = 2};
    TextEditor editor = MakeEmpty(rules);
    editor.Insert("a");
    CHECK(StateOf(editor) == At("a", 1));
    editor.Insert("𠮷");
    CHECK(StateOf(editor) == At("a", 1));
    editor.Undo();
    CHECK(StateOf(editor) == At("", 0));

    TextEditor fits = MakeEmpty(rules);
    fits.Insert("𠮷");
    CHECK(StateOf(fits) == At("𠮷", 4));

    TextEditor stops = MakeEmpty(rules);
    stops.Insert("a𠮷b");
    CHECK(StateOf(stops) == At("a", 1));
}

TEST_CASE("text editor: content type is checked before the limit")
{
    TextEditor editor = MakeEmpty({.character_limit = 2, .content_type = InputContentType::Integer});
    editor.Insert("a1b23");
    CHECK(StateOf(editor) == At("12", 2));
}

TEST_CASE("text editor: single line drops newlines")
{
    TextEditor single = MakeEmpty({});
    single.Insert("a\r\nb\tc");
    CHECK(StateOf(single) == At("abc", 3));

    TextEditor multi = MakeEmpty({.line_type = InputLineType::MultiLine});
    multi.Insert("a\r\nb\tc");
    CHECK(StateOf(multi) == At("a\nbc", 4));

    TextEditor carriage_return = MakeEmpty({.line_type = InputLineType::MultiLine});
    carriage_return.Insert("a\rb\r");
    CHECK(StateOf(carriage_return) == At("a\nb\n", 4));
}

TEST_CASE("text editor: undo and redo restore the caret")
{
    TextEditor editor = MakeAt("ab", 0);
    editor.Insert("X");
    editor.MoveTo({3}, false);
    editor.Insert("Y");

    editor.Undo();
    CHECK(StateOf(editor) == At("Xab", 3));
    editor.Undo();
    CHECK(StateOf(editor) == At("ab", 0));
    editor.Undo();
    CHECK(StateOf(editor) == At("ab", 0));

    editor.Redo();
    CHECK(StateOf(editor) == At("Xab", 1));
    editor.Redo();
    CHECK(StateOf(editor) == At("XabY", 4));
    editor.Redo();
    CHECK(StateOf(editor) == At("XabY", 4));
}

TEST_CASE("text editor: undo restores the selection")
{
    TextEditor editor = MakeSelected("abcd", 1, 3);
    editor.DeleteForward();
    editor.Undo();
    CHECK(StateOf(editor) == Selected("abcd", 1, 3));
}

TEST_CASE("text editor: editing clears redo")
{
    TextEditor editor = MakeAt("a", 1);
    editor.Insert("b");
    editor.Undo();
    editor.Insert("c");
    editor.Redo();
    CHECK(StateOf(editor) == At("ac", 2));
}

TEST_CASE("text editor: history keeps 100 steps")
{
    TextEditor editor = MakeEmpty({});
    for (uint32_t count = 0; count < 101; ++count)
    {
        editor.Insert("a");
    }
    for (uint32_t count = 0; count < 101; ++count)
    {
        editor.Undo();
    }
    CHECK(StateOf(editor) == At("a", 1));
}

TEST_CASE("text editor: reset clears the history")
{
    TextEditor undone = MakeAt("ab", 2);
    undone.Insert("X");
    undone.SelectAll();
    undone.Reset("cde");
    CHECK(StateOf(undone) == At("cde", 3));
    undone.Undo();
    CHECK(StateOf(undone) == At("cde", 3));

    TextEditor redone = MakeAt("ab", 2);
    redone.Insert("X");
    redone.Undo();
    redone.Reset("cde");
    CHECK(StateOf(redone) == At("cde", 3));
    redone.Redo();
    CHECK(StateOf(redone) == At("cde", 3));
}

TEST_CASE("text editor: initial text outside the rules")
{
    struct Case
    {
        TextEditRules rules;
        std::string text;
        std::string input;
        std::string after_deletion;
    };
    const Case cases[] = {
        {{.character_limit = 2}, "abcd", "x", "abc"},
        {{.content_type = InputContentType::Integer}, "abc", "1", "ab"},
    };
    for (const Case& item : cases)
    {
        for (const bool rules_first : {true, false})
        {
            CAPTURE(item.text);
            CAPTURE(rules_first);
            TextEditor editor;
            if (rules_first)
            {
                editor.SetRules(item.rules);
            }
            editor.Reset(item.text);
            if (!rules_first)
            {
                editor.SetRules(item.rules);
            }
            const uint32_t length = static_cast<uint32_t>(item.text.size());
            CHECK(StateOf(editor) == At(item.text, length));
            editor.Insert(item.input);
            CHECK(StateOf(editor) == At(item.text, length));
            editor.DeleteBackward();
            CHECK(StateOf(editor) == At(item.after_deletion, length - 1));
        }
    }
}

TEST_CASE("text editor: read only")
{
    constexpr std::string_view TEXT = "abcdX";
    TextEditor editor = MakeAt("abcd", 4);
    editor.Insert("X");
    editor.Insert("Y");
    editor.Undo();
    editor.SetRules({.read_only = true});
    editor.MoveTo({1}, false);
    editor.MoveTo({3}, true);
    const State selected = Selected(TEXT, 1, 3);
    REQUIRE(StateOf(editor) == selected);

    editor.Insert("Z");
    CHECK(StateOf(editor) == selected);
    editor.DeleteBackward();
    CHECK(StateOf(editor) == selected);
    editor.DeleteForward();
    CHECK(StateOf(editor) == selected);
    CHECK(editor.Cut().empty());
    CHECK(StateOf(editor) == selected);
    editor.Undo();
    CHECK(StateOf(editor) == selected);
    editor.Redo();
    CHECK(StateOf(editor) == selected);
    CHECK(editor.Copy() == "bc");
    CHECK(StateOf(editor) == selected);
    editor.SelectAll();
    CHECK(StateOf(editor) == Selected(TEXT, 5, 0));
}

TEST_CASE("text editor: password")
{
    TextEditor editor = MakeSelected("abcd", 1, 3, {.content_type = InputContentType::Password});
    CHECK(editor.Copy().empty());
    CHECK(editor.Cut().empty());
    CHECK(StateOf(editor) == Selected("abcd", 1, 3));
    editor.Insert("X");
    CHECK(StateOf(editor) == At("aXd", 2));
}

TEST_CASE("text editor: password word is everything")
{
    TextEditor editor = MakeAt("hello world", 0, {.content_type = InputContentType::Password});
    editor.SelectWord(0);
    CHECK(StateOf(editor) == Selected("hello world", 0, 11));
}
