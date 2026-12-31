#include "Runtime/App/ScenePreloadRecord.h"

#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/SceneSource.h"

namespace SDEngine::App
{
    std::optional<int32_t> UpdateScenePreload(FrameContext& context, RenderHardwareInterface::Texture& back_buffer)
    {
        SceneRender& render = context.render;
        if (!render.scene_view || !render.scene_view->asset_loader.IsActive())
        {
            return std::nullopt;
        }
        if (!render.scene_view->renderer)
        {
            if (const auto code = CreateSceneRenderer(context, back_buffer))
            {
                return code;
            }
        }
        // 前のフレームまでに送り終えた置き場を、先に返す。
        render.scene_view->textures.Collect();
        render.scene_view->uploader.Collect();
        render.scene_view->asset_loader.Update();
        return std::nullopt;
    }
} // namespace SDEngine::App
