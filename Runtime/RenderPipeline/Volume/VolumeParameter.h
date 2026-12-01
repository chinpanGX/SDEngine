#pragma once

#include <algorithm>
#include <cstddef>
#include <span>
#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "Core/Assert.h"
#include "Core/Hash64.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::RenderPipeline
{
    // 型を消した Volume のパラメータ。ブレンドが、型を知らずに値を補間するために使う。
    class VolumeParameterBase
    {
      public:
        VolumeParameterBase() = default;
        VolumeParameterBase(const VolumeParameterBase&) = default;
        VolumeParameterBase& operator=(const VolumeParameterBase&) = default;
        virtual ~VolumeParameterBase() = default;

        // 値を上書きするか（Inspector の override のチェック）。
        bool override_state = false;

        // この値を、from と to を t で補間した値にする。from がこのパラメータ自身でもよい。型が違うのはバグ。
        virtual void Interp(const VolumeParameterBase& from, const VolumeParameterBase& to, float t) = 0;

        // 値と override を other から写す。範囲などの、型ごとの設定は写さない。
        virtual void Assign(const VolumeParameterBase& other) = 0;

        // 値のハッシュ（override は含まない）。LUT
        // の焼き直しの判定が毎フレーム使うので、ヒープを確保しない。
        [[nodiscard]] virtual uint64_t HashValue() const = 0;
    };

    // 補間の規則。float、Color、Vector2、Vector4 は成分ごとの lerp、
    // それ以外（bool、enum、texture、curve）は t > 0 のとき to に置き換える。
    template <typename T> [[nodiscard]] T InterpolateValue(const T& from, const T& to, float t)
    {
        const float clamped = std::clamp(t, 0.0f, 1.0f);
        const auto lerp = [clamped](float a, float b) { return a + (b - a) * clamped; };
        if constexpr (std::same_as<T, float>)
        {
            return lerp(from, to);
        }
        else if constexpr (std::same_as<T, Color>)
        {
            return Color{lerp(from.r, to.r), lerp(from.g, to.g), lerp(from.b, to.b), lerp(from.a, to.a)};
        }
        else if constexpr (std::same_as<T, Vector2>)
        {
            return Vector2{lerp(from.x, to.x), lerp(from.y, to.y)};
        }
        else if constexpr (std::same_as<T, Vector4>)
        {
            return Vector4{lerp(from.x, to.x), lerp(from.y, to.y), lerp(from.z, to.z), lerp(from.w, to.w)};
        }
        else
        {
            return t > 0.0f ? to : from;
        }
    }

    // 値と override を持つパラメータ。型ごとの設定（範囲など）は、派生クラスが持つ。
    template <typename T> class VolumeParameter : public VolumeParameterBase
    {
      public:
        using ValueType = T;

        VolumeParameter() = default;
        explicit VolumeParameter(T initial) : value(std::move(initial))
        {
        }

        T value{};

        void Interp(const VolumeParameterBase& from, const VolumeParameterBase& to, float t) override
        {
            if constexpr (std::is_trivially_copyable_v<T>)
            {
                this->value = InterpolateValue(Downcast(from).value, Downcast(to).value, t);
            }
            else
            {
                // curve などは InterpolateValue と同じ規則で、コピー代入で写す。値で返すと毎フレーム確保するが、
                // コピー代入は今の容量を使い回す（NFR-11）。
                this->value = t > 0.0f ? Downcast(to).value : Downcast(from).value;
            }
        }

        void Assign(const VolumeParameterBase& other) override
        {
            const VolumeParameter& source = Downcast(other);
            this->value = source.value;
            this->override_state = source.override_state;
        }

        [[nodiscard]] uint64_t HashValue() const override
        {
            if constexpr (std::same_as<T, AssetRef>)
            {
                return Mix64(Hash64(std::as_bytes(this->value.guid.GetBytes())) ^
                             static_cast<uint64_t>(this->value.file_id));
            }
            else if constexpr (std::same_as<T, Curve>)
            {
                const uint64_t infinity =
                    (static_cast<uint64_t>(static_cast<uint32_t>(this->value.pre_infinity)) << 32) |
                    static_cast<uint32_t>(this->value.post_infinity);
                return Mix64(Hash64(std::as_bytes(std::span(this->value.keys))) ^ infinity);
            }
            else
            {
                // float、Color、Vector2、bool、enum。パディングが無い型だけ
                static_assert(std::is_trivially_copyable_v<T>);
                return Hash64(std::as_bytes(std::span(&this->value, 1)));
            }
        }

        // 型情報のメタ情報と、フィールドの型を、型ごとの設定で書き換える。既定では何もしない。
        void DescribeMeta(FieldInfo& /*info*/) const
        {
        }

      private:
        [[nodiscard]] static const VolumeParameter& Downcast(const VolumeParameterBase& parameter)
        {
            const auto* typed = dynamic_cast<const VolumeParameter*>(&parameter);
            Check(typed != nullptr, "型の違う Volume のパラメータを補間した");
            return *typed;
        }
    };

    class FloatParameter : public VolumeParameter<float>
    {
      public:
        FloatParameter() = default;
        explicit FloatParameter(float initial) : VolumeParameter<float>(initial)
        {
        }
    };

    // スライダー。範囲は型情報の range（Inspector のスライダーの端）。
    class ClampedFloatParameter : public VolumeParameter<float>
    {
      public:
        ClampedFloatParameter() = default;
        ClampedFloatParameter(float initial, float min, float max)
            : VolumeParameter<float>(initial), min_value(min), max_value(max)
        {
        }

        float min_value = 0.0f;
        float max_value = 1.0f;

        void DescribeMeta(FieldInfo& info) const
        {
            info.meta.range = FieldRange{this->min_value, this->max_value};
        }
    };

    // 下限だけがある値。
    class MinFloatParameter : public VolumeParameter<float>
    {
      public:
        MinFloatParameter() = default;
        MinFloatParameter(float initial, float min) : VolumeParameter<float>(initial), min_value(min)
        {
        }

        float min_value = 0.0f;

        void DescribeMeta(FieldInfo& info) const
        {
            info.meta.min = this->min_value;
        }
    };

    // リニアの RGBA。hdr は 1 を超える値を許す、show_alpha はアルファの欄を出す（Inspector の指定）。
    class ColorParameter : public VolumeParameter<Color>
    {
      public:
        ColorParameter() = default;
        explicit ColorParameter(Color initial, bool hdr_color = false, bool alpha_visible = false)
            : VolumeParameter<Color>(initial), hdr(hdr_color), show_alpha(alpha_visible)
        {
        }

        bool hdr = false;
        bool show_alpha = false;

        void DescribeMeta(FieldInfo& info) const
        {
            info.meta.hdr = this->hdr;
            info.meta.show_alpha = this->show_alpha;
        }
    };

    class BoolParameter : public VolumeParameter<bool>
    {
      public:
        BoolParameter() = default;
        explicit BoolParameter(bool initial) : VolumeParameter<bool>(initial)
        {
        }
    };

    // E は列挙型。型情報に出すので、SDENGINE_VOLUME_COMPONENT より前に、E の SDENGINE_ENUM を .cpp に書く。
    template <typename E>
        requires std::is_enum_v<E>
    class EnumParameter : public VolumeParameter<E>
    {
      public:
        EnumParameter() = default;
        explicit EnumParameter(E initial) : VolumeParameter<E>(initial)
        {
        }
    };

    // アセット（Texture）への参照。値は GUID とサブアセットの fileID（AssetRef。Texture の本体は fileID 0）。
    // 型情報では、アセットの種類が Texture の参照（ref）にする。GUID からパスは Asset::AssetRegistry::FindPath で引く。
    class TextureParameter : public VolumeParameter<AssetRef>
    {
      public:
        TextureParameter() = default;
        explicit TextureParameter(AssetRef initial) : VolumeParameter<AssetRef>(initial)
        {
        }

        void DescribeMeta(FieldInfo& info) const
        {
            info.type = FieldType::Ref;
            info.ref = RefInfo{.kind = RefKind::Asset, .asset_type = "Texture", .required_components = {}};
        }
    };

    class CurveParameter : public VolumeParameter<Curve>
    {
      public:
        CurveParameter() = default;
        explicit CurveParameter(Curve initial) : VolumeParameter<Curve>(std::move(initial))
        {
        }
    };

    class Vector2Parameter : public VolumeParameter<Vector2>
    {
      public:
        Vector2Parameter() = default;
        explicit Vector2Parameter(Vector2 initial) : VolumeParameter<Vector2>(initial)
        {
        }
    };

    class Vector4Parameter : public VolumeParameter<Vector4>
    {
      public:
        Vector4Parameter() = default;
        explicit Vector4Parameter(Vector4 initial) : VolumeParameter<Vector4>(initial)
        {
        }
    };
}
