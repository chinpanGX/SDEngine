#include <initializer_list>

#include <doctest/doctest.h>

#include "RenderPipeline/GameViewLayout.h"
#include "Runtime/App/FrameContent.h"
#include "Scene/Scene.h"
#include "Scene/UI/UiInputRect.h"
#include "Scene/UI/UiScreenSize.h"

namespace
{
    using SDEngine::App::ChooseFrameContent;
    using SDEngine::App::ChooseUiInputRect;
    using SDEngine::App::ChooseUiScreenSize;
    using SDEngine::App::FrameContent;
    using SDEngine::App::NeedsGameViewState;
    using SDEngine::RenderPipeline::ComputeGameViewLayout;
    using SDEngine::RenderPipeline::GameViewAspect;
    using SDEngine::RenderPipeline::GameViewResolution;
    using SDEngine::Scene::UiInputRect;
    using SDEngine::Scene::UiScreenSize;
}

TEST_CASE("プレイヤーは、メッシュが無くてもカメラがあればシーンを描く")
{
    for (const bool has_meshes : {false, true})
    {
        CAPTURE(has_meshes);
        CHECK(ChooseFrameContent(
                  {.is_player = true, .can_draw_scene = true, .has_camera = true, .has_meshes = has_meshes}) ==
              FrameContent::Scene);
    }
}

TEST_CASE("プレイヤーは、カメラが無ければ黒にする")
{
    for (const bool has_meshes : {false, true})
    {
        CAPTURE(has_meshes);
        CHECK(ChooseFrameContent({.is_player = true, .can_draw_scene = true, .has_meshes = has_meshes}) ==
              FrameContent::Black);
    }
}

TEST_CASE("プレイヤーでなければ、今までと同じ")
{
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_camera = true, .has_meshes = true}) == FrameContent::Scene);
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_camera = true}) == FrameContent::Triangle);
    CHECK(ChooseFrameContent({.has_editor = true, .can_draw_scene = true, .has_camera = true}) == FrameContent::Scene);
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_meshes = true}) == FrameContent::Triangle);
    // glTF の表示。
    CHECK(ChooseFrameContent({.has_camera = true, .has_meshes = true}) == FrameContent::Triangle);
}

TEST_CASE("frame content: ui without a camera")
{
    // シーンを描けない窓は、UI があっても今までと同じ。
    CHECK(ChooseFrameContent({.is_player = true, .has_camera = true, .has_ui = true}) == FrameContent::Black);
    CHECK(ChooseFrameContent({.has_camera = true, .has_ui = true}) == FrameContent::Triangle);
    CHECK(ChooseFrameContent({.has_ui = true}) == FrameContent::Triangle);

    // カメラがあれば、UI の有無によらずシーンを描く。
    for (const bool has_ui : {false, true})
    {
        CAPTURE(has_ui);
        CHECK(ChooseFrameContent({.can_draw_scene = true, .has_camera = true, .has_meshes = true, .has_ui = has_ui}) ==
              FrameContent::Scene);
        CHECK(ChooseFrameContent({.is_player = true, .can_draw_scene = true, .has_ui = has_ui}) == FrameContent::Black);
    }
    // メッシュの無い単体の窓は、UI があればシーンを描く。
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_camera = true, .has_ui = true}) == FrameContent::Scene);
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_camera = true}) == FrameContent::Triangle);

    // カメラの無い単体の窓は、UI があれば黒の上に UI を描く。
    CHECK(ChooseFrameContent({.can_draw_scene = true, .has_ui = true}) == FrameContent::Black);
    CHECK(ChooseFrameContent({.can_draw_scene = true}) == FrameContent::Triangle);
    // エディタにつないだ窓は Scene View なので、UI を描かない。
    CHECK(ChooseFrameContent({.has_editor = true, .can_draw_scene = true, .has_ui = true}) == FrameContent::Triangle);
}

TEST_CASE("ui screen size: game view that was never opened uses the default")
{
    CHECK(ChooseUiScreenSize({.has_game_surface = true, .back_buffer = {1600, 900}}) == UiScreenSize{1920, 1080});
}

