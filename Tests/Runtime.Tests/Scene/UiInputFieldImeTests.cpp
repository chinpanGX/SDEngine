#include <cmath>
#include <limits>
#include <string>

#include <doctest/doctest.h>

#include "Scene/UI/UiInputRect.h"
#include "Scene/UiInputFieldFixture.h"

namespace
{
    using namespace SDEngine::Tests::InputFieldFixtures;

    constexpr uint32_t AT_END = std::numeric_limits<uint32_t>::max();
    constexpr float OUTSIDE = 10.0f;
    // 2 つ目の欄の中心。Canvas は Y が上、押す px は Y が下。
    constexpr float OTHER_CANVAS_Y = 250.0f;
    constexpr float OTHER_Y = 50.0f;

    // 日本語入力から来た入力と同じにするため、番号を付ける。
    InputEvent MakeComposition(std::string text, uint32_t generation, uint32_t cursor = AT_END, TextRange target = {})
    {
        InputEvent event{.type = InputEventType::Composition};
        event.composition_cursor = cursor == AT_END ? static_cast<uint32_t>(text.size()) : cursor;
        event.composition_target_begin = target.begin;
        event.composition_target_end = target.end;
        event.generation = generation;
        event.text = std::move(text);
        return event;
    }

    InputEvent MakeCommit(std::string text, uint32_t generation)
    {
        InputEvent event{.type = InputEventType::Text};
        event.generation = generation;
        event.text = std::move(text);
        return event;
    }

    FieldOptions MakeOptions(std::string text = "田中", InputContentType content_type = InputContentType::Standard)
    {
        return {.text = std::move(text), .content_type = content_type};
    }

    // 文字の右を押して、カーソルを終わりに置いた入力中から始める。
    struct ImeFixture : FieldFixture
    {
        explicit ImeFixture(const FieldOptions& options = MakeOptions(), bool starts_editing = true)
            : FieldFixture(options)
        {
            if (starts_editing)
            {
                this->Click(250.0f);
            }
        }

        [[nodiscard]] uint32_t GetGeneration() const
        {
            return this->play_input.text_input_request.generation;
        }

        void Compose(std::string text, uint32_t cursor = AT_END, TextRange target = {})
        {
            this->Send({MakeComposition(std::move(text), this->GetGeneration(), cursor, target)});
        }

        // 確定の文字と、変換の終わりが、同じフレームに届く。
        void Commit(std::string text)
        {
            const uint32_t generation = this->GetGeneration();
            this->Send({MakeCommit(std::move(text), generation), MakeComposition("", generation)});
        }

        void PressWith(float x, float y, InputEvent first, InputEvent second = {.type = InputEventType::MouseMove})
        {
            second.x = second.type == InputEventType::MouseMove ? x : second.x;
            second.y = second.type == InputEventType::MouseMove ? y : second.y;
            this->Send({{.type = InputEventType::MouseMove, .x = x, .y = y},
                        {.type = InputEventType::MouseDown, .button = MouseButton::Left},
                        std::move(first),
                        std::move(second)});
        }

        void Pause()
        {
            this->controller.SetState(PlayState::Paused);
        }

        void Resume()
        {
            this->controller.SetState(PlayState::Playing);
        }

        [[nodiscard]] const std::string& GetComposition() const
        {
            return this->GetState().composition;
        }

        [[nodiscard]] size_t GetGlyphCount()
        {
            const UiInputFieldDraw& draw = this->GetDraw();
            REQUIRE(draw.layout != nullptr);
            return draw.layout->glyphs.size();
        }

        // 並びの位置の x。Text Component の四角の左からの距離（ずらす前）。
        [[nodiscard]] float GetStopX(uint32_t offset)
        {
            const UiInputFieldDraw& draw = this->GetDraw();
            REQUIRE(draw.layout != nullptr);
            for (const auto& stop : draw.layout->carets.stops)
            {
                if (stop.offset == offset)
                {
                    return stop.x;
                }
            }
            FAIL("並びに無い位置");
            return 0.0f;
        }

        [[nodiscard]] bool IsChanged() const
        {
            return WasChangedByUser(*this->field);
        }

        [[nodiscard]] Entity MakeOther()
        {
            const Entity other = this->MakeField({.text = "", .center = {CENTER_X, OTHER_CANVAS_Y}});
            this->RunFrame();
            return other;
        }

        [[nodiscard]] const SDEngine::TextInputRequest& GetRequest() const
        {
            return this->play_input.text_input_request;
        }
    };

    // 画面は 1280 × 720、表示は半分の大きさ。Text Component は中心 (300, 385)、200 × 30。
    FieldOptions MakePositionOptions()
    {
        return {.text = "", .center = {300.0f, 385.0f}};
    }

