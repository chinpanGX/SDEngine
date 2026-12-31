#include "Runtime/App/ScenePreloadRecord.h"

#include "Runtime/App/FrameLoop.h"
#include "Runtime/App/SceneSource.h"
#include "Runtime/RenderExtractSystem.h"

namespace SDEngine::App
{
    std::optional<int32_t> UpdateScenePreload(FrameContext& context, RenderHardwareInterface::Texture& back_buffer)
    {
        SceneRender& render = context.render;
        if (!render.scene_view)
        {
            return std::nullopt;
        }
        // 使わない物は、どの描画よりも前に捨てる。裏の読み込みが動いていないフレームでも呼ぶ。
        SceneView& view = *render.scene_view;
        (void)view.unused_assets.Update(
            context.scene.scene_manager, context.scene.scene_holder.Get(), GetRenderExtractContext(),
            {.models = view.library,
             .uploader = view.uploader,
             .materials = view.materials.get(),
             .particle_materials = view.particle_materials.get(),
             .default_profile =
                 context.scene.default_volume_profile ? &*context.scene.default_volume_profile : nullptr});
        if (!view.asset_loader.IsActive())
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
