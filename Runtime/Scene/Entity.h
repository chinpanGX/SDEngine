#pragma once

#include <concepts>
#include <cstdint>
#include <utility>

#include <entt/entt.hpp>

#include "Core/Assert.h"
#include "Core/Guid.h"
#include "Scene/Component.h"

namespace SDEngine::Scene
{
    class Scene;

    // entity と、それが属する Scene を組にした値。Scene より長く持たない。
    // EnTT の型はこのクラスの内側だけで使い、引数と戻り値に出さない（自作 ECS に差し替えられるように）。
    class Entity
    {
      public:
        // 削除されたエンティティの古い値では false。同じ GUID で作り直したあとも、古い値は false のまま。
        [[nodiscard]] bool IsValid() const;

        // 世代の番号も比べる。削除されたエンティティの古い値でも比べられる。
        bool operator==(const Entity&) const = default;

        [[nodiscard]] Guid GetGuid() const;

        // ID バッファに書く番号。1 から始まり、0
        // は無しの印。生きているあいだ変わらず、削除したエンティティの
        // 番号は、同じ場所に作った別のエンティティに使い回さない（EnTT の世代を含む）。番号から引くのは
        // Scene::FindEntityByPickId。
        [[nodiscard]] uint32_t GetPickId() const;

        // EntityGuid は GUID の表と対なので、Add、Remove、Get では触れない（GUID は GetGuid で読む）。
        // すでに同じ型を持っているときは、バグとして止める。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        void Add(T value) const
        {
            Check(this->IsValid(), "無効な Entity にコンポーネントを追加した");
            Check(!this->Has<T>(), "Entity がすでに持っている型のコンポーネントを追加した");
            this->GetRegistry().emplace<T>(this->handle, std::move(value));
            // 外して足した部品を、切って戻した部品と同じに見つけられるようにする。
            if constexpr (requires(T& component) { component.enabled.MarkChanged(); })
            {
                this->GetRegistry().template get<T>(this->handle).enabled.MarkChanged();
            }
            this->MarkChanged<T>();
        }

        // 持っていない型を消すのは何もしない。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        void Remove() const
        {
            Check(this->IsValid(), "無効な Entity からコンポーネントを削除した");
            this->GetRegistry().remove<T>(this->handle);
            this->MarkChanged<T>();
        }

        template <typename T>
            requires Component<T>
        [[nodiscard]] bool Has() const
        {
            Check(this->IsValid(), "無効な Entity のコンポーネントを調べた");
            return this->GetRegistry().all_of<T>(this->handle);
        }

        // 書き換えてよい参照を返す。取った時点で、このエンティティの世代番号を進める（digest のキャッシュが、変わった
        // エンティティだけ計算し直すため）。読むだけなら Read を使う。
        // 返す参照は、そのコンポーネントを削除するか、同じ型のコンポーネントを追加・削除するまで使える。
        // 取った参照を持ち続けて、digest を計算したあとに書き換えてはいけない（世代番号が進まず、digest がずれる）。
        // 物理の部品（Rigidbody、Collider、EntityInfo）も同じ。取った参照を持ち続けて、物理の検索のあとに書いた値は、
        // 次の刻みまで検索に効かない。読むだけなら Read を使う。Get は変更とみなすので、次の検索が階層を回り直す。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        [[nodiscard]] T& Get() const
        {
            Check(this->IsValid(), "無効な Entity のコンポーネントを読んだ");
            Check(this->Has<T>(), "Entity が持っていない型のコンポーネントを読んだ");
            this->MarkChanged<T>();
            return this->GetRegistry().get<T>(this->handle);
        }

        // 読むだけの参照。世代番号は進めない。寿命は Get と同じ。
        template <typename T>
            requires Component<T> && (!std::same_as<T, EntityGuid>)
        [[nodiscard]] const T& Read() const
        {
            Check(this->IsValid(), "無効な Entity のコンポーネントを読んだ");
            Check(this->Has<T>(), "Entity が持っていない型のコンポーネントを読んだ");
            return std::as_const(this->GetRegistry()).template get<T>(this->handle);
        }

        // 変更の世代番号。作ったとき、コンポーネントを追加・削除・Get したときに、Scene の通し番号（1
        // から増える）になる。 ある時点の値と今の値が同じなら、そのあいだに Get
        // 以外の経路で書き換えていない限り、中身は変わっていない。
        [[nodiscard]] uint64_t GetRevision() const;

      private:
        friend class Scene;

        Entity(Scene& owner, entt::entity value) noexcept : scene(&owner), handle(value)
        {
        }

        // Scene の定義をこのヘッダに読ませないために、registry には関数越しに触る。
        [[nodiscard]] entt::registry& GetRegistry() const;

        // 世代番号を Scene の次の番号にする。
        void BumpRevision() const;

        // Scene の物理用の番号を進める。
        void BumpPhysicsRevision() const;

        template <typename T> void MarkChanged() const
        {
            if constexpr (DIGEST_TRACKED<T>)
            {
                this->BumpRevision();
            }
            if constexpr (PHYSICS_TRACKED_COMPONENT<T>)
            {
                this->BumpPhysicsRevision();
            }
        }

        // 値として代入できるように、参照ではなくポインタで持つ。
        Scene* scene;
        entt::entity handle;
    };
}
