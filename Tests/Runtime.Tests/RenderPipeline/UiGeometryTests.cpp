#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "RenderPipeline/UI/UiGeometry.h"

// Image の四角から作る三角形。期待値は、仕様の形の決まりを手で計算した値。
namespace
{
    using SDEngine::Float2;
    using SDEngine::RenderPipeline::AppendUiImage;
    using SDEngine::RenderPipeline::UiFillMethod;
    using SDEngine::RenderPipeline::UiFillOrigin;
    using SDEngine::RenderPipeline::UiImageItem;
    using SDEngine::RenderPipeline::UiImageType;
    using SDEngine::RenderPipeline::UiVertex;

    constexpr float TOLERANCE = 0.001f;
    constexpr Float2 TEXTURE_64{64.0f, 64.0f};

    // 左下が (0, 0) の四角。変換は既定のままなので、頂点の Y は下からの高さになる。
    UiImageItem MakeItem(float width, float height)
    {
        UiImageItem item;
        item.rect_size = {width, height};
        return item;
    }

    std::vector<UiVertex> Build(const UiImageItem& item, Float2 texture_size = {})
    {
        std::vector<UiVertex> vertices;
        AppendUiImage(item, texture_size, vertices);
        return vertices;
    }

    // 重なりを除いて、小さい順に並べた値。
    template <typename Getter> std::vector<float> Distinct(const std::vector<UiVertex>& vertices, Getter getter)
    {
        std::vector<float> values;
        for (const UiVertex& vertex : vertices)
        {
            const float value = getter(vertex);
            const bool known =
                std::ranges::any_of(values, [value](float other) { return std::abs(other - value) <= TOLERANCE; });
            if (!known)
            {
                values.push_back(value);
            }
        }
        std::ranges::sort(values);
        return values;
    }

    void CheckValues(const std::vector<float>& actual, const std::vector<float>& expected)
    {
        REQUIRE(actual.size() == expected.size());
        for (size_t index = 0; index < expected.size(); ++index)
        {
            CAPTURE(index);
            CAPTURE(actual[index]);
            CAPTURE(expected[index]);
            CHECK(std::abs(actual[index] - expected[index]) <= TOLERANCE);
        }
    }

    float GetX(const UiVertex& vertex)
    {
        return vertex.position.x;
    }
    float GetY(const UiVertex& vertex)
    {
        return vertex.position.y;
    }
    float GetU(const UiVertex& vertex)
    {
        return vertex.uv.x;
    }
    float GetV(const UiVertex& vertex)
    {
        return vertex.uv.y;
    }

    // 位置が value の頂点の、UV の値（重なりを除く）。
    template <typename Position, typename Coordinate>
    std::vector<float> UvAt(const std::vector<UiVertex>& vertices, Position position, float value,
                            Coordinate coordinate)
    {
        std::vector<UiVertex> picked;
        for (const UiVertex& vertex : vertices)
        {
            if (std::abs(position(vertex) - value) <= TOLERANCE)
            {
                picked.push_back(vertex);
            }
        }
        return Distinct(picked, coordinate);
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
}

TEST_CASE("ui geometry: simple image is two triangles")
{
    UiImageItem item;
    item.rect_min = {-50.0f, -25.0f};
    item.rect_size = {100.0f, 50.0f};
    // 画面の px は Y が下向きなので、UI の上向きの Y を反転する。
    item.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {200.0f, 150.0f}};
    item.color = {0.1f, 0.2f, 0.3f, 0.4f};
    const std::vector<UiVertex> vertices = Build(item);
    REQUIRE(vertices.size() == 6);
    CheckValues(Distinct(vertices, GetX), {150.0f, 250.0f});
    CheckValues(Distinct(vertices, GetY), {125.0f, 175.0f});
    // 上の辺（px の Y が小さい側）が、画像の上の行。
    CheckValues(UvAt(vertices, GetY, 125.0f, GetV), {0.0f});
    CheckValues(UvAt(vertices, GetY, 175.0f, GetV), {1.0f});
    CheckValues(UvAt(vertices, GetX, 150.0f, GetU), {0.0f});
    CheckValues(UvAt(vertices, GetX, 250.0f, GetU), {1.0f});
    for (const UiVertex& vertex : vertices)
    {
        CHECK(vertex.color == item.color);
    }
    CHECK(Area(vertices) == doctest::Approx(5000.0f));
}

