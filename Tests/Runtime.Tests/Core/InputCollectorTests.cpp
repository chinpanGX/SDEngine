#include <vector>

#include <doctest/doctest.h>

#include "Core/InputCollector.h"

// Game View の入力を、フレームごとの値にまとめる。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;

    // Windows の仮想キーコード（VK_BACK、VK_CONTROL）。
    constexpr int32_t VK_BACK_KEY = 0x08;
    constexpr int32_t VK_CONTROL_KEY = 0x11;

    // ウィンドウの MouseMove は、クライアント座標（絶対の位置）で届く。
    InputEvent MouseMoveTo(float x, float y)
    {
        return {.type = InputEventType::MouseMove, .x = x, .y = y};
    }

    InputEvent Wheel(float steps)
    {
        return {.type = InputEventType::MouseWheel, .wheel = steps};
    }

    InputEvent Key(InputEventType type, int32_t key)
    {
        return {.type = type, .key = key};
    }

    InputEvent Button(InputEventType type, MouseButton button)
    {
        return {.type = type, .button = button};
    }

    InputEvent Of(InputEventType type)
    {
        return {.type = type};
    }
}

TEST_CASE("input collector sums mouse motion and wheel steps over one frame")
{
    SDEngine::InputCollector collector;
    // 最初の位置は基準になるだけで、移動量には入らない。
    const InputEvent events[] = {
        MouseMoveTo(100, 100),
        MouseMoveTo(110, 100),
        MouseMoveTo(115, 97),
        Wheel(+1),
        Wheel(+1),
        Key(InputEventType::KeyDown, '2'),
    };
    collector.Collect(events);
    const SDEngine::InputFrame frame = collector.TakeFrame();
    CHECK(frame.mouse_delta == SDEngine::Int2{15, -3});
    CHECK(frame.wheel_steps == 2.0f);
    CHECK(frame.pressed.Test('2'));
    CHECK(frame.down.Test('2'));

    // 取り出したら、次のフレームの移動量、ホイール、「押した瞬間」は 0。押したままのキーは残る。
    const SDEngine::InputFrame next = collector.TakeFrame();
    CHECK(next.mouse_delta == SDEngine::Int2{0, 0});
    CHECK(next.wheel_steps == 0.0f);
    CHECK_FALSE(next.pressed.Test('2'));
    CHECK(next.down.Test('2'));

    // 次のフレームの移動は、前のフレームの最後の位置から数える。
    const InputEvent more[] = {MouseMoveTo(120, 100), Key(InputEventType::KeyUp, '2')};
    collector.Collect(more);
    const SDEngine::InputFrame third = collector.TakeFrame();
    CHECK(third.mouse_delta == SDEngine::Int2{5, 3});
    CHECK_FALSE(third.down.Test('2'));
}

TEST_CASE("input collector tracks the right button and ignores keys out of range")
{
    SDEngine::InputCollector collector;
    const InputEvent events[] = {
        Button(InputEventType::MouseDown, MouseButton::Left),
        Button(InputEventType::MouseDown, MouseButton::Right),
        Key(InputEventType::KeyDown, -1),
        Key(InputEventType::KeyDown, 256),
    };
    collector.Collect(events);
    SDEngine::InputFrame frame = collector.TakeFrame();
    CHECK(frame.right_button);
    CHECK_FALSE(frame.down.Test(-1));
    CHECK_FALSE(frame.down.Test(256));

    const InputEvent release[] = {Button(InputEventType::MouseUp, MouseButton::Right)};
    collector.Collect(release);
    CHECK_FALSE(collector.TakeFrame().right_button);
}

