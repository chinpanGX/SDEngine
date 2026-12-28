#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // 親子は GUID で持つ。EnTT の entity を公開しないため。
    // 親を持つエンティティだけが Parent を持ち、子を持つエンティティだけが Children を持つ。
    // 根の並び順は Scene が持つ。Scene::SetParent だけが書く（ここを直接書き換えない）。
    struct Parent
    {
        Guid parent;
    };

    // 兄弟の並び順。
    struct Children
    {
        std::vector<Guid> children;
    };

    // 自分と祖先が、すべてアクティブか。EntityInfo の無いエンティティは、アクティブとみなす。
    [[nodiscard]] bool IsActiveInHierarchy(Scene& scene, Entity entity);
}
