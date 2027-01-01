#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestGuid.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/JsonUtility.h"

using SDEngine::Scene::JsonUtility;
using SDEngine::Tests::TestGuid;

namespace
{
    enum class JuMode : int32_t
    {
        Zero,
        One,
        Two,
        Minus = -3,
    };
    SDENGINE_ENUM(JuMode, Zero, One, Two, Minus)

    enum class JuSmall : uint8_t
    {
        A,
        B,
    };
    SDENGINE_ENUM(JuSmall, A, B)

    struct JuInner
    {
        int32_t a = 1;
        float b = 2.5f;
        SDEngine::Vector2 v{3.0f, 4.0f};
        [[nodiscard]] bool operator==(const JuInner&) const = default;
    };
    SDENGINE_STRUCT(JuInner, SDENGINE_FIELD(a), SDENGINE_FIELD(b), SDENGINE_FIELD(v))

    struct JuNamed
    {
        std::string name = "n";
        [[nodiscard]] bool operator==(const JuNamed&) const = default;
    };
    SDENGINE_STRUCT(JuNamed, SDENGINE_FIELD(name))

    // 初めの値は、どれも 0 や空でない。無い項目を 0 で埋める実装を落とすため。
    struct JuAll
    {
        bool flag = true;
        int32_t i = 5;
        int64_t l = 6;
        float f = 1.5f;
        double d = 2.5;
        std::string s = "init";
        JuMode mode = JuMode::One;
        JuSmall small_mode = JuSmall::B;
        SDEngine::Vector2 v2{1.0f, 2.0f};
        SDEngine::Vector3 v3{1.0f, 2.0f, 3.0f};
        SDEngine::Vector4 v4{1.0f, 2.0f, 3.0f, 4.0f};
        SDEngine::Quaternion q{};
        SDEngine::Color c{0.1f, 0.2f, 0.3f, 0.4f};
        SDEngine::EntityRef ref{};
        JuInner inner{};
        JuNamed named{};
        std::vector<int32_t> ints{1, 2, 3};
        std::vector<JuInner> inners{};
        std::vector<float> floats{};
        std::vector<SDEngine::Vector3> points{};
        std::vector<JuMode> modes{};
        std::vector<std::string> strings{};
        std::vector<SDEngine::EntityRef> refs{};
        [[nodiscard]] bool operator==(const JuAll&) const = default;
    };
    SDENGINE_STRUCT(JuAll, SDENGINE_FIELD(flag), SDENGINE_FIELD(i), SDENGINE_FIELD(l), SDENGINE_FIELD(f),
                    SDENGINE_FIELD(d), SDENGINE_FIELD(s), SDENGINE_FIELD(mode), SDENGINE_FIELD(small_mode),
                    SDENGINE_FIELD(v2), SDENGINE_FIELD(v3), SDENGINE_FIELD(v4), SDENGINE_FIELD(q), SDENGINE_FIELD(c),
                    SDENGINE_FIELD(ref), SDENGINE_FIELD(inner), SDENGINE_FIELD(named), SDENGINE_FIELD(ints),
                    SDENGINE_FIELD(inners), SDENGINE_FIELD(floats), SDENGINE_FIELD(points), SDENGINE_FIELD(modes),
                    SDENGINE_FIELD(strings), SDENGINE_FIELD(refs))

    // 今の登録の形のまま読み書きする型。
    struct JuKept
    {
        SDEngine::Curve curve{};
        SDEngine::Gradient gradient{};
        SDEngine::LayerMask mask{};
        SDEngine::AssetRef empty_asset{TestGuid(9), 3};
        SDEngine::AssetRef asset{};
        std::vector<SDEngine::AssetRef> assets{};
        nlohmann::json doc;
        nlohmann::json nothing = 1;
        [[nodiscard]] bool operator==(const JuKept&) const = default;
    };
    SDENGINE_STRUCT(JuKept, SDENGINE_FIELD(curve), SDENGINE_FIELD(gradient), SDENGINE_FIELD(mask),
                    SDENGINE_FIELD(empty_asset), SDENGINE_FIELD(asset), SDENGINE_FIELD(assets), SDENGINE_FIELD(doc),
                    SDENGINE_FIELD(nothing))

