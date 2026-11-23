#include <doctest/doctest.h>

#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewOptions.h"

// FR-SV-06: SetViewOptions の Gizmos（グリッド、アイコン、Volume）の値。
namespace
{
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::SetViewOptions;
    using SDEngine::EditorLink::ViewCameraService;
    using SDEngine::EditorLink::ViewOptions;

    SetViewOptions Make(bool grid, bool icons, bool volume)
    {
        SetViewOptions message;
        message.gizmos = {.grid = grid, .icons = icons, .volume = volume};
        return message;
    }
}

TEST_CASE("SetViewOptions updates the grid, icon and volume flags of the view")
{
    ViewOptions options;
    CHECK(options.show_grid);
    CHECK(options.show_icons);
    CHECK(options.show_volume);
    options.Apply(Make(false, true, false));
    CHECK_FALSE(options.show_grid);
    CHECK(options.show_icons);
    CHECK_FALSE(options.show_volume);
}

TEST_CASE("The gizmo values survive the message round trip")
{
    const Envelope envelope = MakeEnvelope(Make(false, true, false));
    const auto message = SDEngine::EditorLink::ReadMessage<SetViewOptions>(envelope);
    REQUIRE(message);
    CHECK_FALSE(message->gizmos.grid);
    CHECK(message->gizmos.icons);
    CHECK_FALSE(message->gizmos.volume);
}

TEST_CASE("ViewCameraService applies the Gizmos of SetViewOptions and keeps the camera speed")
{
    ViewCameraService service({.test_mode = true}, {}, {});
    CHECK(service.GetViewOptions().show_grid);

    SetViewOptions message = Make(false, false, true);
    message.camera_speed = 7.0f;
    REQUIRE(service.HandleMessage(MakeEnvelope(message)));

    CHECK_FALSE(service.GetViewOptions().show_grid);
    CHECK_FALSE(service.GetViewOptions().show_icons);
    CHECK(service.GetViewOptions().show_volume);
    CHECK(service.GetCamera().GetSpeed() == doctest::Approx(7.0f));
}
