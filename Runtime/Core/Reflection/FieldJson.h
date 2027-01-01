#pragma once

#include <concepts>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Core/Assert.h"
#include "Core/Reflection/TrackedBool.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

namespace SDEngine
{
    // どの .cpp でも、下の型をフィールドにできるように、ここで宣言する。定義は Gradient.cpp と MinMaxCurve.cpp。
    [[nodiscard]] const EnumInfo& ReflectEnumInfo(GradientMode);
    [[nodiscard]] const EnumInfo& ReflectEnumInfo(MinMaxCurveMode);
    [[nodiscard]] const EnumInfo& ReflectEnumInfo(MinMaxGradientMode);
    [[nodiscard]] const StructInfo& ReflectStructInfo(const MinMaxCurve*);
    [[nodiscard]] const StructInfo& ReflectStructInfo(const MinMaxGradient*);

    // SDENGINE_ENUM が、列挙型のある名前空間に作る関数（ADL で見つかる）が返す EnumInfo を持つ列挙型。
    template <typename E>
    concept ReflectedEnum = std::is_enum_v<E> && requires(E value) {
        { ReflectEnumInfo(value) } -> std::same_as<const EnumInfo&>;
    };

    // SDENGINE_STRUCT が、構造体のある名前空間に作る関数（ADL で見つかる）が返す StructInfo を持つ構造体。
    template <typename T>
    concept ReflectedStruct = std::is_class_v<T> && requires(const T* value) {
        { ReflectStructInfo(value) } -> std::same_as<const StructInfo&>;
    };

    // フィールドの C++ の型から、型情報の ftype を引く。
    template <typename T> struct FieldTraits;

    template <> struct FieldTraits<bool>
    {
        static constexpr FieldType TYPE = FieldType::Bool;
    };

    // 型情報と JSON では、bool と同じに扱う。
    template <> struct FieldTraits<TrackedBool>
    {
        static constexpr FieldType TYPE = FieldType::Bool;
    };

    template <> struct FieldTraits<int32_t>
    {
        static constexpr FieldType TYPE = FieldType::Int;
    };

    // 64 bit の整数（digest、fileID）。JSON では整数で書く。
    template <> struct FieldTraits<int64_t>
    {
        static constexpr FieldType TYPE = FieldType::Int64;
    };

    template <> struct FieldTraits<float>
    {
        static constexpr FieldType TYPE = FieldType::Float;
    };

    // 構造体とメッセージだけで使える。コンポーネントでは使えない。
    template <> struct FieldTraits<double>
    {
        static constexpr FieldType TYPE = FieldType::Double;
    };

    template <> struct FieldTraits<Vector2>
    {
        static constexpr FieldType TYPE = FieldType::Vec2;
    };

    template <> struct FieldTraits<Vector3>
    {
        static constexpr FieldType TYPE = FieldType::Vec3;
    };

    template <> struct FieldTraits<Vector4>
    {
        static constexpr FieldType TYPE = FieldType::Vec4;
    };

    template <> struct FieldTraits<Quaternion>
    {
        static constexpr FieldType TYPE = FieldType::Quat;
    };

    template <> struct FieldTraits<Color>
    {
        static constexpr FieldType TYPE = FieldType::Color;
    };

    template <> struct FieldTraits<Curve>
    {
        static constexpr FieldType TYPE = FieldType::Curve;
    };

    template <> struct FieldTraits<Gradient>
    {
        static constexpr FieldType TYPE = FieldType::Gradient;
    };

    template <> struct FieldTraits<std::string>
    {
        static constexpr FieldType TYPE = FieldType::String;
    };

    template <> struct FieldTraits<LayerMask>
    {
        static constexpr FieldType TYPE = FieldType::LayerMask;
    };

    template <> struct FieldTraits<EntityRef>
    {
        static constexpr FieldType TYPE = FieldType::Ref;
    };

    template <> struct FieldTraits<AssetRef>
    {
        static constexpr FieldType TYPE = FieldType::Ref;
    };