    void UsePositionExample(ImeFixture& fixture, bool has_input_rect = true)
    {
        fixture.ui.scene.SetUiScreenSize({1280, 720});
        fixture.ui.scene.SetUiInputRect(has_input_rect ? SDEngine::Scene::UiInputRect{100.0f, 50.0f, 640.0f, 360.0f}
                                                       : SDEngine::Scene::UiInputRect{});
        fixture.RunFrame();
        // 欄の中央（画面の px の (300, 335)）。
        if (has_input_rect)
        {
            fixture.Click(250.0f, 217.5f);
        }
        else
        {
            fixture.Click(300.0f, 335.0f);
        }
    }

    bool IsWithin(float value, float expected, float tolerance)
    {
        return std::abs(value - expected) <= tolerance;
    }

    void CheckRequest(const SDEngine::TextInputRequest& request, int32_t x, int32_t y, int32_t height)
    {
        CHECK(std::abs(request.caret_x - x) <= 1);
        CHECK(std::abs(request.caret_y - y) <= 1);
        CHECK(std::abs(request.caret_height - height) <= 1);
    }

    // 四角の左端と幅と太さ。左端は、枠の左からの距離。
    void CheckUnderline(const UiInputFieldDraw& draw, size_t index, float left, float width, float thickness)
    {
        CAPTURE(index);
        REQUIRE(index < draw.underlines.size());
        const auto& rect = draw.underlines[index];
        CHECK(IsWithin(rect.min.x - draw.clip.min.x, left, 0.5f));
        CHECK(IsWithin(rect.size.x, width, 0.5f));
        CHECK(IsWithin(rect.size.y, thickness, 0.01f));
    }
}

TEST_CASE("ui ime: composition does not change the text")
{
    ImeFixture fixture;
    for (const char* text : {"に", "にほん"})
    {
        fixture.Compose(text);
        CHECK(fixture.GetText() == "田中");
        CHECK(!fixture.IsChanged());
        CHECK(fixture.GetComposition() == text);
    }
    CHECK(fixture.GetGlyphCount() == 5);
}

TEST_CASE("ui ime: commit enters the text once")
{
    ImeFixture fixture;
    fixture.Compose("に");
    fixture.Compose("にほん");
    fixture.Commit("日本");
    CHECK(fixture.GetText() == "田中日本");
    CHECK(fixture.IsChanged());
    fixture.RunFrame();
    CHECK(fixture.GetText() == "田中日本");
    CHECK(!fixture.IsChanged());
    CHECK(fixture.GetGlyphCount() == 4);
}

TEST_CASE("ui ime: commit with the next composition")
{
    ImeFixture fixture;
    fixture.Compose("に");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Send({MakeCommit("日", generation), MakeComposition("ほ", generation)});
    CHECK(fixture.GetText() == "田中日");
    CHECK(fixture.GetComposition() == "ほ");
    CHECK(fixture.GetGlyphCount() == 4);
}

TEST_CASE("ui ime: cancel restores the selection")
{
    ImeFixture fixture;
    fixture.TypeWithControl('A');
    fixture.Compose("に");
    CHECK(fixture.GetGlyphCount() == 1);
    CHECK(fixture.GetDraw().selections.empty());
    fixture.Compose("");
    CHECK(fixture.GetText() == "田中");
    CheckRange(fixture.GetSelection(), {0, 6});
    CHECK(fixture.GetDraw().selections.size() == 1);
    CHECK(fixture.GetGlyphCount() == 2);
}

TEST_CASE("ui ime: commit replaces the selection")
{
    ImeFixture fixture;
    fixture.TypeWithControl('A');
    fixture.Compose("に");
    fixture.Commit("二");
    CHECK(fixture.GetText() == "二");
    CHECK(fixture.GetCaret().offset == 3);
    CheckRange(fixture.GetSelection(), {3, 3});
}

TEST_CASE("ui ime: keys belong to the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const auto check = [&fixture]() {
        CHECK(fixture.GetText() == "田中");
        CHECK(fixture.GetCaret().offset == 6);
        CheckRange(fixture.GetSelection(), {6, 6});
        CHECK(fixture.GetComposition() == "にほん");
        CHECK(IsEditing(*fixture.field));
        CHECK(!WasSubmitted(*fixture.field));
    };
    for (const int32_t key : {KEY_ENTER, KEY_ESCAPE, KEY_LEFT, KEY_BACKSPACE})
    {
        CAPTURE(key);
        fixture.Type(key);
        check();
    }
    fixture.TypeWithControl('A');
    check();
}

