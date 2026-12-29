#include <chrono>
#include <cmath>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "EditorLink/ViewCameraService.h"

// Scene View のカメラの持ち主。GPU もウィンドウも使わない（--null-render の統合テストと同じ道筋）。
namespace
{
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FocusSelection;
    using SDEngine::EditorLink::InjectInput;
    using SDEngine::EditorLink::InputEventKind;
    using SDEngine::EditorLink::InputEventMessage;
    using SDEngine::EditorLink::InputMouseButton;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::QueryViewCamera;
    using SDEngine::EditorLink::QueryViewCameraResult;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::EditorLink::SetViewCamera;
    using SDEngine::EditorLink::SetViewOptions;
    using SDEngine::EditorLink::Shortcut;
    using SDEngine::EditorLink::ViewCamera;
    using SDEngine::EditorLink::ViewCameraService;
    using Clock = ViewCameraService::Clock;

    constexpr float TOLERANCE = 1e-4f;

    struct Fixture
    {
        explicit Fixture(bool test_mode = true)
            : service(
                  {.test_mode = test_mode}, [this](const Envelope& envelope) { this->sent.push_back(envelope); },
                  [this] { return this->selection; })
        {
            this->service.GetCamera().SetPose({0, 0, 0}, 0.0f, 0.0f, 10.0f);
            this->selection.Expand(SDEngine::Float3{1, 2, 3});
            this->selection.Expand(SDEngine::Float3{3, 4, 5});
        }

        void Inject(std::vector<InputEventMessage> events)
        {
            REQUIRE(this->service.HandleMessage(MakeEnvelope(InjectInput{.events = std::move(events)})));
        }

        QueryViewCameraResult Query()
        {
            Envelope request = MakeEnvelope(QueryViewCamera{});
            request.corr = 42;
            const size_t before = this->sent.size();
            REQUIRE(this->service.HandleMessage(request));
            REQUIRE(this->sent.size() == before + 1);
            const Envelope& response = this->sent.back();
            CHECK(response.corr == 42);
            CHECK(response.type == QueryViewCameraResult::TYPE_NAME);
            return *ReadMessage<QueryViewCameraResult>(response);
        }

        [[nodiscard]] std::vector<Envelope> Sent(std::string_view type) const
        {
            std::vector<Envelope> result;
            for (const Envelope& envelope : this->sent)
            {
                if (envelope.type == type)
                {
                    result.push_back(envelope);
                }
            }
            return result;
        }

        SDEngine::Bounds selection;
        std::vector<Envelope> sent;
        ViewCameraService service;
    };

    InputEventMessage Key(InputEventKind kind, int32_t key)
    {
        return {.kind = kind, .key = key};
    }

    InputEventMessage Mouse(InputEventKind kind, InputMouseButton button, float x, float y)
    {
        return {.kind = kind, .button = button, .x = x, .y = y};
    }
}

TEST_CASE("InjectInput then QueryViewCamera returns the camera after the inputs")
{
    Fixture fixture;

    fixture.Inject({Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 100, 100),
                    Mouse(InputEventKind::MouseMove, InputMouseButton::Right, 140, 100),
                    Key(InputEventKind::KeyDown, 'W'),
                    {.kind = InputEventKind::Advance, .seconds = 1.0f},
                    Key(InputEventKind::KeyUp, 'W'),
                    Mouse(InputEventKind::MouseUp, InputMouseButton::Right, 140, 100)});
    const QueryViewCameraResult result = fixture.Query();

    const float yaw = 40.0f * fixture.service.GetCamera().GetSettings().degrees_per_pixel;
    CHECK(result.yaw == doctest::Approx(yaw).epsilon(TOLERANCE));
    CHECK(result.pitch == doctest::Approx(0.0f).epsilon(TOLERANCE));
    // 速度は既定値で、前（ヨーの向き）へ 1 秒。
    const float speed = fixture.service.GetCamera().GetSettings().default_speed;
    const float radians = yaw * 3.14159265358979f / 180.0f;
    CHECK(result.speed == doctest::Approx(speed));
    CHECK(std::abs(result.position.x - speed * std::sin(radians)) <= TOLERANCE);
    CHECK(std::abs(result.position.z - (-10.0f + speed * std::cos(radians))) <= TOLERANCE);
}

