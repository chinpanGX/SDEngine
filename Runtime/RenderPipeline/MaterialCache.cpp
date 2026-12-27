#include "pch.h"

#include "RenderPipeline/MaterialCache.h"

#include <format>
#include <nlohmann/json.hpp>
#include <string>

#include "Asset/MaterialLoader.h"
#include "Asset/TextureImage.h"
#include "Asset/TextureImporter.h"
#include "Core/Assert.h"
#include "Core/Log.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Render";

        Asset::TextureImage MakeWhiteImage()
        {
            Asset::TextureImage image;
            image.format = Asset::TextureFormat::Rgba8Unorm;
            image.width = 1;
            image.height = 1;
            image.mips.push_back({.width = 1, .height = 1, .pixels = {255, 255, 255, 255}});
            return image;
        }

        // registry のパス（UTF-8）を project_root の下の絶対パスにして、UTF-8 の文字列で返す。
        std::string FullPathUtf8(const std::filesystem::path& root, std::string_view relative)
        {
            const std::u8string relative_utf8(relative.begin(), relative.end());
            const std::u8string utf8 = (root / std::filesystem::path(relative_utf8)).generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    MaterialCache::MaterialCache(TextureUploader& uploader_, const Asset::AssetRegistry& registry_,
                                 std::filesystem::path project_root_)
        : uploader(uploader_), registry(registry_), project_root(std::move(project_root_))
    {
    }

    Result<std::unique_ptr<MaterialCache>> MaterialCache::Create(TextureUploader& uploader,
                                                                 const Asset::AssetRegistry& registry,
                                                                 std::filesystem::path project_root)
    {
        return std::unique_ptr<MaterialCache>(new MaterialCache(uploader, registry, std::move(project_root)));
    }

    MaterialCache::~MaterialCache()
    {
        this->Clear();
        if (this->white.IsValid())
        {
            this->uploader.Release(std::move(this->white));
        }
    }

    uint32_t MaterialCache::GetWhiteTextureIndex()
    {
        if (!this->white.IsValid())
        {
            auto uploaded = this->uploader.Upload(MakeWhiteImage(), UploadMethod::Temporary);
            Check(uploaded.has_value(), "白のテクスチャを GPU に載せられない");
            this->white = std::move(*uploaded);
        }
        return this->white.GetSrvIndex();
    }

    void MaterialCache::Clear()
    {
        for (auto& known : this->textures)
        {
            for (auto& [guid, texture] : known)
            {
                this->uploader.Release(std::move(texture));
            }
            known.clear();
        }
        this->materials.clear();
        this->edits.clear();
    }

    uint32_t MaterialCache::LoadTexture(const AssetRef& reference, bool srgb)
    {
        if (reference == AssetRef{} || reference.guid == Guid{})
        {
            return this->GetWhiteTextureIndex();
        }
        const Asset::AssetGuid guid(reference.guid);
        auto& loaded = this->textures[srgb ? 1 : 0];
        if (const auto known = loaded.find(guid); known != loaded.end())
        {
            return known->second.IsValid() ? known->second.GetSrvIndex() : this->GetWhiteTextureIndex();
        }
        // 読めなかったことも覚える（空の GpuTexture。警告は最初の 1 回だけ）。
        GpuTexture& slot = loaded[guid];
        const auto path = this->registry.FindPath(guid);
        if (!path)
        {
            LogWarning(LOG_CATEGORY,
                       std::format("GUID {} のテクスチャが GUID の表に無い（白で描く）", guid.ToString()));
            return this->GetWhiteTextureIndex();
        }
        const auto image = Asset::ImportTexture(FullPathUtf8(this->project_root, *path),
                                                srgb ? Asset::ColorSpace::Srgb : Asset::ColorSpace::Linear);
        if (!image)
        {
            LogWarning(LOG_CATEGORY,
                       std::format("{} を読めない: 0x{:08X}（白で描く）", *path, static_cast<uint32_t>(image.error())));
            return this->GetWhiteTextureIndex();
        }
        auto uploaded = this->uploader.Upload(*image, UploadMethod::Temporary);
        if (!uploaded)
        {
            LogWarning(LOG_CATEGORY, std::format("{} を GPU に載せられない: 0x{:08X}（白で描く）", *path,
                                                 static_cast<uint32_t>(uploaded.error())));
            return this->GetWhiteTextureIndex();
        }
        slot = std::move(*uploaded);
        this->texture_infos[srgb ? 1 : 0][guid] = {srgb, image->width, image->height,
                                                   static_cast<uint32_t>(image->mips.size())};
        return slot.GetSrvIndex();
    }

    std::optional<LookupTextureInfo> MaterialCache::GetTextureInfo(const AssetRef& reference, bool srgb) const
    {
        const auto& infos = this->texture_infos[srgb ? 1 : 0];
        const auto found = infos.find(Asset::AssetGuid(reference.guid));
        return found == infos.end() ? std::nullopt : std::optional(found->second);
    }

    uint32_t MaterialCache::LoadResourceTexture(const std::filesystem::path& path)
    {
        const std::string key = path.generic_string();
        if (const auto known = this->resource_textures.find(key); known != this->resource_textures.end())
        {
            return known->second.IsValid() ? known->second.GetSrvIndex() : 0;
        }
        GpuTexture& slot = this->resource_textures[key]; // 読めなかったことも覚える
        const auto image = Asset::ImportTexture(key, Asset::ColorSpace::Linear);
        if (!image)
        {
            LogWarning(LOG_CATEGORY,
                       std::format("{} を読めない: 0x{:08X}（掛けない）", key, static_cast<uint32_t>(image.error())));
            return 0;
        }
        auto uploaded = this->uploader.Upload(*image, UploadMethod::Temporary);
        if (!uploaded)
        {
            LogWarning(LOG_CATEGORY, std::format("{} を GPU に載せられない: 0x{:08X}（掛けない）", key,
                                                 static_cast<uint32_t>(uploaded.error())));
            return 0;
        }
        slot = std::move(*uploaded);
        return slot.GetSrvIndex();
    }

    std::optional<Asset::LitMaterialDesc> MaterialCache::ResolveDesc(const Asset::AssetGuid& guid)
    {
        if (const auto edited = this->edits.find(guid); edited != this->edits.end())
        {
            return edited->second;
        }
        const auto path = this->registry.FindPath(guid);
        if (!path)
        {
            LogWarning(LOG_CATEGORY,
                       std::format("GUID {} のマテリアルが GUID の表に無い（描かない）", guid.ToString()));
            return std::nullopt;
        }
        const auto desc = Asset::LoadMaterialFile(std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t*>(FullPathUtf8(this->project_root, *path).c_str()))));
        if (!desc)
        {
            LogWarning(LOG_CATEGORY, std::format("{} を読めない: {}（描かない）", *path, desc.error().message));
            return std::nullopt;
        }
        return *desc;
    }

    LitMaterialGpu MaterialCache::BuildGpu(const Asset::LitMaterialDesc& desc)
    {
        LitMaterialGpu material;
        material.base_color = desc.base_color;
        material.emission_color = desc.emission_color;
        material.metallic = desc.metallic;
        material.smoothness = desc.smoothness;
        material.occlusion_strength = desc.occlusion_strength;
        material.alpha_cutoff = desc.alpha_clip ? desc.alpha_cutoff : 0.0f;
        material.base_texture = this->LoadTexture(desc.base_map, true);
        material.metallic_gloss_texture = this->LoadTexture(desc.metallic_gloss_map, false);
        material.occlusion_texture = this->LoadTexture(desc.occlusion_map, false);
        material.emission_texture = this->LoadTexture(desc.emission_map, true);
        material.has_metallic_gloss_map = desc.metallic_gloss_map.guid != Guid{};
        material.normal_texture = this->LoadTexture(desc.bump_map, false);
        material.normal_scale = desc.bump_scale;
        // 読めなかったマップ（白）で法線を傾けない。
        material.has_normal_map = material.normal_texture != this->GetWhiteTextureIndex();
        material.double_sided = desc.double_sided;
        material.transparent = desc.surface_type == Asset::SurfaceType::Transparent;
        return material;
    }

    bool MaterialCache::SetDocument(const Asset::AssetGuid& guid, std::string_view yaml)
    {
        const auto desc = Asset::LoadMaterial(yaml);
        if (!desc)
        {
            LogWarning(LOG_CATEGORY, std::format("DocSet の Material を読めない: {}", desc.error().message));
            return false;
        }
        this->edits[guid] = *desc;
        // 作り直す（次の Find で作る）。テクスチャは残す（同じものを使うことが多い）。
        this->materials.erase(guid);
        return true;
    }

    bool MaterialCache::PatchDocument(const Asset::AssetGuid& guid, std::string_view path, const nlohmann::json& value)
    {
        auto desc = this->ResolveDesc(guid);
        if (!desc || !Asset::ApplyMaterialPatch(*desc, path, value))
        {
            return false;
        }
        this->edits[guid] = *desc;
        this->materials.erase(guid);
        return true;
    }

    const LitMaterialGpu* MaterialCache::Find(const AssetRef& reference)
    {
        if (reference.guid == Guid{})
        {
            return nullptr;
        }
        const Asset::AssetGuid guid(reference.guid);
        if (const auto known = this->materials.find(guid); known != this->materials.end())
        {
            return known->second ? &*known->second : nullptr;
        }
        // 読めなかったことも覚える（警告は最初の 1 回だけ）。
        this->materials[guid] = std::nullopt;
        const auto desc = this->ResolveDesc(guid);
        if (!desc)
        {
            return nullptr;
        }
        auto& stored = this->materials[guid];
        stored = this->BuildGpu(*desc);
        return &*stored;
    }
}
