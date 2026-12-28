#include <format>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/ProjectSettingsFile.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Asset::LoadProjectSettings;
    using SDEngine::Asset::ProjectSettings;

    std::string Document(std::string_view body)
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!129 &1\nPlayerSettings:\n{}", body);
    }

    // 失敗して、理由に expected を含むか。
    bool FailsWith(std::string_view yaml, std::string_view expected)
    {
        const auto loaded = LoadProjectSettings(yaml);
        return !loaded.has_value() && loaded.error().message.contains(expected);
    }
}

// エディタの ProjectSettingsAssetTests と同じ見本を読む。
TEST_CASE("ProjectSettingsFile: reads the shared sample")
{
    const auto loaded =
        SDEngine::Asset::LoadProjectSettingsFile(SDEngine::Tests::TestDataPath("ProjectSettings/known.asset"));
    REQUIRE(loaded.has_value());
    CHECK(loaded->company_name == " 確認: 会社 #1 ");
    CHECK(loaded->product_name == "プレイヤー確認");
    CHECK(loaded->version == "1.2.3");
}

TEST_CASE("ProjectSettingsFile: missing and empty items use the defaults")
{
    const auto missing = LoadProjectSettings(Document("  m_ObjectHideFlags: 0\n"));
    REQUIRE(missing.has_value());
    CHECK(missing->company_name == "DefaultCompany");
    CHECK(missing->product_name.empty());
    CHECK(missing->version == "0.1.0");

    const auto empty = LoadProjectSettings(Document("  companyName:\n  productName: \"\"\n  bundleVersion: \"\"\n"));
    REQUIRE(empty.has_value());
    CHECK(*empty == ProjectSettings{});

    const auto partial = LoadProjectSettings(Document("  companyName:\n  productName: Game\n"));
    REQUIRE(partial.has_value());
    CHECK(partial->company_name == "DefaultCompany");
    CHECK(partial->product_name == "Game");
}

TEST_CASE("ProjectSettingsFile: a wrong top key or a map value fails")
{
    CHECK(FailsWith("--- !u!55 &1\nPhysicsManager:\n  companyName: A\n", "PlayerSettings"));
    CHECK(FailsWith(Document("  companyName: {a: 1}\n"), "companyName"));
    CHECK(FailsWith(Document("  productName: [a]\n"), "productName"));
    CHECK(FailsWith(Document("  bundleVersion:\n    a: 1\n"), "bundleVersion"));
    CHECK_FALSE(LoadProjectSettings("[broken").has_value());
    CHECK_FALSE(SDEngine::Asset::LoadProjectSettingsFile("no-such-folder/ProjectSettings.asset").has_value());
}
