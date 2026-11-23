#pragma once

#include "Scene/Entity.h"
#include "Scene/System.h"

namespace SDEngine::Scene
{
    class Scene;

    // ボーンのワールド行列かメッシュのワールド行列が変わったときだけ、SkinBinding のボーン行列を作り直す
    // （逆バインド行列 × ボーンのワールド行列 × メッシュのワールド行列の逆）。Presentation で、RenderExtractSystem
    // より前に動く（FR-TOON-05）。
    class SkinningPoseSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override;
    };

    // 1 つのエンティティのボーン行列を、変わっていれば作り直す。作り直したら true。SkinBinding が無ければ false。
    bool UpdateSkinPose(Scene& scene, Entity entity);
}
