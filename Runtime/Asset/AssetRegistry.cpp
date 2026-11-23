#include "pch.h"
#include "Asset/AssetRegistry.h"

#include <fstream>
#include <sstream>

#include "Asset/MetaFile.h"
#include "Core/Log.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view META_EXTENSION = ".meta";
        constexpr std::string_view LOG_CATEGORY = "Asset";

        std::string ToUtf8Path(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }

        std::optional<std::string> ReadText(const std::filesystem::path& path)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream)
            {
                return std::nullopt;
            }
            std::ostringstream buffer;
            buffer << stream.rdbuf();
            return buffer.str();
        }
    }

    void AssetRegistry::AddWarning(std::string message)
    {
        LogWarning(LOG_CATEGORY, message);
        this->warnings.push_back(std::move(message));
    }

    void AssetRegistry::Scan(const std::filesystem::path& project_root, std::string_view assets_folder)
    {
        const std::array<std::string, 1> folders = {std::string(assets_folder)};
        this->Scan(project_root, std::span<const std::string>(folders));
    }

    void AssetRegistry::Scan(const std::filesystem::path& project_root, std::span<const std::string> asset_folders)
    {
        this->scanned_root = project_root;
        this->scanned_assets_folders.assign(asset_folders.begin(), asset_folders.end());
        this->is_scanned = true;
        this->path_by_guid.clear();
        this->guid_by_path.clear();
        this->warnings.clear();

        // 重なったときに残す方（先に見つけた方）を決めるため、パスの順に並べる。フォルダが重なる指定でも、同じファイルは
        // 1 回だけ数える。
        std::vector<std::string> files;
        for (const std::string& assets_folder : asset_folders)
        {
            const std::filesystem::path folder =
                project_root / std::u8string(assets_folder.begin(), assets_folder.end());
            std::error_code error;
            if (!std::filesystem::is_directory(folder, error))
            {
                continue;
            }
            for (std::filesystem::recursive_directory_iterator it(folder, error), end; !error && it != end;
                 it.increment(error))
            {
                if (it->is_regular_file(error))
                {
                    files.push_back(ToUtf8Path(std::filesystem::relative(it->path(), project_root, error)));
                }
            }
            if (error)
            {
                this->AddWarning(std::format("{} を最後まで走査できなかった: {}", assets_folder, error.message()));
            }
        }
        std::ranges::sort(files);
        const auto duplicates = std::ranges::unique(files);
        files.erase(duplicates.begin(), duplicates.end());

        for (const std::string& file : files)
        {
            if (file.ends_with(META_EXTENSION))
            {
                continue;
            }
            if (!HasMeta(file))
            {
                continue;
            }

            const std::string meta_path = file + std::string(META_EXTENSION);
            if (!std::ranges::binary_search(files, meta_path))
            {
                this->AddWarning(std::format(
                    "{} に .meta が無い（ランタイムは .meta を作らない。GUID で指す参照は見つからない扱い）", file));
                continue;
            }
            const auto text =
                ReadText(project_root / std::filesystem::path(std::u8string(meta_path.begin(), meta_path.end())));
            if (!text)
            {
                this->AddWarning(std::format("{} を読めない", meta_path));
                continue;
            }
            const auto meta = ReadMetaFile(*text);
            if (!meta)
            {
                this->AddWarning(std::format("{} を読めない: {}", meta_path, meta.error().message));
                continue;
            }
            if (const auto existing = this->path_by_guid.find(meta->guid); existing != this->path_by_guid.end())
            {
                this->AddWarning(std::format("{} の GUID が {} と重なっている（{} は表に載せない）", meta_path,
                                             existing->second, file));
                continue;
            }
            this->path_by_guid.emplace(meta->guid, file);
            this->guid_by_path.emplace(file, meta->guid);
        }
    }

    bool AssetRegistry::Rescan()
    {
        if (!this->is_scanned)
        {
            return false;
        }
        const auto before = this->path_by_guid;
        // Scan が member を書き換えるので、引数は先に写す。
        const std::filesystem::path root = this->scanned_root;
        const std::vector<std::string> folders = this->scanned_assets_folders;
        this->Scan(root, std::span<const std::string>(folders));
        return before != this->path_by_guid;
    }

    std::optional<std::string_view> AssetRegistry::FindPath(const AssetGuid& guid) const
    {
        const auto found = this->path_by_guid.find(guid);
        if (found == this->path_by_guid.end())
        {
            return std::nullopt;
        }
        return std::string_view(found->second);
    }

    std::optional<std::string_view> AssetRegistry::FindPath(std::string_view guid_text) const
    {
        const auto guid = AssetGuid::Parse(guid_text);
        if (!guid)
        {
            return std::nullopt;
        }
        return this->FindPath(*guid);
    }

    std::optional<AssetGuid> AssetRegistry::FindGuid(std::string_view path) const
    {
        const auto found = this->guid_by_path.find(path);
        if (found == this->guid_by_path.end())
        {
            return std::nullopt;
        }
        return found->second;
    }
}
