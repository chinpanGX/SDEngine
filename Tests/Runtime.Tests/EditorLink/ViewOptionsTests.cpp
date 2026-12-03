#include <doctest/doctest.h>

#include "Core/FrameStats.h"
#include "EditorLink/ViewCameraService.h"
#include "EditorLink/ViewOptions.h"

// SetViewOptions の Gizmos（グリッド、アイコン、Volume）の値。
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

// viewId が Game View の SetViewOptions は、Stats、Aspect、Res を Game View の設定に入れる。Scene View
// の設定は変えない。
TEST_CASE("ViewCameraService keeps the Game View options of SetViewOptions apart from the Scene View")
{
    using SDEngine::RenderPipeline::GameViewAspect;
    using SDEngine::RenderPipeline::GameViewResolution;
    ViewCameraService service({.test_mode = true}, {}, {});
    CHECK_FALSE(service.GetGameViewOptions().show_stats);
    CHECK(service.GetGameViewOptions().aspect == GameViewAspect::Free);
    CHECK(service.GetGameViewOptions().resolution == GameViewResolution::Panel);

    SetViewOptions scene_message = Make(true, true, true);
    scene_message.camera_speed = 7.0f;
    REQUIRE(service.HandleMessage(MakeEnvelope(scene_message)));

    SetViewOptions game_message = Make(false, false, false);
    game_message.view_id = SDEngine::EditorLink::GAME_VIEW_ID;
    game_message.show_stats = true;
    game_message.aspect = "16:10";
    game_message.resolution = {.width = 1280, .height = 720};
    REQUIRE(service.HandleMessage(MakeEnvelope(game_message)));

    CHECK(service.GetGameViewOptions().show_stats);
    CHECK(service.GetGameViewOptions().aspect == GameViewAspect::R16x10);
    CHECK(service.GetGameViewOptions().resolution == GameViewResolution::R1280x720);
    CHECK(service.GetViewOptions().show_grid);
    CHECK(service.GetCamera().GetSpeed() == doctest::Approx(7.0f));

    // 選択肢に無い値は、既定（Free Aspect、Panel）に戻す。
    game_message.aspect = "21:9";
    game_message.resolution = {.width = 123, .height = 456};
    REQUIRE(service.HandleMessage(MakeEnvelope(game_message)));
    CHECK(service.GetGameViewOptions().aspect == GameViewAspect::Free);
    CHECK(service.GetGameViewOptions().resolution == GameViewResolution::Panel);
}

// SetViewOptions の renderMode（描画モードとデバッグ表示）。
TEST_CASE("SetViewOptions puts the render mode into the settings of that view")
{
    using SDEngine::RenderPipeline::DebugViewMode;
    using SDEngine::RenderPipeline::DebugViewSettings;
    using SDEngine::RenderPipeline::DrawMode;

    ViewOptions options;
    DebugViewSettings settings;
    SetViewOptions message = Make(true, true, true);
    message.view_id = 3;
    message.render_mode = {.draw_mode = DrawMode::ShadedWireframe, .debug_view_mode = DebugViewMode::Normal};
    options.Apply(message, settings);
    CHECK(settings.GetDrawMode(3) == DrawMode::ShadedWireframe);
    CHECK(settings.GetDebugViewMode(3) == DebugViewMode::Normal);
    CHECK(settings.GetDrawMode(1) == DrawMode::Shaded);

    // 本文の値で丸ごと置き換える。
    message.render_mode = {};
    options.Apply(message, settings);
    CHECK(settings.GetDrawMode(3) == DrawMode::Shaded);
    CHECK(settings.GetDebugViewMode(3) == DebugViewMode::None);
}

TEST_CASE("The render mode survives the message round trip")
{
    SetViewOptions message = Make(true, true, true);
    message.render_mode = {.draw_mode = SDEngine::RenderPipeline::DrawMode::Wireframe,
                           .debug_view_mode = SDEngine::RenderPipeline::DebugViewMode::Albedo};
    const auto read = SDEngine::EditorLink::ReadMessage<SetViewOptions>(MakeEnvelope(message));
    REQUIRE(read);
    CHECK(read->render_mode.draw_mode == SDEngine::RenderPipeline::DrawMode::Wireframe);
    CHECK(read->render_mode.debug_view_mode == SDEngine::RenderPipeline::DebugViewMode::Albedo);
}

TEST_CASE("Stats of the Scene View is off by default and follows SetViewOptions")
{
    ViewOptions options;
    CHECK_FALSE(options.show_stats);
    SetViewOptions message;
    message.show_stats = true;
    options.Apply(message);
    CHECK(options.show_stats);
}

TEST_CASE("The Scene View passes Stats to the Editor Overlay only when show_stats is true")
{
    SDEngine::FrameStats stats;
    ViewOptions options;
    CHECK(SDEngine::EditorLink::MakeSceneOverlayOptions(options, stats, nullptr).stats == nullptr);
    options.show_stats = true;
    CHECK(SDEngine::EditorLink::MakeSceneOverlayOptions(options, stats, nullptr).stats == &stats);
}
