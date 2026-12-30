#include "Runtime/UiExtractSystem.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <ranges>
#include <utility>

#include "Asset/Font/FontLibrary.h"
#include "RenderPipeline/UI/UiClipping.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiInputFieldDraw.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiWorldCanvas.h"

namespace SDEngine
{
    namespace
    {
        // 値の対応は、RenderPipeline の UiPixelTransform にある。画面の UI では、Z を捨てる（平行投影）。
        // World Space では、Z を奥行きとして残す（傾けた要素を、3D 空間の正しい位置に出すため）。
        RenderPipeline::UiPixelTransform MakePixelTransform(const Scene::UiLayoutResult& layout, float screen_height,
                                                            bool is_world)
        {
            const float scale = layout.scale_factor;
            const DirectX::XMFLOAT4X4& world = layout.world;
            RenderPipeline::UiPixelTransform transform{
                .x_axis = {scale * world._11, -scale * world._12},
                .y_axis = {scale * world._21, -scale * world._22},
                .origin = {scale * world._41, screen_height - scale * world._42}};
            if (is_world)
            {
                transform.to_depth = {scale * world._13, scale * world._23, scale * world._43};
            }
            return transform;
        }

        [[nodiscard]] bool IsFinite(const Scene::UiWorldCanvas& canvas) noexcept
        {
            const float* values = &canvas.canvas_to_world._11;
            for (uint32_t index = 0; index < 16; ++index)
            {
                if (!std::isfinite(values[index]))
                {
                    return false;
                }
            }
            return std::isfinite(canvas.size.y) && std::isfinite(canvas.center.x) && std::isfinite(canvas.center.y) &&
                   std::isfinite(canvas.center.z);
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

        // 同じ draw_order の中の順。
        constexpr uint32_t SUB_ORDER_IMAGE = 0;
        constexpr uint32_t SUB_ORDER_SELECTION = 1;
        constexpr uint32_t SUB_ORDER_GLYPHS = 2;
        constexpr uint32_t SUB_ORDER_UNDERLINE = 3;
        constexpr uint32_t SUB_ORDER_CARET = 4;
        // リニア。Unity の既定の選択の色（168, 206, 255, 192）。
        constexpr Float4 SELECTION_COLOR{0.391573f, 0.617207f, 1.0f, 0.752941f};

        // Input Field の枠を px の切り取りにする。全部が切り取られるなら空。
        // 枠の左下と右上の 2 つの角だけを移す（Rect Mask 2D と同じ形）。回転した枠では、見える範囲が枠より狭くなる。
        std::optional<RenderPipeline::UiClip> MakeFieldClip(const Scene::UiLayoutResult& layout,
                                                            const Scene::UiRect& frame, float screen_height)
        {
            Vector2 min = Scene::LocalToCanvas(layout, frame.min);
            Vector2 max = Scene::LocalToCanvas(layout, {frame.min.x + frame.size.x, frame.min.y + frame.size.y});
            if (layout.has_clip)
            {
                min = {std::max(min.x, layout.clip.min.x), std::max(min.y, layout.clip.min.y)};
                max = {std::min(max.x, layout.clip.min.x + layout.clip.size.x),
                       std::min(max.y, layout.clip.min.y + layout.clip.size.y)};
            }
            if (!(max.x > min.x) || !(max.y > min.y))
            {
                return std::nullopt;
            }
            const float scale = layout.scale_factor;
            return RenderPipeline::UiClip{.enabled = true,
                                          .min = {scale * min.x, screen_height - scale * max.y},
                                          .max = {scale * max.x, screen_height - scale * min.y}};
        }
    }

