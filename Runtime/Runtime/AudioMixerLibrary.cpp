#include "Runtime/AudioMixerLibrary.h"

#include <format>

#include "Core/Log.h"

namespace SDEngine
{
    namespace
    {
        constexpr std::string_view LOG_CATEGORY = "Audio";
    }

    AudioMixerLibrary::AudioMixerLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root)
        : registry(&registry), project_root(std::move(project_root))
    {
    }

    AudioMixerLibrary::~AudioMixerLibrary()
    {
        // 壊したあとのポインタを、入口に残さない。
        if (Scene::GetAudioMixerProvider() == this)
        {
            Scene::SetAudioMixerProvider(nullptr);
        }
    }

    std::shared_ptr<const Asset::AudioMixerDesc> AudioMixerLibrary::FindAudioMixer(const AssetRef& reference)
    {
        const Asset::AssetGuid guid(reference.guid);
        // 覚えた中身より先に、表を見る。表から外れたアセットを、返し続けないため。
        const auto path = this->registry->FindPath(guid);
        if (!path)
        {
            this->entries.erase(guid);
            return nullptr;
        }
        auto found = this->entries.find(guid);
        if (found == this->entries.end())
        {
            found = this->entries.emplace(guid, Entry{}).first;
        }
        Entry& entry = found->second;
        if (entry.needs_load)
        {
            entry.needs_load = false;
            this->Load(guid, *path, entry);
        }
        return entry.desc;
    }

    void AudioMixerLibrary::Load(const Asset::AssetGuid& guid, std::string_view path, Entry& entry) const
    {
        const std::filesystem::path file =
            this->project_root / std::filesystem::path(std::u8string(path.begin(), path.end()));
        auto loaded = Asset::LoadAudioMixerFile(file);
        if (!loaded)
        {
            LogError(LOG_CATEGORY, std::format("Audio Mixer を読めない: {}（{} 行目）: {}（GUID {}）{}", path,
                                               loaded.error().line, loaded.error().message, guid.ToString(),
                                               entry.desc != nullptr ? "。前の中身を使い続ける。" : ""));
            return;
        }
        for (const std::string& warning : loaded->warnings)
        {
            LogWarning(LOG_CATEGORY, std::format("{}: {}", path, warning));
        }
        entry.desc = std::make_shared<const Asset::AudioMixerDesc>(std::move(loaded->desc));
    }

    void AudioMixerLibrary::Update(std::span<const Asset::AssetGuid> changed)
    {
        for (const Asset::AssetGuid& guid : changed)
        {
            if (const auto found = this->entries.find(guid); found != this->entries.end())
            {
                found->second.needs_load = true;
            }
        }
    }
}
