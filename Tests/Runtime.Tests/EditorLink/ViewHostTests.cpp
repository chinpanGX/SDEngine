#include <cstdint>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewHost.h"

// FR-SV-01 の ViewHost（GPU もウィンドウも使わない）。描画先は偽物に替える。
namespace
{
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::IViewSurface;
    using SDEngine::EditorLink::ViewSurfaceEvents;

    class FakeSurface final : public IViewSurface
    {
      public:
        SDEngine::Result<void> Attach(uint64_t parent_handle, uint32_t new_width, uint32_t new_height) override
        {
            ++this->attach_count;
            this->parent = parent_handle;
            this->width = new_width;
            this->height = new_height;
            this->attached = !this->fail_attach;
            if (this->fail_attach)
            {
                return std::unexpected(E_FAIL);
            }
            return {};
        }

        void Detach() override
        {
            if (this->attached)
            {
                ++this->detach_count;
            }
            this->attached = false;
        }

        SDEngine::Result<void> Resize(uint32_t new_width, uint32_t new_height) override
        {
            ++this->resize_count;
            this->width = new_width;
            this->height = new_height;
            return {};
        }

        bool IsAttached() const override
        {
            return this->attached;
        }

        bool IsParentAlive() const override
        {
            return this->parent_alive;
        }

        uint32_t GetWidth() const override
        {
            return this->width;
        }

        uint32_t GetHeight() const override
        {
            return this->height;
        }

        void SetEvents(ViewSurfaceEvents value) override
        {
            this->events = std::move(value);
        }

        bool attached = true;
        bool parent_alive = true;
        bool fail_attach = false;
        uint64_t parent = 0;
        uint32_t width = 640;
        uint32_t height = 360;
        uint32_t attach_count = 0;
        uint32_t detach_count = 0;
        uint32_t resize_count = 0;
        ViewSurfaceEvents events;
    };

    struct Fixture
    {
        FakeSurface surface;
        std::vector<Envelope> sent;
        SDEngine::EditorLink::ViewHost host{surface,
                                            [this](const Envelope& envelope) { this->sent.push_back(envelope); }};

        std::vector<std::string> SentTypes() const
        {
            std::vector<std::string> types;
            for (const Envelope& envelope : this->sent)
            {
                types.push_back(envelope.type);
            }
            return types;
        }
    };
}

TEST_CASE("only the newest ViewResize in a frame is applied")
{
    Fixture fixture;
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 100, .height = 100});
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 200, .height = 120});
    fixture.host.BeginFrame();
    CHECK(fixture.surface.resize_count == 1);
    CHECK(fixture.surface.width == 200);
    CHECK(fixture.surface.height == 120);
    CHECK(fixture.host.AnswerQueryView().width == 200);
    CHECK(fixture.host.AnswerQueryView().height == 120);

    fixture.host.BeginFrame();
    CHECK(fixture.surface.resize_count == 1);
}

TEST_CASE("a ViewResize to the same size or to zero does not resize the swap chain")
{
    Fixture fixture;
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 640, .height = 360});
    fixture.host.BeginFrame();
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 0, .height = 0});
    fixture.host.BeginFrame();
    CHECK(fixture.surface.resize_count == 0);
    CHECK(fixture.surface.width == 640);
}

TEST_CASE("a ViewResize while detached is dropped")
{
    Fixture fixture;
    fixture.surface.attached = false;
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 200, .height = 120});
    fixture.host.BeginFrame();
    CHECK(fixture.surface.resize_count == 0);
}

TEST_CASE("QueryView answers the swap chain size with the corr of the query")
{
    Fixture fixture;
    Envelope query = SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::QueryView{});
    query.corr = 7;
    REQUIRE(fixture.host.HandleMessage(query));
    REQUIRE(fixture.sent.size() == 1);
    CHECK(fixture.sent[0].corr == 7);
    CHECK(fixture.sent[0].ok == true);
    const auto result = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::QueryViewResult>(fixture.sent[0]);
    REQUIRE(result.has_value());
    CHECK(result->attached);
    CHECK(result->width == 640);
    CHECK(result->height == 360);
}

