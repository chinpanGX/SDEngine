#include "pch.h"
#include "Asset/ParticleMaterialLoader.h"

#include <algorithm>
#include <cmath>

#include <nlohmann/json.hpp>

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
        // URP のパッケージのシェーダ。Unity で作った .mat をそのまま読めるように、同じ値にする。
        constexpr std::string_view UNLIT_SHADER_GUID_TEXT = "0406db5a14f94604a8c57ccfbc9f3b46";
        constexpr std::string_view LIT_SHADER_GUID_TEXT = "b7839dad95683814aa64166edc107ae2";
        constexpr int64_t SHADER_FILE_ID = 4800000;

        // Inspector の選択肢の行と同じ丸め方（ちょうど中間は偶数）と収め方にして、表示と描画をそろえる。
        ParticleBlendMode ToBlendMode(float value)
        {
            if (std::isnan(value))
            {
                return ParticleBlendMode::Alpha;
            }
            const float clamped = std::clamp(std::nearbyint(value), 0.0f, 3.0f);
            return static_cast<ParticleBlendMode>(static_cast<int32_t>(clamped));
        }

        float ToFinite(float value, float fallback)
        {
            return std::isfinite(value) ? value : fallback;
        }

        // m_Floats の項目を 1 つ入れる。知らない名前は、何もせずに false。
        bool SetFloat(ParticleMaterialDesc& desc, std::string_view name, float value)
        {
            if (name == "_Blend")
            {
                desc.blend_mode = ToBlendMode(value);
            }
            else if (name == "_SoftParticlesEnabled")
            {
                desc.soft_particles_enabled = !std::isnan(value) && value != 0.0f;
            }
            else if (name == "_SoftParticlesNearFadeDistance")
            {
                desc.soft_near_fade = ToFinite(value, ParticleMaterialDesc{}.soft_near_fade);
            }
            else if (name == "_SoftParticlesFarFadeDistance")
            {
                desc.soft_far_fade = ToFinite(value, ParticleMaterialDesc{}.soft_far_fade);
            }
            else if (desc.shading != ParticleShading::Lit)
            {
                return false;
            }
            else if (name == "_Metallic")
            {
                desc.metallic = std::clamp(ToFinite(value, ParticleMaterialDesc{}.metallic), 0.0f, 1.0f);
            }
            else if (name == "_Smoothness")
            {
                desc.smoothness = std::clamp(ToFinite(value, ParticleMaterialDesc{}.smoothness), 0.0f, 1.0f);
            }
            else if (name == "_BumpScale")
            {
                desc.bump_scale = ToFinite(value, ParticleMaterialDesc{}.bump_scale);
            }
            else
            {
                return false;
            }
            return true;
        }

        Result<ParticleMaterialDesc, MaterialFileError> Parse(std::string_view body)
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
            const bool is_lit = shader && IsParticlesLitShader(AssetGuid(shader->guid), shader->file_id);
            if (!is_lit && (!shader || !IsParticlesUnlitShader(AssetGuid(shader->guid), shader->file_id)))
            {
                return Fail("m_Shader が Particles/Unlit でも Particles/Lit でもない");
            }

            ParticleMaterialDesc desc;
            desc.shading = is_lit ? ParticleShading::Lit : ParticleShading::Unlit;
            const auto properties = GetChild(material, "m_SavedProperties");
            if (!properties)
            {
                return desc;
            }
            if (const auto textures = GetChild(*properties, "m_TexEnvs"))
            {
                desc.base_map = ReadTexture(*textures, "_BaseMap");
                if (is_lit)
                {
                    desc.normal_map = ReadTexture(*textures, "_BumpMap");
                }
            }
            if (const auto floats = GetChild(*properties, "m_Floats"))
            {
                desc.blend_mode = ToBlendMode(ReadFloat(*floats, "_Blend", 0.0f));
                SetFloat(desc, "_SoftParticlesEnabled", ReadFloat(*floats, "_SoftParticlesEnabled", 0.0f));
                SetFloat(desc, "_SoftParticlesNearFadeDistance",
                         ReadFloat(*floats, "_SoftParticlesNearFadeDistance", desc.soft_near_fade));
                SetFloat(desc, "_SoftParticlesFarFadeDistance",
                         ReadFloat(*floats, "_SoftParticlesFarFadeDistance", desc.soft_far_fade));
                SetFloat(desc, "_Metallic", ReadFloat(*floats, "_Metallic", desc.metallic));
                SetFloat(desc, "_Smoothness", ReadFloat(*floats, "_Smoothness", desc.smoothness));
                SetFloat(desc, "_BumpScale", ReadFloat(*floats, "_BumpScale", desc.bump_scale));
            }
            if (const auto colors = GetChild(*properties, "m_Colors"))
            {
                desc.base_color = ReadColor(*colors, "_BaseColor", desc.base_color);
                desc.emission_color = ReadColor(*colors, "_EmissionColor", desc.emission_color);
            }
            return desc;
        }
    }

    bool IsParticlesUnlitShader(const AssetGuid& guid, int64_t file_id) noexcept
    {
        static const AssetGuid shader_guid = *AssetGuid::Parse(UNLIT_SHADER_GUID_TEXT);
        return guid == shader_guid && file_id == SHADER_FILE_ID;
    }

    bool IsParticlesLitShader(const AssetGuid& guid, int64_t file_id) noexcept
    {
        static const AssetGuid shader_guid = *AssetGuid::Parse(LIT_SHADER_GUID_TEXT);
        return guid == shader_guid && file_id == SHADER_FILE_ID;
    }

    Result<ParticleMaterialDesc, MaterialFileError> LoadParticleMaterial(std::string_view yaml)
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

    Result<ParticleMaterialDesc, MaterialFileError> LoadParticleMaterialFile(const std::filesystem::path& path)
    {
        const auto text = ReadFile(path);
        if (!text)
        {
            return std::unexpected(text.error());
        }
        return LoadParticleMaterial(*text);
    }

    bool ApplyParticleMaterialPatch(ParticleMaterialDesc& desc, std::string_view path, const nlohmann::json& value)
    {
        if (path.starts_with(FLOATS_PREFIX))
        {
            return value.is_number() && SetFloat(desc, path.substr(FLOATS_PREFIX.size()), value.get<float>());
        }
        if (path.starts_with(COLORS_PREFIX))
        {
            const std::string_view name = path.substr(COLORS_PREFIX.size());
            const auto color = ParsePatchColor(value);
            if (!color || (name != "_BaseColor" && name != "_EmissionColor"))
            {
                return false;
            }
            (name == "_BaseColor" ? desc.base_color : desc.emission_color) = *color;
            return true;
        }
        if (path.starts_with(TEXTURES_PREFIX))
        {
            const std::string_view name = path.substr(TEXTURES_PREFIX.size());
            const auto texture = ParsePatchTexture(value);
            const bool is_normal = desc.shading == ParticleShading::Lit && name == "_BumpMap";
            if (!texture || (name != "_BaseMap" && !is_normal))
            {
                return false;
            }
            (is_normal ? desc.normal_map : desc.base_map) = *texture;
            return true;
        }
        return false;
    }
}
