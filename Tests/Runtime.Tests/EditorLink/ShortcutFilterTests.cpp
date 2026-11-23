#include <ostream>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Core/Input.h"
#include "EditorLink/ShortcutFilter.h"

// FR-EDT-07: 入力を「ショートカット」「カメラのキー」「どちらでもない」に分ける（受け入れ条件 2 の判断の部分）。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::EditorLink::KeyRole;
    using SDEngine::EditorLink::ShortcutFilter;

    constexpr int32_t VK_F2_CODE = 0x71;
    constexpr int32_t VK_DELETE_CODE = 0x2E;

    InputEvent KeyDown(int32_t key, bool ctrl = false, bool shift = false, bool alt = false)
    {
        return {.type = InputEventType::KeyDown, .key = key, .ctrl = ctrl, .shift = shift, .alt = alt};
    }

    InputEvent Mouse(InputEventType type, MouseButton button)
    {
        return {.type = type, .button = button};
    }
}

TEST_CASE("tool keys and F pressed outside a right drag are returned as shortcuts")
{
    ShortcutFilter filter;

    for (const char key : {'Q', 'W', 'E', 'R', 'F'})
    {
        CAPTURE(key);
        CHECK(filter.Classify(KeyDown(key)) == KeyRole::Shortcut);
        CHECK(ShortcutFilter::ChordOf(KeyDown(key)) == std::string(1, key));
    }
    CHECK(filter.Classify(KeyDown(VK_F2_CODE)) == KeyRole::Shortcut);
    CHECK(ShortcutFilter::ChordOf(KeyDown(VK_F2_CODE)) == "F2");
    CHECK(filter.Classify(KeyDown(VK_DELETE_CODE)) == KeyRole::Shortcut);
    CHECK(ShortcutFilter::ChordOf(KeyDown(VK_DELETE_CODE)) == "Delete");
}

TEST_CASE("Ctrl+D, Ctrl+Z, Ctrl+Y and Ctrl+S are shortcuts")
{
    ShortcutFilter filter;

    CHECK(filter.Classify(KeyDown('Z', true)) == KeyRole::Shortcut);
    CHECK(ShortcutFilter::ChordOf(KeyDown('Z', true)) == "Ctrl+Z");
    CHECK(ShortcutFilter::ChordOf(KeyDown('Y', true)) == "Ctrl+Y");
    CHECK(ShortcutFilter::ChordOf(KeyDown('S', true)) == "Ctrl+S");
    CHECK(ShortcutFilter::ChordOf(KeyDown('D', true)) == "Ctrl+D");
    CHECK(filter.Classify(KeyDown('S', true)) == KeyRole::Shortcut);
}

TEST_CASE("WASD Q E during a right drag are camera keys and are not returned")
{
    ShortcutFilter filter;
    filter.Classify(Mouse(InputEventType::MouseDown, MouseButton::Right));

    for (const char key : {'W', 'A', 'S', 'D', 'Q', 'E'})
    {
        CAPTURE(key);
        CHECK(filter.Classify(KeyDown(key)) == KeyRole::Camera);
    }
    // 右ドラッグ中の R、F は、ショートカットにもカメラのキーにもしない。
    CHECK(filter.Classify(KeyDown('R')) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('F')) == KeyRole::None);
}

TEST_CASE("the right drag state ends with the button release and with Reset")
{
    ShortcutFilter filter;

    filter.Classify(Mouse(InputEventType::MouseDown, MouseButton::Right));
    CHECK(filter.IsRightDragging());
    filter.Classify(Mouse(InputEventType::MouseUp, MouseButton::Right));
    CHECK_FALSE(filter.IsRightDragging());
    CHECK(filter.Classify(KeyDown('W')) == KeyRole::Shortcut);

    filter.Classify(Mouse(InputEventType::MouseDown, MouseButton::Right));
    filter.Classify({.type = InputEventType::Reset});
    CHECK(filter.Classify(KeyDown('W')) == KeyRole::Shortcut);

    // 左ボタンは、右ドラッグではない。
    filter.Classify(Mouse(InputEventType::MouseDown, MouseButton::Left));
    CHECK(filter.Classify(KeyDown('E')) == KeyRole::Shortcut);
}

TEST_CASE("other keys, key releases and modified plain keys are not shortcuts")
{
    ShortcutFilter filter;

    CHECK(filter.Classify(KeyDown('A')) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('G')) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('W', true)) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('W', false, true)) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('F', false, false, true)) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('Z', true, true)) == KeyRole::None);
    CHECK(filter.Classify(KeyDown('X', true)) == KeyRole::None);
    CHECK(filter.Classify({.type = InputEventType::KeyUp, .key = 'W'}) == KeyRole::None);
    CHECK(filter.Classify({.type = InputEventType::MouseMove}) == KeyRole::None);
    CHECK(ShortcutFilter::ChordOf(KeyDown('A')).empty());
}

TEST_CASE("Ctrl shortcuts are still returned during a right drag")
{
    ShortcutFilter filter;
    filter.Classify(Mouse(InputEventType::MouseDown, MouseButton::Right));

    CHECK(filter.Classify(KeyDown('Z', true)) == KeyRole::Shortcut);
    // 修飾キーの無い W はカメラのキー、R はどちらでもない（空のスタブがすべて Shortcut を返しても通らないように）。
    CHECK(filter.Classify(KeyDown('W')) == KeyRole::Camera);
    CHECK(filter.Classify(KeyDown('R')) == KeyRole::None);
}
