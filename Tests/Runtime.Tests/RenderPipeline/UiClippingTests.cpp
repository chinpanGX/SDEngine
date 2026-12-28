#include <algorithm>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "RenderPipeline/UI/UiClipping.h"

// 三角形を四角で切る計算と、傾いた四角と切り取る四角の重なり。期待値は、手で計算した値。
namespace
{
    using SDEngine::Float2;
    using SDEngine::RenderPipeline::ClipUiTriangles;
    using SDEngine::RenderPipeline::OverlapsUiClip;
    using SDEngine::RenderPipeline::UiClip;
    using SDEngine::RenderPipeline::UiPixelTransform;
    using SDEngine::RenderPipeline::UiVertex;

    constexpr float TOLERANCE = 0.001f;

    UiVertex MakeVertex(float x, float y, float u, float v)
    {
        return {.position = {x, y}, .uv = {u, v}, .color = {0.1f, 0.2f, 0.3f, 0.4f}};
    }

    // 4 つの角を、2 つの三角形にする。
    std::vector<UiVertex> MakeQuad(const UiVertex& a, const UiVertex& b, const UiVertex& c, const UiVertex& d)
    {
        return {a, b, c, a, c, d};
    }

    float Area(const std::vector<UiVertex>& vertices)
    {
        float area = 0.0f;
        for (size_t index = 0; index + 2 < vertices.size(); index += 3)
        {
            const Float2 a = vertices[index].position;
            const Float2 b = vertices[index + 1].position;
            const Float2 c = vertices[index + 2].position;
            area += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) * 0.5f;
        }
        return area;
    }

    bool IsSame(const UiVertex& a, const UiVertex& b)
    {
        return a.position.x == b.position.x && a.position.y == b.position.y && a.uv.x == b.uv.x && a.uv.y == b.uv.y &&
               a.color == b.color && a.cell == b.cell && a.cell_size == b.cell_size;
    }

    constexpr UiClip FRAME{.enabled = true, .min = {150.0f, 100.0f}, .max = {250.0f, 200.0f}};

    // 45 度まわして、四角の中心を center に置く。
    UiPixelTransform MakeDiagonal(Float2 center)
    {
        const float s = std::sqrt(0.5f);
        return {.x_axis = {s, s}, .y_axis = {-s, s}, .origin = center};
    }
}

TEST_CASE("ui clipping: quad keeps the uv")
{
    std::vector<UiVertex> vertices =
        MakeQuad(MakeVertex(0.0f, 0.0f, 0.0f, 0.0f), MakeVertex(0.0f, 100.0f, 0.0f, 1.0f),
                 MakeVertex(100.0f, 100.0f, 1.0f, 1.0f), MakeVertex(100.0f, 0.0f, 1.0f, 0.0f));
    ClipUiTriangles(vertices, 0, {.enabled = true, .min = {25.0f, 0.0f}, .max = {75.0f, 100.0f}});

    REQUIRE(!vertices.empty());
    REQUIRE(vertices.size() % 3 == 0);
    CHECK(Area(vertices) == doctest::Approx(5000.0f));
    float min_x = 1000.0f;
    float max_x = -1000.0f;
    for (const UiVertex& vertex : vertices)
    {
        min_x = std::min(min_x, vertex.position.x);
        max_x = std::max(max_x, vertex.position.x);
        // uv は位置と一緒に切れる。位置だけを切る実装では、辺の uv が 0 と 1 のまま残る。
        CHECK(std::abs(vertex.uv.x - vertex.position.x / 100.0f) <= TOLERANCE);
        CHECK(std::abs(vertex.uv.y - vertex.position.y / 100.0f) <= TOLERANCE);
    }
    CHECK(min_x == 25.0f);
    CHECK(max_x == 75.0f);
}

TEST_CASE("ui clipping: rotated quad")
{
    // 中心 (50, 50)、対角の半分が 50 のひし形。左半分は、面積が半分の三角形になる。
    std::vector<UiVertex> vertices =
        MakeQuad(MakeVertex(0.0f, 50.0f, 0.0f, 0.0f), MakeVertex(50.0f, 100.0f, 0.0f, 1.0f),
                 MakeVertex(100.0f, 50.0f, 1.0f, 1.0f), MakeVertex(50.0f, 0.0f, 1.0f, 0.0f));
    ClipUiTriangles(vertices, 0, {.enabled = true, .min = {0.0f, 0.0f}, .max = {50.0f, 100.0f}});

    REQUIRE(vertices.size() % 3 == 0);
    CHECK(Area(vertices) == doctest::Approx(2500.0f));
    for (const UiVertex& vertex : vertices)
    {
        CHECK(vertex.position.x <= 50.0f);
    }
}

