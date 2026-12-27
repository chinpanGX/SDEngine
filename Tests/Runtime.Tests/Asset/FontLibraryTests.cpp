#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <dwrite.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/Font/FontFace.h"
#include "Asset/Font/FontLibrary.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Log.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::AssetRegistry;
    using SDEngine::Asset::BuiltinAssets;
    using SDEngine::Asset::FontFace;
    using SDEngine::Asset::FontLibrary;

    constexpr std::string_view FONT_PATH = "Assets/Fonts/Title.ttf";
    constexpr std::string_view FONT_GUID = "0123456789abcdef0123456789abcdef";
    constexpr float METRICS_TOLERANCE = 0.0001f;
    // Noto Sans JP の字の番号。「가」（ハングル）は入っていない。
    constexpr uint32_t NOTO_GLYPH_LATIN_A = 34;
    constexpr uint32_t NOTO_GLYPH_HIRAGANA_A = 1203;
    constexpr size_t NOTO_HALF_SIZE = 2865714;
    // 読み直しをあきらめるまでの Update の回数（最初の 1 回と、再試行の 120 回）。
    constexpr int32_t UPDATE_COUNT_UNTIL_GIVE_UP = 121;

    std::filesystem::path RepositoryPath(std::string_view relative)
    {
        return std::filesystem::path(SDENGINE_TESTS_DIR) / ".." /
               std::filesystem::path(std::u8string(relative.begin(), relative.end()));
    }

    std::vector<uint8_t> ReadBytes(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        REQUIRE(stream.is_open());
        const std::vector<char> text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        return {text.begin(), text.end()};
    }

    const std::vector<uint8_t>& Noto()
    {
        static const std::vector<uint8_t> bytes =
            ReadBytes(RepositoryPath("Editor/Editor/Fonts/NotoSansJP-Regular.ttf"));
        return bytes;
    }

    // 「A」があり、「あ」が無いフォント。
    const std::vector<uint8_t>& Symbols()
    {
        static const std::vector<uint8_t> bytes =
            ReadBytes(RepositoryPath("Editor/Editor/Fonts/MaterialSymbolsOutlined.ttf"));
        return bytes;
    }

    std::vector<uint8_t> Text(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    std::vector<uint8_t> Head(const std::vector<uint8_t>& bytes, size_t size)
    {
        return {bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size)};
    }

    AssetGuid Guid(std::string_view text)
    {
        return *AssetGuid::Parse(text);
    }

    AssetRef Reference(std::string_view guid_text)
    {
        return AssetRef{.guid = Guid(guid_text).GetGuid(), .file_id = 0};
    }

    // Asset のカテゴリの警告とエラーを数える。ほかのテストのログが混ざらないよう、作ってから壊すまでだけ数える。
    class LogCounter
    {
      public:
        LogCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category != "Asset")
                {
                    return;
                }
                const std::scoped_lock lock(this->mutex);
                (entry.level == SDEngine::LogLevel::Error ? this->errors : this->warnings).push_back(entry.message);
            });
        }

        ~LogCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        LogCounter(const LogCounter&) = delete;
        LogCounter& operator=(const LogCounter&) = delete;

        [[nodiscard]] std::vector<std::string> GetWarnings()
        {
            const std::scoped_lock lock(this->mutex);
            return this->warnings;
        }

        [[nodiscard]] std::vector<std::string> GetErrors()
        {
            const std::scoped_lock lock(this->mutex);
            return this->errors;
        }

      private:
        SDEngine::LogSinkHandle handle = 0;
        std::mutex mutex;
        std::vector<std::string> warnings;
        std::vector<std::string> errors;
    };

    struct Project
    {
        [[nodiscard]] std::filesystem::path Full(std::string_view relative) const
        {
            return this->directory.GetPath() / std::filesystem::path(std::u8string(relative.begin(), relative.end()));
        }

        // 上書きが成功したら true（使用中のフォントのファイルを、開いたままにしていないことも確かめる）。
        [[nodiscard]] bool Write(std::string_view relative, std::span<const uint8_t> bytes) const
        {
            std::filesystem::create_directories(this->Full(relative).parent_path());
            std::ofstream stream(this->Full(relative), std::ios::binary | std::ios::trunc);
            stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            stream.flush();
            return stream.good();
        }

        void WriteMeta(std::string_view asset, std::string_view guid) const
        {
            SDEngine::Tests::WriteTextFile(this->Full(std::string(asset) + ".meta"),
                                           "fileFormatVersion: 2\nguid: " + std::string(guid) +
                                               "\nTrueTypeFontImporter:\n  userData: \"\"\n");
        }

        void Put(std::string_view relative, std::span<const uint8_t> bytes, std::string_view guid) const
        {
            REQUIRE(this->Write(relative, bytes));
            this->WriteMeta(relative, guid);
        }

        [[nodiscard]] FontLibrary MakeLibrary()
        {
            this->registry.Scan(this->directory.GetPath());
            return FontLibrary(this->registry, this->directory.GetPath(), RepositoryPath("Runtime/Resources"));
        }

        SDEngine::Tests::TemporaryDirectory directory;
        AssetRegistry registry;
    };

    void Update(FontLibrary& library, std::string_view guid_text)
    {
        const std::array changed = {Guid(guid_text)};
        library.Update(changed);
    }

    void UpdateWithoutChanges(FontLibrary& library, int32_t count)
    {
        for (int32_t index = 0; index < count; ++index)
        {
            library.Update({});
        }
    }
}

