#pragma once

#include <deque>
#include <filesystem>
#include <optional>
#include <unordered_map>

#include "Asset/AssetRegistry.h"
#include "Scene/Animation/AnimationProvider.h"

namespace SDEngine
{
    // IAnimationProvider の実体（FR-ANIM-02）。GUID の表（AssetRegistry）でパスにし、.vrm のレストの姿勢と .vrma の
    // クリップを読んで覚える。読めなかった参照も覚え、警告は最初の 1 回だけ。返したポインタは、このクラスが生きている
    // 間変わらない（deque で持つ）。メインスレッドだけで呼ぶ。
    class AnimationLibrary final : public Scene::IAnimationProvider
    {
      public:
        // registry は、このクラスより長く生きていること。project_root は、registry の Scan に渡したフォルダ。
        AnimationLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);

        [[nodiscard]] const Scene::HumanoidRestPose* FindRestPose(const AssetRef& vrm) override;
        [[nodiscard]] const Asset::AnimationClip* FindClip(const AssetRef& clip) override;

      private:
        [[nodiscard]] std::string FullPath(const AssetRef& reference) const;

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        std::deque<Scene::HumanoidRestPose> rest_poses;
        std::deque<Asset::AnimationClip> clips;
        // 値が nullptr のものは、読めなかった参照。
        std::unordered_map<std::string, const Scene::HumanoidRestPose*> rest_pose_by_guid;
        std::unordered_map<std::string, const Asset::AnimationClip*> clip_by_guid;
    };
}
