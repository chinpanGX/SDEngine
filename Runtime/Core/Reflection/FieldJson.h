#pragma once

#include <concepts>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

#include <nlohmann/json_fwd.hpp>

#include "Core/Assert.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

namespace SDEngine
{
    // SDENGINE_ENUM が、列挙型のある名前空間に作る関数（ADL で見つかる）が返す EnumInfo を持つ列挙型。
    template <typename E>
    concept ReflectedEnum = std::is_enum_v<E> && requires(E value) {
        { ReflectEnumInfo(value) } -> std::same_as<const EnumInfo&>;
    };

    // フィールドの C++ の型から、型情報の ftype を引く。
    template <typename T>
    struct FieldTraits;

    template <>
    struct FieldTraits<bool>
    {
        static constexpr FieldType TYPE = FieldType::Bool;
    };

    template <>
    struct FieldTraits<int32_t>
    {
        static constexpr FieldType TYPE = FieldType::Int;
    };

    template <>
    struct FieldTraits<float>
    {
        static constexpr FieldType TYPE = FieldType::Float;
    };

    template <>
    struct FieldTraits<Vector2>
    {
        static constexpr FieldType TYPE = FieldType::Vec2;
    };

    template <>
    struct FieldTraits<Vector3>
    {
        static constexpr FieldType TYPE = FieldType::Vec3;
    };

    template <>
    struct FieldTraits<Vector4>
    {
        static constexpr FieldType TYPE = FieldType::Vec4;
    };

    template <>
    struct FieldTraits<Quaternion>
    {
        static constexpr FieldType TYPE = FieldType::Quat;
    };

    template <>
    struct FieldTraits<Color>
    {
        static constexpr FieldType TYPE = FieldType::Color;
    };

    template <>
    struct FieldTraits<std::string>
    {
        static constexpr FieldType TYPE = FieldType::String;
    };

    template <>
    struct FieldTraits<EntityRef>
    {
        static constexpr FieldType TYPE = FieldType::Ref;
    };

    template <>
    struct FieldTraits<AssetRef>
    {
        static constexpr FieldType TYPE = FieldType::Ref;
    };

    template <typename E>
        requires ReflectedEnum<E>
    struct FieldTraits<E>
    {
        static constexpr FieldType TYPE = FieldType::Enum;
    };

    template <typename T>
    concept FieldValue = requires { FieldTraits<T>::TYPE; };

    // float の最大値に丸められる範囲の上限（最大値と次の値の中間）。これ以上は float に収まらない。
    // 有効桁 9 桁で書いた float の最大値は、最大値より少し大きい double になるので、最大値そのものでは比べない。
    inline constexpr double FLOAT_OVERFLOW_LIMIT = static_cast<double>(std::numeric_limits<float>::max()) + 0x1p103;

    // 値の書き方は、notes C §2.3 の表と 02_規約（GUID はハイフンなし小文字 32 桁、アセット参照は {"guid", "fileID"}）。
    // float は有効桁 9 桁で書く（N-21-01）。
    [[nodiscard]] nlohmann::json FieldToJson(bool value);
    [[nodiscard]] nlohmann::json FieldToJson(int32_t value);
    [[nodiscard]] nlohmann::json FieldToJson(float value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector2& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector3& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector4& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Quaternion& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Color& value);
    [[nodiscard]] nlohmann::json FieldToJson(const std::string& value);
    // 無参照は null。
    [[nodiscard]] nlohmann::json FieldToJson(const EntityRef& value);
    [[nodiscard]] nlohmann::json FieldToJson(const AssetRef& value);

    // 失敗したときは out を変えない。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, bool& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, int32_t& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, float& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector2& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector3& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector4& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Quaternion& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Color& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, std::string& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, EntityRef& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, AssetRef& out);

    // enum は SDENGINE_ENUM に書いた名前の文字列。値が EnumInfo に無いときはバグとして止める。
    [[nodiscard]] nlohmann::json EnumToJson(const EnumInfo& info, int32_t value);
    // 失敗したときは out を変えない。
    [[nodiscard]] Result<void, FieldError> EnumFromJson(const nlohmann::json& json, const EnumInfo& info, int32_t& out);

    template <typename E>
        requires ReflectedEnum<E>
    [[nodiscard]] nlohmann::json FieldToJson(E value)
    {
        return EnumToJson(ReflectEnumInfo(value), static_cast<int32_t>(std::to_underlying(value)));
    }

    template <typename E>
        requires ReflectedEnum<E>
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, E& out)
    {
        int32_t number = static_cast<int32_t>(std::to_underlying(out));
        if (const auto result = EnumFromJson(json, ReflectEnumInfo(out), number); !result)
        {
            return result;
        }
        out = static_cast<E>(number);
        return {};
    }
}
