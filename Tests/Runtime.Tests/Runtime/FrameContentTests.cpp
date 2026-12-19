#include <initializer_list>

#include <doctest/doctest.h>

#include "Runtime/App/FrameContent.h"

namespace
{
    using SDEngine::App::ChooseFrameContent;
    using SDEngine::App::FrameContent;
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
