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