    void UiExtractSystem::CollectWorldRoots(Scene::Scene& scene)
    {
        this->world_roots.clear();
        scene.ForEach<Scene::UiWorldCanvas>([this](Scene::Entity entity) {
            const Scene::UiWorldCanvas& canvas = entity.Read<Scene::UiWorldCanvas>();
            WorldRoot root{.guid = entity.GetGuid(), .is_drawable = IsFinite(canvas), .height = canvas.size.y};
            // px は左上が原点で Y が下向き。Canvas の点は左下が原点で Y が上向き。
            Matrix4x4 flip;
            flip.m[1][1] = -1.0f;
            flip.m[3][1] = canvas.size.y;
            Matrix4x4 canvas_to_world;
            static_assert(sizeof(canvas_to_world) == sizeof(canvas.canvas_to_world));
            std::memcpy(&canvas_to_world, &canvas.canvas_to_world, sizeof(canvas_to_world));
            root.item.pixel_to_world = Multiply(flip, canvas_to_world);
            root.item.center = {canvas.center.x, canvas.center.y, canvas.center.z};
            root.item.sorting_order = entity.Has<Scene::Canvas>() ? entity.Read<Scene::Canvas>().sorting_order : 0;
            this->world_roots.push_back(root);
        });
    }

    std::optional<UiExtractSystem::Target> UiExtractSystem::FindTarget(const Scene::UiLayoutResult& layout,
                                                                       float screen_height)
    {
        RenderPipeline::UiDrawList& out = GetRenderExtractContext().ui;
        // World Space の Canvas は少ない前提で、端から探す。
        for (uint32_t index = 0; index < this->world_roots.size(); ++index)
        {
            const WorldRoot& root = this->world_roots[index];
            if (root.guid != layout.canvas)
            {
                continue;
            }
            if (!root.is_drawable)
            {
                return std::nullopt;
            }
            return Target{&out.world_images, &out.world_texts, &this->world_keys, root.height, index, true};
        }
        return Target{&out.images, &out.texts, &this->keys, screen_height, 0, false};
    }

    void UiExtractSystem::CollectPickItems(Scene::Scene& scene)
    {
        RenderPipeline::UiDrawList& out = GetRenderExtractContext().ui;
        this->pick_keys.clear();
        // 選ぶのは、四角の全体。画像の透明な所と、字の無い Text も当たる（板の UI の選び方と同じ）。
        scene.ForEach<Scene::UiLayoutResult>([&](Scene::Entity entity) {
            const Scene::UiLayoutResult& layout = entity.Read<Scene::UiLayoutResult>();
            const Scene::UiRect& rect = layout.rect;
            if (!layout.visible || !(rect.size.x > 0.0f) || !(rect.size.y > 0.0f) || !Scene::IsUiGraphicShown(entity))
            {
                return;
            }
            const std::optional<Target> target = this->FindTarget(layout, 0.0f);
            if (!target || !target->is_world)
            {
                return;
            }
            const RenderPipeline::UiPixelTransform to_pixel = MakePixelTransform(layout, target->height, true);
            const auto corner = [&](float x, float y) {
                return Float3{to_pixel.origin.x + x * to_pixel.x_axis.x + y * to_pixel.y_axis.x,
                              to_pixel.origin.y + x * to_pixel.x_axis.y + y * to_pixel.y_axis.y,
                              x * to_pixel.to_depth.x + y * to_pixel.to_depth.y + to_pixel.to_depth.z};
            };
            const float right = rect.min.x + rect.size.x;
            const float top = rect.min.y + rect.size.y;
            this->pick_keys.push_back({.draw_order = layout.draw_order,
                                       .canvas = target->canvas,
                                       .item = {.corners = {corner(rect.min.x, rect.min.y), corner(rect.min.x, top),
                                                            corner(right, top), corner(right, rect.min.y)},
                                                .clip = MakeClip(layout, target->height),
                                                .entity_id = entity.GetPickId()}});
        });
        // draw_order は Canvas ごとに続きの番号なので、並べると Canvas ごとにまとまる（world_canvases と同じ作り方）。
        std::ranges::sort(this->pick_keys, {}, &PickKey::draw_order);
        uint32_t current_canvas = 0;
        for (const PickKey& key : this->pick_keys)
        {
            if (out.world_pick_canvases.empty() || key.canvas != current_canvas)
            {
                RenderPipeline::UiWorldCanvasItem item = this->world_roots[key.canvas].item;
                item.first = static_cast<uint32_t>(out.world_pick_items.size());
                out.world_pick_canvases.push_back(item);
                current_canvas = key.canvas;
            }
            out.world_pick_items.push_back(key.item);
            ++out.world_pick_canvases.back().count;
        }
    }