    // Unity で測った値。登録の順は、名前の順と違う。
    struct JuText
    {
        SDEngine::Vector3 v3{1.0f, 2.0f, 3.0f};
        SDEngine::Vector2 v2{1.0f, -2.5f};
        SDEngine::Quaternion q{1.0f, 2.0f, 3.0f, 4.0f};
        SDEngine::Vector4 v4{1.0f, 2.0f, 3.0f, 4.0f};
        SDEngine::Color c{0.1f, 0.5f, 1.0f, 2.0f};
        JuMode two = JuMode::Two;
        JuMode minus = JuMode::Minus;
        JuMode unnamed = JuMode::Zero;
        float one = 1.0f;
        float tenth = 0.1f;
        float third = 1.0f / 3.0f;
        float neg_zero = -0.0f;
        double d = 0.1;
        double dz = -0.0;
        std::string quoted = "a\"b\\c/d";
        std::string lines = "a\nb";
        std::string cut = std::string("ab\0cd", 5);
        std::vector<int32_t> empty{};
        std::vector<int32_t> ints{1, 2};
        std::vector<SDEngine::Vector3> points{{1.0f, 1.0f, 1.0f}};
        std::vector<JuMode> modes{JuMode::One, JuMode::Minus};
        JuInner inner{};
        bool yes = true;
        int64_t big = std::numeric_limits<int64_t>::max();
    };
    SDENGINE_STRUCT(JuText, SDENGINE_FIELD(v3), SDENGINE_FIELD(v2), SDENGINE_FIELD(q), SDENGINE_FIELD(v4),
                    SDENGINE_FIELD(c), SDENGINE_FIELD(two), SDENGINE_FIELD(minus), SDENGINE_FIELD(unnamed),
                    SDENGINE_FIELD(one), SDENGINE_FIELD(tenth), SDENGINE_FIELD(third), SDENGINE_FIELD(neg_zero),
                    SDENGINE_FIELD(d), SDENGINE_FIELD(dz), SDENGINE_FIELD(quoted), SDENGINE_FIELD(lines),
                    SDENGINE_FIELD(cut), SDENGINE_FIELD(empty), SDENGINE_FIELD(ints), SDENGINE_FIELD(points),
                    SDENGINE_FIELD(modes), SDENGINE_FIELD(inner), SDENGINE_FIELD(yes), SDENGINE_FIELD(big))

    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();

    // 初めの値と違う値を、全部の項目に入れる。
    JuAll MakeFilled()
    {
        JuAll value;
        value.flag = false;
        value.i = -7;
        value.l = 1234567890123;
        value.f = 0.1f;
        value.d = 1.0 / 3.0;
        value.s = "text";
        value.mode = JuMode::Minus;
        value.small_mode = JuSmall::A;
        value.v2 = {5.0f, 6.5f};
        value.v3 = {7.0f, 8.0f, 9.25f};
        value.v4 = {0.1f, 0.2f, 0.3f, 0.4f};
        value.q = {0.5f, 0.5f, 0.5f, 0.5f};
        value.c = {1.0f, 0.5f, 0.0f, 1.0f};
        value.ref = SDEngine::EntityRef{TestGuid(3)};
        value.inner = JuInner{9, 0.3f, {1.5f, -1.5f}};
        value.named.name = "named";
        value.ints = {4, 5};
        value.inners = {JuInner{2, 0.7f, {0.0f, 1.0f}}, JuInner{}};
        value.floats = {0.1f, -2.0f};
        value.points = {{1.0f, 2.0f, 3.0f}};
        value.modes = {JuMode::Two, JuMode::Zero};
        value.strings = {"a", ""};
        value.refs = {SDEngine::EntityRef{TestGuid(4)}, SDEngine::EntityRef{}};
        return value;
    }

    template <typename T> [[nodiscard]] T WriteAndRead(const T& value)
    {
        const auto text = JsonUtility::ToJson(value);
        REQUIRE(text.has_value());
        CAPTURE(*text);
        auto read = JsonUtility::FromJson<T>(*text);
        REQUIRE(read.has_value());
        return std::move(*read);
    }

