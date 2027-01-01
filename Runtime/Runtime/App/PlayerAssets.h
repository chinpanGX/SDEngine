#pragma once

#include <filesystem>

#include "Asset/AssetRegistry.h"
#include "Runtime/AnimationLibrary.h"
#include "Runtime/VolumeProfileFiles.h"

namespace SDEngine::App
{
    // プレイヤーにはエディタが無いので、Volume Profile とアニメーションを Assets/ のファイルから引けるようにする。
    // 作ると、描画データの取り出しの volume_profiles と、Animator の提供者を自分に向ける。壊すと、どちらも外す。
    // volume_profiles を入れるほかの処理（SceneRender::Create）より後に作ること。先に作ると上書きされる。
    // registry は、このオブジェクトより長く生きていること。触るのはメインスレッドだけ。
    class PlayerAssets
    {
      public:
        PlayerAssets(const Asset::AssetRegistry& registry, std::filesystem::path project_root);
        ~PlayerAssets();
        PlayerAssets(const PlayerAssets&) = delete;
        PlayerAssets& operator=(const PlayerAssets&) = delete;

        // 裏で読んだ Volume Profile の渡し先。
        [[nodiscard]] VolumeProfileFiles& GetVolumeProfiles() noexcept
        {
            return this->profile_files;
        }

      private:
        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        AnimationLibrary animations;
        VolumeProfileFiles profile_files;
    };
} // namespace SDEngine::App
