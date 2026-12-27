#include <cstdint>
#include <filesystem>
#include <format>
#include <initializer_list>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/PhysicsManagerFile.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"

namespace
{
    using SDEngine::Vector3;
    using SDEngine::Asset::LoadPhysicsManager;
    using SDEngine::Asset::PhysicsManagerSettings;

    std::string Document(std::string_view body)
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!55 &1\nPhysicsManager:\n{}", body);
    }

    PhysicsManagerSettings LoadBody(std::string_view body)
    {
        const auto loaded = LoadPhysicsManager(Document(body));
        REQUIRE_MESSAGE(loaded.has_value(), std::string(body));
        return *loaded;
    }
}

// エディタ（C#）の PhysicsManagerAssetTests が、同じファイルを 1 文字も違わずに書く。
TEST_CASE("physics manager file: reads what the editor writes")
{
    PhysicsManagerSettings expected;
    expected.gravity = {1.5f, -20.0f, 0.25f};
    expected.fixed_timestep = 0.01f;
    expected.layer_collision_matrix[8] = 0xFFFFFDFFu;
    expected.layer_collision_matrix[9] = 0xFFFFFCFFu;
    expected.layer_names[8] = "Player";
    expected.layer_names[9] = "Bullet";

    const auto loaded =
        SDEngine::Asset::LoadPhysicsManagerFile(SDEngine::Tests::TestDataPath("PhysicsManager/known.asset"));

    REQUIRE(loaded.has_value());
    CHECK(*loaded == expected);
    CHECK(loaded->layer_names[2] == "Ignore Raycast");
    CHECK_FALSE(loaded->CanLayersCollide(8, 9));
    CHECK_FALSE(loaded->CanLayersCollide(9, 9));
    CHECK(loaded->CanLayersCollide(8, 10));

    // 古い Unity が書いた、末尾の u が無いファイル。
    std::string text = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath("PhysicsManager/known.asset"));
    const size_t suffix = text.find("ffffu\n");
    REQUIRE(suffix != std::string::npos);
    text.erase(suffix + 4, 1);
    const auto without_suffix = LoadPhysicsManager(text);
    REQUIRE(without_suffix.has_value());
    CHECK(*without_suffix == expected);
}

TEST_CASE("physics manager file: broken text is an error")
{
    const std::string short_matrix = std::format("  m_LayerCollisionMatrix: {}u\n", std::string(255, 'f'));
    const std::string not_hex_matrix = std::format("  m_LayerCollisionMatrix: {}gu\n", std::string(255, 'f'));
    for (const std::string& text : std::initializer_list<std::string>{
             "--- !u!13 &1\nInputManager:\n  m_Axes: []\n",
             Document("  m_Gravity: {x: 1\n"),
             Document(short_matrix),
             Document(not_hex_matrix),
             Document("  m_LayerCollisionMatrix: {x: 1}\n"),
             Document("  m_Gravity: {x: a, y: 0, z: 0}\n"),
             Document("  m_Gravity: {x: nan, y: 0, z: 0}\n"),
             Document("  m_Gravity: {x: [1], y: 0, z: 0}\n"),
             Document("  m_Gravity: 5\n"),
             Document("  m_Gravity: [1, 2, 3]\n"),
             Document("  m_FixedTimestep: nan\n"),
             Document("  m_FixedTimestep: inf\n"),
             Document("  m_FixedTimestep: +1\n"),
             Document("  m_FixedTimestep: {x: 1}\n"),
             Document("  m_LayerNames: abc\n"),
             Document("  m_LayerNames: {x: 1}\n"),
             Document("  m_LayerNames:\n  - {x: 1}\n"),
         })
    {
        CAPTURE(text);
        const auto loaded = LoadPhysicsManager(text);
        REQUIRE_FALSE(loaded.has_value());
        CHECK_FALSE(loaded.error().message.empty());
    }
}

TEST_CASE("physics manager file: missing keys and range")
{
    PhysicsManagerSettings expected;
    expected.fixed_timestep = 0.3333333f;
    CHECK(LoadBody("  m_FixedTimestep: 5\n") == expected);
    expected.fixed_timestep = 0.001f;
    CHECK(LoadBody("  m_FixedTimestep: 0\n") == expected);
}

TEST_CASE("physics manager file: missing and empty values use the defaults")
{
    const PhysicsManagerSettings defaults;
    CHECK(defaults.gravity == Vector3{0.0f, -9.81f, 0.0f});
    CHECK(defaults.fixed_timestep == 0.02f);
    CHECK(defaults.layer_collision_matrix[31] == 0xFFFFFFFFu);
    CHECK(defaults.layer_names[5] == "UI");

    PhysicsManagerSettings expected;
    expected.gravity = {1.5f, -20.0f, 0.25f};
    CHECK(LoadBody("  m_Gravity: {x: 1.5, y: -20, z: 0.25}\n") == expected);
    expected.gravity = {1.0f, -9.81f, 0.0f};
    CHECK(LoadBody("  m_Gravity: {x: 1}\n") == expected);

    CHECK(LoadBody("  m_FixedTimestep:\n") == defaults);
    CHECK(LoadBody("  m_Gravity:\n") == defaults);
    CHECK(LoadBody("  m_Gravity: {}\n") == defaults);
    CHECK(LoadBody("  m_LayerCollisionMatrix:\n  m_LayerNames:\n") == defaults);
}

TEST_CASE("physics manager file: layer names are filled and cut to the layer count")
{
    const PhysicsManagerSettings few = LoadBody("  m_LayerNames:\n  - A\n  -\n  - C\n");
    CHECK(few.layer_names[0] == "A");
    CHECK(few.layer_names[1].empty());
    CHECK(few.layer_names[2] == "C");
    CHECK(few.layer_names[4].empty());

    std::string many = "  m_LayerNames:\n";
    for (uint32_t index = 0; index < 40; ++index)
    {
        many += std::format("  - L{}\n", index);
    }
    CHECK(LoadBody(many).layer_names[31] == "L31");
}

TEST_CASE("physics manager file: one sided matrix never collides")
{
    std::string matrix(256, 'f');
    matrix.replace(8 * 8, 8, "fffdffff");

    const PhysicsManagerSettings settings = LoadBody(std::format("  m_LayerCollisionMatrix: {}u\n", matrix));

    CHECK(settings.layer_collision_matrix[9] == 0xFFFFFFFFu);
    CHECK_FALSE(settings.CanLayersCollide(8, 9));
    CHECK_FALSE(settings.CanLayersCollide(9, 8));
}