    template <typename T> void CheckWriteFails(const T& value, const std::string& field)
    {
        CAPTURE(field);
        const auto text = JsonUtility::ToJson(value);
        REQUIRE_FALSE(text.has_value());
        CAPTURE(text.error());
        CHECK(text.error().starts_with(field + ":"));
    }

    void CheckReadFails(const std::string& text, const std::string& field)
    {
        CAPTURE(text);
        const auto read = JsonUtility::FromJson<JuAll>(text);
        REQUIRE_FALSE(read.has_value());
        CAPTURE(read.error());
        CHECK(read.error().starts_with(field + ":"));
    }

    [[nodiscard]] JuAll Overwrite(const std::string& text, JuAll value)
    {
        CAPTURE(text);
        const auto result = JsonUtility::FromJsonOverwrite(text, value);
        REQUIRE(result.has_value());
        return value;
    }
}

TEST_CASE("JsonUtility: every type round-trips")
{
    const JuAll value = MakeFilled();
    const JuAll initial{};
    // どの項目も、初めの値と違う。初めの値のままだと、読み飛ばしても一致してしまう。
    CHECK(value.flag != initial.flag);
    CHECK(value.ints != initial.ints);

    const JuAll read = WriteAndRead(value);

    CHECK(read.flag == value.flag);
    CHECK(read.i == value.i);
    CHECK(read.l == value.l);
    CHECK(read.f == value.f);
    CHECK(read.d == value.d);
    CHECK(read.s == value.s);
    CHECK(read.mode == value.mode);
    CHECK(read.small_mode == value.small_mode);
    CHECK(read.v2 == value.v2);
    CHECK(read.v3 == value.v3);
    CHECK(read.v4 == value.v4);
    CHECK(read.q == value.q);
    CHECK(read.c == value.c);
    CHECK(read.ref == value.ref);
    CHECK(read.inner == value.inner);
    CHECK(read.named == value.named);
    CHECK(read.ints == value.ints);
    CHECK(read.inners == value.inners);
    CHECK(read.floats == value.floats);
    CHECK(read.points == value.points);
    CHECK(read.modes == value.modes);
    CHECK(read.strings == value.strings);
    CHECK(read.refs == value.refs);
    CHECK(read == value);
}

TEST_CASE("JsonUtility: types kept in the registered form round-trip")
{
    JuKept value;
    value.curve.keys = {{0.0f, 0.1f, 1.0f, -2.0f}, {1.0f, 3.0f, 0.5f, 0.0f}};
    value.gradient.color_keys = {{0.0f, {1.0f, 0.5f, 0.0f, 1.0f}}, {1.0f, {0.0f, 0.25f, 1.0f, 1.0f}}};
    value.gradient.alpha_keys = {{0.0f, 0.1f}, {1.0f, 1.0f}};
    value.mask.bits = 0x80000001u;
    value.empty_asset = SDEngine::AssetRef{};
    value.asset = SDEngine::AssetRef{TestGuid(5), 7};
    value.assets = {SDEngine::AssetRef{}, SDEngine::AssetRef{TestGuid(6), 8}};
    value.doc = nlohmann::json::parse(R"({"a":null,"b":[1,null,"x"]})");
    value.nothing = nullptr;

    const JuKept read = WriteAndRead(value);

    CHECK(read.curve == value.curve);
    CHECK(read.gradient == value.gradient);
    CHECK(read.mask == value.mask);
    CHECK(read.empty_asset == value.empty_asset);
    CHECK(read.asset == value.asset);
    CHECK(read.assets == value.assets);
    CHECK(read.doc == value.doc);
    CHECK(read.nothing == value.nothing);
}

