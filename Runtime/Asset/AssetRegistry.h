#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Core/StringHash.h"

namespace SDEngine::Asset
{
    // GUID からアセットのパスを引く表（FR-PRJ-05。02_規約 §3.4「GUID からファイルを引く」）。
    // 起動時に Scan が、アセットのフォルダの `.meta`
    // をすべて読んで作る。エディタが書き出す対応表は使わない（ヘッドレスでも単体で動くため）。 ランタイムは `.meta`
    // を書かない（D-ENG-13）ので、`.meta` の無いアセット、読めない `.meta`、GUID が重なった 2 つ目は、表に載せずに
    // 警告をログに書く。それらを GUID で指す参照は「見つからない」として扱う（D-PH-15）。
    // パスは、プロジェクトの根からの「/」区切りの相対パス（例:
    // Assets/Profiles/Sky.volumeprofile）。大文字小文字は区別する。
    // ファイル監視での反映は、TextureReloader が .meta の変更を受けて Rescan を呼ぶ（FR-PRJ-03）。
    class AssetRegistry
    {
      public:
        // 表を作り直す。同じ GUID を重ねて見つけたときは、パスの順で先に見つけた方を残す。
        // assets_folder が無いときは、空の表になる（警告は書かない）。
        void Scan(const std::filesystem::path& project_root, std::string_view assets_folder = "Assets");

        // 走査するフォルダの並びを受け取る形（FR-RND-01。Runtime.exe の --asset-root）。フォルダは project_root からの
        // 相対パスで、表のパスも project_root からの相対。フォルダが重なって同じファイルを 2 回見つけても、2 回目は
        // 載せない（警告も書かない）。無いフォルダは飛ばす。
        void Scan(const std::filesystem::path& project_root, std::span<const std::string> asset_folders);

        // 直近の Scan と同じ場所をもう一度走査する（.meta の追加、削除、移動を表に反映する。FR-PRJ-03）。
        // 表が変わったら true。Scan をまだ呼んでいないときは何もせず false。
        // 返してあった string_view（FindPath）は使えなくなる。メインスレッドの、描画の外で呼ぶこと。
        bool Rescan();

        // 見つからないときは std::nullopt。返した値は、次の Scan までだけ使える。
        [[nodiscard]] std::optional<std::string_view> FindPath(const AssetGuid& guid) const;

        // シーンや Profile に書いてある GUID の文字列（ハイフンなし、小文字の 16 進数 32 桁）から引く。32 桁でない値
        // （パスで保存した古い値や空）と、表に無い GUID は std::nullopt（「見つからない」。D-PH-15）。
        // Profile の Texture のパラメータ（{guid, fileID}）も、guid の文字列をここで引く。
        [[nodiscard]] std::optional<std::string_view> FindPath(std::string_view guid_text) const;

        [[nodiscard]] std::optional<AssetGuid> FindGuid(std::string_view path) const;

        [[nodiscard]] uint32_t GetCount() const noexcept
        {
            return static_cast<uint32_t>(this->path_by_guid.size());
        }

        // 直近の Scan で書いた警告（ログと同じ文）。
        [[nodiscard]] std::span<const std::string> GetWarnings() const noexcept
        {
            return this->warnings;
        }

      private:
        void AddWarning(std::string message);

        std::filesystem::path scanned_root;
        std::vector<std::string> scanned_assets_folders;
        bool is_scanned = false;
        std::unordered_map<AssetGuid, std::string, AssetGuidHash> path_by_guid;
        std::unordered_map<std::string, AssetGuid, StringHash, std::equal_to<>> guid_by_path;
        std::vector<std::string> warnings;
    };
}
