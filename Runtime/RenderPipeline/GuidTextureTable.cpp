#include "pch.h"

#include "RenderPipeline/GuidTextureTable.h"

namespace SDEngine::RenderPipeline
{
    GuidTextureTable::GuidTextureTable(TextureUploader& uploader_) : uploader(uploader_)
    {
    }

    GuidTextureTable::~GuidTextureTable()
    {
        this->Clear();
    }

    void GuidTextureTable::Clear()
    {
        for (auto& [guid, texture] : this->textures)
        {
            this->uploader.Release(std::move(texture));
        }
        this->textures.clear();
    }

    Result<void> GuidTextureTable::Replace(const Asset::AssetGuid& guid, const Asset::TextureImage& image)
    {
        auto uploaded = this->uploader.Upload(image);
        if (!uploaded)
        {
            return std::unexpected(uploaded.error());
        }
        if (const auto existing = this->textures.find(guid); existing != this->textures.end())
        {
            this->uploader.Release(std::move(existing->second));
            existing->second = std::move(*uploaded);
        }
        else
        {
            this->textures.emplace(guid, std::move(*uploaded));
        }
        return {};
    }

    const GpuTexture* GuidTextureTable::Find(const Asset::AssetGuid& guid) const
    {
        const auto found = this->textures.find(guid);
        return found == this->textures.end() ? nullptr : &found->second;
    }

    void GuidTextureTable::Remove(const Asset::AssetGuid& guid)
    {
        if (const auto found = this->textures.find(guid); found != this->textures.end())
        {
            this->uploader.Release(std::move(found->second));
            this->textures.erase(found);
        }
    }
}
