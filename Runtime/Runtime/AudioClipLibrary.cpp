#include "Runtime/AudioClipLibrary.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <optional>

#include "Audio/AudioFileFormat.h"
#include "Core/Async.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";
        // 書きかけのファイルを読み直す回数の上限。フォントとテクスチャの読み直しと同じ回数。
        constexpr uint32_t MAX_RETRY_COUNT = 120;

        // 読んだらすぐ閉じる。開いたままだと、使用中の音を上書きできない。
        [[nodiscard]] std::optional<std::vector<std::byte>> ReadFile(const std::filesystem::path& file)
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
            std::vector<std::byte> bytes(static_cast<size_t>(size));
            stream.seekg(0);
            stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            if (stream.gcount() != static_cast<std::streamsize>(bytes.size()))
            {
                return std::nullopt;
            }
            return bytes;
        }

        [[nodiscard]] std::filesystem::path ToPath(std::string_view utf8)
        {
            return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
        }

        // ファイルを読むのも、波形に直すのも、ワーカーで行う。メインスレッドは、結果を Update で受け取る。
        template <typename PendingLoad> TaskVoid RunLoad(std::shared_ptr<PendingLoad> pending)
        {
            co_await Async::SwitchToThreadPool();
            if (auto bytes = ReadFile(pending->file))
            {
                pending->result =
                    Audio::AudioClipData::Load(std::move(*bytes), Audio::AudioClipLoadDesc{.format = pending->format});
            }
            pending->is_done.store(true, std::memory_order_release);
        }
    }

    AudioClipLibrary::AudioClipLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root)
        : registry(&registry), project_root(std::move(project_root))
    {
    }

    AudioClipLibrary::~AudioClipLibrary()
    {
        // 壊したあとのポインタを、入口に残さない。
        if (Scene::GetAudioClipProvider() == this)
        {
            Scene::SetAudioClipProvider(nullptr);
        }
    }

    Scene::AudioClipLookup AudioClipLibrary::Find(const AssetRef& reference)
    {
        if (reference == AssetRef{})
        {
            return Scene::AudioClipLookup{.error = Scene::AUDIO_CLIP_NOT_FOUND};
        }
        const Asset::AssetGuid guid(reference.guid);
        if (reference.file_id != 0)
        {
            if (std::ranges::find(this->rejected_references, reference) == this->rejected_references.end())
            {
                this->rejected_references.push_back(reference);
                LogWarning(LOG_CATEGORY, std::format("音の参照が見つからない: GUID {}、fileID {}", guid.ToString(),
                                                     reference.file_id));
            }
            return Scene::AudioClipLookup{.error = Scene::AUDIO_CLIP_NOT_FOUND};
        }

        auto found = this->entries.find(guid);
        if (found == this->entries.end())
        {
            found = this->entries.emplace(guid, Entry{}).first;
            Entry& entry = found->second;
            const auto path = this->registry->FindPath(guid);
            if (!path)
            {
                LogWarning(LOG_CATEGORY, std::format("音が見つからない: GUID {}", guid.ToString()));
            }
            else if (!Audio::FindAudioFileFormat(*path))
            {
                entry.error = "音のファイルでない";
                LogWarning(LOG_CATEGORY, std::format("{}（GUID {}）は音のファイルでない", *path, guid.ToString()));
            }
            else
            {
                entry.state = Scene::AudioClipState::Loading;
                entry.pending = this->StartLoad(guid, entry);
                ++this->active_count;
            }
        }
        const Entry& entry = found->second;
        return Scene::AudioClipLookup{.state = entry.state,
                                      .clip = entry.state == Scene::AudioClipState::Ready ? entry.clip : nullptr,
                                      .error = entry.state == Scene::AudioClipState::Failed ? entry.error
                                                                                            : std::string_view{}};
    }

    void AudioClipLibrary::Update(std::span<const Asset::AssetGuid> changed)
    {
        for (const Asset::AssetGuid& guid : changed)
        {
            const auto found = this->entries.find(guid);
            if (found == this->entries.end())
            {
                // まだ引いていない音は読まない。使うときに Find が読む。
                continue;
            }
            Entry& entry = found->second;
            if (entry.state == Scene::AudioClipState::Failed)
            {
                // 失敗の記録を消す。直ったファイルや、後から届いた .meta を、次の Find で読むため。
                this->entries.erase(found);
                continue;
            }
            if (entry.pending == nullptr && !entry.needs_retry)
            {
                ++this->active_count;
            }
            // 読んでいる途中の結果は、古い中身のものなので捨てる。回数は、0 から数え直す。
            entry.pending = this->StartLoad(guid, entry);
            entry.needs_retry = false;
            entry.retry_count = 0;
        }
        if (this->active_count == 0)
        {
            return;
        }

        for (auto& [guid, entry] : this->entries)
        {
            if (entry.needs_retry)
            {
                entry.needs_retry = false;
                entry.pending = this->StartLoad(guid, entry);
            }
            else if (entry.pending != nullptr && entry.pending->is_done.load(std::memory_order_acquire))
            {
                this->ReceiveResult(entry);
            }
        }
    }

    std::shared_ptr<AudioClipLibrary::PendingLoad> AudioClipLibrary::StartLoad(const Asset::AssetGuid& guid,
                                                                               Entry& entry)
    {
        auto pending = std::make_shared<PendingLoad>();
        // 表のパスは、次の走査で無効になる。ワーカーへ移る前に写す。
        const auto path = this->registry->FindPath(guid);
        const auto format = path ? Audio::FindAudioFileFormat(*path) : std::nullopt;
        if (!format)
        {
            // 走査のあとに消えたか、名前が変わった。読めなかった結果として受け取る。
            pending->is_done.store(true, std::memory_order_release);
            return pending;
        }
        entry.path = std::string(*path);
        pending->file = this->project_root / ToPath(*path);
        pending->format = *format;
        RunLoad(pending).Forget();
        return pending;
    }

    void AudioClipLibrary::ReceiveResult(Entry& entry)
    {
        const std::shared_ptr<PendingLoad> pending = std::move(entry.pending);
        entry.pending.reset();
        if (pending->result)
        {
            entry.clip = std::move(*pending->result);
            entry.state = Scene::AudioClipState::Ready;
            --this->active_count;
            return;
        }

        const std::string_view reason = Audio::DescribeAudioClipError(pending->result.error());
        if (entry.state == Scene::AudioClipState::Loading)
        {
            // 初めて引いた音は、自分からは試し直さない。次に変わった知らせで読む。
            entry.state = Scene::AudioClipState::Failed;
            entry.error = reason;
            --this->active_count;
            LogError(LOG_CATEGORY, std::format("音を読めない: {}（{}）", entry.path, reason));
            return;
        }
        if (entry.retry_count < MAX_RETRY_COUNT)
        {
            // 書きかけのファイルかもしれない。途中の失敗では、ログを出さない。
            ++entry.retry_count;
            entry.needs_retry = true;
            return;
        }
        --this->active_count;
        LogWarning(LOG_CATEGORY,
                   std::format("音を読み直せなかった（前の音を使い続ける）: {}（{}）", entry.path, reason));
    }
}