TEST_CASE("ui ime: keys work after the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    fixture.Compose("");
    fixture.Type(KEY_ENTER);
    CHECK(WasSubmitted(*fixture.field));
    CHECK(fixture.GetText() == "田中");
}

TEST_CASE("ui ime: hidden keys stay hidden while composing")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    fixture.KeyDown('A');
    CHECK(!fixture.play_input.down.Test('A'));
    fixture.RunFrame();
    CHECK(!fixture.play_input.down.Test('A'));
}

TEST_CASE("ui ime: candidate position follows the caret")
{
    ImeFixture fixture(MakePositionOptions(), false);
    UsePositionExample(fixture);
    // 描画の解像度のまま渡す実装では、(200, 321, 29) になる。
    CheckRequest(fixture.GetRequest(), 200, 210, 14);
    // 点滅で消えている間も、同じ位置を頼む。
    fixture.RunFrames(5);
    CHECK(!fixture.GetDraw().caret.has_value());
    CheckRequest(fixture.GetRequest(), 200, 210, 14);
}

TEST_CASE("ui ime: candidate position follows typing and scrolling")
{
    ImeFixture fixture(MakePositionOptions(), false);
    UsePositionExample(fixture);
    fixture.TypeText("田中");
    CHECK(std::abs(fixture.GetRequest().caret_x - 220) <= 1);
    // 枠（幅 200）より長い。カーソルは、枠の右端から幅 2 だけ左。
    fixture.TypeText("一二三四五六七八九十一二三四五六七八九十");
    CHECK(std::abs(fixture.GetRequest().caret_x - 299) <= 1);
}

TEST_CASE("ui ime: candidate position without an input rect")
{
    ImeFixture fixture(MakePositionOptions(), false);
    UsePositionExample(fixture, false);
    CheckRequest(fixture.GetRequest(), 200, 321, 29);
}

TEST_CASE("ui ime: caret follows the composition cursor")
{
    ImeFixture fixture(MakePositionOptions(), false);
    UsePositionExample(fixture);
    fixture.TypeText("田中");
    struct Case
    {
        uint32_t cursor;
        int32_t caret_x;
        float left;
    };
    for (const Case& item : {Case{3, 230, -40.0f}, Case{9, 250, 0.0f}})
    {
        CAPTURE(item.cursor);
        fixture.Compose("にほん", item.cursor);
        CHECK(std::abs(fixture.GetRequest().caret_x - item.caret_x) <= 1);
        CHECK(std::abs(fixture.GetRequest().caret_y - 210) <= 1);
        REQUIRE(fixture.GetDraw().caret.has_value());
        CHECK(IsWithin(fixture.GetDraw().caret->min.x, item.left, 0.5f));
    }
}

TEST_CASE("ui ime: composition cursor stays inside the frame")
{
    ImeFixture fixture(MakeOptions("一二三四五六七八"), false);
    fixture.Click(290.0f);
    struct Case
    {
        uint32_t cursor;
        float offset;
        float caret_left;
        float underline_left;
    };
    for (const Case& item : {Case{3, 0.0f, 180.0f, 160.0f}, Case{21, -102.0f, 198.0f, 58.0f}})
    {
        CAPTURE(item.cursor);
        fixture.Compose("にほんごにほん", item.cursor);
        const UiInputFieldDraw& draw = fixture.GetDraw();
        CHECK(IsWithin(draw.offset.x, item.offset, 0.5f));
        CHECK(IsWithin(fixture.GetCaretX(), item.caret_left, 0.5f));
        REQUIRE(draw.underlines.size() == 1);
        CheckUnderline(draw, 0, item.underline_left, 140.0f, 1.0f);
        // pivot が原点。
        CHECK(IsWithin(draw.underlines[0].min.x, item.underline_left - 100.0f, 0.5f));
    }
}

TEST_CASE("ui ime: drag does not select while composing")
{
    ImeFixture fixture(MakeOptions(), false);
    fixture.Press(101.0f);
    fixture.Move(121.0f);
    CheckRange(fixture.GetSelection(), {0, 3});
    fixture.Compose("に");
    CheckRange(fixture.GetSelection(), {0, 3});
    fixture.Move(190.0f);
    CheckRange(fixture.GetSelection(), {0, 3});
    CHECK(fixture.GetComposition() == "に");
    fixture.Compose("");
    CHECK(fixture.GetComposition().empty());
    // 取り消したあとも、離すまではドラッグで選択を変えない。
    fixture.Move(180.0f);
    CheckRange(fixture.GetSelection(), {0, 3});
    fixture.Release();
    CheckRange(fixture.GetSelection(), {0, 3});
    CHECK(fixture.GetText() == "田中");
    CHECK(!fixture.IsChanged());
    fixture.Press(139.0f);
    fixture.Move(101.0f);
    CheckRange(fixture.GetSelection(), {0, 6});
}

