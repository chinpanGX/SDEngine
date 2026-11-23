#include <cmath>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

#include <fstream>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Core/Reflection/SchemaWriter.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "RenderPipeline/VolumeTestComponents.h"

// エディタ（C#）が書いた見本のファイル（Tests/Data/Volume/。D-TST-09）を、ランタイムが読んで同じ値になる。
// 見本は C# の VolumeProfileSerializerTests が、読んで書き直して、バイト列まで同じになることを確かめている。
namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr double TOLERANCE = 1e-5;

    std::filesystem::path DataPath(std::string_view name)
    {
        return Tests::FindRepositoryRoot() / "Tests" / "Data" / "Volume" / name;
    }

    std::string SampleText()
    {
        const std::string text = Tests::ReadAllBytes(DataPath("sample.volumeprofile"));
        REQUIRE_FALSE(text.empty());
        return text;
    }

    // from を to に置き換える。from が無いときはテストの書き間違いなので失敗にする。
    std::string Replace(std::string text, std::string_view from, std::string_view to)
    {
        const auto position = text.find(from);
        REQUIRE_MESSAGE(position != std::string::npos, "置き換える元の文字列が見本に無い: " << std::string(from));
        text.replace(position, from.size(), to);
        return text;
    }

    constexpr std::string_view HEADER = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
                                        "--- !u!114 &11400000\nMonoBehaviour:\n  serializedVersion: 1\n  m_TypeName: "
                                        "\"VolumeProfile\"\n  components:\n";

    constexpr std::string_view MASK_GUID = "0123456789abcdef0123456789abcdef";

    AssetRef MaskRef()
    {
        return AssetRef{*Guid::Parse(MASK_GUID), 0};
    }

    // Assets/Textures/Mask.png と、その .meta（GUID は guid）を root の下に作る。
    void WriteMask(const std::filesystem::path& root, std::string_view guid)
    {
        std::filesystem::create_directories(root / "Assets" / "Textures");
        std::ofstream(root / "Assets" / "Textures" / "Mask.png", std::ios::binary) << "x";
        std::ofstream(root / "Assets" / "Textures" / "Mask.png.meta", std::ios::binary)
            << "fileFormatVersion: 2\nguid: " << guid << "\nTextureImporter:\n  sRGBTexture: 1\n";
    }

    std::string ErrorOf(const std::string& yaml)
    {
        auto profile = ParseVolumeProfile(yaml);
        REQUIRE_FALSE(profile.has_value());
        return profile.error().message;
    }
}

// 補助: ランタイムが同じ値を読む（FR-VOL-02）
// sample.volumeprofile の Texture は前の形（パスの文字列）で、Assets/Textures/Mask.png の .meta の GUID
// に引き直して読む。
TEST_CASE("the profile the editor wrote is read with the same components and values")
{
    const std::filesystem::path root = Tests::MakeTemporaryDirectory();
    WriteMask(root, MASK_GUID);
    Asset::AssetRegistry registry;
    registry.Scan(root);
    auto profile = LoadVolumeProfile(DataPath("sample.volumeprofile"), &registry);
    std::filesystem::remove_all(root);
    INFO((profile.has_value() ? std::string() : profile.error().message));
    REQUIRE(profile.has_value());

    // 型が登録されていない UnknownEffect は飛ばす。並びは components の順
    const auto components = profile->GetComponents();
    REQUIRE(components.size() == 2);
    CHECK(components[0]->GetInfo().type_name == "TestVolumeAll");
    CHECK(components[1]->GetInfo().type_name == "TestVolumeSecond");

    const TestVolumeAll& all = profile->Get<TestVolumeAll>();
    CHECK(all.active);
    CHECK(all.float_value.override_state);
    CHECK(doctest::Approx(all.float_value.value).epsilon(TOLERANCE) == 2.5);
    CHECK_FALSE(all.clamped_value.override_state);
    CHECK(doctest::Approx(all.clamped_value.value).epsilon(TOLERANCE) == 0.5);
    CHECK(all.floor_value.override_state);
    CHECK(doctest::Approx(all.floor_value.value).epsilon(TOLERANCE) == 4.0);
    CHECK(all.tint.override_state);
    CHECK(doctest::Approx(all.tint.value.r).epsilon(TOLERANCE) == 0.5);
    CHECK(doctest::Approx(all.tint.value.g).epsilon(TOLERANCE) == 1.5);
    CHECK(doctest::Approx(all.tint.value.b).epsilon(TOLERANCE) == 2.0);
    CHECK(doctest::Approx(all.tint.value.a).epsilon(TOLERANCE) == 0.25);
    CHECK(all.flag.override_state);
    CHECK(all.flag.value);
    CHECK(all.quality.override_state);
    CHECK((all.quality.value == TestVolumeQuality::Ultra));
    CHECK(all.mask.override_state);
    CHECK(all.mask.value == MaskRef());
    CHECK(all.response.override_state);
    REQUIRE(all.response.value.keys.size() == 2);
    CHECK(all.response.value.keys[0].time == 0.0f);
    CHECK(all.response.value.keys[0].value == 0.0f);
    CHECK(all.response.value.keys[0].in_slope == 0.0f);
    CHECK(all.response.value.keys[0].out_slope == 1.0f);
    CHECK(all.response.value.keys[1].time == 1.0f);
    CHECK(all.response.value.keys[1].value == 1.0f);
    CHECK(all.response.value.keys[1].in_slope == 1.0f);
    CHECK(all.response.value.keys[1].out_slope == 0.0f);
    CHECK(all.response.value.pre_infinity == 2);
    CHECK(all.response.value.post_infinity == 2);
    CHECK_FALSE(all.center.override_state);
    CHECK(doctest::Approx(all.center.value.x).epsilon(TOLERANCE) == 0.25);
    CHECK(doctest::Approx(all.center.value.y).epsilon(TOLERANCE) == 0.75);

    const TestVolumeSecond& second = profile->Get<TestVolumeSecond>();
    CHECK_FALSE(second.active);
    CHECK(second.strength.override_state);
    CHECK(doctest::Approx(second.strength.value).epsilon(TOLERANCE) == 0.75);
}

