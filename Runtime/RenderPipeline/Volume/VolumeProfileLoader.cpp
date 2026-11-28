#include "pch.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"

#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <unordered_map>

#include "Asset/AssetRegistry.h"
#include "Asset/SceneFile.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/StringConversion.h"
#include "RenderPipeline/Volume/VolumeComponent.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr std::string_view PROFILE_TYPE_NAME = "VolumeProfile";
        constexpr int32_t PROFILE_SERIALIZED_VERSION = 1;
        constexpr int32_t SCRIPT_CLASS_ID = 114;
        constexpr std::string_view KEY_ACTIVE = "m_Active";
        constexpr std::string_view KEY_OVERRIDE_STATE = "m_OverrideState";
        constexpr std::string_view KEY_VALUE = "m_Value";
        // Unity の AnimationCurve の前後の繰り返しの既定（Clamp）。C# の VolumeParameterValues.DefaultInfinity と同じ。
        constexpr int32_t DEFAULT_INFINITY = 2;

        constexpr std::array<std::string_view, 2> KEYS_VEC2 = {"x", "y"};
        constexpr std::array<std::string_view, 4> KEYS_VEC4 = {"x", "y", "z", "w"};
        constexpr std::array<std::string_view, 4> KEYS_COLOR = {"r", "g", "b", "a"};
        constexpr std::array<std::string_view, 4> KEYS_CURVE_KEY = {"time", "value", "inSlope", "outSlope"};

        // 値の読み込みの失敗の理由（ファイルの行は、呼び出し側が付ける）。
        using ReadResult = Result<nlohmann::json, std::string>;

        std::unexpected<VolumeProfileError> Fail(uint32_t line, std::string message)
        {
            return std::unexpected(VolumeProfileError{.line = line, .message = std::move(message)});
        }

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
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

        // flow のマップや辞書の子 1 つ。鍵が無いときは null。
        std::optional<c4::yml::ConstNodeRef> Child(c4::yml::ConstNodeRef node, std::string_view key)
        {
            const c4::csubstr name(key.data(), key.size());
            if (!node.is_map() || !node.has_child(name))
            {
                return std::nullopt;
            }
            return node[name];
        }

        std::optional<float> ParseFloatNode(c4::yml::ConstNodeRef node)
        {
            const auto value = node.has_val() ? ParseNumber<float>(node.val()) : std::nullopt;
            if (!value || !std::isfinite(*value))
            {
                return std::nullopt;
            }
            return value;
        }

        // 0 か 1。
        std::optional<bool> ParseFlag(c4::yml::ConstNodeRef node)
        {
            const auto value = node.has_val() ? ParseNumber<int32_t>(node.val()) : std::nullopt;
            if (!value || (*value != 0 && *value != 1))
            {
                return std::nullopt;
            }
            return *value == 1;
        }

        // 鍵がちょうど keys の `{x: , y: }` のような辞書を、数の配列にする。
        ReadResult ReadFloats(c4::yml::ConstNodeRef node, std::span<const std::string_view> keys)
        {
            if (!node.is_map() || node.num_children() != keys.size())
            {
                return std::unexpected("{" + std::string(keys.front()) + ", ...} の形でない");
            }
            nlohmann::json array = nlohmann::json::array();
            for (const std::string_view key : keys)
            {
                const auto child = Child(node, key);
                const auto value = child ? ParseFloatNode(*child) : std::nullopt;
                if (!value)
                {
                    return std::unexpected(std::string(key) + " が数でない");
                }
                array.push_back(static_cast<double>(*value));
            }
            return array;
        }

        // 参照の値を、{"guid", "fileID"} か null（無参照）の JSON にする。形は 3 つ（D-VOL-11）:
        // GUID の参照 `{fileID, guid, type}`（今の形。type は読まない）、`{fileID: 0}`（無参照）、
        // パスの文字列（前の形）。パスは registry があれば GUID に引き直し（fileID は 0）、引けない（registry が無い、
        // 表に無い）ときと空の文字列は無参照にする（D-PH-15。「見つからない」）。
        ReadResult ReadTexture(c4::yml::ConstNodeRef node, const Asset::AssetRegistry* registry)
        {
            if (node.has_val())
            {
                const std::string_view path = ToView(node.val());
                const auto guid = registry != nullptr && !path.empty() ? registry->FindGuid(path) : std::nullopt;
                if (!guid)
                {
                    return nlohmann::json(nullptr);
                }
                return nlohmann::json{{"guid", guid->ToString()}, {"fileID", 0}};
            }
            const auto file_id = Child(node, "fileID");
            const auto number = file_id && file_id->has_val() ? ParseNumber<int64_t>(file_id->val()) : std::nullopt;
            if (!number)
            {
                return std::unexpected("パスの文字列か {fileID: ...} の形でない");
            }
            const auto guid = Child(node, "guid");
            if (!guid)
            {
                if (*number != 0)
                {
                    return std::unexpected("guid が無いのに fileID が 0 でない");
                }
                return nlohmann::json(nullptr);
            }
            if (!guid->has_val())
            {
                return std::unexpected("guid が文字列でない");
            }
            return nlohmann::json{{"guid", std::string(ToView(guid->val()))}, {"fileID", *number}};
        }

        // Unity の AnimationCurve の形（D-ENG-62 (8)）: m_Curve（キーごとに
        // time、value、inSlope、outSlope）、m_PreInfinity、m_PostInfinity。
        ReadResult ReadCurve(c4::yml::ConstNodeRef node)
        {
            if (!node.is_map())
            {
                return std::unexpected("カーブの辞書でない");
            }
            nlohmann::json keys = nlohmann::json::array();
            if (const auto key_nodes = Child(node, "m_Curve"))
            {
                if (!key_nodes->is_seq())
                {
                    return std::unexpected("m_Curve が並びでない");
                }
                for (const c4::yml::ConstNodeRef item : key_nodes->children())
                {
                    if (!item.is_map() || item.num_children() != KEYS_CURVE_KEY.size())
                    {
                        return std::unexpected("m_Curve の要素が {time, value, inSlope, outSlope} の辞書でない");
                    }
                    nlohmann::json key = nlohmann::json::object();
                    for (const std::string_view name : KEYS_CURVE_KEY)
                    {
                        const auto child = Child(item, name);
                        const auto value = child ? ParseFloatNode(*child) : std::nullopt;
                        if (!value)
                        {
                            return std::unexpected(std::string(name) + " が数でない");
                        }
                        key[std::string(name)] = static_cast<double>(*value);
                    }
                    keys.push_back(std::move(key));
                }
            }
            nlohmann::json curve = {{"keys", std::move(keys)}};
            for (const auto& [yaml_key, json_key] :
                 {std::pair<std::string_view, std::string_view>{"m_PreInfinity", "preInfinity"},
                  std::pair<std::string_view, std::string_view>{"m_PostInfinity", "postInfinity"}})
            {
                int32_t value = DEFAULT_INFINITY;
                if (const auto child = Child(node, yaml_key))
                {
                    const auto parsed = child->has_val() ? ParseNumber<int32_t>(child->val()) : std::nullopt;
                    if (!parsed)
                    {
                        return std::unexpected(std::string(yaml_key) + " が整数でない");
                    }
                    value = *parsed;
                }
                curve[std::string(json_key)] = value;
            }
            return curve;
        }

        ReadResult ReadValue(const FieldInfo& field, c4::yml::ConstNodeRef node, const Asset::AssetRegistry* registry)
        {
            switch (field.type)
            {
            case FieldType::Float: {
                const auto value = ParseFloatNode(node);
                if (!value)
                {
                    return std::unexpected("数でない");
                }
                return nlohmann::json(static_cast<double>(*value));
            }
            case FieldType::Bool: {
                const auto value = ParseFlag(node);
                if (!value)
                {
                    return std::unexpected("bool は 0 か 1");
                }
                return nlohmann::json(*value);
            }
            case FieldType::Vec2:
                return ReadFloats(node, KEYS_VEC2);
            case FieldType::Vec4:
                return ReadFloats(node, KEYS_VEC4);
            case FieldType::Color:
                return ReadFloats(node, KEYS_COLOR);
            case FieldType::Enum: {
                // enum は整数（宣言の順に 0 から振った値）で書いてある（D-ENG-61 (1)、D-ENG-62 (1)）。
                const auto info = TypeRegistry::Get().FindEnum(field.enum_name);
                const auto value = node.has_val() ? ParseNumber<int32_t>(node.val()) : std::nullopt;
                if (!info || !value)
                {
                    return std::unexpected("enum の整数でない");
                }
                for (const EnumValueInfo& entry : info->get().values)
                {
                    if (entry.value == *value)
                    {
                        return nlohmann::json(entry.name);
                    }
                }
                return std::unexpected(field.enum_name + " に無い値: " + std::to_string(*value));
            }
            case FieldType::Ref:
                return ReadTexture(node, registry);
            case FieldType::Curve:
                return ReadCurve(node);
            default:
                return std::unexpected("読めないフィールドの型");
            }
        }

        // パラメータ 1 つ（`m_OverrideState` と `m_Value` だけの辞書）を、{"override", "value"} の JSON にする。
        ReadResult ReadParameter(const FieldInfo& field, c4::yml::ConstNodeRef node,
                                 const Asset::AssetRegistry* registry)
        {
            const auto state_node = Child(node, KEY_OVERRIDE_STATE);
            const auto value_node = Child(node, KEY_VALUE);
            if (!node.is_map() || node.num_children() != 2 || !state_node || !value_node)
            {
                return std::unexpected("{m_OverrideState, m_Value} の辞書でない");
            }
            const auto state = ParseFlag(*state_node);
            if (!state)
            {
                return std::unexpected("m_OverrideState は 0 か 1");
            }
            auto value = ReadValue(field, *value_node, registry);
            if (!value)
            {
                return std::unexpected(value.error());
            }
            return nlohmann::json{{"override", *state}, {"value", std::move(*value)}};
        }

        // Profile のドキュメントの components（`{fileID: <ID>}` の並び）。無いときは空。
        Result<std::vector<int64_t>, VolumeProfileError> ReadComponentIds(const Asset::SceneDocumentData& profile)
        {
            std::vector<int64_t> ids;
            if (profile.fields_yaml.empty())
            {
                return ids;
            }
            const ryml::Tree tree =
                ryml::parse_in_arena(c4::csubstr(profile.fields_yaml.data(), profile.fields_yaml.size()));
            const ryml::ConstNodeRef root = tree.rootref();
            const auto components = Child(root, "components");
            if (!components)
            {
                return ids;
            }
            if (!components->is_seq())
            {
                return Fail(profile.line, "components が並びでない");
            }
            for (const ryml::ConstNodeRef item : components->children())
            {
                const auto file_id = Child(item, "fileID");
                const auto id = file_id && file_id->has_val() ? ParseNumber<int64_t>(file_id->val()) : std::nullopt;
                if (!id)
                {
                    return Fail(profile.line, "components の要素が {fileID: ...} の形でない");
                }
                ids.push_back(*id);
            }
            return ids;
        }

        // 型が登録されていなければ、読まずに飛ばす（成功として返す）。登録されていれば、profile に足して値を入れる。
        Result<void, VolumeProfileError> ReadComponent(const Asset::SceneDocumentData& document, VolumeProfile& profile,
                                                       const Asset::AssetRegistry* registry)
        {
            if (document.class_id != SCRIPT_CLASS_ID || !document.type_name)
            {
                return {};
            }
            const std::string& type_name = *document.type_name;
            const auto registered = VolumeComponentRegistry::Get().Find(type_name);
            const auto type_info = TypeRegistry::Get().FindVolumeOverride(type_name);
            if (!registered || !type_info)
            {
                return {};
            }
            const ComponentTypeInfo& schema = type_info->get();
            if (document.serialized_version != schema.serialized_version)
            {
                return Fail(document.line, std::format("{}: serializedVersion が現行の版（{}）と違う（{}）", type_name,
                                                       schema.serialized_version, document.serialized_version));
            }
            if (profile.Has(registered->get()))
            {
                return Fail(document.line, "同じ型のオーバーライドが 2 つある: " + type_name);
            }
            VolumeComponent& component = profile.Add(registered->get());
            if (document.fields_yaml.empty())
            {
                return {};
            }

            const ryml::Tree tree =
                ryml::parse_in_arena(c4::csubstr(document.fields_yaml.data(), document.fields_yaml.size()));
            const ryml::ConstNodeRef root = tree.rootref();
            if (!root.is_map())
            {
                return Fail(document.line, type_name + ": 項目の辞書でない");
            }
            for (const ryml::ConstNodeRef item : root.children())
            {
                const std::string_view key = ToView(item.key());
                if (key == KEY_ACTIVE)
                {
                    const auto active = ParseFlag(item);
                    if (!active)
                    {
                        return Fail(document.line, std::format("{}.{}: 0 か 1 でない", type_name, key));
                    }
                    component.active = *active;
                    continue;
                }
                const auto field = std::ranges::find_if(
                    schema.fields, [key](const FieldInfo& candidate) { return ToYamlName(candidate.name) == key; });
                if (field == schema.fields.end())
                {
                    // 型情報にまだ無い項目（新しい版のファイル）は、読まずに飛ばす。
                    continue;
                }
                const auto json = ReadParameter(*field, item, registry);
                if (!json)
                {
                    return Fail(document.line, std::format("{}.{}: {}", type_name, key, json.error()));
                }
                // 実体は、基底の VolumeComponent を先頭に持つ派生クラス（SDENGINE_VOLUME_COMPONENT が登録した型）。
                if (const auto written = field->write(static_cast<void*>(&component), *json); !written)
                {
                    return Fail(document.line, std::format("{}.{}: 値を書き込めない", type_name, key));
                }
            }
            return {};
        }

        Result<VolumeProfile, VolumeProfileError> Build(std::string_view yaml, const Asset::AssetRegistry* registry)
        {
            const auto file = Asset::ParseSceneYaml(yaml);
            if (!file)
            {
                return Fail(file.error().line, file.error().message);
            }

            std::unordered_map<int64_t, const Asset::SceneDocumentData*> by_file_id;
            const Asset::SceneDocumentData* profile_document = nullptr;
            uint32_t profile_count = 0;
            for (const Asset::SceneDocumentData& document : file->documents)
            {
                if (!by_file_id.emplace(document.file_id, &document).second)
                {
                    return Fail(document.line, "fileID が重なっている: " + std::to_string(document.file_id));
                }
                if (document.class_id == SCRIPT_CLASS_ID && document.type_name == PROFILE_TYPE_NAME)
                {
                    profile_document = &document;
                    ++profile_count;
                }
            }
            if (profile_count != 1)
            {
                return Fail(0, std::format("{} のドキュメント（m_TypeName が {} の 114）が 1 つでない（{}）",
                                           PROFILE_TYPE_NAME, PROFILE_TYPE_NAME, profile_count));
            }
            if (profile_document->serialized_version != PROFILE_SERIALIZED_VERSION)
            {
                return Fail(profile_document->line,
                            std::format("serializedVersion が現行の版（{}）と違う（{}）", PROFILE_SERIALIZED_VERSION,
                                        profile_document->serialized_version));
            }

            const auto ids = ReadComponentIds(*profile_document);
            if (!ids)
            {
                return std::unexpected(ids.error());
            }
            VolumeProfile profile;
            for (const int64_t id : *ids)
            {
                const auto found = by_file_id.find(id);
                if (found == by_file_id.end())
                {
                    return Fail(profile_document->line,
                                "components が指す fileID のドキュメントが無い: " + std::to_string(id));
                }
                if (const auto read = ReadComponent(*found->second, profile, registry); !read)
                {
                    return std::unexpected(read.error());
                }
            }
            return std::move(profile);
        }
    }

    Result<VolumeProfile, VolumeProfileError> ParseVolumeProfile(std::string_view yaml,
                                                                 const Asset::AssetRegistry* registry)
    {
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える（D-ENG-14）。
        try
        {
            return Build(yaml, registry);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail(0, "YAML として読めない");
        }
    }

    Result<VolumeProfile, VolumeProfileError> LoadVolumeProfile(const std::filesystem::path& path,
                                                                const Asset::AssetRegistry* registry)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail(0, "ファイルを開けない: " + ToUtf8(path.native()));
        }
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return ParseVolumeProfile(text, registry);
    }
}
