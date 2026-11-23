#include "pch.h"
#include "Scene/TransformSystem.h"

#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外（Q-ECS-02）。
    SDENGINE_RUNTIME_ONLY_COMPONENT(LocalToWorld, ClassId::Script)

    void TransformSystem::Update(SystemContext& context)
    {
        this->Update(context.scene);
    }

    void TransformSystem::Update(Scene& scene)
    {
        const DirectX::XMFLOAT4X4 identity = LocalToWorld{}.matrix;
        this->stack.clear();
        // 深さ優先で、スタックに積む数は多くてもエンティティの数なので、これで以後は確保しない。
        this->stack.reserve(scene.GetEntityCount());

        const std::span<const Guid> roots = scene.GetRootGuids();
        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        {
            this->stack.push_back(Node{*it, identity});
        }

        while (!this->stack.empty())
        {
            const Node node = this->stack.back();
            this->stack.pop_back();

            const std::optional<Entity> found = scene.FindEntity(node.guid);
            Check(found.has_value(), "親子の表に、存在しないエンティティがある");
            const Entity entity = *found;

            // Transform を持たないエンティティは、変換なしとして子へ親の行列を渡す。
            DirectX::XMFLOAT4X4 world = node.parent_world;
            if (entity.Has<Transform>())
            {
                const Transform& transform = entity.Read<Transform>();
                world = MultiplyMatrices(
                    ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position),
                    node.parent_world);
                if (entity.Has<LocalToWorld>())
                {
                    entity.Get<LocalToWorld>().matrix = world;
                }
                else
                {
                    entity.Add(LocalToWorld{world});
                }
            }

            if (entity.Has<Children>())
            {
                const std::vector<Guid>& children = entity.Read<Children>().children;
                for (auto it = children.rbegin(); it != children.rend(); ++it)
                {
                    this->stack.push_back(Node{*it, world});
                }
            }
        }
    }

    // 停止中の編集も画面に出すので、Always（D-ECS-09）。
    SDENGINE_SYSTEM(TransformSystem, FrameTiming::Simulation, .run_mode = SystemRunMode::Always)

    void UpdateTransforms(Scene& scene)
    {
        thread_local TransformSystem system;
        system.Update(scene);
    }
}
