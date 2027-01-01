#include "pch.h"

#include "RenderPipeline/MaterialCache.h"

#include <algorithm>
#include <format>
#include <nlohmann/json.hpp>
#include <string>

#include "Asset/BuiltinAssets.h"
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

        // 欄ごとの色の扱い。BuildGpu と ListTextures が同じ表を使う（先に読む側と描く側で、色の扱いをそろえるため）。
        struct TextureSlot
        {
            AssetRef Asset::LitMaterialDesc::* map;
            bool is_srgb;
        };
        constexpr TextureSlot BASE_MAP{&Asset::LitMaterialDesc::base_map, true};
        constexpr TextureSlot METALLIC_GLOSS_MAP{&Asset::LitMaterialDesc::metallic_gloss_map, false};
        constexpr TextureSlot OCCLUSION_MAP{&Asset::LitMaterialDesc::occlusion_map, false};
        constexpr TextureSlot EMISSION_MAP{&Asset::LitMaterialDesc::emission_map, true};
        constexpr TextureSlot BUMP_MAP{&Asset::LitMaterialDesc::bump_map, false};
        constexpr std::array TEXTURE_SLOTS{BASE_MAP, METALLIC_GLOSS_MAP, OCCLUSION_MAP, EMISSION_MAP, BUMP_MAP};

        // registry のパス（UTF-8）を project_root の下の絶対パスにして、UTF-8 の文字列で返す。
        std::string FullPathUtf8(const std::filesystem::path& root, std::string_view relative)
        {
            const std::u8string relative_utf8(relative.begin(), relative.end());
            const std::u8string utf8 = (root / std::filesystem::path(relative_utf8)).generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    std::vector<MaterialTextureUse> ListTextures(const Asset::LitMaterialDesc& desc)
    {
        std::vector<MaterialTextureUse> uses;
        for (const TextureSlot& slot : TEXTURE_SLOTS)
        {
            if ((desc.*slot.map).guid != Guid{})
            {
                uses.push_back({.reference = desc.*slot.map, .is_srgb = slot.is_srgb});
            }
        }
        return uses;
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
            for (auto& [key, texture] : known)
            {
                this->uploader.Release(std::move(texture));
            }
            known.clear();
        }
        this->materials.clear();
        this->edits.clear();
        this->other_shaders.clear();
        this->received_documents.clear();
    }

    bool MaterialCache::HasTexture(const AssetRef& reference, bool srgb) const
    {
        return reference.guid == Guid{} || this->textures[srgb ? 1 : 0].contains(MakeTextureKey(reference));
    }

    bool MaterialCache::HasDocument(const Asset::AssetGuid& guid) const
    {
        return this->materials.contains(guid) || this->edits.contains(guid) || this->other_shaders.contains(guid) ||
               this->received_documents.contains(guid);
    }

    const Asset::LitMaterialDesc* MaterialCache::FindEditedDesc(const Asset::AssetGuid& guid) const
    {
        const auto edited = this->edits.find(guid);
        return edited == this->edits.end() ? nullptr : &edited->second;
    }

    void MaterialCache::AddTexture(const AssetRef& reference, bool srgb, Result<UploadedTexture, std::string> texture)
    {
        const TextureKey key = MakeTextureKey(reference);
        auto& loaded = this->textures[srgb ? 1 : 0];
        if (loaded.contains(key))
        {
            if (texture)
            {
                this->uploader.Release(std::move(texture->texture));
            }
            return;
        }
        if (!texture)
        {
            // 読めなかったことも覚える（空の GpuTexture）。
            loaded[key] = {};
            LogWarning(LOG_CATEGORY, texture.error());
            return;
        }
        loaded[key] = std::move(texture->texture);
        this->texture_infos[srgb ? 1 : 0][key] = texture->info;
    }

    void MaterialCache::AddResourceTexture(const std::filesystem::path& path,
                                           Result<UploadedTexture, std::string> texture)
    {
        const std::string key = path.generic_string();
        if (this->resource_textures.contains(key))
        {
            if (texture)
            {
                this->uploader.Release(std::move(texture->texture));
            }
            return;
        }
        if (!texture)
        {
            this->resource_textures[key] = {};
            LogWarning(LOG_CATEGORY, texture.error());
            return;
        }
        this->resource_textures[key] = std::move(texture->texture);
    }

    void MaterialCache::AddDocument(const Asset::AssetGuid& guid, Result<Asset::LitMaterialDesc, std::string> desc)
    {
        this->received_documents.try_emplace(guid, std::move(desc));
    }

    uint32_t MaterialCache::GetFileReadCount() const noexcept
    {
        return this->file_read_count;
    }

    MaterialCache::TextureKey MaterialCache::MakeTextureKey(const AssetRef& reference)
    {
        const Asset::AssetGuid guid(reference.guid);
        return {.guid = guid, .file_id = guid == Asset::BuiltinAssets::GetGuid() ? reference.file_id : 0};
    }

    uint32_t MaterialCache::LoadTexture(const AssetRef& reference, bool srgb)
    {
        if (reference == AssetRef{} || reference.guid == Guid{})
        {
            return this->GetWhiteTextureIndex();
        }
        const Asset::AssetGuid guid(reference.guid);
        const TextureKey key = MakeTextureKey(reference);
        auto& loaded = this->textures[srgb ? 1 : 0];
        if (const auto known = loaded.find(key); known != loaded.end())
        {
            return known->second.IsValid() ? known->second.GetSrvIndex() : this->GetWhiteTextureIndex();
        }
        // 読めなかったことも覚える（空の GpuTexture。警告は最初の 1 回だけ）。
        GpuTexture& slot = loaded[key];
        // 警告に出す名前と、読むファイルの絶対パス（UTF-8）。
        std::optional<std::string> path;
        std::string full_path;
        if (guid == Asset::BuiltinAssets::GetGuid())
        {
            // 内蔵アセットは GUID の表に無い。画像は、同梱したデータから読む。
            const auto builtin = Asset::BuiltinAssets::GetTexturePath(guid, reference.file_id);
            if (!builtin)
            {
                LogWarning(LOG_CATEGORY, std::format("fileID {} は内蔵の画像ではない（白で描く）", reference.file_id));
                return this->GetWhiteTextureIndex();
            }
            const std::u8string utf8 = builtin->generic_u8string();
            full_path.assign(utf8.begin(), utf8.end());
            path = full_path;
        }
        else
        {
            path = this->registry.FindPath(guid);
            if (!path)
            {
                LogWarning(LOG_CATEGORY,
                           std::format("GUID {} のテクスチャが GUID の表に無い（白で描く）", guid.ToString()));
                return this->GetWhiteTextureIndex();
            }
            full_path = FullPathUtf8(this->project_root, *path);
        }
        ++this->file_read_count;
        const auto image = Asset::ImportTexture(full_path, srgb ? Asset::ColorSpace::Srgb : Asset::ColorSpace::Linear);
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
        this->texture_infos[srgb ? 1 : 0][key] = {srgb, image->width, image->height,
                                                  static_cast<uint32_t>(image->mips.size())};
        return slot.GetSrvIndex();
    }

    std::optional<LookupTextureInfo> MaterialCache::GetTextureInfo(const AssetRef& reference, bool srgb) const
    {
        const auto& infos = this->texture_infos[srgb ? 1 : 0];
        const auto found = infos.find(MakeTextureKey(reference));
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
        ++this->file_read_count;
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
        // エンジンの資源の GUID でここへ来るのは、既定の粒の材質だけ（Lit の既定の材質は、内蔵のモデルが持つ）。
        if (guid == Asset::BuiltinAssets::GetGuid())
        {
            LogWarning(LOG_CATEGORY, "粒用の材質はメッシュに使えない（描かない）");
            return std::nullopt;
        }
        if (this->other_shaders.contains(guid))
        {
            LogWarning(LOG_CATEGORY, std::format("GUID {} のマテリアルは Lit でない（描かない）", guid.ToString()));
            return std::nullopt;
        }
        if (const auto received = this->received_documents.find(guid); received != this->received_documents.end())
        {
            if (!received->second)
            {
                LogWarning(LOG_CATEGORY, received->second.error());
                return std::nullopt;
            }
            return *received->second;
        }
        const auto path = this->registry.FindPath(guid);
        if (!path)
        {
            LogWarning(LOG_CATEGORY,
                       std::format("GUID {} のマテリアルが GUID の表に無い（描かない）", guid.ToString()));
            return std::nullopt;
        }
        ++this->file_read_count;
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
        const auto load = [this, &desc](const TextureSlot& slot) {
            return this->LoadTexture(desc.*slot.map, slot.is_srgb);
        };
        material.base_texture = load(BASE_MAP);
        material.metallic_gloss_texture = load(METALLIC_GLOSS_MAP);
        material.occlusion_texture = load(OCCLUSION_MAP);
        material.emission_texture = load(EMISSION_MAP);
        material.has_metallic_gloss_map = desc.metallic_gloss_map.guid != Guid{};
        material.normal_texture = load(BUMP_MAP);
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
        this->other_shaders.erase(guid);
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

    void MaterialCache::SetOtherShader(const Asset::AssetGuid& guid)
    {
        this->edits.erase(guid);
        this->materials.erase(guid);
        this->other_shaders.insert(guid);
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
            return known->second.gpu ? &*known->second.gpu : nullptr;
        }
        // 読めなかったことも覚える（警告は最初の 1 回だけ）。
        this->materials[guid] = {};
        const auto desc = this->ResolveDesc(guid);
        if (!desc)
        {
            return nullptr;
        }
        auto& stored = this->materials[guid];
        stored.gpu = this->BuildGpu(*desc);
        stored.textures = ListTextures(*desc);
        return &*stored.gpu;
    }

    bool MaterialCache::Contains(const AssetRef& reference) const
    {
        const Asset::AssetGuid guid(reference.guid);
        if (const auto row = this->materials.find(guid); row != this->materials.end() && row->second.gpu)
        {
            return true;
        }
        const auto received = this->received_documents.find(guid);
        return this->edits.contains(guid) || (received != this->received_documents.end() && received->second);
    }

    uint32_t MaterialCache::ReleaseUnused(std::span<const AssetRef> used_materials,
                                          std::span<const MaterialTextureUse> used_textures)
    {
        const auto is_used_material = [used_materials](const Asset::AssetGuid& guid) {
            return std::ranges::any_of(used_materials, [&guid](const AssetRef& reference) {
                return Asset::AssetGuid(reference.guid) == guid;
            });
        };
        // 受け取った控えは、失敗の控えも消す。残すと HasDocument が真のままで、次の裏の読み込みがその .mat を読まない
        // （.mat は粒用の表にも渡され、使わない方の表には失敗の控えが入る）。
        std::erase_if(this->received_documents, [&](const auto& entry) { return !is_used_material(entry.first); });
        std::erase_if(this->materials, [&](const auto& entry) {
            return entry.second.gpu.has_value() && !is_used_material(entry.first);
        });

        std::array<std::unordered_set<TextureKey, TextureKeyHash>, 2> kept;
        const auto keep = [&kept](const MaterialTextureUse& use) {
            kept[use.is_srgb ? 1 : 0].insert(MakeTextureKey(use.reference));
        };
        std::ranges::for_each(used_textures, keep);
        for (const auto& [guid, row] : this->materials)
        {
            std::ranges::for_each(row.textures, keep);
        }
        uint32_t released = 0;
        for (size_t srgb = 0; srgb < this->textures.size(); ++srgb)
        {
            std::erase_if(this->textures[srgb], [&](auto& entry) {
                // 読めなかった記録（空）は残す。消すと、次に引いたときに警告をもう 1 回出す。
                if (!entry.second.IsValid() || kept[srgb].contains(entry.first))
                {
                    return false;
                }
                this->uploader.Release(std::move(entry.second));
                this->texture_infos[srgb].erase(entry.first);
                ++released;
                return true;
            });
        }
        return released;
    }
}
