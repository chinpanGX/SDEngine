#include "Runtime/UiExtractSystem.h"

#include <algorithm>
#include <cstdint>

#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine
{
    void UiExtractSystem::Update(Scene::SystemContext& context)
    {
        Scene::Scene& scene = context.scene;
        RenderPipeline::UiDrawList& out = GetRenderExtractContext().ui;
        out.Clear();
        this->order.clear();
        const float screen_height = static_cast<float>(scene.GetUiScreenSize().height);
        scene.ForEach<Scene::Image>([&](Scene::Entity entity) {
            const Scene::Image& image = entity.Read<Scene::Image>();
            // 配置の結果が無い要素は、Canvas の下に無いので描かない。
            if (!image.enabled || !entity.Has<Scene::UiLayoutResult>())
            {
                return;
            }
            const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
            if (!layout.visible)
            {
                return;
            }
            const float scale = layout.scale_factor;
            const DirectX::XMFLOAT4X4& world = layout.world;
            this->order.push_back(layout.draw_order);
            // 値の対応は、RenderPipeline の列挙の定義にある（Scene の列挙と同じ値）。Z は捨てる（平行投影）。
            out.images.push_back(RenderPipeline::UiImageItem{
                .rect_min = {layout.rect.min.x, layout.rect.min.y},
                .rect_size = {layout.rect.size.x, layout.rect.size.y},
                .to_pixel = {.x_axis = {scale * world._11, -scale * world._12},
                             .y_axis = {scale * world._21, -scale * world._22},
                             .origin = {scale * world._41, screen_height - scale * world._42}},
                .color = {image.color.r, image.color.g, image.color.b, image.color.a},
                .texture = image.sprite,
                .type = static_cast<RenderPipeline::UiImageType>(image.type),
                .preserve_aspect = image.preserve_aspect,
                .border = {image.border_left, image.border_bottom, image.border_right, image.border_top},
                .fill_method = static_cast<RenderPipeline::UiFillMethod>(image.fill_method),
                .fill_origin = static_cast<RenderPipeline::UiFillOrigin>(image.fill_origin),
                .fill_amount = image.fill_amount,
                .fill_clockwise = image.fill_clockwise,
            });
        });
        // draw_order はシーンで 1 つずつの番号なので、要素の数は少ない前提で、挿入ソートで奥から手前に並べる
        // （std::sort で 2 本の配列を一緒に並べるには、添え字の配列が要るため）。
        for (size_t i = 1; i < this->order.size(); ++i)
        {
            for (size_t j = i; j > 0 && this->order[j - 1] > this->order[j]; --j)
            {
                std::swap(this->order[j - 1], this->order[j]);
                std::swap(out.images[j - 1], out.images[j]);
            }
        }
    }

    SDENGINE_SYSTEM(UiExtractSystem, FrameTiming::Presentation, .after = {"UiLayoutSystem"},
                    .run_mode = Scene::SystemRunMode::Always)
}
