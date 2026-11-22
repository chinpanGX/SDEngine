#pragma once

#include <concepts>
#include <type_traits>

#include "Core/Guid.h"

namespace SDEngine::Scene
{
    // コンポーネントは、データだけの構造体（D-ECS-01）。
    // 集成体で、既定の構築とコピーができることを条件にする（保存と編集の同期で、値として扱うため）。
    template <typename T>
    concept Component = std::is_aggregate_v<T> && std::default_initializable<T> && std::copyable<T>;

    // 各エンティティが持つ GUID（entity から GUID を引く向き。GUID から entity は Scene の表で引く）。
    struct EntityGuid
    {
        Guid guid;
    };
}
