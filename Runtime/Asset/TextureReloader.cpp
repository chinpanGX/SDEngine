#include "pch.h"
#include "Asset/TextureReloader.h"

#include <format>
#include <fstream>
#include <iterator>

#include "Asset/AssetRegistry.h"
#include "Asset/TextureImporter.h"
#include "Core/FileWatcher.h"
#include "Core/Log.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Asset";
        constexpr std::string_view META_EXTENSION = ".meta";
        // 書きかけのファイルを読み直す回数の上限（毎フレーム 1 回。60 fps で約 2 秒）。
        constexpr uint32_t MAX_RETRY_COUNT = 120;

        bool EndsWithIgnoreCase(std::string_view text, std::string_view suffix)
        {
            return text.size() >= suffix.size() &&
                   std::ranges::equal(text.substr(text.size() - suffix.size()), suffix, [](char left, char right) {
                       return std::tolower(static_cast<unsigned char>(left)) == right;
                   });
        }

        bool IsTexturePath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".png") || EndsWithIgnoreCase(path, ".dds");
        }

        bool IsFontPath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".ttf") || EndsWithIgnoreCase(path, ".otf");
        }

        bool IsAnimatorControllerPath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".controller");
        }

        bool IsAvatarMaskPath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".mask");
        }

        bool IsAudioMixerPath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".mixer");
        }

        bool IsAudioClipPath(std::string_view path)
        {
            return EndsWithIgnoreCase(path, ".wav") || EndsWithIgnoreCase(path, ".ogg") ||
                   EndsWithIgnoreCase(path, ".mp3") || EndsWithIgnoreCase(path, ".flac");
        }

        // FNV-1a 64。内容が同じかを見るだけなので、暗号の強さは要らない。
        uint64_t Fingerprint(std::span<const char> bytes)
        {
            uint64_t hash = 0xcbf29ce484222325ull;
            for (const char byte : bytes)
            {
                hash ^= static_cast<uint8_t>(byte);
                hash *= 0x100000001b3ull;
            }
            return hash;
        }

        std::string ToRelativePath(const std::filesystem::path& root, std::string_view absolute_path)
        {
            std::error_code error;
            const std::filesystem::path relative = std::filesystem::relative(
                std::filesystem::path(std::u8string(absolute_path.begin(), absolute_path.end())), root, error);
            if (error)
            {
                return {};
            }
            const std::u8string utf8 = relative.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    Result<std::unique_ptr<TextureReloader>> TextureReloader::Create(const std::filesystem::path& project_root,
                                                                     AssetRegistry& registry,
                                                                     std::string_view assets_folder)
    {
        auto watcher = FileWatcher::Create(project_root / std::u8string(assets_folder.begin(), assets_folder.end()));
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        std::unique_ptr<TextureReloader> reloader(new TextureReloader());
        reloader->watcher = std::move(*watcher);
        reloader->registry = &registry;
        reloader->project_root = std::filesystem::absolute(project_root);
        return reloader;
    }

    TextureReloader::~TextureReloader() = default;

    std::span<ReloadedTexture> TextureReloader::Update()
    {
        this->reloaded.clear();
        // 早く戻る前に空にする。変更の無いフレームに、前のフレームの一覧を残さないため。
        this->changed_fonts.clear();
        this->changed_animator_controllers.clear();
        this->changed_avatar_masks.clear();
        this->changed_audio_clips.clear();
        this->changed_audio_mixers.clear();
        const std::span<const std::string> changed = this->watcher->TakeChangedPaths();
        const std::span<const std::string> removed = this->watcher->TakeRemovedPaths();
        if (changed.empty() && removed.empty() && this->retries.empty())
        {
            return this->reloaded;
        }

        // .meta の追加、削除、移動は、先に表へ反映する（テクスチャが GUID を引けるように）。
        bool meta_changed = false;
        for (const std::string& path : changed)
        {
            meta_changed = meta_changed || EndsWithIgnoreCase(path, META_EXTENSION);
        }
        for (const std::string& path : removed)
        {
            meta_changed = meta_changed || EndsWithIgnoreCase(path, META_EXTENSION);
        }
        // 消えたテクスチャの指紋は、表から外れる前に引いて捨てる。
        for (const std::string& path : removed)
        {
            if (IsTexturePath(path))
            {
                if (const auto guid = this->registry->FindGuid(ToRelativePath(this->project_root, path)))
                {
                    this->fingerprint_by_guid.erase(*guid);
                }
            }
        }
        if (meta_changed && this->registry->Rescan())
        {
            LogInfo(LOG_CATEGORY, std::format("GUID の表を更新した: {} 件", this->registry->GetCount()));
        }

        // 今のフレームの変更。.meta が変わったときは、そのテクスチャも対象にする（.meta が後から届いても、GUID が引けた
        // 時点で読み直すため）。読めなかったものは、次のフレームからの再試行に回す。
        std::vector<std::string> candidates;
        for (const std::string& path : changed)
        {
            std::string target = path;
            if (EndsWithIgnoreCase(target, META_EXTENSION))
            {
                target.resize(target.size() - META_EXTENSION.size());
            }
            if (const bool is_font = IsFontPath(target), is_mixer = IsAudioMixerPath(target),
                is_mask = IsAvatarMaskPath(target);
                is_font || is_mixer || is_mask || IsAnimatorControllerPath(target))
            {
                // ここではファイルを開かない。GUID だけを知らせる。GUID は、上の Rescan のあとに引く（.meta
                // が後から届いたときのため）。
                std::vector<AssetGuid>& list = is_font    ? this->changed_fonts
                                               : is_mixer ? this->changed_audio_mixers
                                               : is_mask  ? this->changed_avatar_masks
                                                          : this->changed_animator_controllers;
                const auto guid = this->registry->FindGuid(ToRelativePath(this->project_root, target));
                if (guid && std::ranges::find(list, *guid) == list.end())
                {
                    list.push_back(*guid);
                }
            }
            else if (IsAudioClipPath(target))
            {
                // 音も開かない。フォントと同じく、GUID だけを知らせる。
                const auto guid = this->registry->FindGuid(ToRelativePath(this->project_root, target));
                if (guid && std::ranges::find(this->changed_audio_clips, *guid) == this->changed_audio_clips.end())
                {
                    this->changed_audio_clips.push_back(*guid);
                }
            }
            else if (IsTexturePath(target) && std::ranges::find(candidates, target) == candidates.end())
            {
                candidates.push_back(std::move(target));
            }
        }
        for (const std::string& path : candidates)
        {
            const std::string relative = ToRelativePath(this->project_root, path);
            if (relative.empty())
            {
                continue;
            }
            const auto queued = std::ranges::find(this->retries, relative, &Retry::path);
            if (this->TryReload(relative))
            {
                if (queued != this->retries.end())
                {
                    this->retries.erase(queued);
                }
            }
            else if (queued == this->retries.end())
            {
                this->retries.push_back({relative, 0});
            }
            else
            {
                queued->attempts = 0;
            }
        }

        // attempts が 0 のものは、今のフレームで読めなかったばかりなので、次のフレームから数える。
        for (size_t index = 0; index < this->retries.size();)
        {
            Retry& retry = this->retries[index];
            if (retry.attempts == 0)
            {
                retry.attempts = 1;
                ++index;
                continue;
            }
            const bool done = this->TryReload(retry.path);
            if (!done && ++retry.attempts <= MAX_RETRY_COUNT)
            {
                ++index;
                continue;
            }
            if (!done)
            {
                LogWarning(LOG_CATEGORY, std::format("{} を読み直せなかった（あきらめる）", retry.path));
            }
            this->retries.erase(this->retries.begin() + static_cast<std::ptrdiff_t>(index));
        }
        return this->reloaded;
    }

    bool TextureReloader::TryReload(const std::string& relative_path)
    {
        const auto guid = this->registry->FindGuid(relative_path);
        if (!guid)
        {
            // .meta が無いアセットは、GUID で指せないので読み直さない。
            return true;
        }
        const std::filesystem::path full =
            this->project_root / std::filesystem::path(std::u8string(relative_path.begin(), relative_path.end()));
        std::ifstream stream(full, std::ios::binary);
        if (!stream)
        {
            return false;
        }
        const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        if (bytes.empty())
        {
            return false;
        }
        const uint64_t fingerprint = Fingerprint(bytes);
        if (const auto previous = this->fingerprint_by_guid.find(*guid);
            previous != this->fingerprint_by_guid.end() && previous->second == fingerprint)
        {
            ++this->skipped_count;
            return true;
        }
        auto image = ImportTexture(full.generic_string(), ColorSpace::Srgb);
        if (!image)
        {
            return false;
        }
        this->fingerprint_by_guid[*guid] = fingerprint;
        this->reloaded.push_back({*guid, relative_path, std::move(*image)});
        return true;
    }
}