TEST_CASE("JsonUtility: boundary values round-trip")
{
    JuAll value;
    value.i = std::numeric_limits<int32_t>::min();
    value.l = std::numeric_limits<int64_t>::min();
    value.f = std::numeric_limits<float>::max();
    value.d = std::numeric_limits<double>::max();
    value.s = "";
    value.ints = {};
    JuAll read = WriteAndRead(value);
    CHECK(read.i == value.i);
    CHECK(read.l == value.l);
    CHECK(std::bit_cast<uint32_t>(read.f) == std::bit_cast<uint32_t>(value.f));
    CHECK(std::bit_cast<uint64_t>(read.d) == std::bit_cast<uint64_t>(value.d));
    CHECK(read.s.empty());
    CHECK(read.ints.empty());
    CHECK(read.ref == SDEngine::EntityRef{});

    value.i = std::numeric_limits<int32_t>::max();
    value.l = std::numeric_limits<int64_t>::max();
    value.f = std::numeric_limits<float>::denorm_min();
    value.d = std::numeric_limits<double>::denorm_min();
    value.s = "日本語";
    read = WriteAndRead(value);
    CHECK(read.i == value.i);
    CHECK(read.l == value.l);
    CHECK(std::bit_cast<uint32_t>(read.f) == std::bit_cast<uint32_t>(value.f));
    CHECK(std::bit_cast<uint64_t>(read.d) == std::bit_cast<uint64_t>(value.d));
    CHECK(read.s == value.s);

    // double にすると、となりの整数に丸まる値。
    value.l = (int64_t{1} << 53) + 1;
    value.d = 0.1;
    value.s = "a\nb";
    read = WriteAndRead(value);
    CHECK(read.l == value.l);
    CHECK(std::bit_cast<uint64_t>(read.d) == std::bit_cast<uint64_t>(value.d));
    CHECK(read.s == value.s);
}

TEST_CASE("JsonUtility: the text matches Unity")
{
    JuText value;
    value.unnamed = static_cast<JuMode>(55);

    const auto text = JsonUtility::ToJson(value);

    REQUIRE(text.has_value());
    CHECK(*text == R"json({"v3":{"x":1.0,"y":2.0,"z":3.0},"v2":{"x":1.0,"y":-2.5},)json"
                   R"json("q":{"x":1.0,"y":2.0,"z":3.0,"w":4.0},"v4":{"x":1.0,"y":2.0,"z":3.0,"w":4.0},)json"
                   R"json("c":{"r":0.10000000149011612,"g":0.5,"b":1.0,"a":2.0},"two":2,"minus":-3,"unnamed":55,)json"
                   R"json("one":1.0,"tenth":0.10000000149011612,"third":0.3333333432674408,"negZero":0.0,)json"
                   R"json("d":0.1,"dz":0.0,"quoted":"a\"b\\c/d","lines":"a\nb","cut":"ab","empty":[],"ints":[1,2],)json"
                   R"json("points":[{"x":1.0,"y":1.0,"z":1.0}],"modes":[1,-3],)json"
                   R"json("inner":{"a":1,"b":2.5,"v":{"x":3.0,"y":4.0}},"yes":true,"big":9223372036854775807})json");
}

TEST_CASE("JsonUtility: text written by Unity is read")
{
    const auto read = JsonUtility::FromJson<JuAll>(
        R"json({"v3":{"x":1.0,"y":2.0,"z":3.5},"c":{"r":0.10000000149011612,"g":0.5,"b":1.0,"a":2.0},)json"
        R"json("mode":-3,"f":1.0000000116860974e-7,"d":1e-7,"s":"a\u000Bb","ints":[1,2],"l":9007199254740993,)json"
        R"json("points":[{"x":1.0,"y":1.0,"z":1.0}],"modes":[1,-3],"inner":{"a":4,"b":2.5,"v":{"x":3.0,"y":4.5}}})json");
    REQUIRE(read.has_value());
    CHECK(read->v3 == SDEngine::Vector3{1.0f, 2.0f, 3.5f});
    CHECK(read->c == SDEngine::Color{0.1f, 0.5f, 1.0f, 2.0f});
    CHECK(read->mode == JuMode::Minus);
    CHECK(read->f == 1e-7f);
    CHECK(read->d == 1e-7);
    CHECK(read->s == "a\vb");
    CHECK(read->ints == std::vector<int32_t>{1, 2});
    CHECK(read->l == 9007199254740993);
    CHECK(read->points == std::vector<SDEngine::Vector3>{{1.0f, 1.0f, 1.0f}});
    CHECK(read->modes == std::vector<JuMode>{JuMode::One, JuMode::Minus});
    CHECK(read->inner == JuInner{4, 2.5f, {3.0f, 4.5f}});

    // prettyPrint の形。
    const auto pretty = JsonUtility::FromJson<JuAll>(
        "{\n    \"i\": 9,\n    \"v2\": {\n        \"x\": 1.0,\n        \"y\": -2.5\n    },\n    \"ints\": []\n}");
    REQUIRE(pretty.has_value());
    CHECK(pretty->i == 9);
    CHECK(pretty->v2 == SDEngine::Vector2{1.0f, -2.5f});
    CHECK(pretty->ints.empty());

    // \u0000 のあとは読まない。
    const auto cut = JsonUtility::FromJson<JuAll>(R"({"s":"a\u0000b"})");
    REQUIRE(cut.has_value());
    CHECK(cut->s == "a");
}