TEST_CASE("ui ime: composition restarts the blink")
{
    ImeFixture fixture(MakeOptions(), false);
    fixture.Press(250.0f);
    fixture.RunFrames(5);
    CHECK(!fixture.GetDraw().caret.has_value());
    fixture.Compose("に");
    CHECK(fixture.GetDraw().caret.has_value());
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.GetDraw().caret.has_value());
    }
    fixture.RunFrame();
    CHECK(!fixture.GetDraw().caret.has_value());
}

TEST_CASE("ui ime: composition with the same text and cursor restarts the blink")
{
    ImeFixture fixture(MakeOptions(), false);
    fixture.Press(250.0f);
    fixture.Compose("にほん", AT_END, {0, 3});
    // 文節だけが変わる場合と、同じ内容をもう一度受ける場合。
    for (const TextRange target : {TextRange{3, 9}, TextRange{3, 9}})
    {
        fixture.RunFrames(4);
        CHECK(!fixture.GetDraw().caret.has_value());
        fixture.Compose("にほん", AT_END, target);
        CHECK(fixture.GetDraw().caret.has_value());
    }
}

TEST_CASE("ui ime: press outside keeps the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Press(OUTSIDE, OUTSIDE);
    CHECK(fixture.GetText() == "田中にほん");
    CHECK(WasSubmitted(*fixture.field));
    CHECK(fixture.IsChanged());
    CHECK(!IsEditing(*fixture.field));
    CHECK(fixture.GetGeneration() == generation + 1);
    // 取り消しの前に窓が確定した文字が、遅れて届く。
    fixture.Send({MakeCommit("にほん", generation)});
    CHECK(fixture.GetText() == "田中にほん");
    CHECK(!WasSubmitted(*fixture.field));
    CHECK(fixture.GetGeneration() == generation + 1);
}

TEST_CASE("ui ime: press outside applies the rules")
{
    struct Case
    {
        const char* text;
        InputContentType content_type;
        int32_t character_limit;
        const char* composition;
        const char* expected;
        bool is_changed;
    };
    for (const Case& item : {Case{"12", InputContentType::Integer, 0, "あ3い", "123", true},
                             Case{"田中", InputContentType::Standard, 3, "にほん", "田中に", true},
                             Case{"12", InputContentType::Integer, 0, "にほん", "12", false}})
    {
        CAPTURE(item.expected);
        ImeFixture fixture(MakeOptions(item.text, item.content_type), false);
        fixture.GetField().character_limit = item.character_limit;
        fixture.Click(250.0f);
        fixture.Compose(item.composition);
        fixture.Press(OUTSIDE, OUTSIDE);
        CHECK(fixture.GetText() == item.expected);
        CHECK(WasSubmitted(*fixture.field));
        CHECK(fixture.IsChanged() == item.is_changed);
    }
}

TEST_CASE("ui ime: press on another field does not move the text")
{
    ImeFixture fixture;
    const Entity other = fixture.MakeOther();
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Press(CENTER_X, OTHER_Y);
    fixture.Send({MakeCommit("日本", generation)});
    CHECK(fixture.GetText() == "田中にほん");
    CHECK(other.Read<InputField>().text.empty());
    CHECK(IsEditing(other));
}

TEST_CASE("ui ime: press inside keeps the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Press(121.0f);
    CHECK(fixture.GetText() == "田中にほん");
    CHECK(fixture.GetCaret().offset == 3);
    CHECK(IsEditing(*fixture.field));
    CHECK(!WasSubmitted(*fixture.field));
    CHECK(fixture.GetComposition().empty());
    CHECK(fixture.GetGeneration() == generation + 1);
}

