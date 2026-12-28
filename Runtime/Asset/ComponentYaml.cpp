#include "pch.h"
#include "Asset/ComponentYaml.h"

#include <charconv>
#include <cmath>
#include <limits>

#include "Core/Assert.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::unexpected<FieldError> BAD_VALUE{FieldError::BadValue};

        // 型情報の ref の asset_type のうち、本体が YAML のアセットの種類。ほかは、インポートしたアセット。
        constexpr std::array<std::string_view, 4> YAML_ASSET_TYPES = {"Material", "VolumeProfile",
                                                                      "RenderPipelineAsset", "AnimatorController"};
        constexpr int32_t ASSET_TYPE_YAML = 2;
        constexpr int32_t ASSET_TYPE_IMPORTED = 3;

        constexpr std::array<std::string_view, 2> KEYS_VEC2 = {"x", "y"};
        constexpr std::array<std::string_view, 3> KEYS_VEC3 = {"x", "y", "z"};
        constexpr std::array<std::string_view, 4> KEYS_VEC4 = {"x", "y", "z", "w"};
        constexpr std::array<std::string_view, 4> KEYS_COLOR = {"r", "g", "b", "a"};

        // 読み戻すと同じ値になる最短の 10 進表記。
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
            const auto [end, error] =
                std::to_chars(buffer.data(), buffer.data() + buffer.size(), static_cast<float>(wide));
            Check(error == std::errc{}, "float を文字列にできない");
            return std::string(buffer.data(), end);
        }

        // 数だけの配列を、`{x: , y: }` のような YAML の flow のマップにする。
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

        std::string QuoteString(std::string_view value)
        {
            std::string text = "\"";
            for (const char c : value)
            {
                switch (c)
                {
                case '"':
                    text += "\\\"";
                    break;
                case '\\':
                    text += "\\\\";
                    break;
                case '\n':
                    text += "\\n";
                    break;
                case '\r':
                    text += "\\r";
                    break;
                case '\t':
                    text += "\\t";
                    break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20)
                    {
                        text += std::format("\\x{:02X}", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    }
                    else
                    {
                        text += c;
                    }
                    break;
                }
            }
            text += "\"";
            return text;
        }

        Result<std::string, FieldError> ValueToYaml(const FieldInfo& field, const nlohmann::json& json,
                                                    const YamlEntityIds& entity_ids)
        {
            switch (field.type)
            {
            case FieldType::Bool:
                if (!json.is_boolean())
                {
                    return BAD_VALUE;
                }
                return std::string(json.get<bool>() ? "1" : "0");
            case FieldType::Int:
                if (!json.is_number_integer())
                {
                    return BAD_VALUE;
                }
                return std::to_string(json.get<int64_t>());
            case FieldType::Float:
                return FloatToYaml(json);
            case FieldType::Vec2:
                return FloatsToYaml(json, KEYS_VEC2);
            case FieldType::Vec3:
                return FloatsToYaml(json, KEYS_VEC3);
            case FieldType::Vec4:
            case FieldType::Quat:
                return FloatsToYaml(json, KEYS_VEC4);
            case FieldType::Color:
                return FloatsToYaml(json, KEYS_COLOR);
            case FieldType::String:
                if (!json.is_string())
                {
                    return BAD_VALUE;
                }
                return QuoteString(json.get_ref<const std::string&>());
            case FieldType::Enum: {
                // enum は整数（列挙子の値）で書く。
                const auto info = TypeRegistry::Get().FindEnum(field.enum_name);
                if (!info || !json.is_string())
                {
                    return BAD_VALUE;
                }
                for (const EnumValueInfo& entry : info->get().values)
                {
                    if (entry.name == json.get_ref<const std::string&>())
                    {
                        return std::to_string(entry.value);
                    }
                }
                return BAD_VALUE;
            }
            case FieldType::LayerMask: {
                // ビットの集合は、符号なしの整数 1 つで書く。
                if (!json.is_number_integer() || json.get<int64_t>() < 0 ||
                    json.get<int64_t>() > static_cast<int64_t>(std::numeric_limits<uint32_t>::max()))
                {
                    return BAD_VALUE;
                }
                return std::to_string(json.get<int64_t>());
            }
            case FieldType::Ref: {
                if (!field.ref)
                {
                    return BAD_VALUE;
                }
                if (json.is_null())
                {
                    return std::string("{fileID: 0}");
                }
                if (!json.is_object())
                {
                    return BAD_VALUE;
                }
                if (field.ref->kind == RefKind::Entity)
                {
                    if (!json.contains("entity") || !json["entity"].is_string() || !entity_ids.to_file_id)
                    {
                        return BAD_VALUE;
                    }
                    const auto guid = Guid::Parse(json["entity"].get_ref<const std::string&>());
                    if (!guid)
                    {
                        return BAD_VALUE;
                    }
                    const auto file_id = entity_ids.to_file_id(*guid);
                    if (!file_id)
                    {
                        return BAD_VALUE;
                    }
                    return std::format("{{fileID: {}}}", *file_id);
                }
                if (!json.contains("guid") || !json["guid"].is_string() || !json.contains("fileID") ||
                    !json["fileID"].is_number_integer() || !Guid::Parse(json["guid"].get_ref<const std::string&>()))
                {
                    return BAD_VALUE;
                }
                const bool is_yaml_asset =
                    std::ranges::contains(YAML_ASSET_TYPES, std::string_view(field.ref->asset_type));
                return std::format("{{fileID: {}, guid: {}, type: {}}}", json["fileID"].get<int64_t>(),
                                   json["guid"].get_ref<const std::string&>(),
                                   is_yaml_asset ? ASSET_TYPE_YAML : ASSET_TYPE_IMPORTED);
            }
            default:
                // Curve、Struct は、C++ の型を足すときに書く。List は WriteComponentYaml が、要素ごとに書く。
                return BAD_VALUE;
            }
        }

        // 並びのフィールドの本体（鍵の直後から行の終わりまで）。空は ": []"、そうでなければ ":"
        // のあとに、鍵と同じ位置の
        // "- 値" の行（Unity の配列と同じ）。
        Result<std::string, FieldError> ListToYaml(const FieldInfo& field, const nlohmann::json& json,
                                                   const YamlEntityIds& entity_ids)
        {
            if (!json.is_array() || !field.element)
            {
                return BAD_VALUE;
            }
            if (json.empty())
            {
                return std::string(": []");
            }
            std::string text = ":";
            for (const nlohmann::json& item : json)
            {
                const auto value = ValueToYaml(*field.element, item, entity_ids);
                if (!value)
                {
                    return value;
                }
                text += "\n- ";
                text += *value;
            }
            return text;
        }

        template <typename T> std::optional<T> ParseNumber(c4::csubstr text)
        {
            T value{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        // flow のマップの 1 つの数。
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

        Result<nlohmann::json, FieldError> ValueFromYaml(const FieldInfo& field, c4::yml::ConstNodeRef node,
                                                         const YamlEntityIds& entity_ids)
        {
            switch (field.type)
            {
            case FieldType::Bool: {
                const auto value = node.has_val() ? ParseNumber<int32_t>(node.val()) : std::nullopt;
                if (!value || (*value != 0 && *value != 1))
                {
                    return BAD_VALUE;
                }
                return nlohmann::json(*value == 1);
            }
            case FieldType::Int: {
                const auto value = node.has_val() ? ParseNumber<int32_t>(node.val()) : std::nullopt;
                if (!value)
                {
                    return BAD_VALUE;
                }
                return nlohmann::json(*value);
            }
            case FieldType::Float: {
                const auto value = node.has_val() ? ParseNumber<float>(node.val()) : std::nullopt;
                if (!value || !std::isfinite(*value))
                {
                    return BAD_VALUE;
                }
                return nlohmann::json(static_cast<double>(*value));
            }
            case FieldType::Vec2:
                return FloatsFromYaml(node, KEYS_VEC2);
            case FieldType::Vec3:
                return FloatsFromYaml(node, KEYS_VEC3);
            case FieldType::Vec4:
            case FieldType::Quat:
                return FloatsFromYaml(node, KEYS_VEC4);
            case FieldType::Color:
                return FloatsFromYaml(node, KEYS_COLOR);
            case FieldType::String:
                if (!node.has_val())
                {
                    return BAD_VALUE;
                }
                return nlohmann::json(std::string(node.val().data(), node.val().size()));
            case FieldType::Enum: {
                const auto info = TypeRegistry::Get().FindEnum(field.enum_name);
                const auto value = node.has_val() ? ParseNumber<int32_t>(node.val()) : std::nullopt;
                if (!info || !value)
                {
                    return BAD_VALUE;
                }
                for (const EnumValueInfo& entry : info->get().values)
                {
                    if (entry.value == *value)
                    {
                        return nlohmann::json(entry.name);
                    }
                }
                return BAD_VALUE;
            }
            case FieldType::LayerMask: {
                const auto value = node.has_val() ? ParseNumber<uint32_t>(node.val()) : std::nullopt;
                if (!value)
                {
                    return BAD_VALUE;
                }
                return nlohmann::json(static_cast<uint64_t>(*value));
            }
            case FieldType::List: {
                if (!field.element || !node.is_seq())
                {
                    return BAD_VALUE;
                }
                nlohmann::json array = nlohmann::json::array();
                for (const ryml::ConstNodeRef item : node.children())
                {
                    auto value = ValueFromYaml(*field.element, item, entity_ids);
                    if (!value)
                    {
                        return value;
                    }
                    array.push_back(std::move(*value));
                }
                return array;
            }
            case FieldType::Ref: {
                if (!field.ref)
                {
                    return BAD_VALUE;
                }
                const auto file_id = ChildInt(node, "fileID");
                if (!file_id)
                {
                    return BAD_VALUE;
                }
                if (field.ref->kind == RefKind::Entity)
                {
                    if (*file_id == 0)
                    {
                        return nlohmann::json(nullptr);
                    }
                    if (!entity_ids.from_file_id)
                    {
                        return BAD_VALUE;
                    }
                    const auto guid = entity_ids.from_file_id(*file_id);
                    if (!guid)
                    {
                        return BAD_VALUE;
                    }
                    return nlohmann::json{{"entity", guid->ToString()}};
                }
                if (!node.has_child("guid"))
                {
                    // `{fileID: 0}` は無参照。guid が無くて fileID が 0 でないものは壊れている。
                    if (*file_id != 0)
                    {
                        return BAD_VALUE;
                    }
                    return nlohmann::json(nullptr);
                }
                const c4::csubstr guid_text = node["guid"].val();
                const auto guid = Guid::Parse(std::string_view(guid_text.data(), guid_text.size()));
                if (!guid)
                {
                    return BAD_VALUE;
                }
                return nlohmann::json{{"guid", guid->ToString()}, {"fileID", *file_id}};
            }
            default:
                return BAD_VALUE;
            }
        }

        Result<nlohmann::json, FieldError> ReadTree(const ComponentTypeInfo& info, std::string_view yaml,
                                                    const YamlEntityIds& entity_ids)
        {
            const ryml::Tree tree = ryml::parse_in_arena(c4::csubstr(yaml.data(), yaml.size()));
            const ryml::ConstNodeRef root = tree.rootref();
            nlohmann::json fields = nlohmann::json::object();
            if (root.has_val())
            {
                return BAD_VALUE;
            }
            if (!root.has_children())
            {
                // 空の YAML は、フィールドが 1 つも無いもの。
                return fields;
            }
            if (!root.is_map())
            {
                return BAD_VALUE;
            }
            for (const ryml::ConstNodeRef child : root.children())
            {
                if (!child.has_key())
                {
                    return BAD_VALUE;
                }
                const std::string key(child.key().data(), child.key().size());
                const FieldInfo* found = nullptr;
                for (const FieldInfo& field : info.fields)
                {
                    if (ToYamlName(field.name) == key)
                    {
                        found = &field;
                        break;
                    }
                }
                if (found == nullptr)
                {
                    return std::unexpected(FieldError::UnknownField);
                }
                auto value = ValueFromYaml(*found, child, entity_ids);
                if (!value)
                {
                    return std::unexpected(value.error());
                }
                fields[found->name] = std::move(*value);
            }
            return fields;
        }
    }

    std::string QuoteYamlString(std::string_view value)
    {
        return QuoteString(value);
    }

    Result<std::string, FieldError> WriteComponentYaml(const ComponentTypeInfo& info, const nlohmann::json& fields,
                                                       const YamlEntityIds& entity_ids)
    {
        if (!fields.is_object())
        {
            return BAD_VALUE;
        }
        for (const auto& [name, value] : fields.items())
        {
            if (!info.FindField(name))
            {
                return std::unexpected(FieldError::UnknownField);
            }
        }
        std::string text;
        for (const FieldInfo& field : info.fields)
        {
            const auto found = fields.find(field.name);
            if (found == fields.end())
            {
                continue;
            }
            if (field.meta.omit_default && field.default_value && *found == field.default_value())
            {
                continue;
            }
            if (field.type == FieldType::List)
            {
                const auto list = ListToYaml(field, *found, entity_ids);
                if (!list)
                {
                    return std::unexpected(list.error());
                }
                text += ToYamlName(field.name);
                text += *list;
                text += "\n";
                continue;
            }
            const auto value = ValueToYaml(field, *found, entity_ids);
            if (!value)
            {
                return std::unexpected(value.error());
            }
            text += ToYamlName(field.name);
            text += ": ";
            text += *value;
            text += "\n";
        }
        return text;
    }

    Result<nlohmann::json, FieldError> ReadComponentYaml(const ComponentTypeInfo& info, std::string_view yaml,
                                                         const YamlEntityIds& entity_ids)
    {
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
        try
        {
            return ReadTree(info, yaml, entity_ids);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return BAD_VALUE;
        }
    }
}