    template <typename E>
        requires ReflectedEnum<E>
    struct FieldTraits<E>
    {
        static constexpr FieldType TYPE = FieldType::Enum;
    };

    // メッセージだけの、JSON のままのフィールド（命令の本文、表）。コンポーネントでは使えない。
    template <> struct FieldTraits<nlohmann::json>
    {
        static constexpr FieldType TYPE = FieldType::Json;
    };

    // SDENGINE_STRUCT で登録した構造体。
    template <typename T>
        requires ReflectedStruct<T>
    struct FieldTraits<T>
    {
        static constexpr FieldType TYPE = FieldType::Struct;
    };

    // 要素の型が FieldTraits を持つ std::vector。要素の FieldInfo は FieldInfo::element に持つ。
    template <typename T>
        requires requires { FieldTraits<T>::TYPE; }
    struct FieldTraits<std::vector<T>>
    {
        static constexpr FieldType TYPE = FieldType::List;
    };

    template <typename T>
    concept FieldValue = requires { FieldTraits<T>::TYPE; };

    // float の最大値に丸められる範囲の上限（最大値と次の値の中間）。これ以上は float に収まらない。
    // 有効桁 9 桁で書いた float の最大値は、最大値より少し大きい double になるので、最大値そのものでは比べない。
    inline constexpr double FLOAT_OVERFLOW_LIMIT = static_cast<double>(std::numeric_limits<float>::max()) + 0x1p103;

    // 値の書き方は、GUID がハイフンなし小文字 32 桁、アセット参照が {"guid", "fileID"}。
    // float は有効桁 9 桁で書く。
    [[nodiscard]] nlohmann::json FieldToJson(bool value);
    [[nodiscard]] nlohmann::json FieldToJson(const TrackedBool& value);
    [[nodiscard]] nlohmann::json FieldToJson(int32_t value);
    [[nodiscard]] nlohmann::json FieldToJson(int64_t value);
    [[nodiscard]] nlohmann::json FieldToJson(float value);
    // 読み直すと同じ値になる桁で書く。NaN と無限大は null。
    [[nodiscard]] nlohmann::json FieldToJson(double value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector2& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector3& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Vector4& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Quaternion& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Color& value);
    [[nodiscard]] nlohmann::json FieldToJson(const Curve& value);
    // {"mode", "colorKeys": [{"time", "color": [赤, 緑, 青]}], "alphaKeys": [{"time", "alpha"}]}。
    [[nodiscard]] nlohmann::json FieldToJson(const Gradient& value);
    [[nodiscard]] nlohmann::json FieldToJson(const std::string& value);
    // 符号なしの整数（ビットの集合）。
    [[nodiscard]] nlohmann::json FieldToJson(const LayerMask& value);
    // 無参照は null。
    [[nodiscard]] nlohmann::json FieldToJson(const EntityRef& value);
    [[nodiscard]] nlohmann::json FieldToJson(const AssetRef& value);
    // JSON のまま（複製）。
    [[nodiscard]] nlohmann::json FieldToJson(const nlohmann::json& value);

    // 失敗したときは out を変えない。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, bool& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, TrackedBool& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, int32_t& out);
    // 整数だけを受ける（int64 に収まる範囲）。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, int64_t& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, float& out);
    // 有限の数だけを受ける。整数の形の数も受ける。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, double& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector2& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector3& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector4& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Quaternion& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Color& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Curve& out);
    // 断る値: 点が GRADIENT_MAX_KEYS より多い。時間が 0〜1 の外か、前の点より小さい。項目が無い。
    // 直して読むことはしない。同じ時間の点と、点の数 0 は受ける。色の点の color.a は 1 にする。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Gradient& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, std::string& out);
    // 0 から 4294967295 の整数だけを受ける。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, LayerMask& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, EntityRef& out);
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, AssetRef& out);
    // どんな JSON でも受ける。
    [[nodiscard]] Result<void, FieldError> FieldFromJson(const nlohmann::json& json, nlohmann::json& out);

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