TEST_CASE("InjectInput is refused without test mode and the camera stays")
{
    Fixture fixture(false);

    fixture.Inject({Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 0, 0),
                    Mouse(InputEventKind::MouseMove, InputMouseButton::Right, 100, 0)});
    const QueryViewCameraResult result = fixture.Query();

    CHECK(result.yaw == doctest::Approx(0.0f));
}

TEST_CASE("in test mode the frame time does not move the camera, only Advance does")
{
    Fixture fixture;
    fixture.Inject(
        {Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 0, 0), Key(InputEventKind::KeyDown, 'W')});

    fixture.service.Update(1.0f, Clock::now());

    CHECK(fixture.Query().position.z == doctest::Approx(-10.0f).epsilon(TOLERANCE));
}

TEST_CASE("outside test mode the frame time moves the camera")
{
    Fixture fixture(false);
    // InjectInput は断られるので、Win32 の入力と同じ道（InputQueue）に直接積む。
    fixture.service.GetInputQueue().Push(
        {.type = SDEngine::InputEventType::MouseDown, .button = SDEngine::MouseButton::Right});
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::KeyDown, .key = 'W'});

    fixture.service.Update(0.5f, Clock::now());

    const float speed = fixture.service.GetCamera().GetSettings().default_speed;
    CHECK(fixture.Query().position.z == doctest::Approx(-10.0f + 0.5f * speed).epsilon(TOLERANCE));
}

TEST_CASE("F returns a Shortcut to the editor, but not during a right drag or with a modifier")
{
    Fixture fixture;

    fixture.Inject({Key(InputEventKind::KeyDown, 'F')});
    REQUIRE(fixture.Sent(Shortcut::TYPE_NAME).size() == 1);
    CHECK(ReadMessage<Shortcut>(fixture.Sent(Shortcut::TYPE_NAME)[0])->chord == "F");

    InputEventMessage ctrl_f = Key(InputEventKind::KeyDown, 'F');
    ctrl_f.ctrl = true;
    fixture.Inject({ctrl_f});
    fixture.Inject(
        {Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 0, 0), Key(InputEventKind::KeyDown, 'F')});

    CHECK(fixture.Sent(Shortcut::TYPE_NAME).size() == 1);
}

TEST_CASE("InjectInput returns the eleven shortcuts as Shortcut in order and keeps them from the camera")
{
    Fixture fixture;
    constexpr int32_t VK_F2_CODE = 0x71;
    constexpr int32_t VK_DELETE_CODE = 0x2E;
    const auto key = [](int32_t code, bool ctrl) {
        InputEventMessage message = Key(InputEventKind::KeyDown, code);
        message.ctrl = ctrl;
        return message;
    };

    fixture.Inject({key('Q', false), key('W', false), key('E', false), key('R', false), key('F', false),
                    key(VK_F2_CODE, false), key('D', true), key(VK_DELETE_CODE, false), key('Z', true), key('Y', true),
                    key('S', true)});

    const auto shortcuts = fixture.Sent(Shortcut::TYPE_NAME);
    const std::vector<std::string> expected = {"Q",      "W",      "E",      "R",      "F",     "F2",
                                               "Ctrl+D", "Delete", "Ctrl+Z", "Ctrl+Y", "Ctrl+S"};
    REQUIRE(shortcuts.size() == expected.size());
    for (size_t index = 0; index < expected.size(); ++index)
    {
        CHECK(ReadMessage<Shortcut>(shortcuts[index])->chord == expected[index]);
    }
}

TEST_CASE("WASD Q E during a right drag are not returned as Shortcut")
{
    Fixture fixture;

    fixture.Inject({Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 0, 0), Key(InputEventKind::KeyDown, 'W'),
                    Key(InputEventKind::KeyDown, 'A'), Key(InputEventKind::KeyDown, 'S'),
                    Key(InputEventKind::KeyDown, 'D'), Key(InputEventKind::KeyDown, 'Q'),
                    Key(InputEventKind::KeyDown, 'E')});

    CHECK(fixture.Sent(Shortcut::TYPE_NAME).empty());
}

