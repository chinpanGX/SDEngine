#include "pch.h"
#include "RenderPipeline/UI/UiClipping.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // 三角形を 1 つの辺で切るたびに、角は多くて 1 つ増える。4 つの辺で切ると、多くて 7 角形になる。
        constexpr uint32_t MAX_POLYGON_VERTEX_COUNT = 7;
        using Polygon = std::array<UiVertex, MAX_POLYGON_VERTEX_COUNT>;

        // 切り取る四角の 1 つの辺。axis は 0 が X、1 が Y。
        struct ClipEdge
        {
            uint32_t axis = 0;
            float bound = 0.0f;
            // 真なら bound 以上の側を残す。
            bool keeps_greater = true;
        };

        [[nodiscard]] float GetCoordinate(const UiVertex& vertex, uint32_t axis) noexcept
        {
            return axis == 0 ? vertex.position.x : vertex.position.y;
        }

        // NaN は外とみなす。
        [[nodiscard]] bool IsInside(const UiVertex& vertex, const ClipEdge& edge) noexcept
        {
            const float value = GetCoordinate(vertex, edge.axis);
            return edge.keeps_greater ? value >= edge.bound : value <= edge.bound;
        }

        [[nodiscard]] bool IsInside(const UiVertex& vertex, const UiClip& clip) noexcept
        {
            return vertex.position.x >= clip.min.x && vertex.position.x <= clip.max.x &&
                   vertex.position.y >= clip.min.y && vertex.position.y <= clip.max.y;
        }

        // from と to の間で、辺の上に来る点。色とマスは三角形の中で同じ値なので、from の値をそのまま使う。
        [[nodiscard]] UiVertex CutAtEdge(const UiVertex& from, const UiVertex& to, const ClipEdge& edge) noexcept
        {
            const float start = GetCoordinate(from, edge.axis);
            const float ratio = (edge.bound - start) / (GetCoordinate(to, edge.axis) - start);
            UiVertex vertex = from;
            vertex.position = {from.position.x + (to.position.x - from.position.x) * ratio,
                               from.position.y + (to.position.y - from.position.y) * ratio};
            vertex.uv = {from.uv.x + (to.uv.x - from.uv.x) * ratio, from.uv.y + (to.uv.y - from.uv.y) * ratio};
            // 傾いた要素を切っても、3D 空間の面からずれないようにする。
            vertex.depth = from.depth + (to.depth - from.depth) * ratio;
            // 補間の丸めで、辺の外の画素に掛からないようにする。
            (edge.axis == 0 ? vertex.position.x : vertex.position.y) = edge.bound;
            return vertex;
        }

        // source の多角形を edge で切って target に入れる。角の数を返す。
        [[nodiscard]] uint32_t ClipPolygon(const Polygon& source, uint32_t count, const ClipEdge& edge,
                                           Polygon& target) noexcept
        {
            uint32_t target_count = 0;
            for (uint32_t index = 0; index < count; ++index)
            {
                const UiVertex& current = source[index];
                const UiVertex& next = source[(index + 1) % count];
                const bool is_current_inside = IsInside(current, edge);
                if (is_current_inside)
                {
                    target[target_count++] = current;
                }
                if (is_current_inside != IsInside(next, edge))
                {
                    target[target_count++] = CutAtEdge(current, next, edge);
                }
            }
            return target_count;
        }

        struct Range
        {
            float min = 0.0f;
            float max = 0.0f;
        };

        // 4 つの角を axis の向きに写した範囲。
        [[nodiscard]] Range Project(const std::array<Float2, 4>& corners, Float2 axis) noexcept
        {
            Range range{corners[0].x * axis.x + corners[0].y * axis.y, corners[0].x * axis.x + corners[0].y * axis.y};
            for (const Float2& corner : corners)
            {
                const float value = corner.x * axis.x + corner.y * axis.y;
                range.min = std::min(range.min, value);
                range.max = std::max(range.max, value);
            }
            return range;
        }
    }

    void ClipUiTriangles(std::vector<UiVertex>& vertices, size_t first, const UiClip& clip)
    {
        const std::array<ClipEdge, 4> edges{ClipEdge{0, clip.min.x, true}, ClipEdge{0, clip.max.x, false},
                                            ClipEdge{1, clip.min.y, true}, ClipEdge{1, clip.max.y, false}};
        // 切った結果は元より増えることがあるので、その場では書けない。終わりに足してから、元を消す。
        const size_t end = vertices.size();
        for (size_t index = first; index + 2 < end; index += 3)
        {
            // 足すと入れ物が移ることがあるので、写しを取る。
            Polygon polygon{vertices[index], vertices[index + 1], vertices[index + 2]};
            if (IsInside(polygon[0], clip) && IsInside(polygon[1], clip) && IsInside(polygon[2], clip))
            {
                // 中の三角形は、ビットまで同じ値で残す。
                vertices.insert(vertices.end(), polygon.begin(), polygon.begin() + 3);
                continue;
            }
            Polygon other;
            uint32_t count = 3;
            for (const ClipEdge& edge : edges)
            {
                count = ClipPolygon(polygon, count, edge, other);
                std::swap(polygon, other);
            }
            for (uint32_t corner = 1; corner + 1 < count; ++corner)
            {
                const Float2 a = polygon[0].position;
                const Float2 b = polygon[corner].position;
                const Float2 c = polygon[corner + 1].position;
                if ((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y) == 0.0f)
                {
                    continue;
                }
                vertices.push_back(polygon[0]);
                vertices.push_back(polygon[corner]);
                vertices.push_back(polygon[corner + 1]);
            }
        }
        vertices.erase(vertices.begin() + static_cast<std::ptrdiff_t>(first),
                       vertices.begin() + static_cast<std::ptrdiff_t>(end));
    }

    bool OverlapsUiClip(const UiPixelTransform& transform, Float2 min, Float2 max, const UiClip& clip) noexcept
    {
        // 範囲の比べだけでは、大きさ 0 の四角が相手の内側にあると、重なっているとみなす。
        if (!(max.x > min.x) || !(max.y > min.y) || !(clip.max.x > clip.min.x) || !(clip.max.y > clip.min.y))
        {
            return false;
        }
        const auto to_pixel = [&transform](float x, float y) {
            return Float2{x * transform.x_axis.x + y * transform.y_axis.x + transform.origin.x,
                          x * transform.x_axis.y + y * transform.y_axis.y + transform.origin.y};
        };
        const std::array<Float2, 4> rect{to_pixel(min.x, min.y), to_pixel(min.x, max.y), to_pixel(max.x, max.y),
                                         to_pixel(max.x, min.y)};
        const std::array<Float2, 4> frame{clip.min, Float2{clip.min.x, clip.max.y}, clip.max,
                                          Float2{clip.max.x, clip.min.y}};
        // px の X と Y だけで比べると、回転した四角が、枠の角の近くで外にあっても重なるとみなす。
        // そのため、四角の辺に直角な向きでも比べる。
        const std::array<Float2, 4> axes{Float2{1.0f, 0.0f}, Float2{0.0f, 1.0f},
                                         Float2{-transform.x_axis.y, transform.x_axis.x},
                                         Float2{-transform.y_axis.y, transform.y_axis.x}};
        return std::ranges::all_of(axes, [&rect, &frame](Float2 axis) {
            const Range a = Project(rect, axis);
            const Range b = Project(frame, axis);
            // 辺が触れているだけなら、重ならない。
            return a.min < b.max && b.min < a.max;
        });
    }
}
