#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "Asset/AssetRegistry.h"
#include "Core/StringHash.h"
#include "RenderPipeline/Volume/VolumeProfileLoader.h"
#include "Runtime/AnimationLibrary.h"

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

      private:
        // path は、プロジェクトの根からの / 区切り。読めないものは null。
        [[nodiscard]] const RenderPipeline::VolumeProfile* FindProfile(std::string_view path);

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        AnimationLibrary animations;
        // 毎フレーム引かれるので、読めなかったものも空で覚えて、読み直さない。
        std::unordered_map<std::string, std::optional<RenderPipeline::VolumeProfile>, StringHash, std::equal_to<>>
            profiles;
    };
} // namespace SDEngine::App