TEST_CASE("parsing the text gives the same profile as loading the file")
{
    auto from_text = ParseVolumeProfile(SampleText());
    REQUIRE(from_text.has_value());
    CHECK(from_text->GetComponents().size() == 2);
    CHECK(doctest::Approx(from_text->Get<TestVolumeAll>().float_value.value).epsilon(TOLERANCE) == 2.5);
}

TEST_CASE("parameters missing from the file keep the registered defaults and an unknown parameter is skipped")
{
    const std::string yaml = std::string(HEADER) +
                             "  - {fileID: 1}\n"
                             "--- !u!114 &1\nMonoBehaviour:\n  serializedVersion: 1\n  m_TypeName: \"TestVolumeAll\"\n"
                             "  m_FloatValue:\n    m_OverrideState: 1\n    m_Value: 5\n"
                             "  m_FromTheFuture: {m_OverrideState: 1, m_Value: 3}\n";

    auto profile = ParseVolumeProfile(yaml);

    INFO((profile.has_value() ? std::string() : profile.error().message));
    REQUIRE(profile.has_value());
    const TestVolumeAll& all = profile->Get<TestVolumeAll>();
    CHECK(all.active);
    CHECK(doctest::Approx(all.float_value.value).epsilon(TOLERANCE) == 5.0);
    CHECK_FALSE(all.flag.override_state);
    CHECK((all.quality.value == TestVolumeQuality::High));
    CHECK(all.mask.value == TEST_DEFAULT_MASK);
    CHECK(all.response.value.keys.empty());
}

TEST_CASE("a profile whose components list is empty has no components")
{
    const auto empty = ParseVolumeProfile(Replace(std::string(HEADER), "components:\n", "components: []\n"));
    REQUIRE(empty.has_value());
    CHECK(empty->GetComponents().empty());
}

TEST_CASE("a texture written as none or an empty path reads as no reference")
{
    const std::string yaml = std::string(HEADER) +
                             "  - {fileID: 1}\n"
                             "--- !u!114 &1\nMonoBehaviour:\n  serializedVersion: 1\n  m_TypeName: \"TestVolumeAll\"\n"
                             "  m_Mask:\n    m_OverrideState: 1\n    m_Value: {fileID: 0}\n";

    auto profile = ParseVolumeProfile(yaml);

    REQUIRE(profile.has_value());
    CHECK(profile->Get<TestVolumeAll>().mask.override_state);
    CHECK(profile->Get<TestVolumeAll>().mask.value == AssetRef{});

    auto quoted = ParseVolumeProfile(Replace(yaml, "{fileID: 0}", "\"\""));
    REQUIRE(quoted.has_value());
    CHECK(quoted->Get<TestVolumeAll>().mask.value == AssetRef{});
}