TEST_CASE("FocusSelection moves the pivot to the center of the selection box")
{
    Fixture fixture;

    REQUIRE(fixture.service.HandleMessage(MakeEnvelope(FocusSelection{})));
    const QueryViewCameraResult result = fixture.Query();

    CHECK(std::abs(result.pivot.x - 2.0f) <= TOLERANCE);
    CHECK(std::abs(result.pivot.y - 3.0f) <= TOLERANCE);
    CHECK(std::abs(result.pivot.z - 4.0f) <= TOLERANCE);
}

TEST_CASE("FocusSelection with an empty selection leaves the camera")
{
    Fixture fixture;
    fixture.selection = SDEngine::Bounds{};

    REQUIRE(fixture.service.HandleMessage(MakeEnvelope(FocusSelection{})));

    CHECK(fixture.Query().pivot.z == doctest::Approx(0.0f));
}

TEST_CASE("SetViewOptions.cameraSpeed changes the speed, and the movement is proportional to it")
{
    float moved[2] = {};
    int index = 0;
    for (const float speed : {1.0f, 2.0f})
    {
        Fixture fixture;
        REQUIRE(fixture.service.HandleMessage(MakeEnvelope(SetViewOptions{.camera_speed = speed})));
        fixture.Inject({Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 0, 0),
                        Key(InputEventKind::KeyDown, 'W'),
                        {.kind = InputEventKind::Advance, .seconds = 1.0f}});
        const QueryViewCameraResult result = fixture.Query();
        CHECK(result.speed == doctest::Approx(speed));
        moved[index++] = result.position.z - (-10.0f);
    }

    CHECK(std::abs(moved[1] - 2.0f * moved[0]) <= TOLERANCE);
}

TEST_CASE("SetViewCamera restores the camera that was reported by ViewCamera")
{
    Fixture first;
    first.service.GetCamera().SetPose({4, 5, 6}, 25.0f, -12.0f, 8.0f);
    first.service.GetCamera().SetSpeed(7.0f);
    const QueryViewCameraResult before = first.Query();

    Fixture second;
    REQUIRE(second.service.HandleMessage(MakeEnvelope(SetViewCamera{.position = before.position,
                                                                    .rotation = before.rotation,
                                                                    .speed = before.speed,
                                                                    .distance = before.distance})));
    const QueryViewCameraResult after = second.Query();

    CHECK(std::abs(after.position.x - before.position.x) <= TOLERANCE);
    CHECK(std::abs(after.position.y - before.position.y) <= TOLERANCE);
    CHECK(std::abs(after.position.z - before.position.z) <= TOLERANCE);
    CHECK(std::abs(after.pivot.x - 4.0f) <= TOLERANCE);
    CHECK(std::abs(after.pivot.y - 5.0f) <= TOLERANCE);
    CHECK(std::abs(after.pivot.z - 6.0f) <= TOLERANCE);
    CHECK(after.distance == doctest::Approx(8.0f));
    CHECK(after.speed == doctest::Approx(7.0f));
    CHECK(after.yaw == doctest::Approx(25.0f).epsilon(1e-3));
    CHECK(after.pitch == doctest::Approx(-12.0f).epsilon(1e-3));
}

TEST_CASE("ViewCamera is sent at most 10 times a second and the last value always arrives")
{
    Fixture fixture;
    const Clock::time_point start = Clock::now();
    // Fixture の最初の SetPose の分を送らせてから、数え直す。
    fixture.service.Update(0.0f, start - std::chrono::seconds(1));
    fixture.sent.clear();
    // 動いていないあいだは送らない。
    fixture.service.Update(0.0f, start);
    CHECK(fixture.Sent(ViewCamera::TYPE_NAME).empty());

    fixture.service.GetCamera().SetSpeed(2.0f);
    fixture.service.Update(0.0f, start);
    REQUIRE(fixture.Sent(ViewCamera::TYPE_NAME).size() == 1);

    // 100 ミリ秒たたないうちの変更は、まだ送らない。
    fixture.service.GetCamera().SetSpeed(3.0f);
    fixture.service.Update(0.0f, start + std::chrono::milliseconds(50));
    CHECK(fixture.Sent(ViewCamera::TYPE_NAME).size() == 1);

    // 止まったあとも、最後の値が 1 回だけ届く。
    fixture.service.Update(0.0f, start + std::chrono::milliseconds(150));
    const auto events = fixture.Sent(ViewCamera::TYPE_NAME);
    REQUIRE(events.size() == 2);
    CHECK(ReadMessage<ViewCamera>(events[1])->speed == doctest::Approx(3.0f));
    fixture.service.Update(0.0f, start + std::chrono::milliseconds(400));
    CHECK(fixture.Sent(ViewCamera::TYPE_NAME).size() == 2);
}

