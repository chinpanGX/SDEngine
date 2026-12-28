#pragma once

#include <vector>

#include "Core/Guid.h"
#include "Scene/Scene.h"
#include "Scene/VrmNodeReference.h"

namespace SDEngine::Scene
{
    // Animator が動かせるボーン 1 つ。
    struct AnimatorBone
    {
        Guid entity;
        VrmNodeReference reference;
    };

    // root の子孫（root は含まない）で VrmNodeReference を持つものを、out に足す。
    void CollectAnimatorBones(Scene& scene, Entity root, std::vector<AnimatorBone>& out);
}
