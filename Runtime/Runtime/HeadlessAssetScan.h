#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SDEngine
{
    // ヘッドレスの撮影（ECS のシーン）の、GUID の表の根と走査のフォルダを決める入力。
    struct HeadlessAssetScanInput
    {
        // プロジェクトの根（--project-dir）。あれば、これを根にして Assets/ と asset_roots を走査し、
        // 下のシーンごとの既定（repo_asset_folder、extra_repo_asset_folder、asset_folder）は使わない。
        std::optional<std::filesystem::path> project_dir;
        // テストデータのフォルダ（Tests/Data）。project_dir が無いときの根を決める。
        std::filesystem::path data_directory;
        // リポジトリ直下からの相対の走査先。空でなければ、根をリポジトリ直下（data_directory の 2 つ上）にする。
        std::string_view repo_asset_folder;
        std::string_view extra_repo_asset_folder;
        // data_directory の下の走査先。
        std::string_view asset_folder;
        // 足す走査のフォルダ（--asset-root）。project_dir があればその中、無ければ data_directory の中のものだけ。
        std::span<const std::filesystem::path> asset_roots;
    };

    struct HeadlessAssetScan
    {
        // GUID の表の根。表のパスは、ここからの相対。
        std::filesystem::path root;
        // 走査するフォルダ（root からの相対。「/」区切り）。
        std::vector<std::string> folders;
        // 根の外にあって捨てた asset_roots。
        std::vector<std::filesystem::path> ignored_roots;
    };

    HeadlessAssetScan ResolveHeadlessAssetScan(const HeadlessAssetScanInput& input);
}
