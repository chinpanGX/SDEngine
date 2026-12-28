#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Asset/AssetRegistry.h"
#include "Audio/AudioClipData.h"
#include "Core/Result.h"
#include "Scene/Audio/AudioClipProvider.h"

namespace SDEngine
{
    // 音のアセット（.wav、.ogg、.mp3、.flac）を GUID から引く。メインスレッドだけで使う。
    // ファイルを読むのと波形に直すのは、ワーカー。TaskScheduler が要る。
    // 同じ GUID には、同じ clip を返す。声が何個でも、波形は 1 つ。
    // 失敗も覚え、ログは 1 回だけ書く。
    class AudioClipLibrary final : public Scene::IAudioClipProvider
    {
      public:
        // registry は、このオブジェクトより長く生きる。
        AudioClipLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);
        // 読みかけの結果は捨てる。Scene の入口に自分が置かれていたら、外す。
        ~AudioClipLibrary() override;

        AudioClipLibrary(const AudioClipLibrary&) = delete;
        AudioClipLibrary& operator=(const AudioClipLibrary&) = delete;

        // 空の参照は、ログを出さずに Failed。
        [[nodiscard]] Scene::AudioClipLookup Find(const AssetRef& reference) override;

        // 毎フレーム 1 回呼ぶ。changed は TextureReloader::GetChangedAudioClips()。空でも呼ぶ。
        // 読み終えた結果を受け取るのは、ここだけ。呼ばないと、Loading のまま変わらない。
        // 引いたことのある GUID だけを読み直す。読み直しが済むまで、前の音を返す。
        // 書きかけや壊れた中身のあいだは、上限まで読み直す。だめなら、警告を 1 回出して前の音を使い続ける。
        // 失敗を覚えていた GUID は、記録を消し、次の Find で読む。
        // 鳴っている声は、前の音を最後まで使う。
        void Update(std::span<const Asset::AssetGuid> changed);

      private:
        // ワーカーが読んだ結果。is_done を立てたあと、ワーカーは触らない。
        struct PendingLoad
        {
            std::filesystem::path file;
            Audio::AudioFileFormat format = Audio::AudioFileFormat::Wav;
            Result<std::shared_ptr<const Audio::AudioClipData>, Audio::AudioClipError> result =
                std::unexpected(Audio::AudioClipError::Unreadable);
            std::atomic<bool> is_done = false;
        };

        struct Entry
        {
            Scene::AudioClipState state = Scene::AudioClipState::Failed;
            std::shared_ptr<const Audio::AudioClipData> clip;
            // Failed の理由。文字列リテラルだけを指す。
            std::string_view error = Scene::AUDIO_CLIP_NOT_FOUND;
            // ログに書く、プロジェクトからの相対のパス。
            std::string path;
            // 読んでいる途中の結果。入れ替えると、前の結果は捨てられる。
            std::shared_ptr<PendingLoad> pending;
            // 読み直しに失敗した。次の Update で、もう一度読む。
            bool needs_retry = false;
            uint32_t retry_count = 0;
        };

        [[nodiscard]] std::shared_ptr<PendingLoad> StartLoad(const Asset::AssetGuid& guid, Entry& entry);
        void ReceiveResult(Entry& entry);

        const Asset::AssetRegistry* registry = nullptr;
        std::filesystem::path project_root;
        std::unordered_map<Asset::AssetGuid, Entry, Asset::AssetGuidHash> entries;
        // fileID が 0 でない参照。ログを 1 回にするために覚える。
        std::vector<AssetRef> rejected_references;
        // 読んでいる途中か、読み直しを待っている GUID の数。0 なら、Update は何もしない。
        uint32_t active_count = 0;
    };
}