TEST_CASE("ui clipping: inside and outside")
{
    const std::vector<UiVertex> quad =
        MakeQuad(MakeVertex(10.0f, 10.0f, 0.0f, 0.0f), MakeVertex(10.0f, 20.0f, 0.0f, 1.0f),
                 MakeVertex(20.0f, 20.0f, 1.0f, 1.0f), MakeVertex(20.0f, 10.0f, 1.0f, 0.0f));
    const std::vector<UiVertex> before(3, MakeVertex(500.0f, 500.0f, 0.5f, 0.5f));

    // first より前の頂点は、切り取る四角の外にあっても触らない。
    std::vector<UiVertex> inside = before;
    inside.insert(inside.end(), quad.begin(), quad.end());
    ClipUiTriangles(inside, before.size(), {.enabled = true, .min = {0.0f, 0.0f}, .max = {100.0f, 100.0f}});
    REQUIRE(inside.size() == before.size() + quad.size());
    for (size_t index = 0; index < before.size(); ++index)
    {
        CAPTURE(index);
        CHECK(IsSame(inside[index], before[index]));
    }
    for (size_t index = 0; index < quad.size(); ++index)
    {
        CAPTURE(index);
        CHECK(IsSame(inside[before.size() + index], quad[index]));
    }

    std::vector<UiVertex> outside = before;
    outside.insert(outside.end(), quad.begin(), quad.end());
    ClipUiTriangles(outside, before.size(), {.enabled = true, .min = {30.0f, 0.0f}, .max = {100.0f, 100.0f}});
    CHECK(outside.size() == before.size());
}

TEST_CASE("ui clipping: glyph cell is kept")
{
    UiVertex a = MakeVertex(0.0f, 0.0f, 0.0f, 48.0f);
    UiVertex b = MakeVertex(0.0f, 100.0f, 0.0f, 0.0f);
    UiVertex c = MakeVertex(100.0f, 100.0f, 40.0f, 0.0f);
    for (UiVertex* vertex : {&a, &b, &c})
    {
        vertex->cell = 100u | (200u << 16);
        vertex->cell_size = 40u | (48u << 16);
    }
    std::vector<UiVertex> vertices{a, b, c};
    ClipUiTriangles(vertices, 0, {.enabled = true, .min = {10.0f, 10.0f}, .max = {60.0f, 90.0f}});

    REQUIRE(vertices.size() > 3);
    REQUIRE(vertices.size() % 3 == 0);
    for (const UiVertex& vertex : vertices)
    {
        CHECK(vertex.cell == a.cell);
        CHECK(vertex.cell_size == a.cell_size);
        CHECK(vertex.color == a.color);
        CHECK(vertex.position.x >= 10.0f);
        CHECK(vertex.position.x <= 60.0f);
        CHECK(vertex.position.y >= 10.0f);
        CHECK(vertex.position.y <= 90.0f);
    }
}

TEST_CASE("ui clipping: overlap uses the real shape")
{
    const Float2 min{-30.0f, -30.0f};
    const Float2 max{30.0f, 30.0f};
    // 枠の角 (250, 100) までの差は、X も Y も 30。和の 60 が対角の半分の 42.43 より大きいので、外にある。
    CHECK(!OverlapsUiClip(MakeDiagonal({280.0f, 70.0f}), min, max, FRAME));
    // 差は 10 ずつで、和の 20 は 42.43 より小さい。
    CHECK(OverlapsUiClip(MakeDiagonal({260.0f, 90.0f}), min, max, FRAME));
}

TEST_CASE("ui clipping: empty rects never overlap")
{
    const UiPixelTransform transform{.origin = {200.0f, 150.0f}};
    CHECK(!OverlapsUiClip(transform, {0.0f, 0.0f}, {0.0f, 0.0f}, FRAME));
    CHECK(!OverlapsUiClip(transform, {-10.0f, 0.0f}, {10.0f, 0.0f}, FRAME));
    CHECK(OverlapsUiClip(transform, {-10.0f, -10.0f}, {10.0f, 10.0f}, FRAME));
    const UiClip empty{.enabled = true, .min = {200.0f, 150.0f}, .max = {200.0f, 150.0f}};
    CHECK(!OverlapsUiClip(transform, {-10.0f, -10.0f}, {10.0f, 10.0f}, empty));
}
