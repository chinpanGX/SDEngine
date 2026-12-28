#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "Asset/Vrm/VrmNodeConstraint.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class Entity;
    class Scene;
    struct AnimatorBone;

    // 制約と、モデルの初めのローカルの回転。
    struct VrmConstraintRest
    {
        Asset::VrmNodeConstraint constraint;
        Float4 rest_rotation = {0, 0, 0, 1};
        Float4 source_rest_rotation = {0, 0, 0, 1};
    };

    // 制約で動かす骨 1 つ。
    struct VrmConstraintTarget
    {
        Guid entity;
        Guid source;
        // HumanoidRestPose::constraints の添字。
        uint32_t constraint = 0;
    };

    // どれも、動かす骨のローカルの回転を返す。source_rotation は、相手の今のローカルの回転。
    [[nodiscard]] Float4 SolveRollConstraint(const VrmConstraintRest& rest, const Float4& source_rotation);
    [[nodiscard]] Float4 SolveRotationConstraint(const VrmConstraintRest& rest, const Float4& source_rotation);
    // 位置と親の回転は、同じ座標で渡す。
    [[nodiscard]] Float4 SolveAimConstraint(const VrmConstraintRest& rest, const Float4& parent_rotation,
                                            const Float3& position, const Float3& source_position);

    // out を作り直す。どちらかの骨がエンティティに無い制約は飛ばす。
    void BindVrmConstraints(std::span<const AnimatorBone> bones, const AssetRef& vrm,
                            std::span<const VrmConstraintRest> constraints, std::vector<VrmConstraintTarget>& out);

    // 並びの順に計算して、local_rotation だけを書く。骨の姿勢を書いたあと、TransformSystem より前に呼ぶ。
    // ヒープを確保しない。
    void ApplyVrmConstraints(Scene& scene, Entity root, std::span<const VrmConstraintRest> constraints,
                             std::span<const VrmConstraintTarget> targets);
}
