#include "pch.h"
#include "Scene/Audio/AudioListener.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine::Scene
{
    namespace
    {
        bool IsListening(Scene& scene, Entity entity)
        {
            return entity.Read<AudioListener>().enabled && IsActiveInHierarchy(scene, entity);
        }
    }

    bool IsActiveInHierarchy(Scene& scene, Entity entity)
    {
        Entity current = entity;
        while (true)
        {
            if (current.Has<EntityInfo>() && !current.Read<EntityInfo>().is_active)
            {
                return false;
            }
            if (!current.Has<Parent>())
            {
                return true;
            }
            const std::optional<Entity> parent = scene.FindEntity(current.Read<Parent>().parent);
            if (!parent.has_value())
            {
                return true;
            }
            current = *parent;
        }
    }

    AudioListenerSearch SearchAudioListeners(Scene& scene, std::vector<Guid>& walk_stack)
    {
        AudioListenerSearch result;
        scene.ForEach<AudioListener>([&scene, &result](Entity entity) {
            if (!IsListening(scene, entity))
            {
                return;
            }
            if (result.count == 0)
            {
                result.first = entity;
            }
            ++result.count;
        });
        // 1 つまでなら、順番を決めなくてよい。階層を回るのは、2 つ以上あるときだけにする。
        if (result.count < 2)
        {
            return result;
        }

        walk_stack.clear();
        const std::span<const Guid> roots = scene.GetRootGuids();
        walk_stack.insert(walk_stack.end(), roots.rbegin(), roots.rend());
        while (!walk_stack.empty())
        {
            const Guid guid = walk_stack.back();
            walk_stack.pop_back();
            const std::optional<Entity> entity = scene.FindEntity(guid);
            if (!entity.has_value())
            {
                continue;
            }
            if (entity->Has<AudioListener>() && IsListening(scene, *entity))
            {
                result.first = *entity;
                break;
            }
            if (entity->Has<Children>())
            {
                // 1 番目の子から取り出すために、後ろから積む。
                const std::vector<Guid>& children = entity->Read<Children>().children;
                walk_stack.insert(walk_stack.end(), children.rbegin(), children.rend());
            }
        }
        return result;
    }

    std::optional<Entity> FindAudioListener(Scene& scene)
    {
        std::vector<Guid> walk_stack;
        return SearchAudioListeners(scene, walk_stack).first;
    }

    SDENGINE_COMPONENT(AudioListener, "Audio", ClassId::AudioListener, SDENGINE_FIELD(enabled))
}