TEST_CASE("ui ime: press inside maps the caret through the composition")
{
    struct Case
    {
        const char* text;
        InputContentType content_type;
        // 変換を始める位置。全部を選ぶときは AT_END。
        uint32_t start;
        const char* composition;
        // 押す所（並びの位置）。
        uint32_t pressed;
        const char* expected;
        uint32_t caret;
    };
    constexpr InputContentType STANDARD = InputContentType::Standard;
    constexpr InputContentType INTEGER = InputContentType::Integer;
    for (const Case& item :
         {Case{"田中", STANDARD, 3, "にほん", 6, "田にほん中", 6},
          Case{"田中", STANDARD, 3, "にほん", 12, "田にほん中", 12},
          Case{"田中", STANDARD, 3, "にほん", 15, "田にほん中", 15}, Case{"1245", INTEGER, 2, "あ3い", 6, "12345", 3},
          Case{"1245", INTEGER, 2, "あ3い", 10, "12345", 4}, Case{"1245", INTEGER, 2, "にほん", 12, "1245", 3},
          Case{"田中", STANDARD, AT_END, "に", 3, "に", 3}})
    {
        CAPTURE(item.text);
        CAPTURE(item.composition);
        CAPTURE(item.pressed);
        ImeFixture fixture(MakeOptions(item.text, item.content_type), false);
        // 欄の左端は px の 100。
        if (item.start == AT_END)
        {
            fixture.Click(250.0f);
            fixture.TypeWithControl('A');
        }
        else
        {
            fixture.Click(100.0f + fixture.GetStopX(item.start));
            REQUIRE(fixture.GetCaret().offset == item.start);
        }
        fixture.Compose(item.composition);
        const uint32_t generation = fixture.GetGeneration();
        fixture.Press(100.0f + fixture.GetStopX(item.pressed));
        CHECK(fixture.GetText() == item.expected);
        CHECK(fixture.GetCaret().offset == item.caret);
        CheckRange(fixture.GetSelection(), {item.caret, item.caret});
        CHECK(IsEditing(*fixture.field));
        CHECK(fixture.GetGeneration() == generation + 1);
    }
}

TEST_CASE("ui ime: text of the cleanup frame is dropped")
{
    ImeFixture fixture;
    const Entity other = fixture.MakeOther();
    SUBCASE("press inside")
    {
        fixture.Compose("にほん");
        const uint32_t generation = fixture.GetGeneration();
        fixture.PressWith(121.0f, CENTER_Y, MakeCommit("日本", generation), MakeComposition("", generation));
        CHECK(fixture.GetText() == "田中にほん");
        CHECK(fixture.GetCaret().offset == 3);
    }
    SUBCASE("press on another field")
    {
        fixture.Compose("にほん");
        const uint32_t generation = fixture.GetGeneration();
        fixture.PressWith(CENTER_X, OTHER_Y, MakeCommit("日本", generation), MakeComposition("", generation));
        CHECK(fixture.GetText() == "田中にほん");
        CHECK(other.Read<InputField>().text.empty());
    }
    SUBCASE("script write")
    {
        fixture.Compose("にほん");
        fixture.RunScript([&fixture]() { fixture.GetField().text = "新"; });
        const uint32_t generation = fixture.GetGeneration();
        fixture.Send({MakeCommit("日本", generation), MakeComposition("", generation)});
        CHECK(fixture.GetText() == "新");
        CHECK(fixture.GetComposition().empty());
    }
    SUBCASE("press on another field without a composition")
    {
        const uint32_t generation = fixture.GetGeneration();
        fixture.PressWith(CENTER_X, OTHER_Y, MakeComposition("に", generation));
        CHECK(fixture.GetText() == "田中");
        CHECK(other.Read<InputField>().text.empty());
        CHECK(other.Read<InputFieldState>().composition.empty());
        CHECK(IsEditing(other));
    }
    SUBCASE("destroyed field")
    {
        fixture.Compose("にほん");
        const uint32_t generation = fixture.GetGeneration();
        fixture.ui.scene.DestroyEntity(*fixture.field);
        fixture.PressWith(CENTER_X, OTHER_Y, MakeCommit("日本", generation), MakeComposition("", generation));
        CHECK(other.Read<InputField>().text.empty());
        CHECK(IsEditing(other));
    }
}

TEST_CASE("ui ime: losing focus keeps the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Send({{.type = InputEventType::FocusLost}, MakeCommit("日本", generation)});
    // editor だけに入れる実装では、戻ったフレームに、スクリプトの書き換えとみなして消える。
    CHECK(fixture.GetText() == "田中にほん");
    CHECK(fixture.IsChanged());
    CHECK(fixture.GetGeneration() == generation + 1);
    CHECK(IsEditing(*fixture.field));
    fixture.RunFrame();
    CHECK(!fixture.IsChanged());
    CHECK(IsEditing(*fixture.field));
    fixture.Send({{.type = InputEventType::FocusGained}});
    fixture.TypeText("X");
    CHECK(fixture.GetText() == "田中にほんX");
    CHECK(IsEditing(*fixture.field));
    CHECK(fixture.GetGeneration() == generation + 1);
}

TEST_CASE("ui ime: pause keeps the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.Pause();
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.GetText() == "田中にほん");
        CHECK(fixture.GetGeneration() == generation + 1);
        // 一時停止中はスクリプトが動かないので、ここで真にしても誰にも届かない。
        CHECK(!fixture.IsChanged());
    }
    fixture.Resume();
    bool was_seen = false;
    fixture.RunScript([&fixture, &was_seen]() { was_seen = fixture.IsChanged(); });
    CHECK(was_seen);
    was_seen = false;
    fixture.RunScript([&fixture, &was_seen]() { was_seen = fixture.IsChanged(); });
    CHECK(!was_seen);
    fixture.TypeText("X");
    CHECK(fixture.GetText() == "田中にほんX");
}