TEST_CASE("ui geometry: sliced image keeps the borders")
{
    UiImageItem item = MakeItem(100.0f, 100.0f);
    item.type = UiImageType::Sliced;
    item.border = {10.0f, 20.0f, 30.0f, 40.0f};
    const std::vector<UiVertex> vertices = Build(item, TEXTURE_64);
    REQUIRE(vertices.size() == 54);
    CheckValues(Distinct(vertices, GetX), {0.0f, 10.0f, 70.0f, 100.0f});
    CheckValues(Distinct(vertices, GetY), {0.0f, 20.0f, 60.0f, 100.0f});
    CheckValues(Distinct(vertices, GetU), {0.0f, 0.15625f, 0.53125f, 1.0f});
    // UV は、四角の比でなく、画像の px の境界から決まる。
    CheckValues(UvAt(vertices, GetX, 10.0f, GetU), {0.15625f});
    CheckValues(UvAt(vertices, GetX, 70.0f, GetU), {0.53125f});
    CheckValues(UvAt(vertices, GetY, 0.0f, GetV), {1.0f});
    CheckValues(UvAt(vertices, GetY, 20.0f, GetV), {0.6875f});
    CheckValues(UvAt(vertices, GetY, 60.0f, GetV), {0.625f});
    CheckValues(UvAt(vertices, GetY, 100.0f, GetV), {0.0f});
    CHECK(Area(vertices) == doctest::Approx(10000.0f));

    SUBCASE("without a texture or borders it is a simple image")
    {
        CHECK(Build(item).size() == 6);
        item.border = {};
        CHECK(Build(item, TEXTURE_64).size() == 6);
    }
}

TEST_CASE("ui geometry: borders larger than the rect shrink")
{
    UiImageItem item = MakeItem(20.0f, 100.0f);
    item.type = UiImageType::Sliced;
    item.border = {10.0f, 0.0f, 30.0f, 0.0f};
    const std::vector<UiVertex> vertices = Build(item, TEXTURE_64);
    // 左と右の 2 片だけ。大きさ 0 の中央は出さない。
    REQUIRE(vertices.size() == 12);
    CheckValues(Distinct(vertices, GetX), {0.0f, 5.0f, 20.0f});
    CheckValues(UvAt(vertices, GetX, 5.0f, GetU), {0.15625f, 0.53125f});
    CHECK(Area(vertices) == doctest::Approx(2000.0f));
}

TEST_CASE("ui geometry: filled image cuts the rect")
{
    UiImageItem item = MakeItem(100.0f, 100.0f);
    item.type = UiImageType::Filled;
    item.fill_amount = 0.25f;

    item.fill_method = UiFillMethod::Horizontal;
    item.fill_origin = UiFillOrigin::Left;
    std::vector<UiVertex> vertices = Build(item);
    REQUIRE(vertices.size() == 6);
    CheckValues(Distinct(vertices, GetX), {0.0f, 25.0f});
    CheckValues(Distinct(vertices, GetU), {0.0f, 0.25f});
    CheckValues(UvAt(vertices, GetX, 25.0f, GetU), {0.25f});

    item.fill_origin = UiFillOrigin::Right;
    vertices = Build(item);
    CheckValues(Distinct(vertices, GetX), {75.0f, 100.0f});
    CheckValues(UvAt(vertices, GetX, 75.0f, GetU), {0.75f});
    CheckValues(UvAt(vertices, GetX, 100.0f, GetU), {1.0f});

    item.fill_method = UiFillMethod::Vertical;
    item.fill_origin = UiFillOrigin::Bottom;
    vertices = Build(item);
    CheckValues(Distinct(vertices, GetY), {0.0f, 25.0f});
    CheckValues(UvAt(vertices, GetY, 0.0f, GetV), {1.0f});
    CheckValues(UvAt(vertices, GetY, 25.0f, GetV), {0.75f});

    item.fill_origin = UiFillOrigin::Top;
    vertices = Build(item);
    CheckValues(Distinct(vertices, GetY), {75.0f, 100.0f});
    CheckValues(UvAt(vertices, GetY, 75.0f, GetV), {0.25f});
    CheckValues(UvAt(vertices, GetY, 100.0f, GetV), {0.0f});

    // 1 を超える値は 1 に切る。
    item.fill_amount = 2.0f;
    CheckValues(Distinct(Build(item), GetY), {0.0f, 100.0f});
}

