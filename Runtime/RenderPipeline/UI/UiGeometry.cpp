#include "pch.h"

#include "RenderPipeline/UI/UiGeometry.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "RenderPipeline/UI/UiClipping.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr float DEGREES_TO_RADIANS = 3.14159265358979323846f / 180.0f;

        // pivot を原点とした四角（Y は上向き）と、その UV。V は下向きなので、下の辺が v_bottom。
        struct Quad
        {
            float left = 0.0f;
            float bottom = 0.0f;
            float right = 0.0f;
            float top = 0.0f;
            float u_left = 0.0f;
            float v_bottom = 1.0f;
            float u_right = 1.0f;
            float v_top = 0.0f;
        };

        void AppendVertex(const UiImageItem& item, float x, float y, float u, float v, std::vector<UiVertex>& vertices)
        {
            const UiPixelTransform& t = item.to_pixel;
            vertices.push_back({.position = {x * t.x_axis.x + y * t.y_axis.x + t.origin.x,
                                             x * t.x_axis.y + y * t.y_axis.y + t.origin.y},
                                .uv = {u, v},
                                .color = item.color,
                                .depth = x * t.to_depth.x + y * t.to_depth.y + t.to_depth.z});
        }

        void AppendQuad(const UiImageItem& item, const Quad& q, std::vector<UiVertex>& vertices)
        {
            if (!(q.right > q.left) || !(q.top > q.bottom))
            {
                return; // 大きさ 0 の片は出さない
            }
            AppendVertex(item, q.left, q.bottom, q.u_left, q.v_bottom, vertices);
            AppendVertex(item, q.left, q.top, q.u_left, q.v_top, vertices);
            AppendVertex(item, q.right, q.top, q.u_right, q.v_top, vertices);
            AppendVertex(item, q.left, q.bottom, q.u_left, q.v_bottom, vertices);
            AppendVertex(item, q.right, q.top, q.u_right, q.v_top, vertices);
            AppendVertex(item, q.right, q.bottom, q.u_right, q.v_bottom, vertices);
        }

        // 画像の縦横比を保って、四角の中に収める。空いた分は、pivot の割合で両側に分ける。
        void FitAspect(Quad& q, Float2 texture_size)
        {
            const float width = q.right - q.left;
            const float height = q.top - q.bottom;
            const float pivot_x = -q.left / width;
            const float pivot_y = -q.bottom / height;
            const float ratio = texture_size.x / texture_size.y;
            if (ratio > width / height)
            {
                const float fitted = width / ratio;
                q.bottom += (height - fitted) * pivot_y;
                q.top = q.bottom + fitted;
            }
            else
            {
                const float fitted = height * ratio;
                q.left += (width - fitted) * pivot_x;
                q.right = q.left + fitted;
            }
        }

        // 向かい合う 2 つの境界が四角より大きければ、片が重ならないように同じ割合で縮める。
        void ShrinkBorders(float& first, float& second, float size)
        {
            const float sum = first + second;
            if (sum > size)
            {
                first *= size / sum;
                second *= size / sum;
            }
        }

        void AppendSliced(const UiImageItem& item, const Quad& q, Float2 texture_size, std::vector<UiVertex>& vertices)
        {
            const float image_left = std::clamp(item.border.x, 0.0f, texture_size.x);
            const float image_bottom = std::clamp(item.border.y, 0.0f, texture_size.y);
            const float image_right = std::clamp(item.border.z, 0.0f, texture_size.x);
            const float image_top = std::clamp(item.border.w, 0.0f, texture_size.y);
            // 境界の px は、そのまま UI の単位として使う。UV は、縮める前の境界から決める（絵がつぶれない）。
            float left = image_left;
            float right = image_right;
            float bottom = image_bottom;
            float top = image_top;
            ShrinkBorders(left, right, q.right - q.left);
            ShrinkBorders(bottom, top, q.top - q.bottom);
            const std::array<float, 4> xs = {q.left, q.left + left, q.right - right, q.right};
            const std::array<float, 4> ys = {q.bottom, q.bottom + bottom, q.top - top, q.top};
            const std::array<float, 4> us = {0.0f, image_left / texture_size.x, 1.0f - image_right / texture_size.x,
                                             1.0f};
            const std::array<float, 4> vs = {1.0f, 1.0f - image_bottom / texture_size.y, image_top / texture_size.y,
                                             0.0f};
            for (size_t row = 0; row < 3; ++row)
            {
                for (size_t column = 0; column < 3; ++column)
                {
                    AppendQuad(item,
                               {.left = xs[column],
                                .bottom = ys[row],
                                .right = xs[column + 1],
                                .top = ys[row + 1],
                                .u_left = us[column],
                                .v_bottom = vs[row],
                                .u_right = us[column + 1],
                                .v_top = vs[row + 1]},
                               vertices);
                }
            }
        }

        // 四角を -1〜1 の正方形とみなしたときの、中心から angle（度）の向きにある辺の上の点。
        Float2 GetEdgePoint(float angle)
        {
            const float x = std::cos(angle * DEGREES_TO_RADIANS);
            const float y = std::sin(angle * DEGREES_TO_RADIANS);
            const float scale = std::max(std::abs(x), std::abs(y));
            return {x / scale, y / scale};
        }

        void AppendRadial(const UiImageItem& item, const Quad& q, float amount, std::vector<UiVertex>& vertices)
        {
            float start = 270.0f;
            switch (item.fill_origin)
            {
            case UiFillOrigin::Right:
                start = 0.0f;
                break;
            case UiFillOrigin::Top:
                start = 90.0f;
                break;
            case UiFillOrigin::Left:
                start = 180.0f;
                break;
            case UiFillOrigin::Bottom:
                break;
            }
            const float direction = item.fill_clockwise ? -1.0f : 1.0f;
            const float sweep = 360.0f * amount;
            // 始まりは辺の中央なので、掃く向きによらず、四隅は 45 度から 90 度おきに現れる。
            constexpr std::array<float, 4> CORNERS = {45.0f, 135.0f, 225.0f, 315.0f};
            std::array<Float2, 6> points{};
            size_t count = 0;
            points[count++] = GetEdgePoint(start);
            for (const float corner : CORNERS)
            {
                if (corner < sweep)
                {
                    points[count++] = GetEdgePoint(start + direction * corner);
                }
            }
            points[count++] = GetEdgePoint(start + direction * sweep);

            const float width = q.right - q.left;
            const float height = q.top - q.bottom;
            const auto append = [&](Float2 point) {
                const float s = (point.x + 1.0f) * 0.5f;
                const float t = (point.y + 1.0f) * 0.5f;
                AppendVertex(item, q.left + s * width, q.bottom + t * height, s, 1.0f - t, vertices);
            };
            for (size_t index = 0; index + 1 < count; ++index)
            {
                append({0.0f, 0.0f});
                append(points[index]);
                append(points[index + 1]);
            }
        }

        void AppendFilled(const UiImageItem& item, Quad q, std::vector<UiVertex>& vertices)
        {
            // 0 と NaN は、何も出さない。
            if (!(item.fill_amount > 0.0f))
            {
                return;
            }
            const float amount = std::min(item.fill_amount, 1.0f);
            const float width = q.right - q.left;
            const float height = q.top - q.bottom;
            switch (item.fill_method)
            {
            case UiFillMethod::Horizontal:
                if (item.fill_origin == UiFillOrigin::Right)
                {
                    q.left = q.right - width * amount;
                    q.u_left = 1.0f - amount;
                }
                else
                {
                    q.right = q.left + width * amount;
                    q.u_right = amount;
                }
                AppendQuad(item, q, vertices);
                break;
            case UiFillMethod::Vertical:
                if (item.fill_origin == UiFillOrigin::Top)
                {
                    q.bottom = q.top - height * amount;
                    q.v_bottom = amount;
                }
                else
                {
                    q.top = q.bottom + height * amount;
                    q.v_top = 1.0f - amount;
                }
                AppendQuad(item, q, vertices);
                break;
            case UiFillMethod::Radial360:
                AppendRadial(item, q, amount, vertices);
                break;
            }
        }
    }

    void AppendUiGlyph(const UiTextItem& item, const Asset::PositionedGlyph& glyph, const GlyphAtlasEntry& entry,
                       std::vector<UiVertex>& vertices)
    {
        const size_t first = vertices.size();
        const float font_size = item.layout->font_size;
        // 画像は、字の基準点から em の値でずれた所にある。Y は上向きなので、上の辺から高さを引く。
        const float left = item.rect_min.x + glyph.position.x + entry.top_left.x * font_size;
        const float top = item.rect_min.y + glyph.position.y + entry.top_left.y * font_size;
        const float texel = font_size / entry.texels_per_em;
        const float right = left + static_cast<float>(entry.width) * texel;
        const float bottom = top - static_cast<float>(entry.height) * texel;
        const float u = static_cast<float>(entry.width);
        const float v = static_cast<float>(entry.height);
        const uint32_t cell = entry.x | (entry.y << 16);
        const uint32_t cell_size = entry.width | (entry.height << 16);
        const UiPixelTransform& t = item.to_pixel;
        const auto append = [&](float x, float y, float vertex_u, float vertex_v) {
            vertices.push_back({.position = {x * t.x_axis.x + y * t.y_axis.x + t.origin.x,
                                             x * t.x_axis.y + y * t.y_axis.y + t.origin.y},
                                .uv = {vertex_u, vertex_v},
                                .color = item.color,
                                .cell = cell,
                                .cell_size = cell_size,
                                .depth = x * t.to_depth.x + y * t.to_depth.y + t.to_depth.z});
        };
        append(left, bottom, 0.0f, v);
        append(left, top, 0.0f, 0.0f);
        append(right, top, u, 0.0f);
        append(left, bottom, 0.0f, v);
        append(right, top, u, 0.0f);
        append(right, bottom, u, v);
        if (item.clip.enabled)
        {
            ClipUiTriangles(vertices, first, item.clip);
        }
    }

    namespace
    {
        void AppendImageTriangles(const UiImageItem& item, Float2 texture_size, std::vector<UiVertex>& vertices)
        {
            const Float2 size = item.rect_size;
            if (!std::isfinite(size.x) || !std::isfinite(size.y) || !(size.x > 0.0f) || !(size.y > 0.0f) ||
                item.color.w == 0.0f)
            {
                return;
            }
            Quad quad{.left = item.rect_min.x,
                      .bottom = item.rect_min.y,
                      .right = item.rect_min.x + size.x,
                      .top = item.rect_min.y + size.y};
            const bool has_texture = texture_size.x > 0.0f && texture_size.y > 0.0f;
            const bool has_border =
                item.border.x > 0.0f || item.border.y > 0.0f || item.border.z > 0.0f || item.border.w > 0.0f;
            if (item.type == UiImageType::Sliced && has_texture && has_border)
            {
                AppendSliced(item, quad, texture_size, vertices);
                return;
            }
            if (item.preserve_aspect && has_texture && item.type != UiImageType::Sliced)
            {
                FitAspect(quad, texture_size);
            }
            if (item.type == UiImageType::Filled)
            {
                AppendFilled(item, quad, vertices);
                return;
            }
            AppendQuad(item, quad, vertices);
        }
    }

    void AppendUiImage(const UiImageItem& item, Float2 texture_size, std::vector<UiVertex>& vertices)
    {
        const size_t first = vertices.size();
        AppendImageTriangles(item, texture_size, vertices);
        // 切り取りの無い項目は、頂点をビットまで変えない。
        if (item.clip.enabled)
        {
            ClipUiTriangles(vertices, first, item.clip);
        }
    }
}
