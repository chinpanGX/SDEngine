#include <cstdint>
#include <limits>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/DigestBytes.h"
#include "Core/Reflection/TypeInfo.h"

namespace
{
    std::string Hex(const SDEngine::DigestBytes& bytes)
    {
        std::string text;
        for (const std::byte byte : bytes.GetBytes())
        {
            text += std::format("{:02x}", std::to_integer<uint32_t>(byte));
        }
        return text;
    }

    SDEngine::FieldInfo Field(SDEngine::FieldType type)
    {
        SDEngine::FieldInfo field;
        field.type = type;
        return field;
    }
}

// C# の DigestBytes と同じ並び（Editor.Tests の SceneDigestTests）
TEST_CASE("NaN is written as a quiet NaN and negative zero keeps its bits")
{
    SDEngine::DigestBytes bytes;
    bytes.AppendFloat(std::numeric_limits<float>::quiet_NaN());
    bytes.AppendFloat(-0.0f);
    CHECK(Hex(bytes) == "0000c07f00000080");
}

TEST_CASE("values are written little endian by their field type")
{
    SDEngine::DigestBytes bytes;
    CHECK(bytes.AppendField(Field(SDEngine::FieldType::Bool), true).has_value());
    CHECK(bytes.AppendField(Field(SDEngine::FieldType::Int), 258).has_value());
    CHECK(bytes.AppendField(Field(SDEngine::FieldType::String), "ab").has_value());
    CHECK(bytes.AppendField(Field(SDEngine::FieldType::Vec2), nlohmann::json::array({1.0, 2.0})).has_value());
    CHECK(Hex(bytes) == "01"
                        "02010000"
                        "02000000"
                        "6162"
                        "0000803f"
                        "00000040");
}

TEST_CASE("a value of the wrong JSON type is refused")
{
    SDEngine::DigestBytes bytes;
    CHECK_FALSE(bytes.AppendField(Field(SDEngine::FieldType::Bool), 1).has_value());
    CHECK_FALSE(bytes.AppendField(Field(SDEngine::FieldType::Vec3), nlohmann::json::array({1.0, 2.0})).has_value());
    CHECK_FALSE(bytes.AppendField(Field(SDEngine::FieldType::Json), nlohmann::json::object()).has_value());
}

TEST_CASE("an unset reference is zeros, and the document digest depends on the kind")
{
    SDEngine::FieldInfo asset = Field(SDEngine::FieldType::Ref);
    asset.ref = SDEngine::RefInfo{.kind = SDEngine::RefKind::Asset};
    SDEngine::DigestBytes bytes;
    CHECK(bytes.AppendField(asset, nullptr).has_value());
    CHECK(bytes.GetBytes().size() == 24);

    const std::byte content[] = {std::byte{1}, std::byte{2}};
    CHECK(SDEngine::HashDocument("A", content) != SDEngine::HashDocument("B", content));
}

TEST_CASE("DigestBytes: double is rejected")
{
    SDEngine::DigestBytes bytes;
    const auto result = bytes.AppendField(Field(SDEngine::FieldType::Double), 0.5);
    REQUIRE_FALSE(result.has_value());
    CHECK(bytes.GetBytes().empty());
}