TEST_CASE("ui geometry: radial fill sweeps from the origin")
{
    UiImageItem item = MakeItem(100.0f, 100.0f);
    item.type = UiImageType::Filled;
    item.fill_method = UiFillMethod::Radial360;
    item.fill_origin = UiFillOrigin::Top;
    item.fill_clockwise = true;

    item.fill_amount = 0.25f;
    std::vector<UiVertex> vertices = Build(item);
    REQUIRE(vertices.size() == 6);
    CHECK(Area(vertices) == doctest::Approx(2500.0f));
    // 上から時計回りなので、右上の 1/4。
    CheckValues(Distinct(vertices, GetX), {50.0f, 100.0f});
    CheckValues(Distinct(vertices, GetY), {50.0f, 100.0f});
    // 中心の UV は画像の中央、右上の角は画像の右上。
    CheckValues(UvAt(vertices, GetX, 50.0f, GetU), {0.5f});
    CheckValues(UvAt(vertices, GetY, 100.0f, GetV), {0.0f});

    item.fill_clockwise = false;
    vertices = Build(item);
    CHECK(Area(vertices) == doctest::Approx(2500.0f));
    CheckValues(Distinct(vertices, GetX), {0.0f, 50.0f});
    CheckValues(Distinct(vertices, GetY), {50.0f, 100.0f});
    item.fill_clockwise = true;

    item.fill_amount = 1.0f;
    vertices = Build(item);
    CHECK(vertices.size() == 15);
    CHECK(Area(vertices) == doctest::Approx(10000.0f));

    item.fill_amount = 0.0f;
    CHECK(Build(item).empty());

    item.fill_amount = 0.125f;
    vertices = Build(item);
    REQUIRE(vertices.size() == 3);
    CHECK(vertices[2].position.x == doctest::Approx(100.0f));
    CHECK(vertices[2].position.y == doctest::Approx(100.0f));
    CHECK(Area(vertices) == doctest::Approx(1250.0f));

    // 下から時計回りの半分は、左の半分。
    item.fill_origin = UiFillOrigin::Bottom;
    item.fill_amount = 0.5f;
    vertices = Build(item);
    CHECK(Area(vertices) == doctest::Approx(5000.0f));
    CheckValues(Distinct(vertices, GetX), {0.0f, 50.0f});
}

TEST_CASE("ui geometry: preserve aspect fits inside")
{
    UiImageItem item;
    item.rect_min = {-100.0f, -50.0f};
    item.rect_size = {200.0f, 100.0f};
    item.preserve_aspect = true;
    std::vector<UiVertex> vertices = Build(item, TEXTURE_64);
    REQUIRE(vertices.size() == 6);
    CheckValues(Distinct(vertices, GetX), {-50.0f, 50.0f});
    CheckValues(Distinct(vertices, GetY), {-50.0f, 50.0f});

    // 縦長の四角は、高さを縮める。pivot が下の辺なら、下に寄せる。
    item.rect_min = {-50.0f, 0.0f};
    item.rect_size = {100.0f, 300.0f};
    vertices = Build(item, TEXTURE_64);
    CheckValues(Distinct(vertices, GetX), {-50.0f, 50.0f});
    CheckValues(Distinct(vertices, GetY), {0.0f, 100.0f});

    // 画像なしでは、四角のまま。
    CheckValues(Distinct(Build(item), GetY), {0.0f, 300.0f});
}

