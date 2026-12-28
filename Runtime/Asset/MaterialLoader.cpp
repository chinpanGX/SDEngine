#include "pch.h"
#include "Asset/MaterialLoader.h"

#include <nlohmann/json.hpp>

#include "Asset/BuiltinAssets.h"
#include "Asset/MaterialYaml.h"

namespace SDEngine::Asset
{
    using MaterialYaml::COLORS_PREFIX;
    using MaterialYaml::ExtractBody;
    using MaterialYaml::Fail;
    using MaterialYaml::FLOATS_PREFIX;
    using MaterialYaml::GetChild;
    using MaterialYaml::ParsePatchColor;
    using MaterialYaml::ParsePatchTexture;
    using MaterialYaml::ReadAssetRef;
    using MaterialYaml::ReadColor;
    using MaterialYaml::ReadFile;
    using MaterialYaml::ReadFloat;
    using MaterialYaml::ReadTexture;
    using MaterialYaml::TEXTURES_PREFIX;
    using MaterialYaml::ToSubstr;

    namespace
    {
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
    }

    Result<LitMaterialDesc, MaterialFileError> LoadMaterial(std::string_view yaml)
    {
        const auto body = ExtractBody(yaml);
        if (!body)
        {
            return std::unexpected(body.error());
        }
        // rapidyaml のエラーは例外で来る。この関数の中で捕まえて Result に変える。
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
        const auto text = ReadFile(path);
        if (!text)
        {
            return std::unexpected(text.error());
        }
        return LoadMaterial(*text);
    }

    namespace
    {
        bool ApplyFloatPatch(LitMaterialDesc& desc, std::string_view name, float value)
        {
            if (name == "_Metallic")
            {
                desc.metallic = value;
            }
            else if (name == "_Smoothness")
            {
                desc.smoothness = value;
            }
            else if (name == "_BumpScale")
            {
                desc.bump_scale = value;
            }
            else if (name == "_OcclusionStrength")
            {
                desc.occlusion_strength = value;
            }
            else if (name == "_Cutoff")
            {
                desc.alpha_cutoff = value;
            }
            else if (name == "_AlphaClip")
            {
                desc.alpha_clip = value > 0.5f;
            }
            else if (name == "_Surface")
            {
                desc.surface_type = value > 0.5f ? SurfaceType::Transparent : SurfaceType::Opaque;
            }
            else if (name == "_Cull")
            {
                // URP の _Cull は 0 が Off（両面）、2 が Back。
                desc.double_sided = value < 0.5f;
            }
            else
            {
                return false;
            }
            return true;
        }

        AssetRef* FindTextureSlot(LitMaterialDesc& desc, std::string_view name)
        {
            if (name == "_BaseMap")
            {
                return &desc.base_map;
            }
            if (name == "_MetallicGlossMap")
            {
                return &desc.metallic_gloss_map;
            }
            if (name == "_BumpMap")
            {
                return &desc.bump_map;
            }
            if (name == "_OcclusionMap")
            {
                return &desc.occlusion_map;
            }
            if (name == "_EmissionMap")
            {
                return &desc.emission_map;
            }
            return nullptr;
        }
    }

    bool ApplyMaterialPatch(LitMaterialDesc& desc, std::string_view path, const nlohmann::json& value)
    {
        if (path.starts_with(FLOATS_PREFIX))
        {
            if (!value.is_number())
            {
                return false;
            }
            LitMaterialDesc next = desc;
            if (!ApplyFloatPatch(next, path.substr(FLOATS_PREFIX.size()), value.get<float>()))
            {
                return false;
            }
            desc = next;
            return true;
        }
        if (path.starts_with(COLORS_PREFIX))
        {
            const std::string_view name = path.substr(COLORS_PREFIX.size());
            const auto color = ParsePatchColor(value);
            if (!color)
            {
                return false;
            }
            if (name == "_BaseColor")
            {
                desc.base_color = *color;
            }
            else if (name == "_EmissionColor")
            {
                desc.emission_color = *color;
            }
            else
            {
                return false;
            }
            return true;
        }
        if (path.starts_with(TEXTURES_PREFIX))
        {
            AssetRef* slot = FindTextureSlot(desc, path.substr(TEXTURES_PREFIX.size()));
            const auto texture = slot != nullptr ? ParsePatchTexture(value) : std::nullopt;
            if (!texture)
            {
                return false;
            }
            *slot = *texture;
            return true;
        }
        return false;
    }
}
