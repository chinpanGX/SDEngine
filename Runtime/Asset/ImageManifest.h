#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 画像 1 枚の承認の状態と、作ったときの環境（40_検証 §3.4）。
    struct ImageManifestEntry
    {
        bool approved = false;
        std::string gpu_name;
        std::string driver_version;
    };

    class ImageManifest
    {
      public:
        // ファイルが無いときは空のマニフェストを返す（最初の候補を書くときに、先に作らなくて済むように）。
        [[nodiscard]] static Result<ImageManifest> Load(const std::filesystem::path& path);
        [[nodiscard]] Result<void> Save(const std::filesystem::path& path) const;

        [[nodiscard]] std::optional<ImageManifestEntry> Find(std::string_view name) const;
        void Set(std::string name, ImageManifestEntry entry);
        [[nodiscard]] std::vector<std::string> GetNames() const;

      private:
        std::map<std::string, ImageManifestEntry, std::less<>> entries;
    };
}
