#include "pch.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"

#include <format>

#include <nlohmann/json.hpp>

#include "Asset/BuiltinAssets.h"
#include "Asset/ParticleMaterialLoader.h"
#include "Core/Log.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Render";
    }

    ParticleMaterialCache::ParticleMaterialCache(MaterialCache& materials_, const Asset::AssetRegistry& registry_,
                                                 std::filesystem::path project_root_)
        : textures(materials_), registry(registry_), project_root(std::move(project_root_))
    {
    }

    void ParticleMaterialCache::Clear()
    {
        this->materials.clear();
        this->edits.clear();
        this->other_shaders.clear();
    }

    std::optional<ParticleMaterialDesc> ParticleMaterialCache::ResolveDesc(const Asset::AssetGuid& guid, bool warn)
    {
        if (const auto edited = this->edits.find(guid); edited != this->edits.end())
        {
            return edited->second;
        }
        if (this->other_shaders.contains(guid))
        {
            if (warn)
            {
                LogWarning(LOG_CATEGORY,
                           std::format("GUID {} のマテリアルは粒用でない（粒を描かない）", guid.ToString()));
            }
            return std::nullopt;
        }
        const auto path = this->registry.FindPath(guid);
        if (!path)
        {
            if (warn)
            {
                LogWarning(LOG_CATEGORY, std::format("GUID {} の粒用のマテリアルが GUID の表に無い（粒を描かない）",
                                                     guid.ToString()));
            }
            return std::nullopt;
        }
        const auto desc = Asset::LoadParticleMaterialFile(
            this->project_root / std::filesystem::path(std::u8string(path->begin(), path->end())));
        if (!desc)
        {
            if (warn)
            {
                LogWarning(LOG_CATEGORY, std::format("{} を粒用のマテリアルとして読めない: {}（粒を描かない）", *path,
                                                     desc.error().message));
            }
            return std::nullopt;
        }
        return *desc;
    }

    ParticleMaterialGpu ParticleMaterialCache::BuildGpu(const ParticleMaterialDesc& desc)
    {
        return ParticleMaterialGpu{.blend_mode = desc.blend_mode,
                                   .base_color = desc.base_color,
                                   .emission_color = desc.emission_color,
                                   .base_texture = this->textures.LoadTexture(desc.base_map, true)};
    }

    const ParticleMaterialGpu* ParticleMaterialCache::Find(const AssetRef& reference)
    {
        if (reference.guid == Guid{})
        {
            return nullptr;
        }
        const Asset::AssetGuid guid(reference.guid);
        const bool is_builtin = guid == Asset::BuiltinAssets::GetGuid();
        const Key key{.guid = guid, .file_id = is_builtin ? reference.file_id : 0};
        if (const auto known = this->materials.find(key); known != this->materials.end())
        {
            return known->second ? &*known->second : nullptr;
        }
        std::optional<ParticleMaterialDesc> desc;
        if (!is_builtin)
        {
            desc = this->ResolveDesc(guid, true);
        }
        else if (reference == Asset::BuiltinAssets::GetDefaultParticleMaterial())
        {
            desc = Asset::BuiltinAssets::CreateParticleMaterial();
        }
        else
        {
            LogWarning(LOG_CATEGORY, std::format("内蔵アセット（fileID {}）は粒用のマテリアルでない（粒を描かない）",
                                                 reference.file_id));
        }
        auto& stored = this->materials[key];
        if (!desc)
        {
            return nullptr;
        }
        stored = this->BuildGpu(*desc);
        return &*stored;
    }

    bool ParticleMaterialCache::IsParticleMaterial(const Asset::AssetGuid& guid)
    {
        return this->ResolveDesc(guid, false).has_value();
    }

    bool ParticleMaterialCache::SetDocument(const Asset::AssetGuid& guid, std::string_view yaml)
    {
        const auto desc = Asset::LoadParticleMaterial(yaml);
        if (!desc)
        {
            return false;
        }
        this->edits[guid] = *desc;
        this->other_shaders.erase(guid);
        // 作り直す（次の Find で作る）。
        this->materials.erase(Key{.guid = guid});
        return true;
    }

    bool ParticleMaterialCache::PatchDocument(const Asset::AssetGuid& guid, std::string_view path,
                                              const nlohmann::json& value)
    {
        auto desc = this->ResolveDesc(guid, false);
        if (!desc || !Asset::ApplyParticleMaterialPatch(*desc, path, value))
        {
            return false;
        }
        this->edits[guid] = *desc;
        this->materials.erase(Key{.guid = guid});
        return true;
    }

    void ParticleMaterialCache::SetOtherShader(const Asset::AssetGuid& guid)
    {
        this->edits.erase(guid);
        this->materials.erase(Key{.guid = guid});
        this->other_shaders.insert(guid);
    }
}
