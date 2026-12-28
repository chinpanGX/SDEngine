#include "pch.h"
#include "Asset/MaterialYaml.h"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>
#include <ryml_std.hpp>

#include "Asset/AssetGuid.h"

namespace SDEngine::Asset::MaterialYaml
{
    namespace
    {
        constexpr std::string_view DOCUMENT_HEADER = "--- !u!21 &2100000";

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        std::optional<float> ParseFloat(std::string_view text)
        {
            float value = 0.0f;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::optional<int64_t> ParseInteger(std::string_view text)
        {
            int64_t value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (text.empty() || error != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        std::optional<std::string_view> GetScalar(c4::yml::ConstNodeRef map, std::string_view key)
        {
            if (!map.is_map() || !map.has_child(ToSubstr(key)))
            {
                return std::nullopt;
            }
            const c4::yml::ConstNodeRef child = map[ToSubstr(key)];
            if (!child.has_val())
            {
                return std::nullopt;
            }
            return ToView(child.val());
        }

        // 並びの要素ごとに 1 つのキーを持つマップ（Unity の m_Floats の形）から、name のキーの値の節を探す。
        std::optional<c4::yml::ConstNodeRef> FindProperty(c4::yml::ConstNodeRef section, std::string_view name)
        {
            if (!section.valid() || !section.is_seq())
            {
                return std::nullopt;
            }
            for (const c4::yml::ConstNodeRef item : section.children())
            {
                if (item.is_map() && item.has_child(ToSubstr(name)))
                {
                    return item[ToSubstr(name)];
                }
            }
            return std::nullopt;
        }
    }

    c4::csubstr ToSubstr(std::string_view text)
    {
        return c4::csubstr(text.data(), text.size());
    }

    std::unexpected<MaterialFileError> Fail(std::string message)
    {
        return std::unexpected(MaterialFileError{.message = std::move(message)});
    }

    // guid の無い参照（同じファイルの中）は無参照にする。
    std::optional<AssetRef> ReadAssetRef(c4::yml::ConstNodeRef node)
    {
        const auto file_id_text = GetScalar(node, "fileID");
        const auto guid_text = GetScalar(node, "guid");
        const auto file_id = file_id_text ? ParseInteger(*file_id_text) : std::nullopt;
        if (!file_id)
        {
            return std::nullopt;
        }
        const auto guid = guid_text ? Guid::Parse(*guid_text) : std::nullopt;
        if (!guid)
        {
            return AssetRef{};
        }
        return AssetRef{.guid = *guid, .file_id = *file_id};
    }

    std::optional<c4::yml::ConstNodeRef> GetChild(c4::yml::ConstNodeRef map, std::string_view key)
    {
        if (!map.valid() || !map.is_map() || !map.has_child(ToSubstr(key)))
        {
            return std::nullopt;
        }
        return map[ToSubstr(key)];
    }

    float ReadFloat(c4::yml::ConstNodeRef floats, std::string_view name, float fallback)
    {
        const auto node = FindProperty(floats, name);
        if (!node || !node->has_val())
        {
            return fallback;
        }
        return ParseFloat(ToView(node->val())).value_or(fallback);
    }

    Float4 ReadColor(c4::yml::ConstNodeRef colors, std::string_view name, const Float4& fallback)
    {
        const auto node = FindProperty(colors, name);
        if (!node || !node->is_map())
        {
            return fallback;
        }
        const auto component = [&](std::string_view key, float default_value) {
            const auto text = GetScalar(*node, key);
            return text ? ParseFloat(*text).value_or(default_value) : default_value;
        };
        return {component("r", fallback.x), component("g", fallback.y), component("b", fallback.z),
                component("a", fallback.w)};
    }

    AssetRef ReadTexture(c4::yml::ConstNodeRef textures, std::string_view name)
    {
        const auto node = FindProperty(textures, name);
        if (!node)
        {
            return {};
        }
        const auto texture = GetChild(*node, "m_Texture");
        if (!texture)
        {
            return {};
        }
        return ReadAssetRef(*texture).value_or(AssetRef{});
    }

    Result<std::string, MaterialFileError> ExtractBody(std::string_view text)
    {
        std::string body;
        bool found_document = false;
        while (!text.empty())
        {
            const auto end = text.find('\n');
            std::string_view line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
            if (line.ends_with('\r'))
            {
                line.remove_suffix(1);
            }
            if (line.starts_with("---"))
            {
                if (found_document)
                {
                    break;
                }
                if (line != DOCUMENT_HEADER)
                {
                    return Fail("主のオブジェクトの区切りが --- !u!21 &2100000 でない");
                }
                found_document = true;
                continue;
            }
            if (found_document)
            {
                body += line;
                body += '\n';
            }
        }
        if (!found_document)
        {
            return Fail("--- !u!21 &2100000 のドキュメントが無い");
        }
        return body;
    }

    Result<std::string, MaterialFileError> ReadFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return buffer.str();
    }

    std::optional<Float4> ParsePatchColor(const nlohmann::json& value)
    {
        if (!value.is_array() || value.size() != 4 ||
            !std::ranges::all_of(value, [](const nlohmann::json& item) { return item.is_number(); }))
        {
            return std::nullopt;
        }
        return Float4{value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), value[3].get<float>()};
    }

    std::optional<AssetRef> ParsePatchTexture(const nlohmann::json& value)
    {
        if (!value.is_object() || !value.contains("guid") || !value["guid"].is_string() || !value.contains("fileID") ||
            !value["fileID"].is_number_integer())
        {
            return std::nullopt;
        }
        const auto guid = AssetGuid::Parse(value["guid"].get<std::string>());
        if (!guid)
        {
            return std::nullopt;
        }
        return AssetRef{.guid = guid->GetGuid(), .file_id = value["fileID"].get<int64_t>()};
    }
}