    void UiExtractSystem::AddInputField(const Scene::UiInputFieldDraw& draw, const Scene::UiLayoutResult& layout,
                                        Float4 color, const Target& target)
    {
        const std::optional<RenderPipeline::UiClip> clip = MakeFieldClip(layout, draw.clip, target.height);
        if (!clip)
        {
            return;
        }
        const RenderPipeline::UiPixelTransform to_pixel = MakePixelTransform(layout, target.height, target.is_world);
        // 選択、下線、カーソルは、Image の並べ替えと鍵を作ったあとに足す。draw_order の配列には入れない。
        // 四角は、ずらす量を足したあとの値で届く。
        const auto add_rect = [&](const Scene::UiRect& rect, Float4 rect_color, uint32_t sub_order) {
            const Float2 rect_min{rect.min.x, rect.min.y};
            const Float2 rect_size{rect.size.x, rect.size.y};
            if (!RenderPipeline::OverlapsUiClip(to_pixel, rect_min,
                                                {rect_min.x + rect_size.x, rect_min.y + rect_size.y}, *clip))
            {
                return;
            }
            target.keys->push_back(
                {.draw_order = layout.draw_order,
                 .sub_order = sub_order,
                 .item = {RenderPipeline::UiDrawKind::Image, static_cast<uint32_t>(target.images->size())},
                 .canvas = target.canvas});
            target.images->push_back(RenderPipeline::UiImageItem{.rect_min = rect_min,
                                                                 .rect_size = rect_size,
                                                                 .to_pixel = to_pixel,
                                                                 .color = rect_color,
                                                                 .clip = *clip});
        };
        for (const Scene::UiRect& selection : draw.selections)
        {
            add_rect(selection, SELECTION_COLOR, SUB_ORDER_SELECTION);
        }
        const Float2 text_min{layout.rect.min.x + draw.offset.x, layout.rect.min.y + draw.offset.y};
        const bool has_visible_glyph =
            draw.layout && std::ranges::any_of(draw.layout->glyphs, [&](const Asset::PositionedGlyph& glyph) {
                return RenderPipeline::OverlapsUiClip(
                    to_pixel, {text_min.x + glyph.ink_min.x, text_min.y + glyph.ink_min.y},
                    {text_min.x + glyph.ink_max.x, text_min.y + glyph.ink_max.y}, *clip);
            });
        if (has_visible_glyph)
        {
            target.keys->push_back(
                {.draw_order = layout.draw_order,
                 .sub_order = SUB_ORDER_GLYPHS,
                 .item = {RenderPipeline::UiDrawKind::Text, static_cast<uint32_t>(target.texts->size())},
                 .canvas = target.canvas});
            target.texts->push_back(RenderPipeline::UiTextItem{
                .rect_min = text_min, .to_pixel = to_pixel, .color = color, .layout = draw.layout, .clip = *clip});
        }
        for (const Scene::UiRect& underline : draw.underlines)
        {
            add_rect(underline, color, SUB_ORDER_UNDERLINE);
        }
        if (draw.caret)
        {
            add_rect(*draw.caret, color, SUB_ORDER_CARET);
        }
    }

