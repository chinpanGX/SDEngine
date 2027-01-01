#pragma once

#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>

#include "Asset/AssetRegistry.h"
#include "Scene/Animation/AnimationProvider.h"

namespace SDEngine
{
    // IAnimationProvider の実体。GUID の表（AssetRegistry）でパスにし、.vrm のレストの姿勢、.vrma のクリップ、
    // .controller、.mask を読んで覚える。読めなかった参照も覚え、警告は最初の 1 回だけ。
    // 返した生のポインタは、このクラスが生きている間変わらない（deque で持つ）。メインスレッドだけで呼ぶ。
    class AnimationLibrary final : public Scene::IAnimationProvider
    {
      public:
        // registry は、このクラスより長く生きていること。project_root は、registry の Scan に渡したフォルダ。
        AnimationLibrary(const Asset::AssetRegistry& registry, std::filesystem::path project_root);

        [[nodiscard]] const Scene::HumanoidRestPose* FindRestPose(const AssetRef& vrm) override;
        [[nodiscard]] const Asset::AnimationClip* FindClip(const AssetRef& clip) override;
        // 覚えた参照では、ヒープを確保しない（毎フレーム呼ばれるため）。
        [[nodiscard]] std::shared_ptr<const Asset::AnimatorControllerDesc> FindController(
            const AssetRef& controller) override;

        // 覚えた参照では、ヒープを確保しない（毎フレーム呼ばれるため）。
        [[nodiscard]] std::shared_ptr<const Asset::AvatarMaskData> FindMask(const AssetRef& mask) override;

        // 変わった .controller のうち、覚えているものを読み直す。中身が同じなら、前のポインタのまま。読めなければ、
        // エラーを出して前の中身を使い続ける。
        void Update(std::span<const Asset::AssetGuid> changed_controllers);
        // 変わった .mask のうち、覚えているものを読み直す。決まりは Update と同じ。
        void UpdateMasks(std::span<const Asset::AssetGuid> changed_masks);

      private:
        [[nodiscard]] std::string FullPath(const AssetRef& reference) const;
        // 読めなければ nullptr。エラーと警告は、読むたびに出す。
        [[nodiscard]] std::shared_ptr<const Asset::AnimatorControllerDesc> LoadController(const Guid& guid) const;
        // 読めなければ nullptr。エラーと警告は、読むたびに出す。
        [[nodiscard]] std::shared_ptr<const Asset::AvatarMaskData> LoadMask(const Guid& guid) const;

        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
        std::deque<Scene::HumanoidRestPose> rest_poses;
        std::deque<Asset::AnimationClip> clips;
        // 値が nullptr のものは、読めなかった参照。
        std::unordered_map<std::string, const Scene::HumanoidRestPose*> rest_pose_by_guid;
        std::unordered_map<std::string, const Asset::AnimationClip*> clip_by_guid;
        std::unordered_map<Guid, std::shared_ptr<const Asset::AnimatorControllerDesc>, GuidHash> controller_by_guid;
        std::unordered_map<Guid, std::shared_ptr<const Asset::AvatarMaskData>, GuidHash> mask_by_guid;
    };
}
