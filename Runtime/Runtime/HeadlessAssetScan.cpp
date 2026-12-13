#include "Runtime/HeadlessAssetScan.h"

namespace SDEngine
{
    HeadlessAssetScan ResolveHeadlessAssetScan(const HeadlessAssetScanInput& input)
    {
        HeadlessAssetScan scan;
        // asset_roots を引く基準と、根から基準までの接頭辞。
        std::filesystem::path base;
        std::string prefix;
        if (input.project_dir)
        {
            scan.root = *input.project_dir;
            base = *input.project_dir;
            scan.folders.emplace_back("Assets");
        }
        else
        {
            const bool from_repo = !input.repo_asset_folder.empty();
            scan.root = from_repo ? input.data_directory.parent_path().parent_path() : input.data_directory;
            base = input.data_directory;
            prefix = from_repo ? "Tests/Data/" : "";
            if (from_repo)
            {
                scan.folders.emplace_back(input.repo_asset_folder);
            }
            if (!input.extra_repo_asset_folder.empty())
            {
                scan.folders.emplace_back(input.extra_repo_asset_folder);
            }
            if (!input.asset_folder.empty())
            {
                scan.folders.push_back(prefix + std::string(input.asset_folder));
            }
        }
        for (const std::filesystem::path& asset_root : input.asset_roots)
        {
            // 別のドライブなら lexically_relative は空を返す。
            const std::filesystem::path relative =
                asset_root.is_absolute() ? asset_root.lexically_relative(base) : asset_root;
            if (relative.empty() || *relative.begin() == "..")
            {
                scan.ignored_roots.push_back(asset_root);
                continue;
            }
            scan.folders.push_back(prefix + relative.generic_string());
        }
        return scan;
    }
}
