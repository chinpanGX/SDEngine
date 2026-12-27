#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Asset/Font/FontLibrary.h"
#include "Asset/Font/TextLayout.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Common/TestGuid.h"
#include "Runtime/UiTextCache.h"
#include "Scene/UI/Text.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::UiTextCache;
    using SDEngine::Vector2;
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Scene::Text;
    using SDEngine::Tests::TestGuid;

    constexpr std::string_view FONT_PATH = "Assets/Fonts/Shapes.otf";
    constexpr std::string_view FONT_GUID = "0123456789abcdef0123456789abcdef";
    constexpr Vector2 RECT_SIZE{200.0f, 60.0f};

    std::filesystem::path RepositoryPath(std::string_view relative)
    {
        return std::filesystem::path(SDENGINE_TESTS_DIR) / ".." / std::filesystem::path(relative);
    }

    std::vector<char> ReadBytes(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        REQUIRE(stream.is_open());
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    // Assets/ に図形のフォントを 1 つ持つプロジェクト。空の参照は、内蔵のフォントになる。
    struct CacheFixture
    {
        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::optional<SDEngine::Asset::FontLibrary> fonts;
        UiTextCache cache;
        SDEngine::Guid entity = TestGuid(1);

        CacheFixture()
        {
            this->WriteFont(ReadBytes(std::filesystem::path(SDEngine::Tests::TestDataPath("Font/Shapes.otf"))));
            SDEngine::Tests::WriteTextFile(this->directory.GetPath() / (std::string(FONT_PATH) + ".meta"),
                                           "fileFormatVersion: 2\nguid: " + std::string(FONT_GUID) +
                                               "\nTrueTypeFontImporter:\n  userData: \"\"\n");
            this->registry.Scan(this->directory.GetPath());
            this->fonts.emplace(this->registry, this->directory.GetPath(), RepositoryPath("Runtime/Resources"));
        }

        void WriteFont(const std::vector<char>& bytes) const
        {
            const std::filesystem::path file = this->directory.GetPath() / std::filesystem::path(FONT_PATH);
            std::filesystem::create_directories(file.parent_path());
            std::ofstream stream(file, std::ios::binary | std::ios::trunc);
            stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            REQUIRE(stream.good());
        }

        [[nodiscard]] static AssetRef ShapesFont()
        {
            return AssetRef{.guid = AssetGuid::Parse(FONT_GUID)->GetGuid(), .file_id = 0};
        }

        // 1 フレームに 1 回の Find。
        std::shared_ptr<const SDEngine::Asset::TextLayoutResult> Frame(const Text& text, Vector2 size = RECT_SIZE)
        {
            this->cache.BeginFrame();
            auto layout = this->cache.Find(this->entity, text, size, *this->fonts);
            this->cache.EndFrame();
            return layout;
        }
    };

    Text MakeText()
    {
        Text text;
        text.text = "あ漢字Ag8";
        text.font_size = 20.0f;
        return text;
    }
}

TEST_CASE("ui text cache: same value is laid out once")
{
    CacheFixture fixture;
    const Text text = MakeText();
    const auto first = fixture.Frame(text);
    REQUIRE(first != nullptr);
    CHECK(first->glyphs.size() == 6);
    for (int32_t index = 0; index < 9; ++index)
    {
        CHECK(fixture.Frame(text) == first);
    }
    CHECK(fixture.cache.GetLayoutCount() == 1);
}

TEST_CASE("ui text cache: each layout input causes one relayout")
{
    CacheFixture fixture;
    Text text = MakeText();
    Vector2 size = RECT_SIZE;
    REQUIRE(fixture.Frame(text, size) != nullptr);
    uint32_t expected = 1;
    REQUIRE(fixture.cache.GetLayoutCount() == expected);

    const auto check = [&](const char* name) {
        CAPTURE(name);
        REQUIRE(fixture.Frame(text, size) != nullptr);
        CHECK(fixture.cache.GetLayoutCount() == ++expected);
        // 変えた値を覚えていないと、次のフレームでも並べ直す。
        REQUIRE(fixture.Frame(text, size) != nullptr);
        CHECK(fixture.cache.GetLayoutCount() == expected);
    };
    text.text = "あ漢字Ag9";
    check("text");
    text.font = CacheFixture::ShapesFont();
    check("font");
    text.font_size = 24.0f;
    check("font_size");
    size.x = 180.0f;
    check("width");
    size.y = 50.0f;
    check("height");
    text.horizontal_alignment = SDEngine::Scene::TextHorizontalAlignment::Center;
    check("horizontal_alignment");
    text.vertical_alignment = SDEngine::Scene::TextVerticalAlignment::Bottom;
    check("vertical_alignment");
    text.wrap = false;
    check("wrap");
    text.overflow = SDEngine::Scene::TextOverflow::Truncate;
    check("overflow");
    text.line_spacing = 1.5f;
    check("line_spacing");
}

