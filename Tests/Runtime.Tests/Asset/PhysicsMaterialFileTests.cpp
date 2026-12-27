#include <format>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/PhysicsMaterialFile.h"
#include "Common/TestData.h"

namespace
{
    using SDEngine::Asset::LoadPhysicsMaterial;
    using SDEngine::Asset::PhysicsMaterialData;

    std::string Document(std::string_view body, std::string_view top_key = "PhysicsMaterial")
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!134 &13400000\n{}:\n{}", top_key, body);
    }

    PhysicsMaterialData LoadBody(std::string_view body)
    {
        const auto loaded = LoadPhysicsMaterial(Document(body));
        REQUIRE_MESSAGE(loaded.has_value(), std::string(body));
        return *loaded;
    }
}

// エディタ（C#）の PhysicsMaterialSerializerTests が、同じファイルを 1 文字も違わずに書く。
TEST_CASE("physics material file: reads the file written by the editor")
{
    const auto loaded = SDEngine::Asset::LoadPhysicsMaterialFile(
        SDEngine::Tests::TestDataPath("PhysicsMaterial/shared.physicMaterial"));

    REQUIRE(loaded.has_value());
    CHECK(loaded->dynamic_friction == 0.25f);
    CHECK(loaded->static_friction == 0.75f);
    CHECK(loaded->bounciness == 0.5f);
    CHECK(loaded->friction_combine == 2);
    CHECK(loaded->bounce_combine == 3);
}

TEST_CASE("physics material file: clamps and rejects")
{
    const PhysicsMaterialData high = LoadBody("  m_DynamicFriction: -1\n  m_StaticFriction: -1\n  m_Bounciness: 2\n");
    CHECK(high.dynamic_friction == 0.0f);
    CHECK(high.static_friction == 0.0f);
    CHECK(high.bounciness == 1.0f);
    CHECK(LoadBody("  m_Bounciness: -1\n").bounciness == 0.0f);

    for (const std::string_view body : {
             "  m_DynamicFriction: .nan\n",
             "  m_DynamicFriction: nan\n",
             "  m_StaticFriction: inf\n",
             "  m_StaticFriction: abc\n",
             "  m_Bounciness: +1\n",
             "  m_DynamicFriction: {x: 1}\n",
             "  m_FrictionCombine: 4\n",
             "  m_BounceCombine: -1\n",
             "  m_FrictionCombine: 1.5\n",
             "  m_BounceCombine: {x: 1}\n",
         })
    {
        CAPTURE(body);
        CHECK_FALSE(LoadPhysicsMaterial(Document(body)).has_value());
    }
    // 古い Unity の鍵。
    CHECK_FALSE(LoadPhysicsMaterial(Document("  m_DynamicFriction: 0.5\n", "PhysicMaterial")).has_value());
}

TEST_CASE("physics material file: missing and empty values use the defaults")
{
    PhysicsMaterialData expected;
    expected.static_friction = 0.25f;
    CHECK(LoadBody("  m_StaticFriction: 0.25\n") == expected);

    CHECK(LoadBody("  m_DynamicFriction:\n  m_StaticFriction:\n  m_Bounciness:\n  m_FrictionCombine:\n"
                   "  m_BounceCombine:\n") == PhysicsMaterialData{});

    expected = {};
    expected.bounciness = 0.5f;
    CHECK(LoadBody("  m_DynamicFriction:\n  m_Bounciness: 0.5\n") == expected);
}
