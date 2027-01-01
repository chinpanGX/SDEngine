#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <unordered_map>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Asset/AudioMixerFile.h"
#include "Scene/Audio/AudioMixerProvider.h"

namespace SDEngine
{
    // Audio Mixer（.mixer）を GUID から引く。メインスレッドだけで使う。
    // 初めて引いたときに、その場でファイルを読む（小さな YAML なので、ワーカーに回さない）。
    // 読めなかったことも覚え、エラーのログは読むたびに 1 回だけ書く。
    class AudioMixerLibrary final : public Scene::IAudioMixerProvider
    {
      public:
        // registry は、このオブジェクトより長く生きる。
        AudioMixerLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);
        // Scene の入口に自分が置かれていたら、外す。
        ~AudioMixerLibrary() override;

        AudioMixerLibrary(const AudioMixerLibrary&) = delete;
        AudioMixerLibrary& operator=(const AudioMixerLibrary&) = delete;

        // GUID が表に無ければ、ログを出さずに nullptr。覚えた中身も捨てる（消したアセットを鳴らし続けないため）。
        // 表に戻ったら、ファイルを読み直す。
        [[nodiscard]] std::shared_ptr<const Asset::AudioMixerDesc> FindAudioMixer(const AssetRef& reference) override;

        // changed は TextureReloader::GetChangedAudioMixers()。引いたことのある GUID だけ、次に引くときに読み直す。
        // 読み直せなければ、エラーを 1 回出して、前の中身を返し続ける。
        void Update(std::span<const Asset::AssetGuid> changed);

      private:
        struct Entry
        {
            // 初めから読めなかったものは nullptr。
            std::shared_ptr<const Asset::AudioMixerDesc> desc;
            bool needs_load = true;
        };

        void Load(const Asset::AssetGuid& guid, std::string_view path, Entry& entry) const;

        const Asset::AssetRegistry* registry = nullptr;
        std::filesystem::path project_root;
        std::unordered_map<Asset::AssetGuid, Entry, Asset::AssetGuidHash> entries;
    };
}
