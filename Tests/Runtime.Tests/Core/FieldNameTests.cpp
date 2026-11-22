#include <ostream>

#include <doctest/doctest.h>

#include "Core/Reflection/FieldName.h"

// YAML の名前（D-ENG-59 (C)）と、型情報の名前（D-ENG-61 (7)）
TEST_CASE("the YAML name is m_ and the field name with its first letter in upper case")
{
    CHECK(SDEngine::ToYamlName("spotAngle") == "m_SpotAngle");
    CHECK(SDEngine::ToYamlName("localPosition") == "m_LocalPosition");
    CHECK(SDEngine::ToCamelCase("local_position") == "localPosition");
}

TEST_CASE("the camelCase conversion keeps names that have no underscore, and handles digits and many words")
{
    CHECK(SDEngine::ToCamelCase("intensity") == "intensity");
    CHECK(SDEngine::ToCamelCase("spot_angle") == "spotAngle");
    CHECK(SDEngine::ToCamelCase("shadow_near_plane") == "shadowNearPlane");
    CHECK(SDEngine::ToCamelCase("lod_2_bias") == "lod2Bias");
    CHECK(SDEngine::ToCamelCase("") == "");
}

static_assert(SDEngine::ToCamelCase("spot_angle") == "spotAngle");