    void UiExtractSystem::Update(Scene::SystemContext& context)
    {
        Scene::Scene& scene = context.scene;
        RenderPipeline::UiDrawList& out = GetRenderExtractContext().ui;
        out.Clear();
        this->order.clear();
        this->keys.clear();
        this->world_keys.clear();
        this->CollectWorldRoots(scene);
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
            const std::optional<Target> target = this->FindTarget(layout, screen_height);
            if (!target)
            {
                return;
            }
            const Float2 rect_min{layout.rect.min.x, layout.rect.min.y};
            const Float2 rect_size{layout.rect.size.x, layout.rect.size.y};
            const RenderPipeline::UiPixelTransform to_pixel =
                MakePixelTransform(layout, target->height, target->is_world);
            const RenderPipeline::UiClip clip = MakeClip(layout, target->height);
            // 全部が切り取られる Image は入れない。入れると、カメラの無い画面で「UI がある」と判定される。
            if (clip.enabled && !RenderPipeline::OverlapsUiClip(
                                    to_pixel, rect_min, {rect_min.x + rect_size.x, rect_min.y + rect_size.y}, clip))
            {
                return;
            }
            if (target->is_world)
            {
                // World Space の Image は並べ替えない。描く順は鍵で決まるので、ここで鍵を作る。
                this->world_keys.push_back(
                    {.draw_order = layout.draw_order,
                     .sub_order = SUB_ORDER_IMAGE,
                     .item = {RenderPipeline::UiDrawKind::Image, static_cast<uint32_t>(out.world_images.size())},
                     .canvas = target->canvas});
            }
            else
            {
                this->order.push_back(layout.draw_order);
            }
            // 値の対応は、RenderPipeline の列挙の定義にある（Scene の列挙と同じ値）。
            target->images->push_back(RenderPipeline::UiImageItem{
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

        for (const auto& [index, draw_order] : std::views::enumerate(this->order))
        {
            this->keys.push_back({.draw_order = draw_order,
                                  .sub_order = SUB_ORDER_IMAGE,
                                  .item = {RenderPipeline::UiDrawKind::Image, static_cast<uint32_t>(index)}});
        }
        GetRenderExtractContext().text_cache.BeginFrame();
        {
            Asset::FontLibrary* fonts = GetRenderExtractContext().fonts;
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
                const std::optional<Target> target = this->FindTarget(layout, screen_height);
                if (!target)
                {
                    return;
                }
                if (entity.Has<Scene::UiInputFieldDraw>())
                {
                    // Input Field の字は、もう並べてある。Text::text は使わない。
                    this->AddInputField(entity.Read<Scene::UiInputFieldDraw>(), layout,
                                        {text.color.r * tint.color.r, text.color.g * tint.color.g,
                                         text.color.b * tint.color.b, text.color.a * tint.color.a},
                                        *target);
                    return;
                }
                if (fonts == nullptr)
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
                const RenderPipeline::UiPixelTransform to_pixel =
                    MakePixelTransform(layout, target->height, target->is_world);
                const RenderPipeline::UiClip clip = MakeClip(layout, target->height);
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
                target->keys->push_back(
                    {.draw_order = layout.draw_order,
                     .sub_order = SUB_ORDER_GLYPHS,
                     .item = {RenderPipeline::UiDrawKind::Text, static_cast<uint32_t>(target->texts->size())},
                     .canvas = target->canvas});
                target->texts->push_back(RenderPipeline::UiTextItem{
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
        this->CollectPickItems(scene);
        // 同じエンティティ（同じ draw_order）では、Image、選択、字、カーソルの順に奥から並べる。
        // 種類では比べない。選択とカーソルは Image だが、字の前後に分かれるため。
        const auto is_behind = [](const DrawKey& left, const DrawKey& right) {
            return left.draw_order != right.draw_order ? left.draw_order < right.draw_order
                                                       : left.sub_order < right.sub_order;
        };
        std::ranges::sort(this->keys, is_behind);
        for (const DrawKey& key : this->keys)
        {
            out.order.push_back(key.item);
        }
        // draw_order は Canvas ごとに続きの番号なので、並べると Canvas ごとにまとまる。
        // Canvas の順は、Sort Order、Hierarchy の順になる。要素の無い Canvas は入れない。
        std::ranges::sort(this->world_keys, is_behind);
        uint32_t current_canvas = 0;
        for (const DrawKey& key : this->world_keys)
        {
            if (out.world_canvases.empty() || key.canvas != current_canvas)
            {
                RenderPipeline::UiWorldCanvasItem item = this->world_roots[key.canvas].item;
                item.first = static_cast<uint32_t>(out.world_order.size());
                out.world_canvases.push_back(item);
                current_canvas = key.canvas;
            }
            out.world_order.push_back(key.item);
            ++out.world_canvases.back().count;
        }
    }

    uint32_t UiExtractSystem::GetTextLayoutCount() const noexcept
    {
        return GetRenderExtractContext().text_cache.GetLayoutCount();
    }

    SDENGINE_SYSTEM(UiExtractSystem, FrameTiming::Presentation, .after = {"UiLayoutSystem", "UiInputFieldLayoutSystem"},
                    .run_mode = Scene::SystemRunMode::Always)
}