TEST_CASE("ui text cache: color does not relayout")
{
    CacheFixture fixture;
    Text text = MakeText();
    const auto first = fixture.Frame(text);
    REQUIRE(first != nullptr);
    text.color = {1.0f, 0.0f, 0.0f, 0.5f};
    text.raycast_target = false;
    CHECK(fixture.Frame(text) == first);
    CHECK(fixture.cache.GetLayoutCount() == 1);
}

TEST_CASE("ui text cache: unused entries are removed")
{
    CacheFixture fixture;
    const Text text = MakeText();
    REQUIRE(fixture.Frame(text) != nullptr);
    fixture.cache.BeginFrame();
    fixture.cache.EndFrame();
    REQUIRE(fixture.Frame(text) != nullptr);
    CHECK(fixture.cache.GetLayoutCount() == 2);
}

TEST_CASE("ui text cache: replaced font is laid out again")
{
    CacheFixture fixture;
    Text text = MakeText();
    text.font = CacheFixture::ShapesFont();
    const auto first = fixture.Frame(text);
    REQUIRE(first != nullptr);
    REQUIRE(fixture.cache.GetLayoutCount() == 1);

    fixture.WriteFont(ReadBytes(RepositoryPath("Runtime/Resources/Fonts/NotoSansJP-Regular.ttf")));
    const std::array changed = {*AssetGuid::Parse(FONT_GUID)};
    fixture.fonts->Update(changed);

    const auto second = fixture.Frame(text);
    REQUIRE(second != nullptr);
    CHECK(second != first);
    CHECK(fixture.cache.GetLayoutCount() == 2);
}

TEST_CASE("ui text cache: steady frame does not allocate")
{
    CacheFixture fixture;
    const Text text = MakeText();
    REQUIRE(fixture.Frame(text) != nullptr);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t index = 0; index < 5; ++index)
    {
        fixture.cache.BeginFrame();
        // 戻り値を持つ変数を置かない（shared_ptr の写しは確保しない）。
        const bool is_found = fixture.cache.Find(fixture.entity, text, RECT_SIZE, *fixture.fonts) != nullptr;
        fixture.cache.EndFrame();
        REQUIRE(is_found);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
}

namespace
{
    // 幅 100 で折り返す長さの文。
    Text MakeLongText()
    {
        Text text = MakeText();
        text.text = "あ漢字Ag8あ漢字Ag8あ漢字Ag8";
        return text;
    }

    // 控えを通さずに、同じ値で並べた結果。
    SDEngine::Asset::TextLayoutResult LayoutDirectly(CacheFixture& fixture, const Text& text, float width, bool wrap)
    {
        SDEngine::Asset::TextLayouter layouter;
        auto result = layouter.Layout(
            text.text, SDEngine::Asset::TextLayoutDesc{.font = fixture.fonts->Resolve(text.font),
                                                       .fallback_font = fixture.fonts->Resolve(AssetRef{}),
                                                       .font_size = text.font_size,
                                                       .width = width,
                                                       .height = 0.0f,
                                                       .wrap = wrap,
                                                       .line_spacing = text.line_spacing});
        REQUIRE(result.has_value());
        return std::move(*result);
    }

    // 本番と同じ順の 1 フレーム。配置が測ってから、抽出が並べる。
    void MeasuredFrame(CacheFixture& fixture, const Text& text, bool measure)
    {
        if (measure)
        {
            CHECK(fixture.cache.MeasureHeight(fixture.entity, text, 100.0f, *fixture.fonts) > 0.0f);
        }
        fixture.cache.BeginFrame();
        CHECK(fixture.cache.Find(fixture.entity, text, RECT_SIZE, *fixture.fonts) != nullptr);
        fixture.cache.EndFrame();
    }
}

TEST_CASE("ui text cache: measured size matches the layouter")
{
    CacheFixture fixture;
    const Text text = MakeLongText();
    const auto expected = LayoutDirectly(fixture, text, 100.0f, true);
    REQUIRE(expected.line_count >= 2);
    REQUIRE(expected.preferred_size.x > 100.0f);

    CHECK(fixture.cache.MeasureWidth(fixture.entity, text, *fixture.fonts) ==
          doctest::Approx(expected.preferred_size.x));
    CHECK(fixture.cache.MeasureHeight(fixture.entity, text, 100.0f, *fixture.fonts) ==
          doctest::Approx(expected.preferred_size.y));
    CHECK(fixture.cache.GetMeasureCount() == 2);
    CHECK(fixture.cache.GetLayoutCount() == 0);
}

