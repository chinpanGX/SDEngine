#include "pch.h"
#include "Core/Reflection/DigestBytes.h"

#include <bit>
#include <cmath>
#include <limits>

#include "Core/Gradient.h"
#include "Core/Hash64.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::unexpected<FieldError> BAD_VALUE{FieldError::BadValue};
        constexpr uint32_t QUIET_NAN_BITS = 0x7fc00000u;

        // JSON は nan と inf を書けず null にする（FieldJson）。null は NaN として入れる。
        Result<void, FieldError> AppendOneFloat(DigestBytes& out, const nlohmann::json& value)
        {
            if (value.is_null())
            {
                out.AppendFloat(std::numeric_limits<float>::quiet_NaN());
                return {};
            }
            if (!value.is_number())
            {
                return BAD_VALUE;
            }
            out.AppendFloat(static_cast<float>(value.get<double>()));
            return {};
        }

        Result<void, FieldError> AppendFloats(DigestBytes& out, const nlohmann::json& value, uint32_t count)
        {
            if (!value.is_array() || value.size() != count)
            {
                return BAD_VALUE;
            }
            for (const nlohmann::json& element : value)
            {
                if (const auto result = AppendOneFloat(out, element); !result)
                {
                    return result;
                }
            }
            return {};
        }

        Result<void, FieldError> AppendGuidText(DigestBytes& out, const nlohmann::json& value)
        {
            if (!value.is_string())
            {
                return BAD_VALUE;
            }
            const auto guid = Guid::Parse(value.get_ref<const std::string&>());
            if (!guid)
            {
                return BAD_VALUE;
            }
            out.AppendGuid(*guid);
            return {};
        }

        Result<void, FieldError> AppendCurve(DigestBytes& out, const nlohmann::json& value)
        {
            if (!value.is_object() || !value.contains("keys") || !value["keys"].is_array())
            {
                return BAD_VALUE;
            }
            const nlohmann::json& keys = value["keys"];
            out.AppendU32(static_cast<uint32_t>(keys.size()));
            for (const nlohmann::json& key : keys)
            {
                for (const char* name : {"time", "value", "inSlope", "outSlope"})
                {
                    if (!key.is_object() || !key.contains(name))
                    {
                        return BAD_VALUE;
                    }
                    if (const auto result = AppendOneFloat(out, key[name]); !result)
                    {
                        return result;
                    }
                }
            }
            for (const char* name : {"preInfinity", "postInfinity"})
            {
                if (!value.contains(name) || !value[name].is_number_integer())
                {
                    return BAD_VALUE;
                }
                out.AppendI32(static_cast<int32_t>(value[name].get<int64_t>()));
            }
            return {};
        }
        // 時間は、ファイルと同じ刻みで足す。刻みに丸めていない値を持つ側と、ファイルから読んだ側で、値を合わせるため。
        Result<void, FieldError> AppendGradient(DigestBytes& out, const nlohmann::json& value)
        {
            Gradient gradient;
            if (const auto result = FieldFromJson(value, gradient); !result)
            {
                return result;
            }
            out.AppendI32(static_cast<int32_t>(gradient.mode));
            out.AppendU32(static_cast<uint32_t>(gradient.color_keys.size()));
            for (const GradientColorKey& key : gradient.color_keys)
            {
                out.AppendU32(GradientTimeToTicks(key.time));
                out.AppendFloat(key.color.r);
                out.AppendFloat(key.color.g);
                out.AppendFloat(key.color.b);
            }
            out.AppendU32(static_cast<uint32_t>(gradient.alpha_keys.size()));
            for (const GradientAlphaKey& key : gradient.alpha_keys)
            {
                out.AppendU32(GradientTimeToTicks(key.time));
                out.AppendFloat(key.alpha);
            }
            return {};
        }
    }

    void DigestBytes::Clear() noexcept
    {
        this->bytes.clear();
    }

    void DigestBytes::AppendU8(uint8_t value)
    {
        this->bytes.push_back(static_cast<std::byte>(value));
    }

    void DigestBytes::AppendU32(uint32_t value)
    {
        for (uint32_t shift = 0; shift < 32; shift += 8)
        {
            this->AppendU8(static_cast<uint8_t>(value >> shift));
        }
    }

    void DigestBytes::AppendI32(int32_t value)
    {
        this->AppendU32(static_cast<uint32_t>(value));
    }

    void DigestBytes::AppendI64(int64_t value)
    {
        const uint64_t bits = static_cast<uint64_t>(value);
        for (uint32_t shift = 0; shift < 64; shift += 8)
        {
            this->AppendU8(static_cast<uint8_t>(bits >> shift));
        }
    }

    void DigestBytes::AppendFloat(float value)
    {
        this->AppendU32(std::isnan(value) ? QUIET_NAN_BITS : std::bit_cast<uint32_t>(value));
    }

    void DigestBytes::AppendString(std::string_view value)
    {
        this->AppendU32(static_cast<uint32_t>(value.size()));
        this->AppendRaw(value);
    }

    void DigestBytes::AppendRaw(std::string_view value)
    {
        const auto raw = std::as_bytes(std::span(value));
        this->bytes.insert(this->bytes.end(), raw.begin(), raw.end());
    }

    void DigestBytes::AppendGuid(const Guid& value)
    {
        for (const uint8_t byte : value.GetBytes())
        {
            this->AppendU8(byte);
        }
    }

    Result<void, FieldError> DigestBytes::AppendField(const FieldInfo& field, const nlohmann::json& value)
    {
        switch (field.type)
        {
        case FieldType::Bool:
            if (!value.is_boolean())
            {
                return BAD_VALUE;
            }
            this->AppendU8(value.get<bool>() ? 1 : 0);
            return {};
        case FieldType::Int:
            if (!value.is_number_integer())
            {
                return BAD_VALUE;
            }
            this->AppendI32(static_cast<int32_t>(value.get<int64_t>()));
            return {};
        case FieldType::Int64:
            if (!value.is_number_integer())
            {
                return BAD_VALUE;
            }
            this->AppendI64(value.get<int64_t>());
            return {};
        case FieldType::Float:
            return AppendOneFloat(*this, value);
        case FieldType::Vec2:
            return AppendFloats(*this, value, 2);
        case FieldType::Vec3:
            return AppendFloats(*this, value, 3);
        case FieldType::Vec4:
        case FieldType::Quat:
        case FieldType::Color:
            return AppendFloats(*this, value, 4);
        case FieldType::String:
            if (!value.is_string())
            {
                return BAD_VALUE;
            }
            this->AppendString(value.get_ref<const std::string&>());
            return {};
        case FieldType::Enum: {
            if (!value.is_string())
            {
                return BAD_VALUE;
            }
            const auto info = TypeRegistry::Get().FindEnum(field.enum_name);
            if (!info)
            {
                return BAD_VALUE;
            }
            for (const EnumValueInfo& entry : info->get().values)
            {
                if (entry.name == value.get_ref<const std::string&>())
                {
                    this->AppendI32(entry.value);
                    return {};
                }
            }
            return BAD_VALUE;
        }
        case FieldType::LayerMask:
            if (!value.is_number_unsigned())
            {
                return BAD_VALUE;
            }
            this->AppendU32(static_cast<uint32_t>(value.get<uint64_t>()));
            return {};
        case FieldType::Ref: {
            const bool is_asset = !field.ref || field.ref->kind == RefKind::Asset;
            if (value.is_null())
            {
                this->AppendGuid(Guid{});
                if (is_asset)
                {
                    this->AppendI64(0);
                }
                return {};
            }
            if (!value.is_object())
            {
                return BAD_VALUE;
            }
            if (is_asset)
            {
                if (!value.contains("guid") || !value.contains("fileID") || !value["fileID"].is_number_integer())
                {
                    return BAD_VALUE;
                }
                if (const auto result = AppendGuidText(*this, value["guid"]); !result)
                {
                    return result;
                }
                this->AppendI64(value["fileID"].get<int64_t>());
                return {};
            }
            if (!value.contains("entity"))
            {
                return BAD_VALUE;
            }
            return AppendGuidText(*this, value["entity"]);
        }
        case FieldType::Curve:
            return AppendCurve(*this, value);
        case FieldType::Gradient:
            return AppendGradient(*this, value);
        case FieldType::List: {
            if (!value.is_array() || !field.element)
            {
                return BAD_VALUE;
            }
            this->AppendU32(static_cast<uint32_t>(value.size()));
            for (const nlohmann::json& element : value)
            {
                if (const auto result = this->AppendField(*field.element, element); !result)
                {
                    return result;
                }
            }
            return {};
        }
        case FieldType::Struct: {
            const auto info = TypeRegistry::Get().FindStruct(field.struct_name);
            if (!info || !value.is_object())
            {
                return BAD_VALUE;
            }
            for (const FieldInfo& member : info->get().fields)
            {
                const auto found = value.find(member.name);
                if (found == value.end())
                {
                    return BAD_VALUE;
                }
                if (const auto result = this->AppendField(member, *found); !result)
                {
                    return result;
                }
            }
            return {};
        }
        case FieldType::Json:
        // double はコンポーネントに使えないので、digest の並びを決めていない。
        case FieldType::Double:
            return BAD_VALUE;
        }
        return BAD_VALUE;
    }

    std::span<const std::byte> DigestBytes::GetBytes() const noexcept
    {
        return this->bytes;
    }

    uint64_t DigestBytes::Hash() const noexcept
    {
        return Hash64(this->bytes);
    }

    uint64_t HashDocument(std::string_view kind, std::span<const std::byte> content)
    {
        DigestBytes bytes;
        bytes.AppendString(kind);
        for (const std::byte byte : content)
        {
            bytes.AppendU8(std::to_integer<uint8_t>(byte));
        }
        return bytes.Hash();
    }
}
