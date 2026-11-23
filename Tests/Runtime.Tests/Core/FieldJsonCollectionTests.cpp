#include <cstdint>
#include <limits>
#include <ostream>
#include <set>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"

using SDEngine::FieldError;
using SDEngine::FieldFromJson;
using SDEngine::FieldToJson;

namespace
{
    struct TestPoint
    {
        int32_t x = 0;
        int32_t y = 0;
        [[nodiscard]] bool operator==(const TestPoint&) const = default;
    };

    struct TestShape
    {
        std::string name = "shape";
        TestPoint origin;
        std::vector<TestPoint> points;
        std::vector<int32_t> weights;
        int64_t digest = 0;
        nlohmann::json extra = nlohmann::json::object();
    };

    SDENGINE_STRUCT(TestPoint, SDENGINE_FIELD(x), SDENGINE_FIELD(y))
    SDENGINE_STRUCT(TestShape, SDENGINE_FIELD(name), SDENGINE_FIELD(origin), SDENGINE_FIELD(points),
                    SDENGINE_FIELD(weights), SDENGINE_FIELD(digest), SDENGINE_FIELD(extra))
}

// 型情報を広げた分（FR-EDT-03。D-ENG-70）
TEST_CASE("int64 fields round trip through JSON, including the minimum and the maximum")
{
    for (const int64_t value :
         {int64_t{0}, int64_t{-1}, std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max()})
    {
        const nlohmann::json written = FieldToJson(value);
        CHECK(written.is_number_integer());
        int64_t read = 5;
        REQUIRE(FieldFromJson(written, read).has_value());
        CHECK(read == value);
    }

    int64_t out = 7;
    CHECK(FieldFromJson(nlohmann::json(std::numeric_limits<uint64_t>::max()), out).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json(1.5), out).error() == FieldError::BadValue);
    CHECK(FieldFromJson(nlohmann::json("1"), out).error() == FieldError::BadValue);
    CHECK(out == 7);
}

TEST_CASE("list fields round trip, and a bad element fails without changing the output")
{
    const std::vector<int32_t> numbers{1, -2, 3};
    const nlohmann::json written = FieldToJson(numbers);
    CHECK(written == nlohmann::json::array({1, -2, 3}));
    std::vector<int32_t> read;
    REQUIRE(FieldFromJson(written, read).has_value());
    CHECK(read == numbers);

    std::vector<int32_t> out{9, 9};
    CHECK(FieldFromJson(nlohmann::json::array({1, "two", 3}), out).error() == FieldError::BadValue);
    CHECK(out == std::vector<int32_t>{9, 9});
    CHECK(FieldFromJson(nlohmann::json::object(), out).error() == FieldError::BadValue);
    CHECK(out == std::vector<int32_t>{9, 9});

    REQUIRE(FieldFromJson(nlohmann::json::array(), out).has_value());
    CHECK(out.empty());
}

TEST_CASE("struct and json fields round trip, and a bad member fails without changing the output")
{
    TestShape shape;
    shape.name = "ring";
    shape.origin = TestPoint{1, 2};
    shape.points = {TestPoint{3, 4}, TestPoint{5, 6}};
    shape.weights = {7, 8, 9};
    shape.digest = std::numeric_limits<int64_t>::min();
    shape.extra = nlohmann::json{{"a", 1}, {"b", nlohmann::json::array({true, nullptr})}};

    const nlohmann::json written = FieldToJson(shape);
    CHECK(written["origin"] == nlohmann::json{{"x", 1}, {"y", 2}});
    CHECK(written["points"][1] == nlohmann::json{{"x", 5}, {"y", 6}});
    CHECK(written["extra"]["b"][0] == true);

    TestShape read;
    REQUIRE(FieldFromJson(written, read).has_value());
    CHECK(read.name == "ring");
    CHECK(read.origin == shape.origin);
    CHECK(read.points == shape.points);
    CHECK(read.weights == shape.weights);
    CHECK(read.digest == shape.digest);
    CHECK(read.extra == shape.extra);

    // 書いていないメンバは今の値のまま。未知のメンバは無視する。
    TestShape partial;
    partial.name = "keep";
    REQUIRE(FieldFromJson(nlohmann::json{{"digest", 4}, {"unknown", 1}}, partial).has_value());
    CHECK(partial.name == "keep");
    CHECK(partial.digest == 4);

    TestShape untouched;
    untouched.name = "before";
    nlohmann::json broken = written;
    broken["name"] = "after";
    broken["points"][0]["x"] = "not a number";
    CHECK(FieldFromJson(broken, untouched).error() == FieldError::BadValue);
    CHECK(untouched.name == "before");
    CHECK(untouched.points.empty());
}

TEST_CASE("the type info of a struct field lists its members, and the element of a list field")
{
    const auto shape = SDEngine::TypeRegistry::Get().FindStruct("TestShape");
    REQUIRE(shape.has_value());
    const auto& fields = shape->get().fields;
    REQUIRE(fields.size() == 6);
    CHECK(fields[1].type == SDEngine::FieldType::Struct);
    CHECK(fields[1].struct_name == "TestPoint");
    REQUIRE(fields[2].element != nullptr);
    CHECK(fields[2].type == SDEngine::FieldType::List);
    CHECK(fields[2].element->type == SDEngine::FieldType::Struct);
    CHECK(fields[2].element->struct_name == "TestPoint");
    CHECK(fields[3].element->type == SDEngine::FieldType::Int);
    CHECK(fields[4].type == SDEngine::FieldType::Int64);
    CHECK(fields[5].type == SDEngine::FieldType::Json);

    const nlohmann::json schema = SDEngine::FieldInfoToSchemaJson(fields[2]);
    CHECK(schema["ftype"] == "list");
    CHECK(schema["element"]["ftype"] == "struct");
    CHECK(schema["element"]["struct"] == "TestPoint");
    CHECK(schema["default"] == nlohmann::json::array());
    CHECK(SDEngine::FieldInfoToSchemaJson(fields[4])["ftype"] == "int64");
    CHECK(SDEngine::FieldInfoToSchemaJson(fields[5])["ftype"] == "json");

    std::set<std::string> enums;
    std::set<std::string> structs;
    SDEngine::CollectFieldTypeNames(fields[2], enums, structs);
    CHECK(structs == std::set<std::string>{"TestPoint"});
}