TEST_CASE("a texture written as a GUID reference reads as the GUID and the fileID, without a registry")
{
    auto profile = LoadVolumeProfile(DataPath("sample_texture_guid.volumeprofile"));

    INFO((profile.has_value() ? std::string() : profile.error().message));
    REQUIRE(profile.has_value());
    const TestVolumeAll& all = profile->Get<TestVolumeAll>();
    CHECK(all.mask.override_state);
    CHECK(all.mask.value == MaskRef());
    CHECK(doctest::Approx(all.float_value.value).epsilon(TOLERANCE) == 2.5);

    const std::string sub_asset =
        Replace(SampleText(), "m_Value: Assets/Textures/Mask.png",
                "m_Value: {fileID: 2800000, guid: 0123456789abcdef0123456789abcdef, type: 3}");
    auto with_file_id = ParseVolumeProfile(sub_asset);
    REQUIRE(with_file_id.has_value());
    CHECK(with_file_id->Get<TestVolumeAll>().mask.value == AssetRef{*Guid::Parse(MASK_GUID), 2800000});
}

TEST_CASE("a texture written as a path (the old form) without a registry or with an unknown path reads as no reference")
{
    auto without_registry = LoadVolumeProfile(DataPath("sample.volumeprofile"));
    REQUIRE(without_registry.has_value());
    CHECK(without_registry->Get<TestVolumeAll>().mask.override_state);
    CHECK(without_registry->Get<TestVolumeAll>().mask.value == AssetRef{});
    CHECK(doctest::Approx(without_registry->Get<TestVolumeAll>().float_value.value).epsilon(TOLERANCE) == 2.5);

    const std::filesystem::path root = Tests::MakeTemporaryDirectory();
    WriteMask(root, MASK_GUID);
    Asset::AssetRegistry registry;
    registry.Scan(root);
    std::filesystem::remove_all(root);
    auto unknown = ParseVolumeProfile(Replace(SampleText(), "Assets/Textures/Mask.png", "Assets/Other.png"), &registry);
    REQUIRE(unknown.has_value());
    CHECK(unknown->Get<TestVolumeAll>().mask.value == AssetRef{});
}

TEST_CASE("a texture reference without a guid but with a fileID is rejected")
{
    const std::string yaml = Replace(SampleText(), "m_Value: Assets/Textures/Mask.png", "m_Value: {fileID: 5}");
    CHECK(ErrorOf(yaml).find("m_Mask") != std::string::npos);
}

TEST_CASE("broken files are rejected with a message, not read halfway")
{
    const std::string sample = SampleText();

    CHECK(ErrorOf(Replace(sample, "  m_Flag:\n    m_OverrideState: 1\n    m_Value: 1\n",
                          "  m_Flag:\n    m_OverrideState: 1\n    m_Value: 2\n"))
              .find("m_Flag") != std::string::npos);
    CHECK(ErrorOf(Replace(sample, "    m_Value: 2\n  m_Mask", "    m_Value: 9\n  m_Mask")).find("m_Quality") !=
          std::string::npos);
    CHECK(ErrorOf(Replace(sample, "    m_Value: 2.5\n", "    m_Value: abc\n")).find("m_FloatValue") !=
          std::string::npos);
    CHECK(ErrorOf(Replace(sample, "{r: 0.5, g: 1.5, b: 2, a: 0.25}", "{r: 0.5, g: 1.5, b: 2}")).find("m_Tint") !=
          std::string::npos);
    CHECK(ErrorOf(Replace(sample, "  m_Strength:\n    m_OverrideState: 1\n    m_Value: 0.75\n", "  m_Strength: 0.75\n"))
              .find("m_Strength") != std::string::npos);
    CHECK(ErrorOf(Replace(sample, "      m_PreInfinity: 2\n", "      m_PreInfinity: x\n")).find("m_Response") !=
          std::string::npos);
}

TEST_CASE("the version of a registered type must be the current one")
{
    const std::string sample = SampleText();

    const std::string message = ErrorOf(Replace(sample, "  serializedVersion: 1\n  m_TypeName: \"TestVolumeAll\"",
                                                "  serializedVersion: 7\n  m_TypeName: \"TestVolumeAll\""));

    CHECK(message.find("serializedVersion") != std::string::npos);
}