TEST_SUITE("FontLibrary")
{
    TEST_CASE("a font is loaded from its guid")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();

        const auto face = library.Find(Reference(FONT_GUID));

        REQUIRE(face.has_value());
        CHECK((*face)->GetGlyphIndex(U'A') == NOTO_GLYPH_LATIN_A);
        CHECK((*face)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
        CHECK((*face)->GetGlyphIndex(U'가') == 0);
        CHECK(std::abs((*face)->GetMetrics().ascent - 1.160f) <= METRICS_TOLERANCE);
        CHECK(std::abs((*face)->GetMetrics().descent - 0.288f) <= METRICS_TOLERANCE);
        CHECK(std::abs((*face)->GetMetrics().line_gap) <= METRICS_TOLERANCE);
    }

    // Shapes.otf は Tests/Data/Font/make_shapes_font.py で作った、CFF の輪郭のフォント。
    TEST_CASE("an otf font with cff outlines is loaded from its guid")
    {
        Project project;
        const std::string shapes = SDEngine::Tests::TestDataPath("Font/Shapes.otf");
        project.Put("Assets/Fonts/Shapes.otf",
                    ReadBytes(std::filesystem::path(std::u8string(shapes.begin(), shapes.end()))), FONT_GUID);
        FontLibrary library = project.MakeLibrary();

        const auto face = library.Find(Reference(FONT_GUID));

        REQUIRE(face.has_value());
        CHECK((*face)->GetGlyphIndex(U'■') == 1);
        CHECK((*face)->GetGlyphIndex(U'●') == 2);
        CHECK((*face)->GetGlyphIndex(U'A') == 0);
        CHECK(std::abs((*face)->GetMetrics().ascent - 0.8f) <= METRICS_TOLERANCE);
        CHECK(std::abs((*face)->GetMetrics().descent - 0.2f) <= METRICS_TOLERANCE);
        CHECK(std::abs((*face)->GetMetrics().line_gap) <= METRICS_TOLERANCE);
    }

    TEST_CASE("the same reference returns the same face")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();

        const auto first = library.Find(Reference(FONT_GUID));
        const auto second = library.Find(Reference(FONT_GUID));

        REQUIRE(first.has_value());
        REQUIRE(second.has_value());
        CHECK((*first)->GetId() == (*second)->GetId());
    }

    TEST_CASE("the builtin font is available without any asset")
    {
        Project project;
        FontLibrary library = project.MakeLibrary();

        const auto from_empty = library.Find(AssetRef{});
        const auto from_builtin = library.Find(BuiltinAssets::GetDefaultFont());

        REQUIRE(from_empty.has_value());
        REQUIRE(from_builtin.has_value());
        CHECK((*from_empty)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
        CHECK((*from_builtin)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
    }

    TEST_CASE("broken files return an error without crashing")
    {
        struct Input
        {
            std::string_view path;
            std::string_view guid;
            std::vector<uint8_t> bytes;
        };
        const std::array inputs = {
            Input{"Assets/Fonts/Empty.ttf", "000000000000000000000000000000a1", {}},
            Input{"Assets/Fonts/Text.ttf", "000000000000000000000000000000a2", Text("not a font")},
            Input{"Assets/Fonts/Head.ttf", "000000000000000000000000000000a3", Head(Noto(), 1000)},
            Input{"Assets/Fonts/Half.ttf", "000000000000000000000000000000a4", Head(Noto(), NOTO_HALF_SIZE)},
            Input{"Assets/Fonts/Cut.ttf", "000000000000000000000000000000a5", Head(Noto(), Noto().size() - 1)},
        };
        Project project;
        for (const Input& input : inputs)
        {
            project.Put(input.path, input.bytes, input.guid);
        }
        FontLibrary library = project.MakeLibrary();
        LogCounter log;

        for (const Input& input : inputs)
        {
            INFO(input.path);
            const size_t warnings_before = log.GetWarnings().size();

            const auto first = library.Find(Reference(input.guid));
            const auto second = library.Find(Reference(input.guid));
            const auto resolved = library.Resolve(Reference(input.guid));

            REQUIRE_FALSE(first.has_value());
            CHECK(first.error() == DWRITE_E_FILEFORMAT);
            REQUIRE_FALSE(second.has_value());
            CHECK(second.error() == DWRITE_E_FILEFORMAT);
            REQUIRE(resolved != nullptr);
            CHECK(resolved->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
            const auto warnings = log.GetWarnings();
            REQUIRE(warnings.size() == warnings_before + 1);
            CHECK(warnings.back().find(input.path) != std::string::npos);
        }
        CHECK(log.GetErrors().empty());
    }

    TEST_CASE("a font collection is rejected")
    {
        // .ttc の見出し（ttcf、版 1.0、フォントの数 1、1 つ目の位置 16）を前に付け、表の位置を 16 ずらす。
        constexpr size_t HEADER_SIZE = 16;
        const std::vector<uint8_t>& noto = Noto();
        std::vector<uint8_t> collection = {'t', 't', 'c', 'f', 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, HEADER_SIZE};
        collection.insert(collection.end(), noto.begin(), noto.end());
        const size_t table_count = (static_cast<size_t>(noto[4]) << 8) | noto[5];
        for (size_t index = 0; index < table_count; ++index)
        {
            uint8_t* field = collection.data() + HEADER_SIZE + 12 + 16 * index + 8;
            const uint32_t offset = ((static_cast<uint32_t>(field[0]) << 24) | (static_cast<uint32_t>(field[1]) << 16) |
                                     (static_cast<uint32_t>(field[2]) << 8) | field[3]) +
                                    static_cast<uint32_t>(HEADER_SIZE);
            field[0] = static_cast<uint8_t>(offset >> 24);
            field[1] = static_cast<uint8_t>(offset >> 16);
            field[2] = static_cast<uint8_t>(offset >> 8);
            field[3] = static_cast<uint8_t>(offset);
        }
        Project project;
        project.Put(FONT_PATH, collection, FONT_GUID);
        FontLibrary library = project.MakeLibrary();

        const auto face = library.Find(Reference(FONT_GUID));

        REQUIRE_FALSE(face.has_value());
        CHECK(face.error() == DWRITE_E_FILEFORMAT);
    }

    TEST_CASE("a missing guid falls back to the builtin font")
    {
        Project project;
        FontLibrary library = project.MakeLibrary();
        LogCounter log;

        const auto first = library.Find(Reference(FONT_GUID));
        const auto second = library.Find(Reference(FONT_GUID));
        const auto resolved = library.Resolve(Reference(FONT_GUID));

        CHECK_FALSE(first.has_value());
        CHECK_FALSE(second.has_value());
        REQUIRE(resolved != nullptr);
        CHECK(resolved->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
        const auto warnings = log.GetWarnings();
        REQUIRE(warnings.size() == 1);
        CHECK(warnings[0].find(FONT_GUID) != std::string::npos);
    }

    TEST_CASE("replacing a used font gives a new face and keeps the old one")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        const auto old_face = library.Find(Reference(FONT_GUID));
        REQUIRE(old_face.has_value());

        REQUIRE(project.Write(FONT_PATH, Symbols()));
        Update(library, FONT_GUID);

        const auto new_face = library.Find(Reference(FONT_GUID));
        REQUIRE(new_face.has_value());
        CHECK((*new_face)->GetId() != (*old_face)->GetId());
        CHECK((*new_face)->GetGlyphIndex(U'あ') == 0);
        CHECK((*new_face)->GetGlyphIndex(U'A') != 0);
        CHECK((*old_face)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
    }

    TEST_CASE("a broken replacement keeps the previous font")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        const auto old_face = library.Find(Reference(FONT_GUID));
        REQUIRE(old_face.has_value());
        LogCounter log;

        REQUIRE(project.Write(FONT_PATH, Text("broken")));
        Update(library, FONT_GUID);
        UpdateWithoutChanges(library, UPDATE_COUNT_UNTIL_GIVE_UP - 2);
        CHECK(log.GetWarnings().empty());
        UpdateWithoutChanges(library, 1);

        const auto kept = library.Find(Reference(FONT_GUID));
        REQUIRE(kept.has_value());
        CHECK((*kept)->GetId() == (*old_face)->GetId());
        CHECK(log.GetWarnings().size() == 1);
        // あきらめたあとは、読み直さない。
        UpdateWithoutChanges(library, UPDATE_COUNT_UNTIL_GIVE_UP);
        CHECK(log.GetWarnings().size() == 1);

        REQUIRE(project.Write(FONT_PATH, Symbols()));
        Update(library, FONT_GUID);

        const auto replaced = library.Find(Reference(FONT_GUID));
        REQUIRE(replaced.has_value());
        CHECK((*replaced)->GetId() != (*old_face)->GetId());
    }

    TEST_CASE("a truncated replacement keeps the previous font")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        const auto old_face = library.Find(Reference(FONT_GUID));
        REQUIRE(old_face.has_value());
        LogCounter log;

        REQUIRE(project.Write(FONT_PATH, Head(Noto(), NOTO_HALF_SIZE)));
        Update(library, FONT_GUID);

        const auto during = library.Find(Reference(FONT_GUID));
        REQUIRE(during.has_value());
        CHECK((*during)->GetId() == (*old_face)->GetId());

        REQUIRE(project.Write(FONT_PATH, Noto()));
        Update(library, FONT_GUID);
        // 同じ中身に戻ったので、再試行もやめる。
        UpdateWithoutChanges(library, UPDATE_COUNT_UNTIL_GIVE_UP);

        const auto after = library.Find(Reference(FONT_GUID));
        REQUIRE(after.has_value());
        CHECK((*after)->GetId() == (*old_face)->GetId());
        CHECK(log.GetWarnings().empty());
    }

    TEST_CASE("a missing builtin font returns an error and a null face")
    {
        Project project;
        SDEngine::Tests::TemporaryDirectory empty_resources;
        project.registry.Scan(project.directory.GetPath());
        FontLibrary library(project.registry, project.directory.GetPath(), empty_resources.GetPath());
        LogCounter log;

        CHECK_FALSE(library.Find(AssetRef{}).has_value());
        CHECK_FALSE(library.Find(AssetRef{}).has_value());
        CHECK(library.Resolve(AssetRef{}) == nullptr);
        CHECK(library.Resolve(AssetRef{}) == nullptr);

        CHECK(log.GetErrors().size() == 1);
    }

    TEST_CASE("a failed font is loaded after its file is fixed")
    {
        Project project;
        project.Put(FONT_PATH, Text("broken"), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        REQUIRE_FALSE(library.Find(Reference(FONT_GUID)).has_value());

        REQUIRE(project.Write(FONT_PATH, Noto()));
        Update(library, FONT_GUID);

        const auto face = library.Find(Reference(FONT_GUID));
        REQUIRE(face.has_value());
        CHECK((*face)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
    }

    TEST_CASE("a font is loaded after its meta arrives")
    {
        Project project;
        REQUIRE(project.Write(FONT_PATH, Noto()));
        FontLibrary library = project.MakeLibrary();
        REQUIRE_FALSE(library.Find(Reference(FONT_GUID)).has_value());

        project.WriteMeta(FONT_PATH, FONT_GUID);
        REQUIRE(project.registry.Rescan());
        Update(library, FONT_GUID);

        const auto face = library.Find(Reference(FONT_GUID));
        REQUIRE(face.has_value());
        CHECK((*face)->GetGlyphIndex(U'あ') == NOTO_GLYPH_HIRAGANA_A);
    }

    TEST_CASE("an unused font in the changed list is not read")
    {
        Project project;
        project.Put(FONT_PATH, Text("broken"), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        LogCounter log;

        Update(library, FONT_GUID);
        UpdateWithoutChanges(library, UPDATE_COUNT_UNTIL_GIVE_UP);
        CHECK(log.GetWarnings().empty());

        CHECK_FALSE(library.Find(Reference(FONT_GUID)).has_value());
        CHECK(log.GetWarnings().size() == 1);
    }

    TEST_CASE("writing the same content keeps the face")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        const auto old_face = library.Find(Reference(FONT_GUID));
        REQUIRE(old_face.has_value());

        REQUIRE(project.Write(FONT_PATH, Noto()));
        Update(library, FONT_GUID);

        const auto face = library.Find(Reference(FONT_GUID));
        REQUIRE(face.has_value());
        CHECK((*face)->GetId() == (*old_face)->GetId());
    }

    TEST_CASE("a removed font stays in use")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        const auto old_face = library.Find(Reference(FONT_GUID));
        REQUIRE(old_face.has_value());
        LogCounter log;

        REQUIRE(std::filesystem::remove(project.Full(FONT_PATH)));
        REQUIRE(std::filesystem::remove(project.Full(std::string(FONT_PATH) + ".meta")));
        REQUIRE(project.registry.Rescan());
        UpdateWithoutChanges(library, 1);

        const auto face = library.Find(Reference(FONT_GUID));
        REQUIRE(face.has_value());
        CHECK((*face)->GetId() == (*old_face)->GetId());
        CHECK(log.GetWarnings().empty());
    }

    TEST_CASE("a reference with a file id other than 0 is not found")
    {
        Project project;
        project.Put(FONT_PATH, Noto(), FONT_GUID);
        FontLibrary library = project.MakeLibrary();
        LogCounter log;
        AssetRef reference = Reference(FONT_GUID);
        reference.file_id = 1;

        const auto first = library.Find(reference);
        const auto second = library.Find(reference);

        REQUIRE_FALSE(first.has_value());
        CHECK(first.error() == HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
        CHECK_FALSE(second.has_value());
        CHECK(log.GetWarnings().size() == 1);
        CHECK(library.Find(Reference(FONT_GUID)).has_value());
    }
}