TEST_CASE("ui geometry: invalid rect emits nothing")
{
    CHECK(Build(MakeItem(0.0f, 100.0f)).empty());
    CHECK(Build(MakeItem(100.0f, -50.0f)).empty());
    CHECK(Build(MakeItem(std::numeric_limits<float>::quiet_NaN(), 100.0f)).empty());
    CHECK(Build(MakeItem(100.0f, std::numeric_limits<float>::infinity())).empty());

    UiImageItem filled = MakeItem(100.0f, 100.0f);
    filled.type = UiImageType::Filled;
    filled.fill_amount = std::numeric_limits<float>::quiet_NaN();
    CHECK(Build(filled).empty());

    UiImageItem transparent = MakeItem(100.0f, 100.0f);
    transparent.color.w = 0.0f;
    CHECK(Build(transparent).empty());

    // 前に入っていた頂点は残す（終わりに足す）。
    std::vector<UiVertex> vertices(3);
    AppendUiImage(MakeItem(100.0f, 100.0f), {}, vertices);
    CHECK(vertices.size() == 9);
}

TEST_CASE("ui geometry: glyph quad follows the baseline")
{
    const auto layout = std::make_shared<SDEngine::Asset::TextLayoutResult>();
    layout->font_size = 32.0f;
    SDEngine::RenderPipeline::UiTextItem item;
    item.rect_min = {-50.0f, -20.0f};
    item.color = {0.25f, 0.5f, 0.75f, 1.0f};
    item.layout = layout;
    const SDEngine::Asset::PositionedGlyph glyph{.position = {10.0f, 5.0f}};
    SDEngine::RenderPipeline::GlyphAtlasEntry entry;
    entry.x = 100;
    entry.y = 200;
    entry.width = 40;
    entry.height = 48;
    entry.texels_per_em = 64.0f;
    entry.top_left = {-0.125f, 0.75f};

    // 前に入っていた頂点は残す（終わりに足す）。
    std::vector<UiVertex> vertices(3);
    SDEngine::RenderPipeline::AppendUiGlyph(item, glyph, entry, vertices);
    REQUIRE(vertices.size() == 9);
    vertices.erase(vertices.begin(), vertices.begin() + 3);

    // 基準点は (-40, -15)。左上は、そこから em の (-0.125, 0.75) 倍の 32。大きさは 40x48 テクセルの半分。
    // 基準点を左上とみなす実装では、上の辺が -15 になる。
    const auto [left, right] =
        std::minmax_element(vertices.begin(), vertices.end(),
                            [](const UiVertex& a, const UiVertex& b) { return a.position.x < b.position.x; });
    const auto [bottom, top] =
        std::minmax_element(vertices.begin(), vertices.end(),
                            [](const UiVertex& a, const UiVertex& b) { return a.position.y < b.position.y; });
    CHECK(std::abs(left->position.x - -44.0f) <= TOLERANCE);
    CHECK(std::abs(right->position.x - -24.0f) <= TOLERANCE);
    CHECK(std::abs(top->position.y - 9.0f) <= TOLERANCE);
    CHECK(std::abs(bottom->position.y - -15.0f) <= TOLERANCE);
    for (const UiVertex& vertex : vertices)
    {
        // uv は、画像の左上からのテクセルの位置。左上が (0, 0)、右下が (40, 48)。
        CHECK(std::abs(vertex.uv.x - (vertex.position.x < -34.0f ? 0.0f : 40.0f)) <= TOLERANCE);
        CHECK(std::abs(vertex.uv.y - (vertex.position.y > -3.0f ? 0.0f : 48.0f)) <= TOLERANCE);
        CHECK(vertex.color.x == 0.25f);
        CHECK(vertex.cell == (100u | (200u << 16)));
        CHECK(vertex.cell_size == (40u | (48u << 16)));
    }
}

namespace
{
    struct ExpectedVertex
    {
        Float2 position;
        Float2 uv;
    };

    // 左下、左上、右上、右下の角から、頂点の順（左下、左上、右上、左下、右上、右下）に並べる。
    std::vector<ExpectedVertex> MakeExpectedQuad(ExpectedVertex bottom_left, ExpectedVertex top_left,
                                                 ExpectedVertex top_right, ExpectedVertex bottom_right)
    {
        return {bottom_left, top_left, top_right, bottom_left, top_right, bottom_right};
    }

