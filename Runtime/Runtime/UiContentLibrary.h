#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "Asset/AssetGuid.h"
#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/UI/UiContentProvider.h"

namespace SDEngine::Asset
{
    class AssetRegistry;
    class FontLibrary;
}

namespace SDEngine
{
    class UiTextCache;

    // UiLayoutSystem に、Text と Image の望ましい大きさを返す。
    // 画像の大きさは、ファイルのヘッダから読んで覚える。描画が GPU に載せるのを待つと、最初のフレームの配置に
    // 間に合わないため。メインスレッドだけで使う。コンストラクタの引数は、このオブジェクトより長く生きること。
    class UiContentLibrary final : public Scene::IUiContentProvider
    {
      public:
        UiContentLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root,
                         Asset::FontLibrary& fonts, UiTextCache& text_cache);
        UiContentLibrary(const UiContentLibrary&) = delete;
        UiContentLibrary& operator=(const UiContentLibrary&) = delete;

        [[nodiscard]] float GetTextWidth(const Guid& entity, const Scene::Text& text) override;
        [[nodiscard]] float GetTextHeight(const Guid& entity, const Scene::Text& text, float width) override;
        // 読めない画像も空で覚え、警告は 1 回だけ書く。空の参照と、GUID の表に無い参照は、覚えずに空を返す。
        [[nodiscard]] std::optional<Vector2> GetImageSize(const AssetRef& sprite) override;
        // ほかのスレッドで分かった大きさを受け取る。空は、読めなかったこと。覚えている画像と、空の参照なら何もしない。
        // ForgetImage で消した画像も受け取らない。渡す側の大きさが、ファイルが変わる前のものかもしれないため。
        void SetImageSize(const AssetRef& sprite, std::optional<Vector2> size);
        // 覚えた大きさを消す。次の GetImageSize で読み直す。
        void ForgetImage(const Asset::AssetGuid& guid);
        // 画像のファイルを読んだ回数の合計。失敗も数える。
        [[nodiscard]] uint32_t GetImageReadCount() const noexcept;

      private:
        // 内蔵の画像は、1 つの GUID の下に fileID で並ぶので、fileID も鍵にする。
        struct AssetRefHash
        {
            [[nodiscard]] size_t operator()(const AssetRef& reference) const noexcept
            {
                return GuidHash{}(reference.guid) ^ std::hash<int64_t>{}(reference.file_id);
            }
        };

        const Asset::AssetRegistry* registry;
        std::filesystem::path project_root;
        Asset::FontLibrary* fonts;
        UiTextCache* text_cache;
        std::unordered_map<AssetRef, std::optional<Vector2>, AssetRefHash> image_sizes;
        // ファイルが変わった画像。大きさは、GetImageSize がファイルから読んだものだけを信じる。
        std::unordered_set<Guid, GuidHash> changed_images;
        uint32_t image_read_count = 0;
    };
}