TEST_CASE("QueryView applies a ViewResize that arrived before it in the same frame")
{
    Fixture fixture;
    fixture.host.Enqueue(SDEngine::EditorLink::ViewResize{.width = 300, .height = 200});
    Envelope query = SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::QueryView{});
    query.corr = 1;
    REQUIRE(fixture.host.HandleMessage(query));
    const auto result = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::QueryViewResult>(fixture.sent.back());
    CHECK(result->width == 300);
    CHECK(result->height == 200);
    CHECK(fixture.surface.resize_count == 1);
}

TEST_CASE("QueryView on a detached host reports attached false and size 0")
{
    Fixture fixture;
    fixture.surface.attached = false;
    const auto result = fixture.host.AnswerQueryView();
    CHECK_FALSE(result.attached);
    CHECK(result.width == 0);
    CHECK(result.height == 0);
}

TEST_CASE("ViewAttach attaches the surface and answers ViewReady")
{
    Fixture fixture;
    fixture.surface.attached = false;
    const Envelope attach = SDEngine::EditorLink::MakeEnvelope(
        SDEngine::EditorLink::ViewAttach{.parent_hwnd = 0x1234, .width = 800, .height = 600, .dpi = 144});
    REQUIRE(fixture.host.HandleMessage(attach));
    CHECK(fixture.surface.attach_count == 1);
    CHECK(fixture.surface.parent == 0x1234);
    CHECK(fixture.surface.width == 800);
    REQUIRE(fixture.SentTypes() == std::vector<std::string>{"ViewReady"});
    const auto ready = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewReady>(fixture.sent[0]);
    CHECK(ready->width == 800);
    CHECK(ready->height == 600);
}

TEST_CASE("ViewAttach for a new parent detaches the old one first (the editor rebuilt the container)")
{
    Fixture fixture;
    const Envelope attach = SDEngine::EditorLink::MakeEnvelope(
        SDEngine::EditorLink::ViewAttach{.parent_hwnd = 0x2000, .width = 800, .height = 600});
    REQUIRE(fixture.host.HandleMessage(attach));
    CHECK(fixture.surface.detach_count == 1);
    CHECK(fixture.surface.attach_count == 1);
}

TEST_CASE("a ViewAttach that cannot be built answers ViewLost")
{
    Fixture fixture;
    fixture.surface.fail_attach = true;
    const Envelope attach = SDEngine::EditorLink::MakeEnvelope(
        SDEngine::EditorLink::ViewAttach{.parent_hwnd = 0x2000, .width = 800, .height = 600});
    REQUIRE(fixture.host.HandleMessage(attach));
    REQUIRE(fixture.SentTypes() == std::vector<std::string>{"ViewLost"});
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewLost>(fixture.sent[0])->reason == "AttachFailed");
}

TEST_CASE("a ViewAttach with a zero parent or size is ignored")
{
    Fixture fixture;
    REQUIRE(fixture.host.HandleMessage(
        SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::ViewAttach{.width = 800, .height = 600})));
    REQUIRE(fixture.host.HandleMessage(SDEngine::EditorLink::MakeEnvelope(
        SDEngine::EditorLink::ViewAttach{.parent_hwnd = 5, .width = 0, .height = 600})));
    CHECK(fixture.surface.attach_count == 0);
    CHECK(fixture.sent.empty());
}

TEST_CASE("ViewDetach detaches the surface")
{
    Fixture fixture;
    REQUIRE(fixture.host.HandleMessage(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::ViewDetach{})));
    CHECK_FALSE(fixture.surface.attached);
    CHECK(fixture.surface.detach_count == 1);
}

TEST_CASE("ViewHost does not take messages of other kinds")
{
    Fixture fixture;
    CHECK_FALSE(fixture.host.HandleMessage(SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::Bye{})));
}

