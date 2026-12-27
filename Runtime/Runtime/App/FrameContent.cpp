#include "Runtime/App/FrameContent.h"

namespace SDEngine::App
{
    FrameContent ChooseFrameContent(const FrameContentInput& input)
    {
        // エディタのビューとプレイヤーは、メッシュが 0 件でも描く（空やライトだけのシーンでも、背景と効果を出す）。
        if (input.can_draw_scene && input.has_camera && (input.has_meshes || input.has_editor || input.is_player))
        {
            return FrameContent::Scene;
        }
        // 配ったゲームで、開発用の三角形を見せない。
        return input.is_player ? FrameContent::Black : FrameContent::Triangle;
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

    bool NeedsGameViewState(bool sent, std::string_view name, std::string_view sent_name, Scene::UiScreenSize screen,
                            Scene::UiScreenSize sent_screen)
    {
        return !sent || name != sent_name || screen != sent_screen;
    }
} // namespace SDEngine::App
