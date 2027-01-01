#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Asset/TextureImage.h"
#include "Core/Result.h"

namespace SDEngine
{
    class FileWatcher;
}

namespace SDEngine::Asset
{
    class AssetRegistry;

    // 読み直したテクスチャ。GPU への転送は RenderPipeline が行う。
    struct ReloadedTexture
    {
        AssetGuid guid;
        // プロジェクトの根からの「/」区切りの相対パス。
        std::string path;
        TextureImage image;
    };

    // Assets/ のテクスチャ（.png、.dds）の変更を FileWatcher で受け、CPU の画素を読み直して返す。
    // 内容の指紋が前回と同じなら飛ばす（タイムスタンプだけの変更で GPU のリソースを作り直さないため）。
    // .meta の追加、削除、移動も同じ監視で受け、AssetRegistry に反映する。
    // メインスレッドだけで使う。registry は、このオブジェクトより長く生きている必要がある。
    class TextureReloader
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<TextureReloader>> Create(const std::filesystem::path& project_root,
                                                                             AssetRegistry& registry,
                                                                             std::string_view assets_folder = "Assets");

        ~TextureReloader();
        TextureReloader(const TextureReloader&) = delete;
        TextureReloader& operator=(const TextureReloader&) = delete;

        // 毎フレーム呼ぶ。前に呼んだあとに変わったテクスチャを読み直して返す。返した span は、次に呼ぶまで有効。
        // 変更が無いフレームでは、ヒープを確保しない。
        // 書きかけで読めなかったファイルは、読めるまで（上限あり）あとのフレームで読み直す。
        [[nodiscard]] std::span<ReloadedTexture> Update();

        // 直近の Update で変わったフォント（.ttf、.otf）の GUID。次の Update まで有効。
        // フォントのファイルか、その .meta の、追加、書き込み、名前の変更で入る。削除では入らない。
        // フォントのファイルは開かない。読み直しは FontLibrary::Update が行う（フォルダの監視を 2
        // つにしないため、ここで受ける）。
        [[nodiscard]] std::span<const AssetGuid> GetChangedFonts() const noexcept
        {
            return this->changed_fonts;
        }

        // 直近の Update で変わった Animator Controller（.controller）の GUID。入る条件と有効な期間は GetChangedFonts
        // と同じ。 ファイルは開かない。読み直しは AnimationLibrary::Update が行う。
        [[nodiscard]] std::span<const AssetGuid> GetChangedAnimatorControllers() const noexcept
        {
            return this->changed_animator_controllers;
        }

        // 直近の Update で変わった Avatar Mask（.mask）の GUID。入る条件と有効な期間は GetChangedFonts と同じ。
        // ファイルは開かない。読み直しは AnimationLibrary::UpdateMasks が行う。
        [[nodiscard]] std::span<const AssetGuid> GetChangedAvatarMasks() const noexcept
        {
            return this->changed_avatar_masks;
        }

        // 直近の Update で変わった Audio Mixer（.mixer）の GUID。入る条件と有効な期間は GetChangedFonts と同じ。
        // ファイルは開かない。読み直しは AudioMixerLibrary が行う。
        [[nodiscard]] std::span<const AssetGuid> GetChangedAudioMixers() const noexcept
        {
            return this->changed_audio_mixers;
        }

        // 直近の Update で変わった音（.wav、.ogg、.mp3、.flac）の GUID。次の Update まで有効。
        // 入る条件は、フォントと同じ。音のファイルは開かない。読み直しは、受け取った側が行う。
        [[nodiscard]] std::span<const AssetGuid> GetChangedAudioClips() const noexcept
        {
            return this->changed_audio_clips;
        }

        // 指紋が前回と同じで飛ばした回数（テスト用）。
        [[nodiscard]] uint32_t GetSkippedCount() const noexcept
        {
            return this->skipped_count;
        }

      private:
        TextureReloader() = default;

        struct Retry
        {
            std::string path;
            uint32_t attempts = 0;
        };

        // 読めた（または、読む対象ではない）なら true。読めなかったときは false（呼び出し側が再試行に入れる）。
        bool TryReload(const std::string& relative_path);

        std::unique_ptr<FileWatcher> watcher;
        AssetRegistry* registry = nullptr;
        std::filesystem::path project_root;
        std::unordered_map<AssetGuid, uint64_t, AssetGuidHash> fingerprint_by_guid;
        std::vector<ReloadedTexture> reloaded;
        std::vector<Retry> retries;
        std::vector<AssetGuid> changed_fonts;
        std::vector<AssetGuid> changed_animator_controllers;
        std::vector<AssetGuid> changed_avatar_masks;
        std::vector<AssetGuid> changed_audio_clips;
        std::vector<AssetGuid> changed_audio_mixers;
        uint32_t skipped_count = 0;
    };
}