TEST_CASE("ui screen size: open game view uses the render size")
{
    CHECK(ChooseUiScreenSize(
              {.has_game_surface = true,
               .game_view = ComputeGameViewLayout(800, 600, GameViewAspect::R16x9, GameViewResolution::Panel),
               .back_buffer = {1600, 900}}) == UiScreenSize{800, 450});
    CHECK(ChooseUiScreenSize(
              {.has_game_surface = true,
               .game_view = ComputeGameViewLayout(800, 600, GameViewAspect::Free, GameViewResolution::R1280x720),
               .back_buffer = {1600, 900}}) == UiScreenSize{1280, 720});
}

TEST_CASE("ui screen size: closed game view keeps the last size")
{
    const UiScreenSize chosen =
        ChooseUiScreenSize({.has_game_surface = true, .back_buffer = {1600, 900}, .last = {800, 450}});
    CHECK(chosen == UiScreenSize{800, 450});

    // 全体送りで替わった新しい Scene にも、同じ大きさが入る。
    SDEngine::Scene::Scene scene;
    CHECK(scene.GetUiScreenSize() == UiScreenSize{1920, 1080});
    scene.SetUiScreenSize(chosen);
    CHECK(scene.GetUiScreenSize() == UiScreenSize{800, 450});
}

TEST_CASE("ui screen size: zero size keeps the last size")
{
    CHECK(
        ChooseUiScreenSize({.has_game_surface = true,
                            .game_view = ComputeGameViewLayout(0, 600, GameViewAspect::Free, GameViewResolution::Panel),
                            .back_buffer = {1600, 900},
                            .last = {800, 450}}) == UiScreenSize{800, 450});
    CHECK(ChooseUiScreenSize({.back_buffer = {0, 900}, .last = {800, 450}}) == UiScreenSize{800, 450});
}

TEST_CASE("ui input rect: follows the game view layout")
{
    CHECK(ChooseUiInputRect(ComputeGameViewLayout(800, 600, GameViewAspect::R16x9, GameViewResolution::Panel)) ==
          UiInputRect{0.0f, 75.0f, 800.0f, 450.0f});
    CHECK(ChooseUiInputRect(std::nullopt) == UiInputRect{});
}

TEST_CASE("ui screen size: player uses the back buffer")
{
    CHECK(ChooseUiScreenSize({.back_buffer = {1600, 900}}) == UiScreenSize{1600, 900});
}

TEST_CASE("game view state: is sent when the name or the size changes")
{
    const UiScreenSize sent{1280, 720};
    CHECK_FALSE(NeedsGameViewState(true, "Main Camera", "Main Camera", {1280, 720}, sent));
    CHECK(NeedsGameViewState(true, "Main Camera", "Main Camera", {1280, 800}, sent));
    CHECK(NeedsGameViewState(true, "Main Camera", "Main Camera", {1000, 720}, sent));
    CHECK(NeedsGameViewState(true, "", "Main Camera", {1280, 720}, sent));
    CHECK(NeedsGameViewState(false, "Main Camera", "Main Camera", {1280, 720}, sent));
}

TEST_CASE("ui world mode: needs the main camera")
{
    using SDEngine::App::ShouldDrawWorldUi;
    using SDEngine::RenderPipeline::RenderCamera;
    RenderCamera main_camera;
    main_camera.is_main = true;
    RenderCamera fallback_camera;
    fallback_camera.is_main = false;

    CHECK_FALSE(ShouldDrawWorldUi(std::nullopt, false));
    // Main Camera が無いときに、代わりに描く最初のカメラ。
    CHECK_FALSE(ShouldDrawWorldUi(fallback_camera, false));
    CHECK(ShouldDrawWorldUi(main_camera, false));
    CHECK_FALSE(ShouldDrawWorldUi(main_camera, true));
}

TEST_CASE("scene ui: shown only in shaded without a debug view")
{
    using SDEngine::App::IsSceneUiShown;
    using SDEngine::RenderPipeline::DebugViewMode;
    using SDEngine::RenderPipeline::DrawMode;

    CHECK(IsSceneUiShown(DrawMode::Shaded, DebugViewMode::None));
    CHECK_FALSE(IsSceneUiShown(DrawMode::Wireframe, DebugViewMode::None));
    CHECK_FALSE(IsSceneUiShown(DrawMode::ShadedWireframe, DebugViewMode::None));
    CHECK_FALSE(IsSceneUiShown(DrawMode::Shaded, DebugViewMode::Albedo));
}
