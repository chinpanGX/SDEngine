#pragma once

#include <concepts>
#include <cstdint>
#include <type_traits>

#include "Core/Guid.h"

namespace SDEngine::Scene
{
    // コンポーネントは、データだけの構造体。
    // 集成体で、既定の構築とコピーができることを条件にする（保存と編集の同期で、値として扱うため）。
    template <typename T>
    concept Component = std::is_aggregate_v<T> && std::default_initializable<T> && std::copyable<T>;

    // 各エンティティが持つ GUID（entity から GUID を引く向き。GUID から entity は Scene の表で引く）。
    struct EntityGuid
    {
        Guid guid;
    };

    // エンティティの変更の世代番号（digest のキャッシュが、変わったエンティティだけ計算し直すために読む）。
    // Entity の Add、Remove、Get が、Scene の通し番号を書く。保存と通信の対象外で、Scene が作る。
    struct EntityRevision
    {
        uint64_t value = 0;
    };

    // digest に入らない型（実行中に作る値）は、変更を世代番号に数えない。型に DIGEST_UNTRACKED を持たせる。
    template <typename T> inline constexpr bool DIGEST_TRACKED = !requires { T::DIGEST_UNTRACKED; };

    // 物理の世界に写す型は、変更を Scene の物理用の番号に数える。型に PHYSICS_TRACKED を持たせる。
    // 物理の検索が、番号が進んだときだけ階層を回り直すため。Transform には持たせない。Transform
    // の書き換えは、次の刻みで効かせる。
    template <typename T> inline constexpr bool PHYSICS_TRACKED_COMPONENT = requires { T::PHYSICS_TRACKED; };
}
