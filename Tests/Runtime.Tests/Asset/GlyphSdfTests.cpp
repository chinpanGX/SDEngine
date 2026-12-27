#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/GlyphSdf.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Float2;
    using SDEngine::Asset::CreateGlyphSdf;
    using SDEngine::Asset::FontFace;
    using SDEngine::Asset::GlyphOutline;
    using SDEngine::Asset::GlyphSdf;
    using SDEngine::Asset::LoadGlyphOutline;

    // Noto Sans JP の字の番号。
    constexpr uint32_t GLYPH_SPACE = 1;
    constexpr uint32_t GLYPH_KAI = 3893;
    // Shapes.otf の字の番号。
    constexpr uint32_t GLYPH_SHAPES_SQUARE = 1;
    constexpr uint32_t GLYPH_SHAPES_CIRCLE = 2;
    constexpr uint32_t INVALID_GLYPH = 60000;

    std::shared_ptr<const FontFace> LoadFontFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        REQUIRE(stream.is_open());
        const std::vector<char> text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        auto face = FontFace::Create({text.begin(), text.end()});
        REQUIRE(face.has_value());
        return *face;
    }

    const std::shared_ptr<const FontFace>& Noto()
    {
        static const std::shared_ptr<const FontFace> face = LoadFontFile(
            std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / "Runtime/Resources/Fonts/NotoSansJP-Regular.ttf");
        return face;
    }

    const std::shared_ptr<const FontFace>& Shapes()
    {
        static const std::shared_ptr<const FontFace> face =
            LoadFontFile(SDEngine::Tests::TestDataPath("Font/Shapes.otf"));
        return face;
    }

    std::vector<Float2> Rectangle(float left, float bottom, float right, float top)
    {
        return {{left, bottom}, {right, bottom}, {right, top}, {left, top}};
    }

    int At(const GlyphSdf& sdf, uint32_t x, uint32_t y)
    {
        REQUIRE(x < sdf.width);
        REQUIRE(y < sdf.height);
        return sdf.pixels[static_cast<size_t>(y) * sdf.width + x];
    }

    void CheckValue(const GlyphSdf& sdf, uint32_t x, uint32_t y, int expected)
    {
        CAPTURE(x);
        CAPTURE(y);
        CHECK(std::abs(At(sdf, x, y) - expected) <= 1);
    }

    double ToDistance(double value)
    {
        return (value / 255.0 - 0.5) * (2.0 * GlyphSdf::SPREAD);
    }

    // 画像の左上からのテクセルの位置（em の点から）。
    double TexelX(const GlyphSdf& sdf, double em_x)
    {
        return (em_x - sdf.top_left.x) * sdf.texels_per_em;
    }

    double TexelY(const GlyphSdf& sdf, double em_y)
    {
        return (sdf.top_left.y - em_y) * sdf.texels_per_em;
    }

    // 点は em の 1/1000。
    int AtPoint(const GlyphSdf& sdf, double x, double y)
    {
        return At(sdf, static_cast<uint32_t>(TexelX(sdf, x / 1000.0)), static_cast<uint32_t>(TexelY(sdf, y / 1000.0)));
    }

    // シェーダと同じ混ぜ方。位置は、画像の左上からのテクセル。
    double SampleLinear(const GlyphSdf& sdf, double x, double y)
    {
        const double fx = x - 0.5;
        const double fy = y - 0.5;
        const double base_x = std::floor(fx);
        const double base_y = std::floor(fy);
        const auto read = [&sdf](double tx, double ty) {
            const auto cx = static_cast<uint32_t>(std::clamp(tx, 0.0, static_cast<double>(sdf.width - 1)));
            const auto cy = static_cast<uint32_t>(std::clamp(ty, 0.0, static_cast<double>(sdf.height - 1)));
            return static_cast<double>(sdf.pixels[static_cast<size_t>(cy) * sdf.width + cx]);
        };
        const double wx = fx - base_x;
        const double wy = fy - base_y;
        const double top = std::lerp(read(base_x, base_y), read(base_x + 1, base_y), wx);
        const double bottom = std::lerp(read(base_x, base_y + 1), read(base_x + 1, base_y + 1), wx);
        return std::lerp(top, bottom, wy);
    }

    // 中心と半径（テクセル）の円からの、一番大きなずれ。表せる距離の範囲だけを見る。
    double MaxCircleError(const GlyphSdf& sdf, double center, double radius)
    {
        double worst = 0.0;
        for (uint32_t y = 0; y < sdf.height; ++y)
        {
            for (uint32_t x = 0; x < sdf.width; ++x)
            {
                const double expected = radius - std::hypot(x + 0.5 - center, y + 0.5 - center);
                if (std::abs(expected) < GlyphSdf::SPREAD - 0.5)
                {
                    worst = std::max(worst, std::abs(ToDistance(At(sdf, x, y)) - expected));
                }
            }
        }
        return worst;
    }

    GlyphSdf LoadSdf(const FontFace& font, uint32_t glyph_index)
    {
        const auto outline = LoadGlyphOutline(font, glyph_index);
        REQUIRE(outline.has_value());
        return CreateGlyphSdf(*outline);
    }

    // 輪郭の中か（巻き数が 0 でない）。計測の基準に使う。
    bool IsInside(const GlyphOutline& outline, double x, double y)
    {
        int winding = 0;
        for (const auto& contour : outline.contours)
        {
            for (size_t i = 0; i < contour.size(); ++i)
            {
                const Float2 a = contour[i];
                const Float2 b = contour[(i + 1) % contour.size()];
                const bool up = a.y <= y && y < b.y;
                const bool down = b.y <= y && y < a.y;
                if (!up && !down)
                {
                    continue;
                }
                const double cross = a.x + (y - a.y) / (static_cast<double>(b.y) - a.y) * (b.x - a.x);
                if (cross > x)
                {
                    winding += up ? 1 : -1;
                }
            }
        }
        return winding != 0;
    }

    // 1 つの大きさでの、SDF から求めた塗る割合と、輪郭を細かく数えた塗る割合の差の平均。
    double MeasureCoverageError(const GlyphOutline& outline, const GlyphSdf& sdf, double font_size)
    {
        constexpr int SAMPLES = 16;
        const double pixels_per_texel = font_size / sdf.texels_per_em;
        const int width = static_cast<int>(std::ceil(sdf.width * pixels_per_texel));
        const int height = static_cast<int>(std::ceil(sdf.height * pixels_per_texel));
        double total = 0.0;
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                int inside = 0;
                for (int sy = 0; sy < SAMPLES; ++sy)
                {
                    for (int sx = 0; sx < SAMPLES; ++sx)
                    {
                        const double em_x = sdf.top_left.x + (x + (sx + 0.5) / SAMPLES) / font_size;
                        const double em_y = sdf.top_left.y - (y + (sy + 0.5) / SAMPLES) / font_size;
                        inside += IsInside(outline, em_x, em_y) ? 1 : 0;
                    }
                }
                const double reference = static_cast<double>(inside) / (SAMPLES * SAMPLES);
                const double value =
                    SampleLinear(sdf, (x + 0.5) / pixels_per_texel, (y + 0.5) / pixels_per_texel) / 255.0;
                const double coverage =
                    std::clamp((value - 0.5) * (2.0 * GlyphSdf::SPREAD) * pixels_per_texel + 0.5, 0.0, 1.0);
                total += std::abs(coverage - reference);
            }
        }
        return total / (static_cast<double>(width) * height);
    }
}

