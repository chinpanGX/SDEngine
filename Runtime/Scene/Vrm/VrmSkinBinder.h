#pragma once

#include <cstdint>

#include "Asset/ModelData.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // SkinnedMeshRenderer を持つエンティティに、モデルの skin を結び直して SkinBinding
    // を付ける（FR-TOON-05、D-TOON-10）。 skin は VrmNodeReference のノードの skin。VrmNodeReference が無いときは、mesh
    // の番号を指すノードの skin。 結べたら true。skin が無い、bones の数が joints と違うときは false（SkinBinding
    // は付けない）。 既に SkinBinding があれば、何もしないで true。
    bool BindVrmSkin(Entity entity, const Asset::ModelData& model, uint32_t mesh_index);
}
