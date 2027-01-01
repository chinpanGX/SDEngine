#include <bit>
#include <cstdint>
#include <limits>
#include <ostream>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/ValueTypes.h"

using SDEngine::FieldError;
using SDEngine::FieldFromJson;
using SDEngine::FieldToJson;
using SDEngine::Tests::TestGuid;

namespace
{
    // 書いた JSON を読み戻して、元の値と同じになることを確かめる。
    template <typename T> void CheckRoundTrip(const T& value)
    {
        const nlohmann::json written = FieldToJson(value);
        T read{};
        REQUIRE(FieldFromJson(written, read).has_value());
        CHECK(read == value);
    }
}

// 値の書き方
TEST_CASE("scalars round-trip through JSON")
{
    CheckRoundTrip(true);
    CheckRoundTrip(false);
    CheckRoundTrip(int32_t{-7});
    CheckRoundTrip(std::numeric_limits<int32_t>::max());
    CheckRoundTrip(std::numeric_limits<int32_t>::min());
    CheckRoundTrip(2.5f);
    CheckRoundTrip(std::string("明るさ"));
    CHECK(FieldToJson(true) == true);
    CHECK(FieldToJson(int32_t{3}) == 3);
    CHECK(FieldToJson(std::string("a")) == "a");
}

TEST_CASE("vectors, quaternions and colors are arrays and round-trip")
{
    CHECK(FieldToJson(SDEngine::Vector2{1, 2}) == nlohmann::json::array({1.0, 2.0}));
    CHECK(FieldToJson(SDEngine::Vector3{1, 2, 3}) == nlohmann::json::array({1.0, 2.0, 3.0}));
    CHECK(FieldToJson(SDEngine::Vector4{1, 2, 3, 4}) == nlohmann::json::array({1.0, 2.0, 3.0, 4.0}));
    CHECK(FieldToJson(SDEngine::Quaternion{0, 0, 0, 1}) == nlohmann::json::array({0.0, 0.0, 0.0, 1.0}));
    CHECK(FieldToJson(SDEngine::Color{0.5f, 0.25f, 0.125f, 1.0f}) == nlohmann::json::array({0.5, 0.25, 0.125, 1.0}));

    CheckRoundTrip(SDEngine::Vector2{1, 2});
    CheckRoundTrip(SDEngine::Vector3{1, 2, 3});
    CheckRoundTrip(SDEngine::Vector4{1, 2, 3, 4});
    CheckRoundTrip(SDEngine::Quaternion{0.1f, 0.2f, 0.3f, 0.4f});
    CheckRoundTrip(SDEngine::Color{0.1f, 0.2f, 0.3f, 0.4f});
}

TEST_CASE("asset references are guid and fileID, and empty entity references are null")
{
    const SDEngine::AssetRef asset{TestGuid(2), 1234};
    const nlohmann::json asset_json = FieldToJson(asset);
    CHECK(asset_json["guid"] == TestGuid(2).ToString());
    CHECK(asset_json["guid"].get<std::string>().size() == 32);
    CHECK(asset_json["fileID"] == 1234);
    CheckRoundTrip(asset);

    const SDEngine::AssetRef negative_file_id{TestGuid(3), -4300000000000000LL};
    CheckRoundTrip(negative_file_id);
    CHECK(FieldToJson(negative_file_id)["fileID"] == -4300000000000000LL);

    CHECK(FieldToJson(SDEngine::AssetRef{}).is_null());
    CheckRoundTrip(SDEngine::AssetRef{});

    CHECK(FieldToJson(SDEngine::EntityRef{}).is_null());
    CheckRoundTrip(SDEngine::EntityRef{});

    const SDEngine::EntityRef entity{TestGuid(5)};
    const nlohmann::json entity_json = FieldToJson(entity);
    CHECK(entity_json["entity"] == TestGuid(5).ToString());
    CheckRoundTrip(entity);
}

