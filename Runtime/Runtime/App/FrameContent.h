#pragma once

#include <cstdint>
#include <optional>

#include "RenderPipeline/GameViewLayout.h"
#include "Scene/UI/UiScreenSize.h"

namespace SDEngine::App
{
    // 単体の窓に描くもの。
    enum class FrameContent
    {
        Scene,
        // 背景の色でクリアするだけ。
        Black,
        Triangle
    };

    struct FrameContentInput
    {
        bool is_player = false;
        bool has_editor = false;
        // glTF の表示でなく、scene_view がある。
        bool can_draw_scene = false;
        bool has_camera = false;
        bool has_meshes = false;
        // 描く Image が 1 つ以上ある。
        bool has_ui = false;
    };

    // GPU を使わずに決める（単体テストで確かめるため、記録の処理から分けてある）。
    [[nodiscard]] FrameContent ChooseFrameContent(const FrameContentInput& input);

    struct UiScreenSizeInput
    {
        // エディタの Game View の入れ物がある。
        bool has_game_surface = false;
        // Game View が開いていなければ空。
        std::optional<RenderPipeline::GameViewLayout> game_view;
        // 窓のバックバッファの大きさ。
        Scene::UiScreenSize back_buffer;
        // 最後に選んだ大きさ。
        Scene::UiScreenSize last;
    };

    // UI を置く画面の大きさ。エディタでは Game View の描く大きさ、ほかは窓のバックバッファの大きさ。
    // Game View が閉じているときと、大きさが 0 のときは、最後の大きさを保つ（UI が潰れないため）。
    [[nodiscard]] Scene::UiScreenSize ChooseUiScreenSize(const UiScreenSizeInput& input);
} // namespace SDEngine::App