TEST_CASE("JsonUtility: enum values without a name round-trip")
{
    JuAll value;
    value.mode = static_cast<JuMode>(55);
    value.modes = {static_cast<JuMode>(55), static_cast<JuMode>(-7)};

    const JuAll read = WriteAndRead(value);

    CHECK(read.mode == value.mode);
    CHECK(read.modes == value.modes);
}

TEST_CASE("JsonUtility: partial vectors keep the other components")
{
    const JuAll initial{};
    CHECK(Overwrite(R"({"v3":{"y":9}})", initial).v3 == SDEngine::Vector3{1.0f, 9.0f, 3.0f});
    CHECK(Overwrite(R"({"v3":{}})", initial).v3 == initial.v3);
    CHECK(Overwrite(R"({"v3":{"k":5}})", initial).v3 == initial.v3);
    CHECK(Overwrite(R"({"q":{"x":0.5}})", initial).q == SDEngine::Quaternion{0.5f, 0.0f, 0.0f, 1.0f});
    CHECK(Overwrite(R"({"c":{"g":9}})", initial).c == SDEngine::Color{0.1f, 9.0f, 0.3f, 0.4f});
    // リストの要素は、前の値を持たない。無い成分は 0。
    JuAll with_points;
    with_points.points = {{4.0f, 5.0f, 6.0f}};
    CHECK(Overwrite(R"({"points":[{"y":9}]})", with_points).points ==
          std::vector<SDEngine::Vector3>{{0.0f, 9.0f, 0.0f}});

    const auto read = JsonUtility::FromJson<JuAll>(R"({"v3":{"y":9},"v2":{}})");
    REQUIRE(read.has_value());
    CHECK(read->v3 == SDEngine::Vector3{1.0f, 9.0f, 3.0f});
    CHECK(read->v2 == initial.v2);
}

TEST_CASE("JsonUtility: lists are replaced")
{
    const JuAll initial{};
    REQUIRE(initial.ints.size() == 3);
    CHECK(Overwrite(R"({"ints":[9]})", initial).ints == std::vector<int32_t>{9});
    CHECK(Overwrite(R"({"ints":[]})", initial).ints.empty());
    CHECK(Overwrite(R"({"ints":[9,8,7,6]})", initial).ints == std::vector<int32_t>{9, 8, 7, 6});
}

TEST_CASE("JsonUtility: the first of repeated fields is used")
{
    const JuAll initial{};
    CHECK(Overwrite(R"({"i":1,"i":2})", initial).i == 1);
    CHECK(Overwrite(R"({"inner":{"a":7,"a":8}})", initial).inner.a == 7);
    CHECK(Overwrite(R"({"inners":[{"a":7,"a":8}]})", initial).inners.at(0).a == 7);

    // 捨てた 2 つ目の入れ子のあとも、読み続ける。
    const JuAll read = Overwrite(R"({"inner":{"a":7},"inner":{"b":9.0},"i":3})", initial);
    CHECK(read.inner.a == 7);
    CHECK(read.inner.b == initial.inner.b);
    CHECK(read.i == 3);
}

