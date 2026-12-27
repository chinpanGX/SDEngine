#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Asset/Font/FontFace.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/ResourceDirectory.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    class AssetRegistry;

    // AssetRef から FontFace を引く。最初に引いたときに読み、あとは覚えたものを返す。
    // 内蔵のフォント（resource_directory の Fonts/）を持ち、Assets/ に何も無くても字を出せるようにする。
    // メインスレッドだけで使う。
    class FontLibrary
    {
      public:
        // registry は、このオブジェクトより長く生きる。
        FontLibrary(const AssetRegistry& registry, std::filesystem::path project_root,
                    std::filesystem::path resource_directory = GetResourceDirectory());
        ~FontLibrary();
        FontLibrary(const FontLibrary&) = delete;
        FontLibrary& operator=(const FontLibrary&) = delete;

        // 空の参照と、内蔵の参照は、内蔵のフォントを返す。失敗も覚え、ログは 1 回だけ書く。
        // Assets/ のフォントの fileID は 0。0 でない参照は、見つからない扱いにする。
        [[nodiscard]] Result<std::shared_ptr<const FontFace>> Find(const AssetRef& reference);

        // Find が失敗したら、内蔵のフォントを返す。内蔵も読めないときだけ nullptr。
        [[nodiscard]] std::shared_ptr<const FontFace> Resolve(const AssetRef& reference);

        // 毎フレーム 1 回、描画の外で呼ぶ。changed は TextureReloader::GetChangedFonts()。
        // 使用中のフォントだけを読み直す。中身が同じなら作り直さない（番号を変えると、字の控えが全部捨てられるため）。
        // 書きかけや壊れた中身のあいだは前のフォントを使い続け、読めるまで（上限あり）あとのフレームで読み直す。
        // 失敗を覚えていた GUID は、記録を消し、次の Find で読み直す。
        void Update(std::span<const AssetGuid> changed);

      private:
        struct Entry
        {
            // 読めていれば face、読めなかったら error。
            std::shared_ptr<const FontFace> face;
            HRESULT error = S_OK;
            // 読み直しの再試行。attempts が 0 のものは、今のフレームで失敗したばかり。
            bool retrying = false;
            uint32_t attempts = 0;
        };

        [[nodiscard]] Result<std::shared_ptr<const FontFace>> FindBuiltin();
        [[nodiscard]] Entry Load(const AssetGuid& guid) const;
        // 読み直しが済んだ（替えた、または中身が同じ）なら true。読めなかったら false。
        [[nodiscard]] bool TryReload(const AssetGuid& guid, Entry& entry) const;

        const AssetRegistry* registry = nullptr;
        std::filesystem::path project_root;
        std::filesystem::path resource_directory;
        std::unordered_map<AssetGuid, Entry, AssetGuidHash> entries;
        // fileID が 0 でない参照。ログを 1 回にするために覚える。
        std::vector<AssetRef> rejected_references;
        Entry builtin;
        bool is_builtin_loaded = false;
        uint32_t retry_count = 0;
    };
}