// float は有効桁 9 桁で書く
TEST_CASE("a float is written with at most 9 significant digits and comes back bit for bit")
{
    const float values[] = {0.1f,
                            1.0f / 3.0f,
                            3.14159265f,
                            16777217.0f,
                            1.0e-30f,
                            123456.789f,
                            -0.0f,
                            std::numeric_limits<float>::max(),
                            std::numeric_limits<float>::denorm_min()};
    for (const float value : values)
    {
        const nlohmann::json written = FieldToJson(value);
        float read = 0.0f;
        REQUIRE(FieldFromJson(written, read).has_value());
        CHECK(std::bit_cast<uint32_t>(read) == std::bit_cast<uint32_t>(value));

        // 仮数部の桁数。指数と小数点と符号を除き、先頭の 0 と、整数の末尾の 0（桁としては数えない）を落とす。
        const std::string text = written.dump();
        std::string digits;
        for (const char c : text.substr(0, text.find_first_of("eE")))
        {
            if (c >= '0' && c <= '9')
            {
                digits.push_back(c);
            }
        }
        const size_t first_position = digits.find_first_not_of('0');
        uint32_t significant = 1U;
        if (first_position != std::string::npos)
        {
            const uint32_t first = static_cast<uint32_t>(first_position);
            const uint32_t last = static_cast<uint32_t>(digits.find_last_not_of('0'));
            significant = last - first + 1U;
        }
        CHECK(significant <= 9U);
    }
    CHECK(FieldToJson(0.1f).dump() == "0.100000001");
}

TEST_CASE("an integer JSON number is accepted for a float field")
{
    float value = 0.0f;
    REQUIRE(FieldFromJson(nlohmann::json(3), value).has_value());
    CHECK(value == 3.0f);
}

// 値の型が違えば BadValue
TEST_CASE("a value of the wrong type is rejected as BadValue, and the output is not changed")
{
    float intensity = 1.5f;
    const auto float_result = FieldFromJson(nlohmann::json("text"), intensity);
    REQUIRE_FALSE(float_result.has_value());
    CHECK(float_result.error() == FieldError::BadValue);
    CHECK(intensity == 1.5f);

    bool flag = true;
    CHECK(FieldFromJson(nlohmann::json(1), flag).error() == FieldError::BadValue);
    CHECK(flag);

    int32_t count = 3;
    CHECK(FieldFromJson(nlohmann::json(1.5), count).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json(std::numeric_limits<int64_t>::max()), count).error() == FieldError::BadValue);
    CHECK(count == 3);

    SDEngine::Vector3 vector{1, 2, 3};
    CHECK(FieldFromJson(nlohmann::json::array({1.0, 2.0}), vector).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json::array({1.0, "a", 3.0}), vector).error() == FieldError::BadValue);
    CHECK(vector == SDEngine::Vector3{1, 2, 3});

    SDEngine::AssetRef asset{TestGuid(1), 7};
    CHECK(FieldFromJson(nlohmann::json{{"guid", "not a guid"}, {"fileID", 1}}, asset).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json{{"guid", TestGuid(2).ToString()}}, asset).error() == FieldError::BadValue);
    CHECK(asset == SDEngine::AssetRef{TestGuid(1), 7});

    SDEngine::EntityRef entity{TestGuid(1)};
    CHECK(FieldFromJson(nlohmann::json{{"entity", 5}}, entity).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json("x"), entity).error() == FieldError::BadValue);
    CHECK(entity == SDEngine::EntityRef{TestGuid(1)});
}

TEST_CASE("FieldJson: double round-trips")
{
    // float を通すと、0.1 と最大の値が変わる。
    for (const double value :
         {0.1, std::numeric_limits<double>::max(), std::numeric_limits<double>::denorm_min(), -0.0, 9007199254740993.0})
    {
        const nlohmann::json written = FieldToJson(value);
        double read = 1.0;
        REQUIRE(FieldFromJson(written, read).has_value());
        CHECK(std::bit_cast<uint64_t>(read) == std::bit_cast<uint64_t>(value));
        // 文字列にしても同じ値に戻る。
        double parsed = 1.0;
        REQUIRE(FieldFromJson(nlohmann::json::parse(written.dump()), parsed).has_value());
        CHECK(std::bit_cast<uint64_t>(parsed) == std::bit_cast<uint64_t>(value));
    }

    CHECK(FieldToJson(std::numeric_limits<double>::quiet_NaN()).is_null());
    CHECK(FieldToJson(std::numeric_limits<double>::infinity()).is_null());

    double out = 1.5;
    CHECK(FieldFromJson(nlohmann::json(nullptr), out).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json("1.0"), out).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json(true), out).error() == FieldError::BadValue);
    CHECK(out == 1.5);
    // 整数の形の数も読む。
    REQUIRE(FieldFromJson(nlohmann::json(3), out).has_value());
    CHECK(out == 3.0);
}