TEST_CASE("ui ime: pause with dropped characters is not a change")
{
    ImeFixture fixture(MakeOptions("12", InputContentType::Integer));
    fixture.Compose("にほん");
    fixture.Pause();
    fixture.RunFrame();
    CHECK(!fixture.IsChanged());
    fixture.Resume();
    for (int frame = 0; frame < 2; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.GetText() == "12");
        CHECK(!fixture.IsChanged());
    }
    CHECK(fixture.GetComposition().empty());
}

TEST_CASE("ui ime: unreadable frame drops the composition after a script write")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    fixture.RunScript([&fixture]() { fixture.GetField().text = "新"; });
    const uint32_t generation = fixture.GetGeneration();
    const auto check = [&fixture, generation]() {
        // 読めないフレームでいつも入れる実装では、古い文字と変換中の文字に戻る。
        CHECK(fixture.GetText() == "新");
        CHECK(fixture.GetComposition().empty());
        CHECK(fixture.GetGeneration() == generation + 1);
        CHECK(!fixture.IsChanged());
        CHECK(IsEditing(*fixture.field));
    };
    SUBCASE("focus")
    {
        fixture.Send({{.type = InputEventType::FocusLost}});
        check();
        fixture.RunFrame();
        check();
        fixture.Send({{.type = InputEventType::FocusGained}});
        check();
    }
    SUBCASE("pause")
    {
        fixture.Pause();
        for (int frame = 0; frame < 3; ++frame)
        {
            fixture.RunFrame();
            check();
        }
        fixture.Resume();
        for (int frame = 0; frame < 2; ++frame)
        {
            fixture.RunFrame();
            check();
        }
    }
}

TEST_CASE("ui ime: unreadable frame drops the composition of a disabled field")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.GetField().interactable = false;
    fixture.Pause();
    const auto check = [&fixture](uint32_t expected) {
        CHECK(fixture.GetComposition().empty());
        CHECK(fixture.GetGeneration() == expected);
        CHECK(fixture.GetText() == "田中");
        CHECK(!WasSubmitted(*fixture.field));
        CHECK(!fixture.IsChanged());
    };
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        check(generation + 1);
    }
    fixture.Resume();
    // 入力を終えるのは、別の片付け。
    for (int frame = 0; frame < 2; ++frame)
    {
        fixture.RunFrame();
        check(generation + 2);
        CHECK(!IsEditing(*fixture.field));
    }
}

TEST_CASE("ui ime: script write drops the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.RunScript([&fixture]() { fixture.GetField().text = "新"; });
    fixture.RunFrame();
    CHECK(fixture.GetText() == "新");
    CHECK(fixture.GetComposition().empty());
    CHECK(fixture.GetGeneration() == generation + 1);
    CHECK(IsEditing(*fixture.field));
    CHECK(fixture.GetGlyphCount() == 1);
}

TEST_CASE("ui ime: removed part drops the composition")
{
    enum class Removal
    {
        DestroyEntity,
        RemoveComponent,
        Deactivate,
        Disable,
    };
    for (const Removal removal :
         {Removal::DestroyEntity, Removal::RemoveComponent, Removal::Deactivate, Removal::Disable})
    {
        CAPTURE(static_cast<int>(removal));
        ImeFixture fixture;
        const Entity other = fixture.MakeOther();
        fixture.Compose("にほん");
        const uint32_t generation = fixture.GetGeneration();
        switch (removal)
        {
        case Removal::DestroyEntity:
            fixture.ui.scene.DestroyEntity(*fixture.field);
            break;
        case Removal::RemoveComponent:
            fixture.field->Remove<InputField>();
            break;
        case Removal::Deactivate:
            fixture.field->Get<EntityInfo>().is_active = false;
            break;
        case Removal::Disable:
            fixture.GetField().interactable = false;
            break;
        }
        // 見えなくなったことは、前のフレームの配置で分かるので、2 フレーム回す。
        fixture.RunFrames(2);
        CHECK(fixture.GetGeneration() == generation + 1);
        fixture.PressWith(CENTER_X, OTHER_Y, MakeCommit("日本", generation));
        // 入力中の欄が無いので、押しても増えない。
        CHECK(fixture.GetGeneration() == generation + 1);
        CHECK(other.Read<InputField>().text.empty());
        CHECK(IsEditing(other));
        if (removal == Removal::Deactivate || removal == Removal::Disable)
        {
            CHECK(fixture.GetText() == "田中");
            CHECK(!WasSubmitted(*fixture.field));
            CHECK(fixture.GetComposition().empty());
        }
    }
}

