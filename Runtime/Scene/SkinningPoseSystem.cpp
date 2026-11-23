#include "pch.h"
#include "Scene/SkinningPoseSystem.h"

#include <cstring>

#include "Scene/ComponentRegistration.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SystemRegistry.h"

namespace SDEngine::Scene
{
    // 保存と digest の対象外（Q-ECS-02）。
    SDENGINE_RUNTIME_ONLY_COMPONENT(SkinBinding, ClassId::Script)

    namespace
    {
        DirectX::XMFLOAT4X4 WorldOf(const std::optional<Entity>& entity)
        {
            return entity && entity->Has<LocalToWorld>() ? entity->Read<LocalToWorld>().matrix : LocalToWorld{}.matrix;
        }

        bool Same(const DirectX::XMFLOAT4X4& a, const DirectX::XMFLOAT4X4& b)
        {
            return std::memcmp(&a, &b, sizeof(DirectX::XMFLOAT4X4)) == 0;
        }
    }

    bool UpdateSkinPose(Scene& scene, Entity entity)
    {
        if (!entity.Has<SkinBinding>() || !entity.Has<SkinnedMeshRenderer>())
        {
            return false;
        }
        const SkinnedMeshRenderer& renderer = entity.Read<SkinnedMeshRenderer>();
        SkinBinding& binding = entity.Get<SkinBinding>();
        const size_t count = binding.inverse_bind_matrices.size();
        if (renderer.bones.size() != count)
        {
            return false;
        }
        const DirectX::XMFLOAT4X4 mesh_world = WorldOf(entity);
        // 毎フレームの確保をしない（D-ENG-37）。大きさが変わるのは、結び直したときだけ。
        const bool first = binding.pose_version == 0;
        if (first)
        {
            binding.bone_matrices.resize(count);
            binding.last_bone_worlds.resize(count);
        }
        bool changed = first || !Same(mesh_world, binding.last_mesh_world);
        for (size_t index = 0; index < count && !changed; ++index)
        {
            changed = !Same(WorldOf(scene.FindEntity(renderer.bones[index].guid)), binding.last_bone_worlds[index]);
        }
        if (!changed)
        {
            return false;
        }
        const DirectX::XMMATRIX inverse_mesh = DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&mesh_world));
        for (size_t index = 0; index < count; ++index)
        {
            const DirectX::XMFLOAT4X4 bone_world = WorldOf(scene.FindEntity(renderer.bones[index].guid));
            binding.last_bone_worlds[index] = bone_world;
            const DirectX::XMMATRIX matrix = DirectX::XMMatrixMultiply(
                DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&binding.inverse_bind_matrices[index]),
                                          DirectX::XMLoadFloat4x4(&bone_world)),
                inverse_mesh);
            DirectX::XMStoreFloat4x4(&binding.bone_matrices[index], matrix);
        }
        binding.last_mesh_world = mesh_world;
        ++binding.pose_version;
        return true;
    }

    void SkinningPoseSystem::Update(SystemContext& context)
    {
        context.scene.ForEach<SkinBinding>([&](Entity entity) { UpdateSkinPose(context.scene, entity); });
    }

    // 停止中のポーズの編集も画面に出すので、Always（D-ECS-09）。
    SDENGINE_SYSTEM(SkinningPoseSystem, FrameTiming::Presentation, .run_mode = SystemRunMode::Always)
}
