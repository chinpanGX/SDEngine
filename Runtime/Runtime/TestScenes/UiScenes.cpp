#include "Runtime/TestScenes/UiScenes.h"

#include <array>
#include <span>

#include "Core/InputCollector.h"
#include "Runtime/TestScenes/EcsSceneRun.h"

namespace SDEngine::TestScenes
{
    namespace
    {
        // InputEvent は文字（std::string）を持つので、定数式にできない。
        const InputEvent FOCUS{.type = InputEventType::FocusGained};
        // Button の外。
        const InputEvent MOVE_OUTSIDE{.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f};
        // Button の中央。
        const InputEvent MOVE_INSIDE{.type = InputEventType::MouseMove, .x = 320.0f, .y = 180.0f};
        const InputEvent PRESS_INSIDE{
            .type = InputEventType::MouseDown, .button = MouseButton::Left, .x = 320.0f, .y = 180.0f};

        const std::array<InputEvent, 2> OUTSIDE_EVENTS = {FOCUS, MOVE_OUTSIDE};
        const std::array<InputEvent, 2> INSIDE_EVENTS = {FOCUS, MOVE_INSIDE};
        const std::array<InputEvent, 3> PRESSED_EVENTS = {FOCUS, MOVE_INSIDE, PRESS_INSIDE};
        // Input Field を押して離し、Ctrl+A で全部を選ぶ。キーは Windows の仮想キーコード（0x11 は Ctrl）。
        const std::array<InputEvent, 6> SELECT_ALL_EVENTS = {
            FOCUS,
            MOVE_INSIDE,
            PRESS_INSIDE,
            InputEvent{.type = InputEventType::MouseUp, .button = MouseButton::Left, .x = 320.0f, .y = 180.0f},
            InputEvent{.type = InputEventType::KeyDown, .key = 0x11},
            InputEvent{.type = InputEventType::KeyDown, .key = 'A'}};

        Result<TestSceneImage> RenderControl(Rhi::Device& device, const TestSceneRequest& request,
                                             std::string_view scene_file, std::span<const InputEvent> events)
        {
            return RenderEcsScene(device, request,
                                  {.scene_file = scene_file, .width = 640, .height = 360, .play_events = events});
        }
    }

    Result<TestSceneImage> RenderUiButtonNormal(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_button.scene", OUTSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiButtonHighlighted(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_button.scene", INSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiButtonPressed(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_button.scene", PRESSED_EVENTS);
    }

    Result<TestSceneImage> RenderUiButtonDisabled(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_button_disabled.scene", INSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiInputFieldEmpty(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_input_field_empty.scene", OUTSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiInputFieldText(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_input_field.scene", OUTSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiInputFieldSelection(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_input_field.scene", SELECT_ALL_EVENTS);
    }

    Result<TestSceneImage> RenderUiInputFieldPassword(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_input_field_password.scene", OUTSIDE_EVENTS);
    }

    Result<TestSceneImage> RenderUiInputFieldMultiLine(Rhi::Device& device, const TestSceneRequest& request)
    {
        return RenderControl(device, request, "test_ui_input_field_multi_line.scene", OUTSIDE_EVENTS);
    }
}