TEST_CASE("JsonUtility: missing fields keep the initial values")
{
    const auto empty = JsonUtility::FromJson<JuAll>("{}");
    REQUIRE(empty.has_value());
    CHECK(*empty == JuAll{});

    const auto one = JsonUtility::FromJson<JuAll>(R"({"i":9})");
    REQUIRE(one.has_value());
    JuAll expected;
    expected.i = 9;
    CHECK(*one == expected);

    const JuAll filled = MakeFilled();
    CHECK(Overwrite("{}", filled) == filled);
    expected = filled;
    expected.i = 9;
    CHECK(Overwrite(R"({"i":9})", filled) == expected);
}

TEST_CASE("JsonUtility: missing fields in nested values")
{
    const std::string text = R"({"inner":{"a":9},"inners":[{"a":9}]})";
    const JuInner from_initial{9, 2.5f, {3.0f, 4.0f}};

    const auto read = JsonUtility::FromJson<JuAll>(text);
    REQUIRE(read.has_value());
    CHECK(read->inner == from_initial);
    CHECK(read->inners == std::vector<JuInner>{from_initial});

    JuAll value;
    value.inner = JuInner{7, 8.0f, {5.0f, 6.0f}};
    value.inners = {JuInner{7, 8.0f, {5.0f, 6.0f}}};
    const JuAll written = Overwrite(text, value);
    CHECK(written.inner == JuInner{9, 8.0f, {5.0f, 6.0f}});
    CHECK(written.inners == std::vector<JuInner>{from_initial});
}

TEST_CASE("JsonUtility: unknown fields are ignored")
{
    const auto read = JsonUtility::FromJson<JuAll>(
        R"({"zzz":1,"nul":null,"obj":{"a":1},"i":9,"inner":{"zzz":null,"a":4,"obj":{"b":[1]}}})");
    REQUIRE(read.has_value());
    JuAll expected;
    expected.i = 9;
    expected.inner.a = 4;
    CHECK(*read == expected);
}

TEST_CASE("JsonUtility: wrong kinds fail")
{
    CheckReadFails(R"({"f":"x"})", "f");
    CheckReadFails(R"({"d":"x"})", "d");
    CheckReadFails(R"({"s":5})", "s");
    CheckReadFails(R"({"flag":1})", "flag");
    CheckReadFails(R"({"i":1.5})", "i");
    CheckReadFails(R"({"i":1.0})", "i");
    CheckReadFails(R"({"i":1e3})", "i");
    CheckReadFails(R"({"i":2147483648})", "i");
    CheckReadFails(R"({"i":true})", "i");
    CheckReadFails(R"({"l":9223372036854775808})", "l");
    CheckReadFails(R"({"mode":"One"})", "mode");
    CheckReadFails(R"({"mode":1.5})", "mode");
    CheckReadFails(R"({"mode":1.0})", "mode");
    CheckReadFails(R"({"mode":2147483648})", "mode");
    CheckReadFails(R"({"mode":-2147483649})", "mode");
    CheckReadFails(R"({"smallMode":256})", "smallMode");
    CheckReadFails(R"({"smallMode":-1})", "smallMode");
    CheckReadFails(R"({"v3":[1,2,3]})", "v3");
    CheckReadFails(R"({"v3":5})", "v3");
    CheckReadFails(R"({"v3":{"x":"a"}})", "v3");
    CheckReadFails(R"({"c":{"r":null}})", "c");
    CheckReadFails(R"({"ints":{}})", "ints");
    CheckReadFails(R"({"ints":[1,"a"]})", "ints");
    CheckReadFails(R"({"inner":5})", "inner");
    CheckReadFails(R"({"inner":{"b":"x"}})", "inner.b");
    CheckReadFails(R"({"inners":[{"a":1},{"a":"x"}]})", "inners.a");

    for (const std::string field :
         {"flag", "i", "l",     "f",    "d",      "s",      "mode",   "smallMode", "v2",      "v3",  "v4",
          "q",    "c", "inner", "ints", "inners", "floats", "points", "modes",     "strings", "refs"})
    {
        CheckReadFails(std::format(R"({{"{}":null}})", field), field);
    }

    // 空の参照は null で書くので、null を読める。
    const auto empty_ref = JsonUtility::FromJson<JuAll>(R"({"ref":null,"refs":[null]})");
    REQUIRE(empty_ref.has_value());
    CHECK(empty_ref->ref == SDEngine::EntityRef{});
    CHECK(empty_ref->refs == std::vector<SDEngine::EntityRef>{SDEngine::EntityRef{}});
}

