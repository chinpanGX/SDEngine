#include "pch.h"
#include "Core/Reflection/FieldJson.h"

#include <charconv>
#include <cmath>
#include <limits>

namespace SDEngine
{
    namespace
    {
        constexpr std::unexpected<FieldError> BAD_VALUE{FieldError::BadValue};

        // 有効桁 9 桁の文字列を経由して double にする。9 桁あれば float は一意に戻り、
        // double の最短表記（nlohmann/json が書く文字列）が 9 桁を超えない。
        nlohmann::json FloatToJson(float value)
        {
            if (!std::isfinite(value))
            {
                // JSON に nan と inf は書けない。nlohmann/json は null にする。
                return nullptr;
            }
            const std::string text = std::format("{:.9g}", value);
            double rounded = 0.0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), rounded);
            Check(error == std::errc{} && end == text.data() + text.size(), "float の文字列を double に戻せない");
            return rounded;
        }

        Result<float, FieldError> FloatFromJson(const nlohmann::json& json)
        {
            if (!json.is_number())
            {
                return BAD_VALUE;
            }
            const double value = json.get<double>();
            if (!std::isfinite(value) || std::abs(value) >= FLOAT_OVERFLOW_LIMIT)
            {
                return BAD_VALUE;
            }
            return static_cast<float>(value);
        }

        // 長さが out と同じ、数だけの配列を読む。失敗したときは out を変えない。
        Result<void, FieldError> FloatsFromJson(const nlohmann::json& json, std::span<float> out)
        {
            if (!json.is_array() || json.size() != out.size())
            {
                return BAD_VALUE;
            }
            std::array<float, 4> values{};
            for (const auto& [index, element] : std::views::enumerate(json))
            {
                const auto value = FloatFromJson(element);
                if (!value)
                {
                    return std::unexpected(value.error());
                }
                values[static_cast<uint32_t>(index)] = *value;
            }
            std::ranges::copy_n(values.begin(), static_cast<std::ptrdiff_t>(out.size()), out.begin());
            return {};
        }

        nlohmann::json FloatsToJson(std::span<const float> values)
        {
            nlohmann::json array = nlohmann::json::array();
            for (const float value : values)
            {
                array.push_back(FloatToJson(value));
            }
            return array;
        }

        Result<Guid, FieldError> GuidFromJson(const nlohmann::json& json)
        {
            if (!json.is_string())
            {
                return BAD_VALUE;
            }
            const std::optional<Guid> guid = Guid::Parse(json.get_ref<const std::string&>());
            if (!guid)
            {
                return BAD_VALUE;
            }
            return *guid;
        }
    }

    nlohmann::json FieldToJson(bool value)
    {
        return value;
    }

    nlohmann::json FieldToJson(const TrackedBool& value)
    {
        return static_cast<bool>(value);
    }

    nlohmann::json FieldToJson(int32_t value)
    {
        return value;
    }

    nlohmann::json FieldToJson(int64_t value)
    {
        return value;
    }

    nlohmann::json FieldToJson(const nlohmann::json& value)
    {
        return value;
    }

    nlohmann::json FieldToJson(float value)
    {
        return FloatToJson(value);
    }

    nlohmann::json FieldToJson(double value)
    {
        if (!std::isfinite(value))
        {
            // float と同じ。JSON に nan と inf は書けない。
            return nullptr;
        }
        return value;
    }

    nlohmann::json FieldToJson(const Vector2& value)
    {
        const std::array<float, 2> values{value.x, value.y};
        return FloatsToJson(values);
    }

    nlohmann::json FieldToJson(const Vector3& value)
    {
        const std::array<float, 3> values{value.x, value.y, value.z};
        return FloatsToJson(values);
    }

    nlohmann::json FieldToJson(const Vector4& value)
    {
        const std::array<float, 4> values{value.x, value.y, value.z, value.w};
        return FloatsToJson(values);
    }

    nlohmann::json FieldToJson(const Quaternion& value)
    {
        const std::array<float, 4> values{value.x, value.y, value.z, value.w};
        return FloatsToJson(values);
    }

    nlohmann::json FieldToJson(const Color& value)
    {
        const std::array<float, 4> values{value.r, value.g, value.b, value.a};
        return FloatsToJson(values);
    }

    nlohmann::json FieldToJson(const Curve& value)
    {
        nlohmann::json keys = nlohmann::json::array();
        for (const CurveKey& key : value.keys)
        {
            keys.push_back({{"time", FloatToJson(key.time)},
                            {"value", FloatToJson(key.value)},
                            {"inSlope", FloatToJson(key.in_slope)},
                            {"outSlope", FloatToJson(key.out_slope)}});
        }
        return {{"keys", std::move(keys)}, {"preInfinity", value.pre_infinity}, {"postInfinity", value.post_infinity}};
    }

    nlohmann::json FieldToJson(const Gradient& value)
    {
        nlohmann::json color_keys = nlohmann::json::array();
        for (const GradientColorKey& key : value.color_keys)
        {
            color_keys.push_back(
                {{"time", FloatToJson(key.time)},
                 {"color", {FloatToJson(key.color.r), FloatToJson(key.color.g), FloatToJson(key.color.b)}}});
        }
        nlohmann::json alpha_keys = nlohmann::json::array();
        for (const GradientAlphaKey& key : value.alpha_keys)
        {
            alpha_keys.push_back({{"time", FloatToJson(key.time)}, {"alpha", FloatToJson(key.alpha)}});
        }
        return {{"mode", FieldToJson(value.mode)},
                {"colorKeys", std::move(color_keys)},
                {"alphaKeys", std::move(alpha_keys)}};
    }

    nlohmann::json FieldToJson(const std::string& value)
    {
        return value;
    }

    nlohmann::json FieldToJson(const LayerMask& value)
    {
        return static_cast<uint64_t>(value.bits);
    }

    nlohmann::json FieldToJson(const EntityRef& value)
    {
        if (value.guid == Guid{})
        {
            return nullptr;
        }
        return nlohmann::json{{"entity", value.guid.ToString()}};
    }

    nlohmann::json FieldToJson(const AssetRef& value)
    {
        if (value.guid == Guid{} && value.file_id == 0)
        {
            return nullptr;
        }
        return nlohmann::json{{"guid", value.guid.ToString()}, {"fileID", value.file_id}};
    }

    nlohmann::json EnumToJson(const EnumInfo& info, int32_t value)
    {
        for (const EnumValueInfo& entry : info.values)
        {
            if (entry.value == value)
            {
                return entry.name;
            }
        }
        Check(false, "SDENGINE_ENUM に書いていない値の enum を JSON にした");
        return nullptr;
    }

    Result<void, FieldError> EnumFromJson(const nlohmann::json& json, const EnumInfo& info, int32_t& out)
    {
        if (!json.is_string())
        {
            return BAD_VALUE;
        }
        const std::string& name = json.get_ref<const std::string&>();
        for (const EnumValueInfo& entry : info.values)
        {
            if (entry.name == name)
            {
                out = entry.value;
                return {};
            }
        }
        return BAD_VALUE;
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, bool& out)
    {
        if (!json.is_boolean())
        {
            return BAD_VALUE;
        }
        out = json.get<bool>();
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, TrackedBool& out)
    {
        if (!json.is_boolean())
        {
            return BAD_VALUE;
        }
        // 同じ値を書いても、番号は変わらない。
        out = json.get<bool>();
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, int32_t& out)
    {
        if (json.is_number_unsigned())
        {
            const uint64_t value = json.get<uint64_t>();
            if (value > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()))
            {
                return BAD_VALUE;
            }
            out = static_cast<int32_t>(value);
            return {};
        }
        if (json.is_number_integer())
        {
            const int64_t value = json.get<int64_t>();
            if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max())
            {
                return BAD_VALUE;
            }
            out = static_cast<int32_t>(value);
            return {};
        }
        return BAD_VALUE;
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, LayerMask& out)
    {
        if (json.is_number_unsigned())
        {
            const uint64_t value = json.get<uint64_t>();
            if (value > std::numeric_limits<uint32_t>::max())
            {
                return BAD_VALUE;
            }
            out.bits = static_cast<uint32_t>(value);
            return {};
        }
        if (json.is_number_integer())
        {
            const int64_t value = json.get<int64_t>();
            if (value < 0 || value > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
            {
                return BAD_VALUE;
            }
            out.bits = static_cast<uint32_t>(value);
            return {};
        }
        return BAD_VALUE;
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, int64_t& out)
    {
        if (json.is_number_unsigned())
        {
            const uint64_t value = json.get<uint64_t>();
            if (value > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            {
                return BAD_VALUE;
            }
            out = static_cast<int64_t>(value);
            return {};
        }
        if (json.is_number_integer())
        {
            out = json.get<int64_t>();
            return {};
        }
        return BAD_VALUE;
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, nlohmann::json& out)
    {
        out = json;
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, float& out)
    {
        const auto value = FloatFromJson(json);
        if (!value)
        {
            return std::unexpected(value.error());
        }
        out = *value;
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, double& out)
    {
        if (!json.is_number())
        {
            return BAD_VALUE;
        }
        const double value = json.get<double>();
        if (!std::isfinite(value))
        {
            return BAD_VALUE;
        }
        out = value;
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector2& out)
    {
        std::array<float, 2> values{};
        if (const auto result = FloatsFromJson(json, values); !result)
        {
            return result;
        }
        out = Vector2{values[0], values[1]};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector3& out)
    {
        std::array<float, 3> values{};
        if (const auto result = FloatsFromJson(json, values); !result)
        {
            return result;
        }
        out = Vector3{values[0], values[1], values[2]};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Vector4& out)
    {
        std::array<float, 4> values{};
        if (const auto result = FloatsFromJson(json, values); !result)
        {
            return result;
        }
        out = Vector4{values[0], values[1], values[2], values[3]};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Quaternion& out)
    {
        std::array<float, 4> values{};
        if (const auto result = FloatsFromJson(json, values); !result)
        {
            return result;
        }
        out = Quaternion{values[0], values[1], values[2], values[3]};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Color& out)
    {
        std::array<float, 4> values{};
        if (const auto result = FloatsFromJson(json, values); !result)
        {
            return result;
        }
        out = Color{values[0], values[1], values[2], values[3]};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Curve& out)
    {
        if (!json.is_object() || !json.contains("keys") || !json["keys"].is_array() || !json.contains("preInfinity") ||
            !json.contains("postInfinity"))
        {
            return BAD_VALUE;
        }
        Curve curve;
        for (const nlohmann::json& element : json["keys"])
        {
            if (!element.is_object())
            {
                return BAD_VALUE;
            }
            CurveKey key;
            const std::array<std::pair<std::string_view, float*>, 4> members{{
                {"time", &key.time},
                {"value", &key.value},
                {"inSlope", &key.in_slope},
                {"outSlope", &key.out_slope},
            }};
            for (const auto& [name, target] : members)
            {
                if (!element.contains(name))
                {
                    return BAD_VALUE;
                }
                if (const auto result = FieldFromJson(element[name], *target); !result)
                {
                    return result;
                }
            }
            curve.keys.push_back(key);
        }
        if (const auto result = FieldFromJson(json["preInfinity"], curve.pre_infinity); !result)
        {
            return result;
        }
        if (const auto result = FieldFromJson(json["postInfinity"], curve.post_infinity); !result)
        {
            return result;
        }
        out = std::move(curve);
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, Gradient& out)
    {
        if (!json.is_object() || !json.contains("mode") || !json.contains("colorKeys") ||
            !json["colorKeys"].is_array() || !json.contains("alphaKeys") || !json["alphaKeys"].is_array() ||
            json["colorKeys"].size() > GRADIENT_MAX_KEYS || json["alphaKeys"].size() > GRADIENT_MAX_KEYS)
        {
            return BAD_VALUE;
        }
        Gradient gradient;
        if (const auto result = FieldFromJson(json["mode"], gradient.mode); !result)
        {
            return result;
        }
        // 点の時間。0〜1 の中で、前の点より小さくないものだけを受ける。
        const auto read_time = [](const nlohmann::json& element, float previous) -> Result<float, FieldError> {
            if (!element.is_object() || !element.contains("time"))
            {
                return BAD_VALUE;
            }
            const auto time = FloatFromJson(element["time"]);
            if (!time || *time < 0.0f || *time > 1.0f || *time < previous)
            {
                return BAD_VALUE;
            }
            return *time;
        };
        float previous = 0.0f;
        for (const nlohmann::json& element : json["colorKeys"])
        {
            const auto time = read_time(element, previous);
            std::array<float, 3> rgb{};
            if (!time || !element.contains("color") || !FloatsFromJson(element["color"], rgb))
            {
                return BAD_VALUE;
            }
            previous = *time;
            gradient.color_keys.push_back({*time, Color{rgb[0], rgb[1], rgb[2], 1.0f}});
        }
        previous = 0.0f;
        for (const nlohmann::json& element : json["alphaKeys"])
        {
            const auto time = read_time(element, previous);
            if (!time || !element.contains("alpha"))
            {
                return BAD_VALUE;
            }
            const auto alpha = FloatFromJson(element["alpha"]);
            if (!alpha)
            {
                return BAD_VALUE;
            }
            previous = *time;
            gradient.alpha_keys.push_back({*time, *alpha});
        }
        out = std::move(gradient);
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, std::string& out)
    {
        if (!json.is_string())
        {
            return BAD_VALUE;
        }
        out = json.get_ref<const std::string&>();
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, EntityRef& out)
    {
        if (json.is_null())
        {
            out = EntityRef{};
            return {};
        }
        if (!json.is_object() || !json.contains("entity"))
        {
            return BAD_VALUE;
        }
        const auto guid = GuidFromJson(json["entity"]);
        if (!guid)
        {
            return std::unexpected(guid.error());
        }
        out = EntityRef{*guid};
        return {};
    }

    Result<void, FieldError> FieldFromJson(const nlohmann::json& json, AssetRef& out)
    {
        if (json.is_null())
        {
            out = AssetRef{};
            return {};
        }
        if (!json.is_object() || !json.contains("guid") || !json.contains("fileID"))
        {
            return BAD_VALUE;
        }
        const auto guid = GuidFromJson(json["guid"]);
        if (!guid)
        {
            return std::unexpected(guid.error());
        }
        const nlohmann::json& file_id = json["fileID"];
        if (!file_id.is_number_integer() && !file_id.is_number_unsigned())
        {
            return BAD_VALUE;
        }
        if (file_id.is_number_unsigned() &&
            file_id.get<uint64_t>() > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
        {
            return BAD_VALUE;
        }
        out = AssetRef{*guid, file_id.get<int64_t>()};
        return {};
    }
}
