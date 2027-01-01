#pragma once

#include <memory>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/AvatarMaskFile.h"
#include "Asset/Vrm/AnimationClip.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Animation/HumanoidRetarget.h"

namespace SDEngine::Scene
{
    // AnimatorSystem が、VRM のレストの姿勢と .vrma のクリップを引く入口。Scene は RenderPipeline と Asset の読み込みに
    // 依存できないため、実体は呼び出し側（Runtime.exe の ModelLibrary、テスト）が作ってここに置く。
    // 返したポインタは、提供者が生きている間、同じ参照に対して変わらない。引けない参照は nullptr。
    // 触るのは、システムを動かすスレッド（メインスレッド）だけ。
    class IAnimationProvider
    {
      public:
        virtual ~IAnimationProvider() = default;

        // .vrm のアセットの参照から、Humanoid のレストの姿勢を引く。
        [[nodiscard]] virtual const HumanoidRestPose* FindRestPose(const AssetRef& vrm) = 0;
        // .vrma のアセットの参照から、クリップを引く。
        [[nodiscard]] virtual const Asset::AnimationClip* FindClip(const AssetRef& clip) = 0;
        // .controller のアセットの参照から、Animator Controller を引く。中身が変わると、別のポインタを返す。
        // 既定の中身を持つのは、Controller を使わない提供の実装を変えずに済ませるため。
        [[nodiscard]] virtual std::shared_ptr<const Asset::AnimatorControllerDesc> FindController(
            [[maybe_unused]] const AssetRef& controller)
        {
            return nullptr;
        }
        // .mask のアセットの参照から、Avatar Mask を引く。空の参照は nullptr。中身が変わると、別のポインタを返す。
        // 毎フレーム呼ばれる。
        [[nodiscard]] virtual std::shared_ptr<const Asset::AvatarMaskData> FindMask(
            [[maybe_unused]] const AssetRef& mask)
        {
            return nullptr;
        }
    };

    // nullptr なら、Animator は何もしない。呼び出し側が所有し、外す前に nullptr を入れる。
    void SetAnimationProvider(IAnimationProvider* provider) noexcept;
    [[nodiscard]] IAnimationProvider* GetAnimationProvider() noexcept;
}