TEST_CASE("messages that are not for the camera are left alone")
{
    Fixture fixture;

    CHECK_FALSE(fixture.service.HandleMessage(MakeEnvelope(SDEngine::EditorLink::QueryView{})));
}

// Game View への InjectInput は、Scene View のカメラに混ぜず、Game View の入力として取り出せる。
TEST_CASE("InjectInput for the Game View goes to the game input and leaves the scene camera")
{
    Fixture fixture;
    const QueryViewCameraResult before = fixture.Query();

    REQUIRE(fixture.service.HandleMessage(MakeEnvelope(InjectInput{
        .view_id = SDEngine::EditorLink::GAME_VIEW_ID,
        .events = {Mouse(InputEventKind::MouseDown, InputMouseButton::Right, 100, 100),
                   Mouse(InputEventKind::MouseMove, InputMouseButton::Right, 140, 100),
                   Key(InputEventKind::KeyDown, 'F')},
    })));

    // Scene View のカメラは動かず、ショートカット（F）もエディタに返さない。
    CHECK(fixture.Query().yaw == before.yaw);
    CHECK(fixture.Sent(Shortcut::TYPE_NAME).empty());

    const auto game_input = fixture.service.DrainGameInput();
    REQUIRE(game_input.size() == 3);
    CHECK(game_input[0].type == SDEngine::InputEventType::MouseDown);
    CHECK(game_input[2].type == SDEngine::InputEventType::KeyDown);
    CHECK(game_input[2].key == 'F');
    // 取り出したら空になる。
    CHECK(fixture.service.DrainGameInput().empty());

    // Scene View への入力は、Game View の入力に混ざらない。
    fixture.Inject({Key(InputEventKind::KeyDown, 'W')});
    CHECK(fixture.service.DrainGameInput().empty());
}

TEST_CASE("InjectInput for the Game View is refused without test mode")
{
    Fixture fixture(false);
    REQUIRE(fixture.service.HandleMessage(MakeEnvelope(InjectInput{
        .view_id = SDEngine::EditorLink::GAME_VIEW_ID,
        .events = {Key(InputEventKind::KeyDown, '2')},
    })));
    CHECK(fixture.service.DrainGameInput().empty());
}

TEST_CASE("focus events in the Scene View queue do not reach the camera or the shortcuts")
{
    // ViewHost は、フォーカスの変化も InputQueue に積む。Scene View は読み飛ばす。
    Fixture fixture(false);
    int observed = 0;
    fixture.service.SetInputObserver([&observed](const SDEngine::InputEvent&) { ++observed; });
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::FocusGained});
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::FocusLost});
    fixture.service.Update(0.0f, Clock::now());
    CHECK(observed == 0);
    CHECK(fixture.Sent(Shortcut::TYPE_NAME).empty());
}

TEST_CASE("scene view ignores text events")
{
    // 窓は、くり返しのキーと文字も積む。Scene View は読み飛ばす（F のくり返しで、何度も寄らないように）。
    Fixture fixture(false);
    int observed = 0;
    fixture.service.SetInputObserver([&observed](const SDEngine::InputEvent&) { ++observed; });
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::KeyRepeat, .key = 'F'});
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::Text, .text = "f"});
    fixture.service.GetInputQueue().Push({.type = SDEngine::InputEventType::Composition, .text = "f"});
    fixture.service.Update(0.0f, Clock::now());
    CHECK(observed == 0);
    CHECK(fixture.Sent(Shortcut::TYPE_NAME).empty());
}
