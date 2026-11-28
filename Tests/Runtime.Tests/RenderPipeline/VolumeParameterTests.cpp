#include <cstdint>
#include <ostream>
#include <string>
#include <typeindex>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"
#include "RenderPipeline/VolumeTestComponents.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;

    constexpr double TOLERANCE = 1e-5;

    const FieldInfo& FieldOf(const ComponentTypeInfo& info, std::string_view name)
    {
        const auto found = info.FindField(name);
        REQUIRE(found.has_value());
        return found->get();
    }
}

// 受け入れ条件（補助）: Curve と Vector2 の補間。float と Color は lerp（D-VOL-04）
TEST_CASE("float, Color and Vector2 parameters interpolate by lerp")
{
    FloatParameter number{2.0f};
    number.Interp(number, FloatParameter{6.0f}, 0.25f);
    CHECK(doctest::Approx(number.value).epsilon(TOLERANCE) == 3.0);

    ColorParameter color{Color{0.0f, 1.0f, 2.0f, 1.0f}};
    color.Interp(color, ColorParameter{Color{1.0f, 0.0f, 4.0f, 0.0f}}, 0.5f);
    CHECK(doctest::Approx(color.value.r).epsilon(TOLERANCE) == 0.5);
    CHECK(doctest::Approx(color.value.g).epsilon(TOLERANCE) == 0.5);
    CHECK(doctest::Approx(color.value.b).epsilon(TOLERANCE) == 3.0);
    CHECK(doctest::Approx(color.value.a).epsilon(TOLERANCE) == 0.5);

    Vector2Parameter vector{Vector2{0.0f, 10.0f}};
    vector.Interp(vector, Vector2Parameter{Vector2{4.0f, 20.0f}}, 0.25f);
    CHECK(doctest::Approx(vector.value.x).epsilon(TOLERANCE) == 1.0);
    CHECK(doctest::Approx(vector.value.y).epsilon(TOLERANCE) == 12.5);

    Vector4Parameter vector4{Vector4{0.0f, 1.0f, 2.0f, 3.0f}};
    vector4.Interp(vector4, Vector4Parameter{Vector4{4.0f, 1.0f, 4.0f, 7.0f}}, 0.5f);
    CHECK(doctest::Approx(vector4.value.x).epsilon(TOLERANCE) == 2.0);
    CHECK(doctest::Approx(vector4.value.y).epsilon(TOLERANCE) == 1.0);
    CHECK(doctest::Approx(vector4.value.z).epsilon(TOLERANCE) == 3.0);
    CHECK(doctest::Approx(vector4.value.w).epsilon(TOLERANCE) == 5.0);
    CHECK(Vector4Parameter{Vector4{1, 2, 3, 4}}.HashValue() != Vector4Parameter{Vector4{1, 2, 3, 5}}.HashValue());
}

TEST_CASE("ClampedFloat and MinFloat interpolate like float")
{
    ClampedFloatParameter clamped{0.0f, 0.0f, 1.0f};
    clamped.Interp(clamped, ClampedFloatParameter{1.0f, 0.0f, 1.0f}, 0.4f);
    CHECK(doctest::Approx(clamped.value).epsilon(TOLERANCE) == 0.4);

    MinFloatParameter floor{1.0f, 0.0f};
    floor.Interp(floor, MinFloatParameter{3.0f, 0.0f}, 0.5f);
    CHECK(doctest::Approx(floor.value).epsilon(TOLERANCE) == 2.0);
}

