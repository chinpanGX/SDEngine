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
} // namespace SDEngine::App
