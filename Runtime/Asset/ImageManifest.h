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
    // 画像 1 枚の承認の状態と、作ったときの環境。
    struct ImageManifestEntry
    {
        bool approved = false;
        std::string gpu_name;
        std::string driver_version;
        // L2 が共通の引数のあとに付ける引数（省略できる）。
        std::vector<std::string> args;
        // 描くシーンの名前。省略（空）のときは画像の名前と同じ。
        std::string scene;
        // 画像の種類。省略（空）は L2 で描き直して比べる画像。"reference" は L2 で描き直さず、テストが読むだけの
        // 正解画像（パストレーサの .pfm と、その表示用の PNG。FR-DEMO-02 の決めたこと 5）。
        std::string kind;
        // DXR Tier 1.1 を使う画像か。true の画像は、満たさない PC の L2 で理由付きの SKIP になる。省略は false。
        bool requires_raytracing = false;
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
