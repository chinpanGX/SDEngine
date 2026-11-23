#include <vector>

#include <doctest/doctest.h>

#include "Core/Input.h"
#include "EditorLink/InputInjector.h"
#include "EditorLink/Protocol/Messages.h"

// FR-SV-03: InjectInput は --test-mode のときだけ受け付け、Win32 の入力と同じ InputQueue に入れる。
namespace
{
    using SDEngine::EditorLink::InjectInput;
    using SDEngine::EditorLink::InputEventKind;
    using SDEngine::EditorLink::InputEventMessage;
    using SDEngine::EditorLink::InputInjector;
    using SDEngine::EditorLink::InputMouseButton;

    InjectInput InjectKey(int32_t key)
    {
        return {.events = {{.kind = InputEventKind::KeyDown, .key = key}}};
    }
}

TEST_CASE("InjectInput is queued only in test mode")
{
    SDEngine::InputQueue queue;

    CHECK_FALSE(InputInjector({.test_mode = false}, queue).Apply(InjectKey('W')));
    CHECK(queue.Drain().empty());

    CHECK(InputInjector({.test_mode = true}, queue).Apply(InjectKey('W')));
    const auto events = queue.Drain();
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == SDEngine::InputEventType::KeyDown);
    CHECK(events[0].key == 'W');
}

TEST_CASE("InjectInput keeps the order and every field of the events")
{
    SDEngine::InputQueue queue;
    InputInjector injector({.test_mode = true}, queue);
    InjectInput message;
    message.events = {
        {.kind = InputEventKind::MouseDown, .button = InputMouseButton::Right, .x = 10.0f, .y = 20.0f, .alt = true},
        {.kind = InputEventKind::MouseMove, .x = 30.0f, .y = 25.0f, .ctrl = true, .shift = true},
        {.kind = InputEventKind::MouseWheel, .wheel = -2.0f},
        {.kind = InputEventKind::Advance, .seconds = 0.5f},
        {.kind = InputEventKind::Reset},
    };

    REQUIRE(injector.Apply(message));

    const auto events = queue.Drain();
    REQUIRE(events.size() == 5);
    CHECK(events[0].type == SDEngine::InputEventType::MouseDown);
    CHECK(events[0].button == SDEngine::MouseButton::Right);
    CHECK(events[0].x == doctest::Approx(10.0f));
    CHECK(events[0].y == doctest::Approx(20.0f));
    CHECK(events[0].alt);
    CHECK_FALSE(events[0].ctrl);
    CHECK(events[1].type == SDEngine::InputEventType::MouseMove);
    CHECK(events[1].ctrl);
    CHECK(events[1].shift);
    CHECK(events[2].type == SDEngine::InputEventType::MouseWheel);
    CHECK(events[2].wheel == doctest::Approx(-2.0f));
    CHECK(events[3].type == SDEngine::InputEventType::Advance);
    CHECK(events[3].seconds == doctest::Approx(0.5f));
    CHECK(events[4].type == SDEngine::InputEventType::Reset);
}

TEST_CASE("InputQueue drains in the order pushed and is empty afterwards, reusing the output vector")
{
    SDEngine::InputQueue queue;
    queue.Push({.type = SDEngine::InputEventType::KeyDown, .key = 'A'});
    queue.Push({.type = SDEngine::InputEventType::KeyUp, .key = 'A'});

    std::vector<SDEngine::InputEvent> out;
    out.push_back({});
    queue.DrainInto(out);
    REQUIRE(out.size() == 2);
    CHECK(out[0].type == SDEngine::InputEventType::KeyDown);
    CHECK(out[1].type == SDEngine::InputEventType::KeyUp);

    queue.DrainInto(out);
    CHECK(out.empty());
}