TEST_CASE("JsonUtility: a failed overwrite keeps the value")
{
    const JuAll before = MakeFilled();
    JuAll value = before;

    // refs は最後に登録した項目。前の項目は、全部読めている。
    const auto result =
        JsonUtility::FromJsonOverwrite(R"({"i":9,"s":"new","v3":{"y":7},"inner":{"a":5},"ints":[7],"refs":5})", value);

    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().starts_with("refs:"));
    CHECK(value == before);
}

TEST_CASE("JsonUtility: NaN and infinity fail")
{
    for (const float bad : {NOT_A_NUMBER, POSITIVE_INFINITY, -POSITIVE_INFINITY})
    {
        JuAll value;
        value.f = bad;
        CheckWriteFails(value, "f");

        value = JuAll{};
        value.d = static_cast<double>(bad);
        CheckWriteFails(value, "d");

        value = JuAll{};
        value.v3.y = bad;
        CheckWriteFails(value, "v3");

        value = JuAll{};
        value.floats = {1.0f, bad};
        CheckWriteFails(value, "floats");

        value = JuAll{};
        value.inner.b = bad;
        CheckWriteFails(value, "inner.b");

        value = JuAll{};
        value.inners = {JuInner{}, JuInner{1, bad, {}}};
        CheckWriteFails(value, "inners.b");
    }

    JuKept kept;
    kept.curve.keys = {{0.0f, NOT_A_NUMBER, 0.0f, 0.0f}};
    CheckWriteFails(kept, "curve");

    kept = JuKept{};
    kept.gradient.color_keys = {{0.0f, {NOT_A_NUMBER, 0.0f, 0.0f, 1.0f}}};
    CheckWriteFails(kept, "gradient");

    kept = JuKept{};
    kept.gradient.alpha_keys = {{0.0f, NOT_A_NUMBER}};
    CheckWriteFails(kept, "gradient");
}

TEST_CASE("JsonUtility: invalid UTF-8 is replaced")
{
    const std::string broken = std::string("a\xFF") + "b";
    const std::string replaced = std::string("a\xEF\xBF\xBD") + "b";
    JuAll value;
    value.s = broken;
    value.named.name = broken;
    value.strings = {broken};

    const JuAll read = WriteAndRead(value);

    CHECK(read.s == replaced);
    CHECK(read.named.name == replaced);
    CHECK(read.strings == std::vector<std::string>{replaced});
}

TEST_CASE("JsonUtility: an empty reference is not an error")
{
    JuAll value;
    value.ref = SDEngine::EntityRef{};
    value.refs = {SDEngine::EntityRef{}};

    const auto text = JsonUtility::ToJson(value);

    REQUIRE(text.has_value());
    CHECK(text->contains(R"("ref":null)"));
    CHECK(text->contains(R"("refs":[null])"));
}

TEST_CASE("JsonUtility: broken text fails")
{
    const auto valid = JsonUtility::ToJson(MakeFilled());
    REQUIRE(valid.has_value());
    REQUIRE(JsonUtility::FromJson<JuAll>(*valid).has_value());

    // 長さ 0（空の文字列）から、終わりの 1 バイト前まで。
    for (size_t length = 0; length < valid->size(); ++length)
    {
        CAPTURE(length);
        const auto read = JsonUtility::FromJson<JuAll>(std::string_view(*valid).substr(0, length));
        REQUIRE_FALSE(read.has_value());
        CHECK_FALSE(read.error().empty());
    }

    const std::vector<std::string> texts{
        " \n\t",          "[]",         "1",           "null",        "\"a\"",   R"({"d":1e400})",
        R"({"f":1e400})", *valid + "x", *valid + "{}", R"({"i":1,})", R"({i:1})"};
    for (const std::string& text : texts)
    {
        CAPTURE(text);
        JuAll value = MakeFilled();
        const auto read = JsonUtility::FromJsonOverwrite(text, value);
        REQUIRE_FALSE(read.has_value());
        CHECK_FALSE(read.error().empty());
        CHECK(value == MakeFilled());
    }
}
