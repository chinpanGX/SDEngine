#include "pch.h"
#include "Scene/Vrm/VrmSkinBinder.h"

#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/VrmNodeReference.h"

namespace SDEngine::Scene
{
    namespace
    {
        int32_t FindSkin(Entity entity, const Asset::ModelData& model, uint32_t mesh_index)
        {
            if (entity.Has<VrmNodeReference>())
            {
                const int32_t node = entity.Read<VrmNodeReference>().node_index;
                if (node >= 0 && static_cast<size_t>(node) < model.nodes.size())
                {
                    return model.nodes[static_cast<size_t>(node)].skin;
                }
            }
            for (const Asset::NodeData& node : model.nodes)
            {
                if (node.mesh == static_cast<int32_t>(mesh_index) && node.skin >= 0)
                {
                    return node.skin;
                }
            }
            return -1;
        }
    }

    bool BindVrmSkin(Entity entity, const Asset::ModelData& model, uint32_t mesh_index)
    {
        if (entity.Has<SkinBinding>())
        {
            return true;
        }
        const int32_t skin_index = FindSkin(entity, model, mesh_index);
        if (skin_index < 0 || static_cast<size_t>(skin_index) >= model.skins.size())
        {
            return false;
        }
        const Asset::SkinData& skin = model.skins[static_cast<size_t>(skin_index)];
        if (entity.Read<SkinnedMeshRenderer>().bones.size() != skin.joints.size() ||
            skin.inverse_bind_matrices.size() != skin.joints.size())
        {
            return false;
        }
        SkinBinding binding;
        binding.inverse_bind_matrices.resize(skin.joints.size());
        for (size_t index = 0; index < skin.joints.size(); ++index)
        {
            for (int32_t row = 0; row < 4; ++row)
            {
                for (int32_t column = 0; column < 4; ++column)
                {
                    binding.inverse_bind_matrices[index].m[row][column] =
                        skin.inverse_bind_matrices[index].m[row][column];
                }
            }
        }
        entity.Add(std::move(binding));
        return true;
    }
}