TEST_CASE("a parent that disappeared detaches the surface and sends ViewLost once")
{
    Fixture fixture;
    fixture.surface.parent_alive = false;
    fixture.host.BeginFrame();
    fixture.host.BeginFrame();
    CHECK_FALSE(fixture.surface.attached);
    CHECK(fixture.SentTypes() == std::vector<std::string>{"ViewLost"});
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewLost>(fixture.sent[0])->reason == "ParentLost");
}

TEST_CASE("ViewFocus is sent before the Shortcut of the same frame's Ctrl+Z (the real path through InputQueue)")
{
    Fixture fixture;
    SDEngine::EditorLink::ViewCameraService camera_service(
        {.test_mode = false}, [&fixture](const Envelope& envelope) { fixture.sent.push_back(envelope); },
        [] { return SDEngine::Bounds{}; });
    fixture.host.SetInputQueue(&camera_service.GetInputQueue());

    // クリックのフォーカスのあとに Ctrl+Z。ウィンドウのスレッドは、フォーカスを ViewHost に、キーを InputQueue に積む。
    fixture.surface.events.on_focus(true);
    fixture.surface.events.on_input({.type = SDEngine::InputEventType::KeyDown, .key = 'Z', .ctrl = true});
    CHECK(fixture.sent.empty());

    // main.cpp のフレームの順: ViewHost::BeginFrame（ViewFocus）、そのあと ViewCameraService::Update（Shortcut）。
    fixture.host.BeginFrame();
    camera_service.Update(0.0f, SDEngine::EditorLink::ViewCameraService::Clock::now());
    REQUIRE(fixture.SentTypes() == std::vector<std::string>{"ViewFocus", "Shortcut"});
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewFocus>(fixture.sent[0])->focused);
    CHECK(SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::Shortcut>(fixture.sent[1])->chord == "Ctrl+Z");
}

TEST_CASE("a drop is sent as DropOnView with the pixel position")
{
    Fixture fixture;
    fixture.surface.events.on_drop("0123456789abcdef0123456789abcdef", 12, 34);
    fixture.host.BeginFrame();
    REQUIRE(fixture.SentTypes() == std::vector<std::string>{"DropOnView"});
    const auto drop = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::DropOnView>(fixture.sent[0]);
    CHECK(drop->guid == "0123456789abcdef0123456789abcdef");
    CHECK(drop->x == 12);
    CHECK(drop->y == 34);
}

TEST_CASE("events that arrive after the surface was detached are dropped")
{
    Fixture fixture;
    fixture.surface.events.on_focus(true);
    fixture.surface.attached = false;
    fixture.host.BeginFrame();
    CHECK(fixture.sent.empty());
}

TEST_CASE("view messages round-trip through the envelope")
{
    const auto attach = SDEngine::EditorLink::ReadMessage<SDEngine::EditorLink::ViewAttach>(
        SDEngine::EditorLink::MakeEnvelope(SDEngine::EditorLink::ViewAttach{
            .parent_hwnd = 0x7FFFFFFFFFFFLL, .width = 1202, .height = 902, .dpi = 144}));
    REQUIRE(attach.has_value());
    CHECK(attach->parent_hwnd == 0x7FFFFFFFFFFFLL);
    CHECK(attach->width == 1202);
    CHECK(attach->dpi == 144);
}

// FR-PLAY-01: フォーカスの変化は、キーと同じ InputQueue にも、届いた順に積む。
TEST_CASE("focus changes are pushed to the input queue in order with the keys")
{
    Fixture fixture;
    SDEngine::InputQueue queue;
    fixture.host.SetInputQueue(&queue);

    fixture.surface.events.on_focus(true);
    fixture.surface.events.on_input({.type = SDEngine::InputEventType::KeyDown, .key = '2'});
    fixture.surface.events.on_focus(false);

    const std::vector<SDEngine::InputEvent> events = queue.Drain();
    REQUIRE(events.size() == 3);
    CHECK(events[0].type == SDEngine::InputEventType::FocusGained);
    CHECK(events[1].type == SDEngine::InputEventType::KeyDown);
    CHECK(events[2].type == SDEngine::InputEventType::FocusLost);
}