TEST_CASE("bool, enum, texture and curve parameters are replaced when t > 0, and kept at t = 0")
{
    BoolParameter flag{false};
    flag.Interp(flag, BoolParameter{true}, 0.0f);
    CHECK_FALSE(flag.value);
    flag.Interp(flag, BoolParameter{true}, 0.001f);
    CHECK(flag.value);

    EnumParameter<TestVolumeQuality> quality{TestVolumeQuality::Low};
    quality.Interp(quality, EnumParameter<TestVolumeQuality>{TestVolumeQuality::Ultra}, 0.0f);
    CHECK(quality.value == TestVolumeQuality::Low);
    quality.Interp(quality, EnumParameter<TestVolumeQuality>{TestVolumeQuality::Ultra}, 0.1f);
    CHECK(quality.value == TestVolumeQuality::Ultra);

    const AssetRef texture_a{*Guid::Parse("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 0};
    const AssetRef texture_b{*Guid::Parse("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"), 0};
    TextureParameter texture{texture_a};
    texture.Interp(texture, TextureParameter{texture_b}, 0.0f);
    CHECK(texture.value == texture_a);
    texture.Interp(texture, TextureParameter{texture_b}, 0.5f);
    CHECK(texture.value == texture_b);

    Curve target;
    target.keys.push_back(CurveKey{0.0f, 1.0f, 0.0f, 0.0f});
    CurveParameter curve;
    curve.Interp(curve, CurveParameter{target}, 0.0f);
    CHECK(curve.value.keys.empty());
    curve.Interp(curve, CurveParameter{target}, 0.5f);
    CHECK(curve.value == target);
}

TEST_CASE("Assign copies the value and override, but not the range")
{
    ClampedFloatParameter destination{0.0f, 0.0f, 10.0f};
    ClampedFloatParameter source{0.7f, 0.0f, 1.0f};
    source.override_state = true;
    destination.Assign(source);
    CHECK(destination.value == 0.7f);
    CHECK(destination.override_state);
    CHECK(destination.max_value == 10.0f);
}

// 型情報: パラメータの型から ftype とメタ情報が決まり、既定値は {"override", "value"}（D-VOL-14）
TEST_CASE("the parameter type decides ftype and meta of the field, and the default is {override, value}")
{
    const auto registered = TypeRegistry::Get().FindVolumeOverride("TestVolumeAll");
    REQUIRE(registered.has_value());
    const ComponentTypeInfo& info = registered->get();
    CHECK(info.category == "Post-processing");
    CHECK(info.class_id == 114);
    REQUIRE(info.fields.size() == 9);

    const FieldInfo& number = FieldOf(info, "floatValue");
    CHECK(number.type == FieldType::Float);
    CHECK(number.meta.tooltip == "ふつうの float");
    CHECK(number.default_value() == nlohmann::json{{"override", false}, {"value", 1.0}});

    const FieldInfo& clamped = FieldOf(info, "clampedValue");
    CHECK(clamped.type == FieldType::Float);
    REQUIRE(clamped.meta.range.has_value());
    CHECK(clamped.meta.range->min == 0.0f);
    CHECK(clamped.meta.range->max == 2.0f);

    const FieldInfo& floor = FieldOf(info, "floorValue");
    CHECK(floor.type == FieldType::Float);
    CHECK(floor.meta.min == 1.0f);
    CHECK_FALSE(floor.meta.range.has_value());

    const FieldInfo& tint = FieldOf(info, "tint");
    CHECK(tint.type == FieldType::Color);
    CHECK(tint.meta.hdr);
    CHECK(tint.meta.show_alpha);

    CHECK(FieldOf(info, "flag").type == FieldType::Bool);
    CHECK(FieldOf(info, "flag").default_value() == nlohmann::json{{"override", false}, {"value", false}});

    const FieldInfo& quality = FieldOf(info, "quality");
    CHECK(quality.type == FieldType::Enum);
    CHECK(quality.enum_name == "TestVolumeQuality");
    CHECK(quality.default_value() == nlohmann::json{{"override", false}, {"value", "High"}});

    const FieldInfo& mask = FieldOf(info, "mask");
    CHECK(mask.type == FieldType::Ref);
    REQUIRE(mask.ref.has_value());
    CHECK(mask.ref->kind == RefKind::Asset);
    CHECK(mask.ref->asset_type == "Texture");
    CHECK(mask.default_value()["value"] == nlohmann::json{{"guid", "11111111111111111111111111111111"}, {"fileID", 0}});

    CHECK(FieldOf(info, "response").type == FieldType::Curve);
    CHECK(FieldOf(info, "center").type == FieldType::Vec2);
    CHECK(FieldOf(info, "center").default_value()["value"] == nlohmann::json::array({0.5, 0.5}));
}

TEST_CASE("the default of every field equals the C++ initial value")
{
    const auto registered = TypeRegistry::Get().FindVolumeOverride("TestVolumeAll");
    REQUIRE(registered.has_value());
    const nlohmann::json defaults = registered->get().default_to_json();
    const TestVolumeAll initial;
    const nlohmann::json written = registered->get().ToJson(&initial);
    CHECK(defaults == written);
    for (const FieldInfo& field : registered->get().fields)
    {
        CHECK(field.default_value() == written[field.name]);
    }
}

TEST_CASE("a field is written from {override, value}, and a bad value leaves the parameter unchanged")
{
    const auto registered = TypeRegistry::Get().FindVolumeOverride("TestVolumeAll");
    REQUIRE(registered.has_value());
    TestVolumeAll component;

    const auto good = registered->get().FromJson(
        &component,
        nlohmann::json{
            {"floatValue", {{"override", true}, {"value", 4.5}}},
            {"quality", {{"value", "Ultra"}}},
            {"response",
             {{"value",
               {{"keys", nlohmann::json::array({{{"time", 0.0}, {"value", 1.0}, {"inSlope", 0.0}, {"outSlope", 2.0}}})},
                {"preInfinity", 2},
                {"postInfinity", 0}}}}}});
    REQUIRE(good.has_value());
    CHECK(component.float_value.override_state);
    CHECK(component.float_value.value == 4.5f);
    CHECK_FALSE(component.quality.override_state);
    CHECK(component.quality.value == TestVolumeQuality::Ultra);
    REQUIRE(component.response.value.keys.size() == 1);
    CHECK(component.response.value.keys[0].out_slope == 2.0f);
    CHECK(component.response.value.post_infinity == 0);

    const auto bad_value = registered->get().FromJson(
        &component, nlohmann::json{{"floatValue", {{"override", false}, {"value", "text"}}}});
    CHECK_FALSE(bad_value.has_value());
    CHECK(component.float_value.override_state);
    CHECK(component.float_value.value == 4.5f);

    const auto unknown_key =
        registered->get().FromJson(&component, nlohmann::json{{"floatValue", {{"overide", false}}}});
    CHECK_FALSE(unknown_key.has_value());
    CHECK(component.float_value.override_state);

    const auto not_object = registered->get().FromJson(&component, nlohmann::json{{"floatValue", 1.0}});
    CHECK_FALSE(not_object.has_value());
}

TEST_CASE("a Curve survives the JSON round trip")
{
    Curve curve;
    curve.keys.push_back(CurveKey{0.0f, 0.5f, 1.0f, -1.0f});
    curve.keys.push_back(CurveKey{1.0f, 2.0f, 0.25f, 0.0f});
    curve.pre_infinity = 4;
    curve.post_infinity = 8;
    Curve restored;
    REQUIRE(FieldFromJson(FieldToJson(curve), restored).has_value());
    CHECK(restored == curve);
    CHECK_FALSE(FieldFromJson(nlohmann::json{{"keys", 1}}, restored).has_value());
    CHECK(restored == curve);
}

TEST_CASE("the macro registers the component in VolumeComponentRegistry, and the registry creates it with the defaults")
{
    const auto info = VolumeComponentRegistry::Get().Find("TestVolumeAll");
    REQUIRE(info.has_value());
    CHECK(info->get().category == "Post-processing");
    CHECK(VolumeComponentRegistry::Get().Find(std::type_index(typeid(TestVolumeAll))).has_value());
    const auto component = VolumeComponentRegistry::Get().Create(info->get());
    REQUIRE(component != nullptr);
    CHECK(component->GetParameterCount() == 9);
    CHECK(&component->GetInfo() == &info->get());
    const auto& typed = static_cast<const TestVolumeAll&>(*component);
    CHECK(&component->GetParameter(0) == &typed.float_value);
    CHECK(&component->GetParameter(8) == &typed.center);
    CHECK(component->IsActive());
}
