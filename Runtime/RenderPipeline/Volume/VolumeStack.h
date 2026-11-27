#pragma once

#include <concepts>
#include <memory>
#include <span>
#include <typeindex>
#include <vector>

#include "RenderPipeline/Volume/VolumeComponent.h"

namespace SDEngine::RenderPipeline
{
    // 登録された全型の、ブレンド後の値（D-VOL-03）。カメラごとに 1 つ持つ（13_Volume §3.2）。
    // 作った時点で登録されている型だけを持つ。
    class VolumeStack
    {
      public:
        VolumeStack();

        // すべてのパラメータを、派生クラスの既定の値に戻す。ヒープを確保しない。
        void Reset();

        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] const T& Get() const
        {
            return static_cast<const T&>(this->GetComponent(VolumeComponentRegistry::Get().FindRequired(typeid(T))));
        }

        // ブレンド後の T の効果が 0 でないか（FR-VOL-04）。false なら、その効果のパスを足さない。
        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] bool IsActive() const
        {
            return this->Get<T>().IsActive();
        }

        // スタックにない型はバグとして止める。ブレンド（VolumeManager）が書くために、書き込み用の参照も返す。
        [[nodiscard]] VolumeComponent& GetComponent(const VolumeComponentInfo& info);
        [[nodiscard]] const VolumeComponent& GetComponent(const VolumeComponentInfo& info) const;

        [[nodiscard]] std::span<const std::unique_ptr<VolumeComponent>> GetComponents() const;

      private:
        std::vector<std::unique_ptr<VolumeComponent>> components;
        std::vector<std::unique_ptr<VolumeComponent>> defaults;
    };
}
