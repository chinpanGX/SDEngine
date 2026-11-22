#pragma once

#include <concepts>

#include <entt/entt.hpp>

#include "Core/Assert.h"
#include "Core/Guid.h"
#include "Scene/Component.h"

namespace SDEngine::Scene
{
    class Scene;

    // entity と、それが属する Scene を組にした値。Scene より長く持たない。
    // EnTT の型はこのクラスの内側だけで使い、引数と戻り値に出さない（D-ENG-06。自作 ECS に差し替えられるように）。
    class Entity
    {
      public:
        // 削除されたエンティティの古い値では false。同じ GUID で作り直したあとも、古い値は false のまま。
        [[nodiscard]] bool IsValid() const;

        [[nodiscard]] Guid GetGuid() const;

        // EntityGuid は GUID の表と対なので、Add、Remove、Get では触れない（GUID は GetGuid で読む）。
        // すでに同じ型を持っているときは、バグとして止める。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        void Add(T value) const
        {
            Check(this->IsValid(), "無効な Entity にコンポーネントを追加した");
            Check(!this->Has<T>(), "Entity がすでに持っている型のコンポーネントを追加した");
            this->GetRegistry().emplace<T>(this->handle, std::move(value));
        }

        // 持っていない型を消すのは何もしない。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        void Remove() const
        {
            Check(this->IsValid(), "無効な Entity からコンポーネントを削除した");
            this->GetRegistry().remove<T>(this->handle);
        }

        template <typename T>
            requires Component<T>
        [[nodiscard]] bool Has() const
        {
            Check(this->IsValid(), "無効な Entity のコンポーネントを調べた");
            return this->GetRegistry().all_of<T>(this->handle);
        }

        // 返す参照は、そのコンポーネントを削除するか、同じ型のコンポーネントを追加・削除するまで使える。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        [[nodiscard]] T& Get() const
        {
            Check(this->IsValid(), "無効な Entity のコンポーネントを読んだ");
            Check(this->Has<T>(), "Entity が持っていない型のコンポーネントを読んだ");
            return this->GetRegistry().get<T>(this->handle);
        }

      private:
        friend class Scene;

        Entity(Scene& owner, entt::entity value) noexcept : scene(&owner), handle(value)
        {
        }

        // Scene の定義をこのヘッダに読ませないために、registry には関数越しに触る。
        [[nodiscard]] entt::registry& GetRegistry() const;

        // 値として代入できるように、参照ではなくポインタで持つ。
        Scene* scene;
        entt::entity handle;
    };
}
