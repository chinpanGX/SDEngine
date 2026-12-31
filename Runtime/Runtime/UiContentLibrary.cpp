#include "Runtime/UiContentLibrary.h"

#include <format>
#include <string>
#include <utility>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/TextureImporter.h"
#include "Core/Log.h"
#include "Runtime/UiTextCache.h"

namespace SDEngine
{
    UiContentLibrary::UiContentLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root,
                                       Asset::FontLibrary& fonts, UiTextCache& text_cache)
        : registry(&registry), project_root(std::move(project_root)), fonts(&fonts), text_cache(&text_cache)
    {
    }

    float UiContentLibrary::GetTextWidth(const Guid& entity, const Scene::Text& text)
    {
        return this->text_cache->MeasureWidth(entity, text, *this->fonts);
    }

    float UiContentLibrary::GetTextHeight(const Guid& entity, const Scene::Text& text, float width)
    {
        return this->text_cache->MeasureHeight(entity, text, width, *this->fonts);
    }

    void UiContentLibrary::SetImageSize(const AssetRef& sprite, std::optional<Vector2> size)
    {
        if (!(sprite == AssetRef{}) && !this->changed_images.contains(sprite.guid))
        {
            this->image_sizes.try_emplace(sprite, size);
        }
    }

    std::optional<Vector2> UiContentLibrary::GetImageSize(const AssetRef& sprite)
    {
        if (sprite == AssetRef{})
        {
            return std::nullopt;
        }
        if (const auto found = this->image_sizes.find(sprite); found != this->image_sizes.end())
        {
            return found->second;
        }

        const Asset::AssetGuid guid(sprite.guid);
        std::filesystem::path file;
        if (const auto path = this->registry->FindPath(guid))
        {
            file = this->project_root / std::filesystem::path(std::u8string(path->begin(), path->end()));
        }
        else if (auto builtin = Asset::BuiltinAssets::GetTexturePath(guid, sprite.file_id))
        {
            file = std::move(*builtin);
        }
        else
        {
            // あとから GUID の表に入る画像を引けるように、覚えない。
            return std::nullopt;
        }

        ++this->image_read_count;
        const std::u8string utf8 = file.u8string();
        const auto size =
            Asset::ReadTextureSize(std::string_view(reinterpret_cast<const char*>(utf8.data()), utf8.size()));
        std::optional<Vector2> result;
        if (size)
        {
            result = Vector2{static_cast<float>(size->width), static_cast<float>(size->height)};
        }
        else
        {
            // 失敗も覚えるので、ここに来るのは、ファイルが変わるまで 1 回だけ。
            LogWarning("UI", std::format("画像の大きさを読めない: {}（0x{:08X}）", file.generic_string(),
                                         static_cast<uint32_t>(size.error())));
        }
        this->image_sizes.emplace(sprite, result);
        return result;
    }

    void UiContentLibrary::ForgetImage(const Asset::AssetGuid& guid)
    {
        std::erase_if(this->image_sizes, [&guid](const auto& pair) { return pair.first.guid == guid.GetGuid(); });
        this->changed_images.insert(guid.GetGuid());
    }

    uint32_t UiContentLibrary::GetImageReadCount() const noexcept
    {
        return this->image_read_count;
    }
}