TEST_CASE("ui text cache: assigned preferred width keeps one line")
{
    CacheFixture fixture;
    const Text text = MakeLongText();
    const auto one_line = LayoutDirectly(fixture, text, 0.0f, false);
    REQUIRE(one_line.line_count == 1);

    const float width = fixture.cache.MeasureWidth(fixture.entity, text, *fixture.fonts);
    CHECK(fixture.cache.MeasureHeight(fixture.entity, text, width, *fixture.fonts) ==
          doctest::Approx(one_line.preferred_size.y));
}

TEST_CASE("ui text cache: measuring does not disturb the layout")
{
    CacheFixture fixture;
    const Text text = MakeLongText();
    for (int32_t frame = 0; frame < 10; ++frame)
    {
        MeasuredFrame(fixture, text, true);
    }
    CHECK(fixture.cache.GetLayoutCount() == 1);
    CHECK(fixture.cache.GetMeasureCount() == 1);
}

TEST_CASE("ui text cache: unused measurements are dropped")
{
    CacheFixture fixture;
    const Text text = MakeLongText();
    MeasuredFrame(fixture, text, true);
    MeasuredFrame(fixture, text, false);
    CHECK(fixture.cache.GetMeasureCount() == 1);
    MeasuredFrame(fixture, text, true);
    CHECK(fixture.cache.GetMeasureCount() == 2);
    CHECK(fixture.cache.GetLayoutCount() == 1);
}

TEST_CASE("ui text cache: measuring without a font returns zero")
{
    SDEngine::Tests::TemporaryDirectory directory;
    SDEngine::Asset::AssetRegistry registry;
    // 内蔵のフォントの無いフォルダ。
    SDEngine::Asset::FontLibrary fonts(registry, directory.GetPath(), directory.GetPath());
    UiTextCache cache;
    const Text text = MakeLongText();
    CHECK(cache.MeasureWidth(TestGuid(1), text, fonts) == 0.0f);
    CHECK(cache.MeasureHeight(TestGuid(1), text, 100.0f, fonts) == 0.0f);
    CHECK(cache.GetMeasureCount() == 0);
}

TEST_CASE("ui text cache: measure inputs")
{
    CacheFixture fixture;
    Text text = MakeLongText();
    float width = 100.0f;
    uint32_t expected = 0;
    const auto measure = [&] { return fixture.cache.MeasureHeight(fixture.entity, text, width, *fixture.fonts); };
    const auto check_remeasured = [&](const char* name) {
        CAPTURE(name);
        static_cast<void>(measure());
        ++expected;
        CHECK(fixture.cache.GetMeasureCount() == expected);
        static_cast<void>(measure());
        CHECK(fixture.cache.GetMeasureCount() == expected);
    };
    const auto check_kept = [&](const char* name) {
        CAPTURE(name);
        static_cast<void>(measure());
        CHECK(fixture.cache.GetMeasureCount() == expected);
    };

    check_remeasured("first");
    text.text += "あ";
    check_remeasured("text");
    text.font = CacheFixture::ShapesFont();
    check_remeasured("font");
    text.font_size = 24.0f;
    check_remeasured("font_size");
    text.line_spacing = 1.5f;
    check_remeasured("line_spacing");
    width = 80.0f;
    check_remeasured("width");
    text.wrap = false;
    check_remeasured("wrap");

    text.horizontal_alignment = SDEngine::Scene::TextHorizontalAlignment::Right;
    text.vertical_alignment = SDEngine::Scene::TextVerticalAlignment::Bottom;
    check_kept("alignment");
    text.overflow = SDEngine::Scene::TextOverflow::Ellipsis;
    check_kept("overflow");
    text.color = {1.0f, 0.0f, 0.0f, 0.5f};
    check_kept("color");
    // 折り返さないときは、幅は高さに効かない。
    width = 300.0f;
    check_kept("width without wrap");

    // 幅は、高さとは別に 1 回だけ測る。
    static_cast<void>(fixture.cache.MeasureWidth(fixture.entity, text, *fixture.fonts));
    static_cast<void>(fixture.cache.MeasureWidth(fixture.entity, text, *fixture.fonts));
    CHECK(fixture.cache.GetMeasureCount() == expected + 1);
}