TEST_SUITE("GlyphSdf")
{
    TEST_CASE("a square has the expected distances")
    {
        const GlyphSdf sdf = CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.5f, 0.5f)}});
        REQUIRE(sdf.width == 36);
        REQUIRE(sdf.height == 36);
        CHECK(sdf.texels_per_em == doctest::Approx(48.0f));
        CHECK(sdf.top_left.x == doctest::Approx(-0.125f));
        CHECK(sdf.top_left.y == doctest::Approx(0.625f));
        CheckValue(sdf, 6, 18, 138);
        CheckValue(sdf, 5, 18, 117);
        CheckValue(sdf, 5, 5, 112);
        CheckValue(sdf, 0, 18, 11);
        CheckValue(sdf, 18, 18, 255);
    }

    TEST_CASE("a circle has the expected distances")
    {
        constexpr int SIDES = 256;
        std::vector<Float2> circle;
        for (int i = 0; i < SIDES; ++i)
        {
            const double angle = 2.0 * std::numbers::pi * i / SIDES;
            circle.push_back(
                {static_cast<float>(0.25 + 0.25 * std::cos(angle)), static_cast<float>(0.25 + 0.25 * std::sin(angle))});
        }
        const GlyphSdf sdf = CreateGlyphSdf({.contours = {circle}});
        REQUIRE(sdf.width == 36);
        REQUIRE(sdf.height == 36);
        CHECK(MaxCircleError(sdf, 18.0, 12.0) <= 0.5);
    }

    TEST_CASE("overlapping contours have no inner edge")
    {
        const GlyphSdf sdf =
            CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.5f, 0.5f), Rectangle(0.25f, 0.0f, 0.75f, 0.5f)}});
        REQUIRE(sdf.width == 48);
        REQUIRE(sdf.height == 36);
        CheckValue(sdf, 18, 18, 255);
    }

    TEST_CASE("partly overlapping edges keep the outline")
    {
        const GlyphSdf sdf =
            CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.5f, 0.5f), Rectangle(0.25f, 0.0f, 0.75f, 0.5f)}});
        REQUIRE(sdf.width == 48);
        REQUIRE(sdf.height == 36);
        CheckValue(sdf, 24, 6, 138);
        CheckValue(sdf, 24, 5, 117);
    }

    TEST_CASE("touching contours have no inner edge")
    {
        const GlyphSdf sdf =
            CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.25f, 0.5f), Rectangle(0.25f, 0.0f, 0.5f, 0.25f)}});
        REQUIRE(sdf.width == 36);
        REQUIRE(sdf.height == 36);
        CheckValue(sdf, 18, 24, 244);
        CheckValue(sdf, 18, 12, 117);
    }

    TEST_CASE("a thin stroke is kept")
    {
        const GlyphSdf sdf = CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.002f, 0.5f)}});
        REQUIRE(sdf.width == 13);
        REQUIRE(sdf.height == 36);
        CheckValue(sdf, 5, 18, 117);
        CheckValue(sdf, 6, 18, 119);
    }

    TEST_CASE("a hole is outside")
    {
        const GlyphSdf sdf = LoadSdf(*Noto(), GLYPH_KAI);
        REQUIRE(sdf.width > 0);
        CHECK(AtPoint(sdf, 120, 400) > 128);
        CHECK(AtPoint(sdf, 495, 10) > 128);
        CHECK(AtPoint(sdf, 340, 385) > 128);
        CHECK(AtPoint(sdf, 495, 385) < 128);
        CHECK(AtPoint(sdf, 230, 385) < 128);
    }

    TEST_CASE("overlapping strokes of a real glyph have no inner edge")
    {
        const GlyphSdf sdf = LoadSdf(*Noto(), GLYPH_KAI);
        REQUIRE(sdf.width > 0);
        const double distance = ToDistance(SampleLinear(sdf, TexelX(sdf, 0.142), TexelY(sdf, 0.010)));
        CHECK(std::abs(distance - 1.87) <= 0.5);
    }

    TEST_CASE("a wide glyph is scaled into the cell")
    {
        const uint32_t glyph_index = Noto()->GetGlyphIndex(U'\u2E3A');
        REQUIRE(glyph_index != 0);
        const GlyphSdf sdf = LoadSdf(*Noto(), glyph_index);
        REQUIRE(sdf.width > 0);
        CHECK(sdf.width <= GlyphSdf::MAX_SIZE);
        CHECK(sdf.height <= GlyphSdf::MAX_SIZE);
        CHECK(sdf.texels_per_em < static_cast<float>(GlyphSdf::TEXELS_PER_EM));
        CHECK(std::ranges::any_of(sdf.pixels, [](uint8_t value) { return value > 128; }));
    }

    TEST_CASE("every wide outline fits the cell")
    {
        constexpr std::array<float, 9> LENGTHS = {1.1f, 1.3f, 1.7f, 1.9f, 2.1f, 2.3f, 2.7f, 2.9f, 3.1f};
        for (const float length : LENGTHS)
        {
            CAPTURE(length);
            const GlyphSdf wide = CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, length, 0.3f)}});
            CHECK(wide.width == GlyphSdf::MAX_SIZE);
            CHECK(wide.height <= GlyphSdf::MAX_SIZE);
            CHECK(wide.height > 0);
            const GlyphSdf tall = CreateGlyphSdf({.contours = {Rectangle(0.0f, 0.0f, 0.3f, length)}});
            CHECK(tall.height == GlyphSdf::MAX_SIZE);
            CHECK(tall.width <= GlyphSdf::MAX_SIZE);
            CHECK(tall.width > 0);
        }
    }

    TEST_CASE("a cff square has the expected distances")
    {
        const GlyphSdf sdf = LoadSdf(*Shapes(), GLYPH_SHAPES_SQUARE);
        REQUIRE(sdf.width == 41);
        REQUIRE(sdf.height == 41);
        CHECK(sdf.texels_per_em == doctest::Approx(48.0f));
        CHECK(std::abs(sdf.top_left.x - 0.075f) <= 0.001f);
        CHECK(std::abs(sdf.top_left.y - 0.725f) <= 0.001f);
        CheckValue(sdf, 6, 20, 138);
        CheckValue(sdf, 5, 20, 117);
        CheckValue(sdf, 20, 6, 138);
        CheckValue(sdf, 20, 5, 117);
        CheckValue(sdf, 34, 20, 134);
        CheckValue(sdf, 35, 20, 113);
        CheckValue(sdf, 20, 34, 134);
        CheckValue(sdf, 20, 35, 113);
        CheckValue(sdf, 20, 20, 255);
    }

    TEST_CASE("a cff circle has the expected distances")
    {
        const GlyphSdf sdf = LoadSdf(*Shapes(), GLYPH_SHAPES_CIRCLE);
        REQUIRE(sdf.width == 41);
        REQUIRE(sdf.height == 41);
        CHECK(std::abs(sdf.top_left.x - 0.075f) <= 0.001f);
        CHECK(std::abs(sdf.top_left.y - 0.725f) <= 0.001f);
        CHECK(MaxCircleError(sdf, 20.4, 14.4) <= 0.5);
    }

    TEST_CASE("a space has no image")
    {
        const GlyphSdf sdf = LoadSdf(*Noto(), GLYPH_SPACE);
        CHECK(sdf.width == 0);
        CHECK(sdf.height == 0);
    }

    TEST_CASE("an invalid glyph index is an error")
    {
        CHECK_FALSE(LoadGlyphOutline(*Noto(), INVALID_GLYPH).has_value());
    }

    // TEXELS_PER_EM を決めるための計測。値を書き換えて Release でビルドし、--no-skip で動かす。
    TEST_CASE("child: measure glyph sdf sizes" * doctest::skip())
    {
        constexpr std::u32string_view TEXT = U"あ漢回鬱国語永Aag8";
        constexpr std::array<double, 4> FONT_SIZES = {12.0, 16.0, 32.0, 96.0};
        constexpr int REPEAT = 5;
        constexpr uint32_t PAGE_SIZE = 2048;
        constexpr uint32_t GLYPH_COUNT = 2500;

        std::array<double, 4> errors = {};
        double total_seconds = 0.0;
        double max_seconds = 0.0;
        for (const char32_t code_point : TEXT)
        {
            const auto outline = LoadGlyphOutline(*Noto(), Noto()->GetGlyphIndex(code_point));
            REQUIRE(outline.has_value());
            GlyphSdf sdf;
            for (int i = 0; i < REPEAT; ++i)
            {
                const auto start = std::chrono::steady_clock::now();
                sdf = CreateGlyphSdf(*outline);
                const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                total_seconds += seconds;
                max_seconds = std::max(max_seconds, seconds);
            }
            REQUIRE(sdf.width > 0);
            for (size_t i = 0; i < FONT_SIZES.size(); ++i)
            {
                errors[i] += MeasureCoverageError(*outline, sdf, FONT_SIZES[i]) / static_cast<double>(TEXT.size());
            }
        }
        const uint32_t per_side = PAGE_SIZE / GlyphSdf::MAX_SIZE;
        const uint32_t pages = (GLYPH_COUNT + per_side * per_side - 1) / (per_side * per_side);
        const double mean_error = (errors[0] + errors[1] + errors[2] + errors[3]) / 4.0;
        MESSAGE(std::format("TEXELS_PER_EM {}: 誤差 12px {:.5f}, 16px {:.5f}, 32px {:.5f}, 96px {:.5f}, 平均 {:.5f}; "
                            "生成 平均 {:.3f} ms, 最大 {:.3f} ms; 2500 字 {} MB",
                            GlyphSdf::TEXELS_PER_EM, errors[0], errors[1], errors[2], errors[3], mean_error,
                            total_seconds * 1000.0 / (REPEAT * static_cast<double>(TEXT.size())), max_seconds * 1000.0,
                            pages * 4));
    }
}