TEST_CASE("focus follows the last focus event in the frame")
{
    SDEngine::InputCollector collector;
    CHECK_FALSE(collector.TakeFrame().has_focus);

    const InputEvent gained_then_lost[] = {Of(InputEventType::FocusGained), Of(InputEventType::FocusLost)};
    collector.Collect(gained_then_lost);
    CHECK_FALSE(collector.TakeFrame().has_focus);

    const InputEvent lost_then_gained[] = {Of(InputEventType::FocusLost), Of(InputEventType::FocusGained)};
    collector.Collect(lost_then_gained);
    CHECK(collector.TakeFrame().has_focus);
    // フォーカスは、次のイベントが来るまで残る。
    CHECK(collector.TakeFrame().has_focus);
}

TEST_CASE("losing focus releases the held keys and the right button")
{
    SDEngine::InputCollector collector;
    // 押したままフォーカスを失うと WM_KEYUP が来ないので、FocusLost で離したことにする。
    const InputEvent events[] = {
        Of(InputEventType::FocusGained),
        Key(InputEventType::KeyDown, 'W'),
        Button(InputEventType::MouseDown, MouseButton::Right),
        MouseMoveTo(10, 10),
        Of(InputEventType::FocusLost),
    };
    collector.Collect(events);
    const SDEngine::InputFrame frame = collector.TakeFrame();
    CHECK_FALSE(frame.down.Test('W'));
    CHECK_FALSE(frame.right_button);

    // 戻ってきたあとの最初の位置は、基準になるだけ（離れているあいだの移動で飛ばない）。
    const InputEvent back[] = {Of(InputEventType::FocusGained), MouseMoveTo(500, 400), MouseMoveTo(501, 400)};
    collector.Collect(back);
    CHECK(collector.TakeFrame().mouse_delta == SDEngine::Int2{1, 0});
}

TEST_CASE("input collector keeps the order of text and keys")
{
    SDEngine::InputCollector collector;
    const InputEvent events[] = {
        {.type = InputEventType::Text, .text = "a"},
        Key(InputEventType::KeyDown, VK_BACK_KEY),
        Key(InputEventType::KeyRepeat, VK_BACK_KEY),
        {.type = InputEventType::Text, .text = "b"},
    };
    collector.Collect(events);
    std::vector<InputEvent> text;
    collector.TakeTextEvents(text);
    REQUIRE(text.size() == 4);
    CHECK(text[0].type == InputEventType::Text);
    CHECK(text[0].text == "a");
    CHECK(text[1].type == InputEventType::KeyDown);
    CHECK(text[1].key == VK_BACK_KEY);
    CHECK(text[2].type == InputEventType::KeyRepeat);
    CHECK(text[2].key == VK_BACK_KEY);
    CHECK(text[3].type == InputEventType::Text);
    CHECK(text[3].text == "b");

    // くり返しは、押した瞬間に数えない。
    CHECK(collector.TakeFrame().pressed.Test(VK_BACK_KEY));
    const InputEvent repeat[] = {Key(InputEventType::KeyRepeat, VK_BACK_KEY)};
    collector.Collect(repeat);
    const SDEngine::InputFrame next = collector.TakeFrame();
    CHECK_FALSE(next.pressed.Test(VK_BACK_KEY));
    CHECK(next.down.Test(VK_BACK_KEY));

    // 取り出したあとは空。前の中身は残らない。
    collector.TakeTextEvents(text);
    REQUIRE(text.size() == 1);
    CHECK(text[0].type == InputEventType::KeyRepeat);
    collector.TakeTextEvents(text);
    CHECK(text.empty());
}

TEST_CASE("input collector fills modifiers from held keys")
{
    SDEngine::InputCollector collector;
    // PlayMode テストは、修飾キーの欄を持たない PressKey だけで Ctrl+A を送る。
    const InputEvent events[] = {Key(InputEventType::KeyDown, VK_CONTROL_KEY), Key(InputEventType::KeyDown, 'A')};
    collector.Collect(events);
    std::vector<InputEvent> text;
    collector.TakeTextEvents(text);
    REQUIRE(text.size() == 2);
    CHECK(text[1].key == 'A');
    CHECK(text[1].ctrl);
    CHECK_FALSE(text[1].shift);
    CHECK_FALSE(text[1].alt);
}