TEST_CASE("ui ime: stop drops the composition")
{
    ImeFixture fixture;
    const Entity other = fixture.MakeOther();
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    fixture.controller.SetState(PlayState::Stopped);
    for (int frame = 0; frame < 2; ++frame)
    {
        fixture.RunFrame();
        // 停止中に毎フレーム増やす実装では、2 フレーム目で 2 増える。
        CHECK(fixture.GetGeneration() == generation + 1);
        CHECK(fixture.GetText() == "田中");
        CHECK(fixture.GetComposition().empty());
        CHECK(!WasSubmitted(*fixture.field));
        CHECK(!fixture.IsChanged());
        CHECK(!IsEditing(*fixture.field));
    }
    fixture.Resume();
    fixture.RunFrame();
    fixture.PressWith(CENTER_X, OTHER_Y, MakeCommit("日本", generation));
    CHECK(other.Read<InputField>().text.empty());
    CHECK(fixture.GetText() == "田中");
}

TEST_CASE("ui ime: read only drops the composition")
{
    ImeFixture fixture;
    fixture.Compose("にほん");
    const uint32_t generation = fixture.GetGeneration();
    CHECK(fixture.GetRequest().ime_enabled);
    fixture.GetField().read_only = true;
    fixture.RunFrame();
    CHECK(fixture.GetText() == "田中");
    CHECK(fixture.GetComposition().empty());
    CHECK(fixture.GetGeneration() == generation + 1);
    CHECK(!fixture.GetRequest().ime_enabled);
    CHECK(IsEditing(*fixture.field));
    // 変換中の印が残る実装では、キーが無視され続ける。
    fixture.Type(KEY_LEFT);
    CHECK(fixture.GetCaret().offset == 3);
    // Read Only では、変換中の文字も受けない。
    fixture.Compose("に");
    CHECK(fixture.GetComposition().empty());
}

TEST_CASE("ui ime: enabled for every content type")
{
    {
        ImeFixture fixture(MakeOptions(), false);
        CHECK(!fixture.GetRequest().ime_enabled);
    }
    for (const InputContentType content_type :
         {InputContentType::Standard, InputContentType::Integer, InputContentType::Decimal, InputContentType::Password})
    {
        CAPTURE(static_cast<int>(content_type));
        ImeFixture fixture(MakeOptions("12", content_type));
        CHECK(fixture.GetRequest().ime_enabled);
        // 入力を終えると、無効に戻る。
        fixture.Press(OUTSIDE, OUTSIDE);
        CHECK(!fixture.GetRequest().ime_enabled);
    }
    {
        FieldOptions options = MakeOptions();
        options.read_only = true;
        ImeFixture fixture(options);
        REQUIRE(IsEditing(*fixture.field));
        CHECK(!fixture.GetRequest().ime_enabled);
    }
    {
        ImeFixture fixture;
        REQUIRE(fixture.GetRequest().ime_enabled);
        fixture.controller.SetState(PlayState::Stopped);
        fixture.RunFrame();
        CHECK(!fixture.GetRequest().ime_enabled);
    }
}

TEST_CASE("ui ime: commit drops characters of the wrong type")
{
    SUBCASE("integer")
    {
        ImeFixture fixture(MakeOptions("12", InputContentType::Integer));
        fixture.Compose("３日");
        fixture.Commit("３日");
        CHECK(fixture.GetText() == "12");
        CHECK(!fixture.IsChanged());
        fixture.Compose("3日");
        fixture.Commit("3日");
        CHECK(fixture.GetText() == "123");
        CHECK(fixture.IsChanged());
    }
    SUBCASE("decimal")
    {
        ImeFixture fixture(MakeOptions("12", InputContentType::Decimal));
        fixture.Compose(".5円");
        fixture.Commit(".5円");
        CHECK(fixture.GetText() == "12.5");
    }
    SUBCASE("password")
    {
        ImeFixture fixture(MakeOptions("田中", InputContentType::Password));
        fixture.Compose("にほん");
        fixture.Commit("日本");
        CHECK(fixture.GetText() == "田中日本");
    }
}

