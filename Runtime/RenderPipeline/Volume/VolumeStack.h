#pragma once

#include <concepts>
#include <cstdint>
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

        // 全コンポーネントの active、override、値から求めるハッシュ（D-PP-02）。ヒープを確保しない。
        [[nodiscard]] uint64_t ComputeHash() const;

        // すべてのパラメータを、派生クラスの既定の値に戻す。ヒープを確保しない。
        void Reset();

        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] const T& Get() const
        {
            return static_cast<const T&>(this->GetComponent(VolumeComponentRegistry::Get().FindRequired(typeid(T))));
        }

        // Get<T>() と同じ（URP の VolumeStack.GetComponent<T>() の名前。FR-VOL-04）。型の引きは登録の配列を
        // 順に比べるだけで、ヒープを確保しない（D-ENG-37）。
        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] const T& GetComponent() const
        {
            return this->Get<T>();
        }

        // 効果のパスを足すかどうか（FR-VOL-04）。ブレンド後の値の IsActive()。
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
