#include "Runtime/App/FrameContent.h"

namespace SDEngine::App
{
    FrameContent ChooseFrameContent(const FrameContentInput& input)
    {
        // エディタのビューとプレイヤーは、メッシュが 0 件でも描く（空やライトだけのシーンでも、背景と効果を出す）。
        // UI があるときも、UI を重ねるために描く。
        if (input.can_draw_scene && input.has_camera &&
            (input.has_meshes || input.has_editor || input.is_player || input.has_ui))
        {
            return FrameContent::Scene;
        }
        // 配ったゲームで、開発用の三角形を見せない。
        if (input.is_player)
        {
            return FrameContent::Black;
        }
        // カメラが無くても、UI は黒の上に描く。エディタにつないだ窓は Scene View なので、UI を描かない。
        return input.can_draw_scene && input.has_ui && !input.has_editor ? FrameContent::Black : FrameContent::Triangle;
    }

    Scene::UiScreenSize ChooseUiScreenSize(const UiScreenSizeInput& input)
    {
        Scene::UiScreenSize chosen = input.back_buffer;
        if (input.has_game_surface)
        {
            // Game View が閉じているあいだの窓の大きさは、UI を出す画面ではないので使わない。
            chosen = input.game_view
                         ? Scene::UiScreenSize{input.game_view->render_width, input.game_view->render_height}
                         : input.last;
        }
        return chosen.width == 0 || chosen.height == 0 ? input.last : chosen;
    }

    Scene::UiInputRect ChooseUiInputRect(const std::optional<RenderPipeline::GameViewLayout>& game_view)
    {
        if (!game_view)
        {
            return {};
        }
        return {static_cast<float>(game_view->viewport_x), static_cast<float>(game_view->viewport_y),
                static_cast<float>(game_view->viewport_width), static_cast<float>(game_view->viewport_height)};
    }

    bool ShouldDrawWorldUi(const std::optional<RenderPipeline::RenderCamera>& camera, bool is_scene_view)
    {
        return camera.has_value() && camera->is_main && !is_scene_view;
    }

    bool IsSceneUiShown(RenderPipeline::DrawMode draw_mode, RenderPipeline::DebugViewMode debug_view_mode)
    {
        return draw_mode == RenderPipeline::DrawMode::Shaded && debug_view_mode == RenderPipeline::DebugViewMode::None;
    }

    bool NeedsGameViewState(bool sent, std::string_view name, std::string_view sent_name, Scene::UiScreenSize screen,
                            Scene::UiScreenSize sent_screen)
    {
        return !sent || name != sent_name || screen != sent_screen;
    }
} // namespace SDEngine::App
