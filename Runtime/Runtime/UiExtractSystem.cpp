#include "Runtime/UiExtractSystem.h"

#include <algorithm>
#include <cstdint>
#include <ranges>
#include <utility>

#include "Asset/Font/FontLibrary.h"
#include "RenderPipeline/UI/UiClipping.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine
{
    namespace
    {
        // 値の対応は、RenderPipeline の UiPixelTransform にある。Z は捨てる（平行投影）。
        RenderPipeline::UiPixelTransform MakePixelTransform(const Scene::UiLayoutResult& layout, float screen_height)
        {
            const float scale = layout.scale_factor;
            const DirectX::XMFLOAT4X4& world = layout.world;
            return {.x_axis = {scale * world._11, -scale * world._12},
                    .y_axis = {scale * world._21, -scale * world._22},
                    .origin = {scale * world._41, screen_height - scale * world._42}};
        }

        // 切り取る四角を px にする。四角は根の Canvas の面の座標で、要素の行列はもう掛かっているので、
        // to_pixel は掛けない。Y の向きが変わるので、上の辺が min.y になる。
        RenderPipeline::UiClip MakeClip(const Scene::UiLayoutResult& layout, float screen_height)
        {
            if (!layout.has_clip)
            {
                return {};
            }
            const float scale = layout.scale_factor;
            const Scene::UiRect& clip = layout.clip;
            return {.enabled = true,
                    .min = {scale * clip.min.x, screen_height - scale * (clip.min.y + clip.size.y)},
                    .max = {scale * (clip.min.x + clip.size.x), screen_height - scale * clip.min.y}};
        }
    }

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
            const Scene::UiGraphicTint tint =
                entity.Has<Scene::UiGraphicTint>() ? entity.Read<Scene::UiGraphicTint>() : Scene::UiGraphicTint{};
            if (tint.is_hidden)
            {
                return;
            }
            const Float2 rect_min{layout.rect.min.x, layout.rect.min.y};
            const Float2 rect_size{layout.rect.size.x, layout.rect.size.y};
            const RenderPipeline::UiPixelTransform to_pixel = MakePixelTransform(layout, screen_height);
            const RenderPipeline::UiClip clip = MakeClip(layout, screen_height);
            // 全部が切り取られる Image は入れない。入れると、カメラの無い画面で「UI がある」と判定される。
            if (clip.enabled && !RenderPipeline::OverlapsUiClip(
                                    to_pixel, rect_min, {rect_min.x + rect_size.x, rect_min.y + rect_size.y}, clip))
            {
                return;
            }
            this->order.push_back(layout.draw_order);
            // 値の対応は、RenderPipeline の列挙の定義にある（Scene の列挙と同じ値）。
            out.images.push_back(RenderPipeline::UiImageItem{
                .rect_min = rect_min,
                .rect_size = rect_size,
                .to_pixel = to_pixel,
                .color = {image.color.r * tint.color.r, image.color.g * tint.color.g, image.color.b * tint.color.b,
                          image.color.a * tint.color.a},
                .texture = image.sprite,
                .type = static_cast<RenderPipeline::UiImageType>(image.type),
                .preserve_aspect = image.preserve_aspect,
                .border = {image.border_left, image.border_bottom, image.border_right, image.border_top},
                .fill_method = static_cast<RenderPipeline::UiFillMethod>(image.fill_method),
                .fill_origin = static_cast<RenderPipeline::UiFillOrigin>(image.fill_origin),
                .fill_amount = image.fill_amount,
                .fill_clockwise = image.fill_clockwise,
                .clip = clip,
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

        this->keys.clear();
        for (const auto& [index, draw_order] : std::views::enumerate(this->order))
        {
            this->keys.push_back(
                {.draw_order = draw_order, .item = {RenderPipeline::UiDrawKind::Image, static_cast<uint32_t>(index)}});
        }
        GetRenderExtractContext().text_cache.BeginFrame();
        if (Asset::FontLibrary* fonts = GetRenderExtractContext().fonts; fonts != nullptr)
        {
            scene.ForEach<Scene::Text>([&](Scene::Entity entity) {
                const Scene::Text& text = entity.Read<Scene::Text>();
                if (!text.enabled || !entity.Has<Scene::UiLayoutResult>())
                {
                    return;
                }
                const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
                if (!layout.visible)
                {
                    return;
                }
                const Scene::UiGraphicTint tint =
                    entity.Has<Scene::UiGraphicTint>() ? entity.Read<Scene::UiGraphicTint>() : Scene::UiGraphicTint{};
                if (tint.is_hidden)
                {
                    return;
                }
                // 並びは UI の単位で求める。倍率を掛けた大きさを渡すと、画面の大きさが変わるたびに並べ直す。
                auto glyphs = GetRenderExtractContext().text_cache.Find(
                    entity.GetGuid(), text, {layout.rect.size.x, layout.rect.size.y}, *fonts);
                // 字の無い Text を入れると、カメラの無い画面で「UI がある」と判定される。
                if (!glyphs || glyphs->glyphs.empty())
                {
                    return;
                }
                const Float2 rect_min{layout.rect.min.x, layout.rect.min.y};
                const RenderPipeline::UiPixelTransform to_pixel = MakePixelTransform(layout, screen_height);
                const RenderPipeline::UiClip clip = MakeClip(layout, screen_height);
                // 字の形で決める。Text の四角では決めない（Overflow の字が、四角の外から枠の中に見えるため）。
                // 控えを引いたあとで抜ける。先に抜けると控えが消え、枠の中へ戻ったときに並べ直す。
                const bool is_clipped_out =
                    clip.enabled && std::ranges::none_of(glyphs->glyphs, [&](const Asset::PositionedGlyph& glyph) {
                        return RenderPipeline::OverlapsUiClip(
                            to_pixel, {rect_min.x + glyph.ink_min.x, rect_min.y + glyph.ink_min.y},
                            {rect_min.x + glyph.ink_max.x, rect_min.y + glyph.ink_max.y}, clip);
                    });
                if (is_clipped_out)
                {
                    return;
                }
                this->keys.push_back(
                    {.draw_order = layout.draw_order,
                     .item = {RenderPipeline::UiDrawKind::Text, static_cast<uint32_t>(out.texts.size())}});
                out.texts.push_back(RenderPipeline::UiTextItem{
                    .rect_min = rect_min,
                    .to_pixel = to_pixel,
                    .color = {text.color.r * tint.color.r, text.color.g * tint.color.g, text.color.b * tint.color.b,
                              text.color.a * tint.color.a},
                    .layout = std::move(glyphs),
                    .clip = clip,
                });
            });
        }
        GetRenderExtractContext().text_cache.EndFrame();
        // 同じエンティティ（同じ draw_order）では、Image を奥にする。文字が手前になる。
        std::ranges::sort(this->keys, [](const DrawKey& left, const DrawKey& right) {
            return left.draw_order != right.draw_order ? left.draw_order < right.draw_order
                                                       : left.item.kind < right.item.kind;
        });
        for (const DrawKey& key : this->keys)
        {
            out.order.push_back(key.item);
        }
    }

    uint32_t UiExtractSystem::GetTextLayoutCount() const noexcept
    {
        return GetRenderExtractContext().text_cache.GetLayoutCount();
    }

    SDENGINE_SYSTEM(UiExtractSystem, FrameTiming::Presentation, .after = {"UiLayoutSystem"},
                    .run_mode = Scene::SystemRunMode::Always)
}
