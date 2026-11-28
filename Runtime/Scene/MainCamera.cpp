#include "pch.h"
#include "Scene/MainCamera.h"

#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        bool IsMainCamera(Entity entity)
        {
            if (!entity.Has<Camera>() || !entity.Read<Camera>().enabled)
            {
                return false;
            }
            if (!entity.Has<EntityInfo>())
            {
                return false;
            }
            const EntityInfo& info = entity.Read<EntityInfo>();
            return info.is_active && info.tag_string == "MainCamera";
        }

        // 深さ優先で最初に見つかったメインカメラ。
        std::optional<Entity> Search(Scene& scene, const Guid& guid)
        {
            const std::optional<Entity> entity = scene.FindEntity(guid);
            if (!entity)
            {
                return std::nullopt;
            }
            if (IsMainCamera(*entity))
            {
                return entity;
            }
            if (entity->Has<Children>())
            {
                for (const Guid& child : entity->Read<Children>().children)
                {
                    if (auto found = Search(scene, child))
                    {
                        return found;
                    }
                }
            }
            return std::nullopt;
        }
    }

    std::optional<Entity> FindMainCamera(Scene& scene)
    {
        for (const Guid& root : scene.GetRootGuids())
        {
            if (auto found = Search(scene, root))
            {
                return found;
            }
        }
        return std::nullopt;
    }
}
