#pragma once

#include <optional>

#include "Scene/Entity.h"
#include "Scene/Scene.h"

// T を持つ最初のエンティティを返す。無ければ空。
template <typename T> std::optional<SDEngine::Scene::Entity> FindFirst(SDEngine::Scene::Scene& scene)
{
    std::optional<SDEngine::Scene::Entity> found;
    scene.ForEach<T>([&found](SDEngine::Scene::Entity entity) {
        if (!found.has_value())
        {
            found = entity;
        }
    });
    return found;
}
