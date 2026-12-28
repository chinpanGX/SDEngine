#include "pch.h"

#include "Asset/ComponentYamlValues.h"

#include <cmath>
#include <limits>

#include "Core/Assert.h"
#include "Core/Gradient.h"
#include "Core/Reflection/FieldJson.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::unexpected<FieldError> BAD_VALUE{FieldError::BadValue};

        constexpr std::array<std::string_view, 4> KEYS_CURVE_KEY = {"time", "value", "inSlope", "outSlope"};
        constexpr int32_t INFINITY_DEFAULT = 2;
        constexpr int64_t TICKS_MAX = 65535;
        // 色の変化の辞書の項目の数。key、ctime、atime が 8 個ずつと、m_Mode、点の数が 2 つ。
        constexpr size_t GRADIENT_CHILD_COUNT = GRADIENT_MAX_KEYS * 3 + 3;

        std::string FloatText(float value)
        {
            // 有限の float は、必ず文字列にできる。
            return *FloatToYaml(nlohmann::json(static_cast<double>(value)));
        }

        std::optional<int64_t> IndexedInt(c4::yml::ConstNodeRef node, std::string_view prefix, uint32_t index)
        {
            return ChildInt(node, std::format("{}{}", prefix, index));
        }
    }

    Result<std::string, FieldError> CurveToYaml(const nlohmann::json& json)
    {
        Curve curve;
        if (const auto result = FieldFromJson(json, curve); !result)
        {
            return std::unexpected(result.error());
        }
        std::string text = "{m_Curve: [";
        for (const auto& [index, key] : std::views::enumerate(curve.keys))
        {
            if (index != 0)
            {
                text += ", ";
            }
            text += std::format("{{time: {}, value: {}, inSlope: {}, outSlope: {}}}", FloatText(key.time),
                                FloatText(key.value), FloatText(key.in_slope), FloatText(key.out_slope));
        }
        text += std::format("], m_PreInfinity: {}, m_PostInfinity: {}}}", curve.pre_infinity, curve.post_infinity);
        return text;
    }

    Result<nlohmann::json, FieldError> CurveFromYaml(c4::yml::ConstNodeRef node)
    {
        if (!node.is_map())
        {
            return BAD_VALUE;
        }
        Curve curve;
        curve.pre_infinity = INFINITY_DEFAULT;
        curve.post_infinity = INFINITY_DEFAULT;
        for (const c4::yml::ConstNodeRef child : node.children())
        {
            const std::string_view key(child.key().data(), child.key().size());
            if (key == "m_Curve")
            {
                if (!child.is_seq())
                {
                    return BAD_VALUE;
                }
                for (const c4::yml::ConstNodeRef item : child.children())
                {
                    const auto values = FloatsFromYaml(item, KEYS_CURVE_KEY);
                    if (!values)
                    {
                        return values;
                    }
                    curve.keys.push_back({(*values)[0].get<float>(), (*values)[1].get<float>(),
                                          (*values)[2].get<float>(), (*values)[3].get<float>()});
                }
            }
            else if (key == "m_PreInfinity" || key == "m_PostInfinity")
            {
                const auto value = child.has_val() ? ParseNumber<int32_t>(child.val()) : std::nullopt;
                if (!value)
                {
                    return BAD_VALUE;
                }
                (key == "m_PreInfinity" ? curve.pre_infinity : curve.post_infinity) = *value;
            }
            else
            {
                return BAD_VALUE;
            }
        }
        return FieldToJson(curve);
    }

    Result<std::string, FieldError> GradientToYaml(const nlohmann::json& json)
    {
        Gradient gradient;
        if (const auto result = FieldFromJson(json, gradient); !result)
        {
            return std::unexpected(result.error());
        }
        const size_t color_count = gradient.color_keys.size();
        const size_t alpha_count = gradient.alpha_keys.size();
        std::string text = "{";
        // 不透明度の点の値は、同じ番号の key の a に書く。使わない所は 0。
        for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
        {
            const Color color = i < color_count ? gradient.color_keys[i].color : Color{};
            const float alpha = i < alpha_count ? gradient.alpha_keys[i].alpha : 0.0f;
            text += std::format("key{}: {{r: {}, g: {}, b: {}, a: {}}}, ", i, FloatText(color.r), FloatText(color.g),
                                FloatText(color.b), FloatText(alpha));
        }
        for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
        {
            text += std::format("ctime{}: {}, ", i,
                                i < color_count ? GradientTimeToTicks(gradient.color_keys[i].time) : 0u);
        }
        for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
        {
            text += std::format("atime{}: {}, ", i,
                                i < alpha_count ? GradientTimeToTicks(gradient.alpha_keys[i].time) : 0u);
        }
        text += std::format("m_Mode: {}, m_NumColorKeys: {}, m_NumAlphaKeys: {}}}", static_cast<int32_t>(gradient.mode),
                            color_count, alpha_count);
        return text;
    }

    Result<nlohmann::json, FieldError> GradientFromYaml(c4::yml::ConstNodeRef node)
    {
        // 項目の数が合い、下で読む 27 個が全部あれば、知らない項目は無い。
        if (!node.is_map() || node.num_children() != GRADIENT_CHILD_COUNT)
        {
            return BAD_VALUE;
        }
        const auto mode = ChildInt(node, "m_Mode");
        const auto color_count = ChildInt(node, "m_NumColorKeys");
        const auto alpha_count = ChildInt(node, "m_NumAlphaKeys");
        const auto valid_count = [](const std::optional<int64_t>& count) {
            return count && *count >= 0 && *count <= static_cast<int64_t>(GRADIENT_MAX_KEYS);
        };
        if (!mode || !valid_count(color_count) || !valid_count(alpha_count))
        {
            return BAD_VALUE;
        }
        const EnumInfo& modes = ReflectEnumInfo(GradientMode{});
        const auto mode_entry =
            std::ranges::find_if(modes.values, [&mode](const EnumValueInfo& entry) { return entry.value == *mode; });
        if (mode_entry == modes.values.end())
        {
            return BAD_VALUE;
        }
        nlohmann::json color_keys = nlohmann::json::array();
        nlohmann::json alpha_keys = nlohmann::json::array();
        for (uint32_t i = 0; i < GRADIENT_MAX_KEYS; ++i)
        {
            const std::string key_name = std::format("key{}", i);
            const c4::csubstr name(key_name.data(), key_name.size());
            const auto color_ticks = IndexedInt(node, "ctime", i);
            const auto alpha_ticks = IndexedInt(node, "atime", i);
            if (!node.has_child(name) || !color_ticks || !alpha_ticks || *color_ticks < 0 || *color_ticks > TICKS_MAX ||
                *alpha_ticks < 0 || *alpha_ticks > TICKS_MAX)
            {
                return BAD_VALUE;
            }
            const auto rgba = FloatsFromYaml(node[name], KEYS_COLOR);
            if (!rgba)
            {
                return rgba;
            }
            // 点の数より後ろの値は、使わない。
            if (i < *color_count)
            {
                color_keys.push_back(
                    {{"time", static_cast<double>(GradientTimeFromTicks(static_cast<uint32_t>(*color_ticks)))},
                     {"color", {(*rgba)[0], (*rgba)[1], (*rgba)[2]}}});
            }
            if (i < *alpha_count)
            {
                alpha_keys.push_back(
                    {{"time", static_cast<double>(GradientTimeFromTicks(static_cast<uint32_t>(*alpha_ticks)))},
                     {"alpha", (*rgba)[3]}});
            }
        }
        nlohmann::json json = {
            {"mode", mode_entry->name}, {"colorKeys", std::move(color_keys)}, {"alphaKeys", std::move(alpha_keys)}};
        // 時間の逆順などの検査は、JSON の側の 1 か所に置いてある。
        Gradient checked;
        if (const auto result = FieldFromJson(json, checked); !result)
        {
            return std::unexpected(result.error());
        }
        return FieldToJson(checked);
    }

    Result<std::string, FieldError> StructToYaml(const StructInfo& info, const nlohmann::json& json,
                                                 const YamlEntityIds& entity_ids)
    {
        if (!json.is_object())
        {
            return BAD_VALUE;
        }
        for (const auto& [name, value] : json.items())
        {
            if (std::ranges::none_of(info.fields, [&name](const FieldInfo& field) { return field.name == name; }))
            {
                return std::unexpected(FieldError::UnknownField);
            }
        }
        std::string text = "{";
        for (const FieldInfo& field : info.fields)
        {
            // 構造体の JSON は、全部の項目を持つ。
            const auto found = json.find(field.name);
            if (found == json.end())
            {
                return BAD_VALUE;
            }
            const auto value = ValueToYaml(field, *found, entity_ids);
            if (!value)
            {
                return value;
            }
            if (text.size() > 1)
            {
                text += ", ";
            }
            text += field.name;
            text += ": ";
            text += *value;
        }
        text += "}";
        return text;
    }

    Result<nlohmann::json, FieldError> StructFromYaml(const StructInfo& info, c4::yml::ConstNodeRef node,
                                                      const YamlEntityIds& entity_ids)
    {
        if (!node.is_map())
        {
            return BAD_VALUE;
        }
        nlohmann::json json = nlohmann::json::object();
        for (const c4::yml::ConstNodeRef child : node.children())
        {
            const std::string_view key(child.key().data(), child.key().size());
            const auto field = std::ranges::find_if(info.fields, [key](const FieldInfo& f) { return f.name == key; });
            if (field == info.fields.end())
            {
                return std::unexpected(FieldError::UnknownField);
            }
            auto value = ValueFromYaml(*field, child, entity_ids);
            if (!value)
            {
                return value;
            }
            json[field->name] = std::move(*value);
        }
        // 無い項目にも既定値を入れる。入れないと、FromJson が今の値（コンポーネントの既定値）を残す。
        for (const FieldInfo& field : info.fields)
        {
            if (!json.contains(field.name))
            {
                if (!field.default_value)
                {
                    return BAD_VALUE;
                }
                json[field.name] = field.default_value();
            }
        }
        return json;
    }

    Result<std::string, FieldError> FloatToYaml(const nlohmann::json& json)
    {
        if (!json.is_number())
        {
            return BAD_VALUE;
        }
        const double wide = json.get<double>();
        if (!std::isfinite(wide) || std::abs(wide) >= FLOAT_OVERFLOW_LIMIT)
        {
            return BAD_VALUE;
        }
        std::array<char, 64> buffer{};
        const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), static_cast<float>(wide));
        Check(error == std::errc{}, "float を文字列にできない");
        return std::string(buffer.data(), end);
    }

    Result<std::string, FieldError> FloatsToYaml(const nlohmann::json& json, std::span<const std::string_view> keys)
    {
        if (!json.is_array() || json.size() != keys.size())
        {
            return BAD_VALUE;
        }
        std::string text = "{";
        for (const auto& [index, element] : std::views::enumerate(json))
        {
            const auto number = FloatToYaml(element);
            if (!number)
            {
                return number;
            }
            if (index != 0)
            {
                text += ", ";
            }
            text += keys[static_cast<uint32_t>(index)];
            text += ": ";
            text += *number;
        }
        text += "}";
        return text;
    }

    std::optional<float> ChildFloat(c4::yml::ConstNodeRef node, std::string_view key)
    {
        const c4::csubstr name(key.data(), key.size());
        if (!node.is_map() || !node.has_child(name) || !node[name].has_val())
        {
            return std::nullopt;
        }
        const auto value = ParseNumber<float>(node[name].val());
        if (!value || !std::isfinite(*value))
        {
            return std::nullopt;
        }
        return value;
    }

    std::optional<int64_t> ChildInt(c4::yml::ConstNodeRef node, std::string_view key)
    {
        const c4::csubstr name(key.data(), key.size());
        if (!node.is_map() || !node.has_child(name) || !node[name].has_val())
        {
            return std::nullopt;
        }
        return ParseNumber<int64_t>(node[name].val());
    }

    Result<nlohmann::json, FieldError> FloatsFromYaml(c4::yml::ConstNodeRef node,
                                                      std::span<const std::string_view> keys)
    {
        if (!node.is_map() || node.num_children() != keys.size())
        {
            return BAD_VALUE;
        }
        nlohmann::json array = nlohmann::json::array();
        for (const std::string_view key : keys)
        {
            const auto value = ChildFloat(node, key);
            if (!value)
            {
                return BAD_VALUE;
            }
            array.push_back(static_cast<double>(*value));
        }
        return array;
    }
}
