#include "pch.h"

#include "RenderPipeline/Toon/ToonDrawList.h"

namespace SDEngine::RenderPipeline
{
    void ToonDrawList::Build(const RenderScene& scene)
    {
        this->entries_.clear();
        for (size_t i = 0; i < scene.meshes.size(); ++i)
        {
            const RenderMeshItem& item = scene.meshes[i];
            for (uint32_t m = 0; m < item.material_count; ++m)
            {
                const uint32_t slot = item.material_first + m;
                if (slot < scene.materials.size() && scene.materials[slot].mtoon)
                {
                    this->entries_.push_back({static_cast<uint32_t>(i), slot});
                }
            }
        }
    }
}
