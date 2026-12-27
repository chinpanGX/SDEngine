#include "pch.h"
#include "Asset/Font/FontLibrary.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Core/Log.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Asset";
        constexpr std::string_view BUILTIN_FONT_PATH = "Fonts/NotoSansJP-Regular.ttf";
        // 書きかけのファイルを読み直す回数の上限（毎フレーム 1 回。60 fps で約 2 秒）。テクスチャの読み直しと同じ回数。
        constexpr uint32_t MAX_RETRY_COUNT = 120;
        const HRESULT NOT_FOUND = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);

        // 読んだらすぐ閉じる。開いたままだと、使用中のフォントを上書きできない。
        std::optional<std::vector<uint8_t>> ReadFile(const std::filesystem::path& file)
        {
            std::ifstream stream(file, std::ios::binary | std::ios::ate);
            if (!stream)
            {
                return std::nullopt;
            }
            const std::streamoff size = stream.tellg();
            if (size < 0)
            {
                return std::nullopt;
            }
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            stream.seekg(0);
            stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (stream.gcount() != static_cast<std::streamsize>(bytes.size()))
            {
                return std::nullopt;
            }
            return bytes;
        }

        std::filesystem::path ToPath(std::string_view utf8)
        {
            return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
        }

        bool IsBuiltinFont(const AssetRef& reference)
        {
            return reference == AssetRef{} || reference == BuiltinAssets::GetDefaultFont();
        }
    }

    FontLibrary::FontLibrary(const AssetRegistry& registry, std::filesystem::path project_root,
                             std::filesystem::path resource_directory)
        : registry(&registry), project_root(std::move(project_root)), resource_directory(std::move(resource_directory))
    {
    }

    FontLibrary::~FontLibrary() = default;

    Result<std::shared_ptr<const FontFace>> FontLibrary::Find(const AssetRef& reference)
    {
        if (IsBuiltinFont(reference))
        {
            return this->FindBuiltin();
        }
        const AssetGuid guid(reference.guid);
        if (reference.file_id != 0)
        {
            if (std::ranges::find(this->rejected_references, reference) == this->rejected_references.end())
            {
                this->rejected_references.push_back(reference);
                LogWarning(LOG_CATEGORY, std::format("フォントの参照が見つからない: GUID {}、fileID {}",
                                                     guid.ToString(), reference.file_id));
            }
            return std::unexpected(NOT_FOUND);
        }
        auto found = this->entries.find(guid);
        if (found == this->entries.end())
        {
            found = this->entries.emplace(guid, this->Load(guid)).first;
        }
        if (!found->second.face)
        {
            return std::unexpected(found->second.error);
        }
        return found->second.face;
    }

    std::shared_ptr<const FontFace> FontLibrary::Resolve(const AssetRef& reference)
    {
        if (auto face = this->Find(reference))
        {
            return std::move(*face);
        }
        if (auto builtin_face = this->FindBuiltin())
        {
            return std::move(*builtin_face);
        }
        return nullptr;
    }

    void FontLibrary::Update(std::span<const AssetGuid> changed)
    {
        for (const AssetGuid& guid : changed)
        {
            const auto found = this->entries.find(guid);
            if (found == this->entries.end())
            {
                // まだ引いていないフォントは読まない。使うときに Find が読む。
                continue;
            }
            Entry& entry = found->second;
            if (!entry.face)
            {
                // 失敗の記録を消す。直ったファイルや、後から届いた .meta を、次の Find で読むため。
                this->entries.erase(found);
                continue;
            }
            if (entry.retrying)
            {
                --this->retry_count;
            }
            entry.retrying = !this->TryReload(guid, entry);
            entry.attempts = 0;
            if (entry.retrying)
            {
                ++this->retry_count;
            }
        }
        if (this->retry_count == 0)
        {
            return;
        }
        for (auto& [guid, entry] : this->entries)
        {
            if (!entry.retrying)
            {
                continue;
            }
            // attempts が 0 のものは、今のフレームで読めなかったばかりなので、次のフレームから数える。
            if (entry.attempts == 0)
            {
                entry.attempts = 1;
                continue;
            }
            const bool done = this->TryReload(guid, entry);
            if (!done && ++entry.attempts <= MAX_RETRY_COUNT)
            {
                continue;
            }
            if (!done)
            {
                LogWarning(LOG_CATEGORY, std::format("フォントを読み直せなかった（前のフォントを使い続ける）: GUID {}",
                                                     guid.ToString()));
            }
            entry.retrying = false;
            --this->retry_count;
        }
    }

    Result<std::shared_ptr<const FontFace>> FontLibrary::FindBuiltin()
    {
        if (!this->is_builtin_loaded)
        {
            this->is_builtin_loaded = true;
            const std::filesystem::path file = this->resource_directory / ToPath(BUILTIN_FONT_PATH);
            auto bytes = ReadFile(file);
            auto face = bytes ? FontFace::Create(std::move(*bytes))
                              : Result<std::shared_ptr<const FontFace>>(
                                    std::unexpected(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)));
            if (face)
            {
                this->builtin.face = std::move(*face);
            }
            else
            {
                this->builtin.error = face.error();
                LogError(LOG_CATEGORY, std::format("内蔵のフォントを読めない: {}（HRESULT 0x{:08X}）",
                                                   file.generic_string(), static_cast<uint32_t>(face.error())));
            }
        }
        if (!this->builtin.face)
        {
            return std::unexpected(this->builtin.error);
        }
        return this->builtin.face;
    }

    FontLibrary::Entry FontLibrary::Load(const AssetGuid& guid) const
    {
        Entry entry;
        const auto path = this->registry->FindPath(guid);
        if (!path)
        {
            entry.error = NOT_FOUND;
            LogWarning(LOG_CATEGORY, std::format("フォントが見つからない: GUID {}", guid.ToString()));
            return entry;
        }
        auto bytes = ReadFile(this->project_root / ToPath(*path));
        if (!bytes)
        {
            entry.error = HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
            LogWarning(LOG_CATEGORY,
                       std::format("フォントのファイルを開けない: {}（GUID {}）", *path, guid.ToString()));
            return entry;
        }
        auto face = FontFace::Create(std::move(*bytes));
        if (!face)
        {
            entry.error = face.error();
            LogWarning(LOG_CATEGORY, std::format("フォントを読めない: {}（HRESULT 0x{:08X}）", *path,
                                                 static_cast<uint32_t>(face.error())));
            return entry;
        }
        entry.face = std::move(*face);
        return entry;
    }

    bool FontLibrary::TryReload(const AssetGuid& guid, Entry& entry) const
    {
        const auto path = this->registry->FindPath(guid);
        if (!path)
        {
            return false;
        }
        auto bytes = ReadFile(this->project_root / ToPath(*path));
        if (!bytes)
        {
            return false;
        }
        if (std::ranges::equal(*bytes, entry.face->GetBytes()))
        {
            return true;
        }
        auto face = FontFace::Create(std::move(*bytes));
        if (!face)
        {
            return false;
        }
        entry.face = std::move(*face);
        return true;
    }
}