TEST_CASE("the structure of the file is checked")
{
    const std::string sample = SampleText();

    CHECK(ErrorOf(Replace(sample, "- {fileID: 6205739338132944610}", "- {fileID: 42}")).find("42") !=
          std::string::npos);
    CHECK(ErrorOf(Replace(sample, "- {fileID: 6205739338132944610}", "- {fileID: 2672778047316163777}"))
              .find("TestVolumeAll") != std::string::npos);
    CHECK(ErrorOf(Replace(sample, "m_TypeName: \"VolumeProfile\"", "m_TypeName: \"Other\"")).find("VolumeProfile") !=
          std::string::npos);
    CHECK_FALSE(ErrorOf("stray\n" + sample).empty());
    CHECK_FALSE(ErrorOf(Replace(sample, "--- !u!114 &6205739338132944610", "--- !u!114")).empty());
    CHECK_FALSE(ErrorOf(Replace(sample, "{x: 0.25, y: 0.75}", "{x: 0.25, y: ")).empty());
    CHECK_FALSE(ErrorOf("").empty());
}

TEST_CASE("a missing file is an error with no line")
{
    const auto profile = LoadVolumeProfile(DataPath("no_such_file.volumeprofile"));

    REQUIRE_FALSE(profile.has_value());
    CHECK(profile.error().line == 0);
    CHECK_FALSE(profile.error().message.empty());
}

TEST_CASE("an error in a document carries the line of its separator")
{
    const std::string yaml = Replace(SampleText(), "    m_Value: 2.5\n", "    m_Value: abc\n");
    uint32_t separator_line = 0;
    uint32_t line_number = 0;
    std::string_view rest = yaml;
    while (!rest.empty())
    {
        const auto end = rest.find('\n');
        const std::string_view line = rest.substr(0, end);
        ++line_number;
        if (line.starts_with("--- !u!114 &2672778047316163777"))
        {
            separator_line = line_number;
        }
        rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    }
    REQUIRE(separator_line != 0);

    auto profile = ParseVolumeProfile(yaml);

    REQUIRE_FALSE(profile.has_value());
    CHECK(profile.error().line == separator_line);
}

// 補助: エディタが読む型情報の見本が、ランタイムの型情報と同じ形（D-TST-09）
TEST_CASE("the sample schema of the editor tests has the shape the runtime writes")
{
    const auto sample = nlohmann::json::parse(Tests::ReadAllBytes(DataPath("schema_volume_sample.json")));
    const auto runtime = nlohmann::json::parse(WriteSchemaJson());

    for (const std::string type : {"TestVolumeAll", "TestVolumeSecond"})
    {
        std::optional<nlohmann::json> expected;
        std::optional<nlohmann::json> actual;
        for (const nlohmann::json& item : sample["volumeOverrides"])
        {
            if (item["type"] == type)
            {
                expected = item;
            }
        }
        for (const nlohmann::json& item : runtime["volumeOverrides"])
        {
            if (item["type"] == type)
            {
                actual = item;
            }
        }
        REQUIRE(expected.has_value());
        REQUIRE(actual.has_value());
        CHECK((*expected)["category"] == (*actual)["category"]);
        CHECK((*expected)["classId"] == (*actual)["classId"]);
        CHECK((*expected)["serializedVersion"] == (*actual)["serializedVersion"]);
        REQUIRE((*expected)["fields"].size() == (*actual)["fields"].size());
        for (size_t index = 0; index < (*expected)["fields"].size(); ++index)
        {
            const nlohmann::json& left = (*expected)["fields"][index];
            const nlohmann::json& right = (*actual)["fields"][index];
            INFO(type << " field " << index);
            CHECK(left["name"] == right["name"]);
            CHECK(left["ftype"] == right["ftype"]);
            CHECK(left["meta"] == right["meta"]);
            CHECK(left.value("enum", "") == right.value("enum", ""));
            CHECK(left.value("ref", nlohmann::json::object()) == right.value("ref", nlohmann::json::object()));
            CHECK(left["default"]["override"] == right["default"]["override"]);
        }
    }
    // enum の整数は宣言の順（D-ENG-62 (1)）
    for (const nlohmann::json& item : sample["enums"])
    {
        for (const nlohmann::json& runtime_item : runtime["enums"])
        {
            if (runtime_item["name"] == item["name"])
            {
                CHECK(runtime_item["values"] == item["values"]);
            }
        }
    }
}
