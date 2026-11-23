#include "pch.h"
#include "Asset/MaterialLoader.h"

#include <charconv>
#include <fstream>
#include <sstream>

#include <ryml_std.hpp>

#include "Asset/BuiltinAssets.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view DOCUMENT_HEADER = "--- !u!21 &2100000";

        std::string_view ToView(c4::csubstr text)
        {
            return std::string_view(text.data(), text.size());
        }

        c4::csubstr ToSubstr(std::string_view text)
        {
            return c4::csubstr(text.data(), text.size());
        }

        std::unexpected<MaterialFileError> Fail(std::string message)
        {
            return std::unexpected(MaterialFileError{.message = std::move(message)});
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

        Result<LitMaterialDesc, MaterialFileError> Parse(std::string_view body)
        {
            const ryml::Tree tree = ryml::parse_in_arena(ToSubstr(body));
            const ryml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child("Material"))
            {
                return Fail("最上位の鍵が Material でない");
            }
            const ryml::ConstNodeRef material = root["Material"];

            const auto shader_node = GetChild(material, "m_Shader");
            const auto shader = shader_node ? ReadAssetRef(*shader_node) : std::nullopt;
            if (!shader || !BuiltinAssets::IsLitShader(AssetGuid(shader->guid), shader->file_id))
            {
                return Fail("m_Shader が内蔵の Lit でない");
            }

            LitMaterialDesc desc;
            const auto properties = GetChild(material, "m_SavedProperties");
            if (!properties)
            {
                return desc;
            }
            const auto textures = GetChild(*properties, "m_TexEnvs");
            const auto floats = GetChild(*properties, "m_Floats");
            const auto colors = GetChild(*properties, "m_Colors");
            if (textures)
            {
                desc.base_map = ReadTexture(*textures, "_BaseMap");
                desc.metallic_gloss_map = ReadTexture(*textures, "_MetallicGlossMap");
                desc.bump_map = ReadTexture(*textures, "_BumpMap");
                desc.occlusion_map = ReadTexture(*textures, "_OcclusionMap");
                desc.emission_map = ReadTexture(*textures, "_EmissionMap");
            }
            if (floats)
            {
                desc.metallic = ReadFloat(*floats, "_Metallic", desc.metallic);
                desc.smoothness = ReadFloat(*floats, "_Smoothness", desc.smoothness);
                desc.bump_scale = ReadFloat(*floats, "_BumpScale", desc.bump_scale);
                desc.occlusion_strength = ReadFloat(*floats, "_OcclusionStrength", desc.occlusion_strength);
                desc.alpha_cutoff = ReadFloat(*floats, "_Cutoff", desc.alpha_cutoff);
                desc.alpha_clip = ReadFloat(*floats, "_AlphaClip", 0.0f) > 0.5f;
                desc.surface_type =
                    ReadFloat(*floats, "_Surface", 0.0f) > 0.5f ? SurfaceType::Transparent : SurfaceType::Opaque;
                // URP の _Cull は 0 が Off（両面）、2 が Back。
                desc.double_sided = ReadFloat(*floats, "_Cull", 2.0f) < 0.5f;
            }
            if (colors)
            {
                desc.base_color = ReadColor(*colors, "_BaseColor", desc.base_color);
                desc.emission_color = ReadColor(*colors, "_EmissionColor", desc.emission_color);
            }
            return desc;
        }

        // ヘッダ行（%YAML、%TAG）と区切りの行を除いた、主のオブジェクトの本体を取り出す。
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
    }

    Result<LitMaterialDesc, MaterialFileError> LoadMaterial(std::string_view yaml)
    {
        const auto body = ExtractBody(yaml);
        if (!body)
        {
            return std::unexpected(body.error());
        }
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える（D-ENG-14）。
        try
        {
            return Parse(*body);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail(".mat が YAML として読めない");
        }
    }

    Result<LitMaterialDesc, MaterialFileError> LoadMaterialFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadMaterial(buffer.str());
    }
}
