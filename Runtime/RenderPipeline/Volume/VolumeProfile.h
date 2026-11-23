#pragma once

#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <typeindex>
#include <vector>

#include "Core/Assert.h"
#include "RenderPipeline/Volume/VolumeComponent.h"

namespace SDEngine::RenderPipeline
{
    // コンポーネントの集まり。型ごとに 1 つ（Unity の VolumeProfile。D-VOL-01）。
    // 追加の順を保つ（ファイルの components の並び。FR-VOL-02）。
    class VolumeProfile
    {
      public:
        VolumeProfile() = default;
        VolumeProfile(const VolumeProfile&) = delete;
        VolumeProfile& operator=(const VolumeProfile&) = delete;
        VolumeProfile(VolumeProfile&&) = default;
        VolumeProfile& operator=(VolumeProfile&&) = default;
        ~VolumeProfile() = default;

        // 同じ型をすでに持っているときは、バグとして止める。返す参照は、そのコンポーネントを消すまで使える。
        VolumeComponent& Add(const VolumeComponentInfo& info);

        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        T& Add()
        {
            return static_cast<T&>(this->Add(VolumeComponentRegistry::Get().FindRequired(typeid(T))));
        }

        // 持っていない型を消すのは何もしない。
        void Remove(const VolumeComponentInfo& info);

        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        void Remove()
        {
            this->Remove(VolumeComponentRegistry::Get().FindRequired(typeid(T)));
        }

        [[nodiscard]] std::optional<std::reference_wrapper<VolumeComponent>> Find(const VolumeComponentInfo& info);
        [[nodiscard]] std::optional<std::reference_wrapper<const VolumeComponent>> Find(
            const VolumeComponentInfo& info) const;

        [[nodiscard]] bool Has(const VolumeComponentInfo& info) const;

        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] bool Has() const
        {
            return this->Has(VolumeComponentRegistry::Get().FindRequired(typeid(T)));
        }

        // 持っていない型を読むのはバグとして止める。
        template <typename T>
            requires std::derived_from<T, VolumeComponent>
        [[nodiscard]] T& Get()
        {
            const auto found = this->Find(VolumeComponentRegistry::Get().FindRequired(typeid(T)));
            Check(found.has_value(), "VolumeProfile が持っていない型を読んだ");
            return static_cast<T&>(found->get());
        }

        [[nodiscard]] std::span<const std::unique_ptr<VolumeComponent>> GetComponents() const;

      private:
        std::vector<std::unique_ptr<VolumeComponent>> components;
    };
}