TEST_CASE("ui ime: password hides the composition")
{
    ImeFixture fixture(MakeOptions("田中", InputContentType::Password));
    fixture.Compose("にほん", AT_END, {3, 9});
    CHECK(fixture.GetText() == "田中");
    {
        const UiInputFieldDraw& draw = fixture.GetDraw();
        REQUIRE(fixture.GetGlyphCount() == 5);
        for (const auto& glyph : draw.layout->glyphs)
        {
            CHECK(glyph.glyph_index == draw.layout->glyphs[0].glyph_index);
            CHECK(glyph.font_index == draw.layout->glyphs[0].font_index);
        }
        // 並びの位置は、伏せる前の文字のバイトの位置（1 字が 3 バイト）。
        const float third = fixture.GetStopX(6);
        const float fourth = fixture.GetStopX(9);
        const float end = fixture.GetStopX(15);
        REQUIRE(fourth > third);
        REQUIRE(draw.underlines.size() == 2);
        CheckUnderline(draw, 0, third, fourth - third, 1.0f);
        CheckUnderline(draw, 1, fourth, end - fourth, 2.0f);
        CHECK(IsWithin(fixture.GetCaretX(), end, 0.5f));
    }
    fixture.Commit("日本");
    CHECK(fixture.GetText() == "田中日本");
    CHECK(fixture.GetGlyphCount() == 4);
    CHECK(fixture.GetDraw().underlines.empty());
}

TEST_CASE("ui ime: character limit applies at the commit")
{
    ImeFixture fixture(MakeOptions(), false);
    fixture.GetField().character_limit = 3;
    fixture.Click(250.0f);
    SUBCASE("cut")
    {
        fixture.Compose("にほん");
        CHECK(fixture.GetGlyphCount() == 5);
        fixture.Commit("日本");
        CHECK(fixture.GetText() == "田中日");
    }
    SUBCASE("surrogate pair")
    {
        fixture.Compose("よし");
        CHECK(fixture.GetGlyphCount() == 4);
        // UTF-16 で 2 つと数えるので、入らない。
        fixture.Commit("𠮷");
        CHECK(fixture.GetText() == "田中");
    }
}

TEST_CASE("ui ime: underline of the target clause")
{
    ImeFixture fixture(MakeOptions(""));
    fixture.Compose("日本語入力", AT_END, {9, 15});
    const UiInputFieldDraw& draw = fixture.GetDraw();
    REQUIRE(draw.underlines.size() == 2);
    CheckUnderline(draw, 0, 0.0f, 60.0f, 1.0f);
    CheckUnderline(draw, 1, 60.0f, 40.0f, 2.0f);
    REQUIRE(draw.caret.has_value());
    // カーソルの四角の下端は、行の下端。
    CHECK(IsWithin(draw.underlines[0].min.y, draw.caret->min.y, 0.01f));
    CHECK(IsWithin(draw.underlines[1].min.y, draw.caret->min.y, 0.01f));
}

TEST_CASE("ui ime: underline of a wrapped composition")
{
    ImeFixture fixture(MakeWrappedOptions("田中"), false);
    // 1 行目の右の端。
    fixture.Click(230.0f, 110.0f);
    REQUIRE(fixture.GetCaret().offset == 6);
    const auto check_bottom = [&fixture](size_t index, size_t line) {
        const UiInputFieldDraw& draw = fixture.GetDraw();
        REQUIRE(line < draw.layout->carets.lines.size());
        CHECK(IsWithin(draw.underlines[index].min.y - draw.clip.min.y, draw.layout->carets.lines[line].bottom, 0.01f));
    };
    SUBCASE("no target")
    {
        fixture.Compose("にほんご");
        const UiInputFieldDraw& draw = fixture.GetDraw();
        REQUIRE(draw.underlines.size() == 2);
        CheckUnderline(draw, 0, 40.0f, 20.0f, 1.0f);
        CheckUnderline(draw, 1, 0.0f, 60.0f, 1.0f);
        check_bottom(0, 0);
        check_bottom(1, 1);
    }
    SUBCASE("target")
    {
        fixture.Compose("にほんご", AT_END, {3, 9});
        const UiInputFieldDraw& draw = fixture.GetDraw();
        REQUIRE(draw.underlines.size() == 3);
        CheckUnderline(draw, 0, 40.0f, 20.0f, 1.0f);
        CheckUnderline(draw, 1, 0.0f, 40.0f, 2.0f);
        CheckUnderline(draw, 2, 40.0f, 20.0f, 1.0f);
        check_bottom(0, 0);
        check_bottom(1, 1);
        check_bottom(2, 1);
    }
}

TEST_CASE("ui ime: steady composition does not allocate")
{
    for (const InputContentType content_type : {InputContentType::Standard, InputContentType::Password})
    {
        CAPTURE(static_cast<int>(content_type));
        ImeFixture fixture(MakeOptions("田中", content_type));
        fixture.Compose("にほん", AT_END, {3, 9});
        fixture.RunFrames(3);
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        fixture.RunFrame();
        CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
        CHECK(fixture.GetComposition() == "にほん");
    }
}