    // 誤差を許さずに比べる。
    bool HasSamePlaces(const std::vector<UiVertex>& vertices, const std::vector<ExpectedVertex>& expected)
    {
        return std::ranges::equal(vertices, expected, [](const UiVertex& vertex, const ExpectedVertex& value) {
            return vertex.position == value.position && vertex.uv == value.uv;
        });
    }
}

TEST_CASE("ui clipping: disabled clip is bitwise identical")
{
    SUBCASE("image")
    {
        UiImageItem item;
        item.rect_min = {-50.0f, -25.0f};
        item.rect_size = {100.0f, 50.0f};
        item.to_pixel = {.x_axis = {1.0f, 0.0f}, .y_axis = {0.0f, -1.0f}, .origin = {200.0f, 150.0f}};
        item.color = {0.1f, 0.2f, 0.3f, 0.4f};
        item.clip = {.enabled = false, .min = {0.0f, 0.0f}, .max = {200.0f, 150.0f}};
        const std::vector<ExpectedVertex> expected =
            MakeExpectedQuad({{150.0f, 175.0f}, {0.0f, 1.0f}}, {{150.0f, 125.0f}, {0.0f, 0.0f}},
                             {{250.0f, 125.0f}, {1.0f, 0.0f}}, {{250.0f, 175.0f}, {1.0f, 1.0f}});

        const std::vector<UiVertex> plain = Build(item);
        REQUIRE(plain.size() == 6);
        CHECK(HasSamePlaces(plain, expected));
        for (const UiVertex& vertex : plain)
        {
            CHECK(vertex.color == item.color);
            CHECK(vertex.cell == 0u);
            CHECK(vertex.cell_size == 0u);
        }

        item.clip.enabled = true;
        const std::vector<UiVertex> clipped = Build(item);
        REQUIRE(!clipped.empty());
        CHECK(!HasSamePlaces(clipped, expected));
        for (const UiVertex& vertex : clipped)
        {
            CHECK(vertex.position.x <= 200.0f);
            CHECK(vertex.position.y <= 150.0f);
        }
    }
    SUBCASE("glyph")
    {
        const auto layout = std::make_shared<SDEngine::Asset::TextLayoutResult>();
        layout->font_size = 32.0f;
        SDEngine::RenderPipeline::UiTextItem item;
        item.rect_min = {-50.0f, -20.0f};
        item.color = {0.25f, 0.5f, 0.75f, 1.0f};
        item.layout = layout;
        item.clip = {.enabled = false, .min = {-34.0f, -3.0f}, .max = {100.0f, 100.0f}};
        const SDEngine::Asset::PositionedGlyph glyph{.position = {10.0f, 5.0f}};
        SDEngine::RenderPipeline::GlyphAtlasEntry entry;
        entry.x = 100;
        entry.y = 200;
        entry.width = 40;
        entry.height = 48;
        entry.texels_per_em = 64.0f;
        entry.top_left = {-0.125f, 0.75f};
        // 変換は既定のまま（Y が上）なので、左上の Y が左下より大きい。
        const std::vector<ExpectedVertex> expected =
            MakeExpectedQuad({{-44.0f, -15.0f}, {0.0f, 48.0f}}, {{-44.0f, 9.0f}, {0.0f, 0.0f}},
                             {{-24.0f, 9.0f}, {40.0f, 0.0f}}, {{-24.0f, -15.0f}, {40.0f, 48.0f}});

        std::vector<UiVertex> plain;
        SDEngine::RenderPipeline::AppendUiGlyph(item, glyph, entry, plain);
        REQUIRE(plain.size() == 6);
        CHECK(HasSamePlaces(plain, expected));
        for (const UiVertex& vertex : plain)
        {
            CHECK(vertex.color == item.color);
            CHECK(vertex.cell == (100u | (200u << 16)));
            CHECK(vertex.cell_size == (40u | (48u << 16)));
        }

        item.clip.enabled = true;
        std::vector<UiVertex> clipped;
        SDEngine::RenderPipeline::AppendUiGlyph(item, glyph, entry, clipped);
        REQUIRE(!clipped.empty());
        CHECK(!HasSamePlaces(clipped, expected));
        for (const UiVertex& vertex : clipped)
        {
            CHECK(vertex.position.x >= -34.0f);
            CHECK(vertex.position.y >= -3.0f);
        }
    }
}
