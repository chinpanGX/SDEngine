#pragma once

#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"

namespace SDEngine::Scene
{
    // alpha は 0〜1。0 で previous、1 で current。位置は線形、回転は球面線形で、近いほうを回る。
    [[nodiscard]] Physics::BodyPose InterpolatePose(const Physics::BodyPose& previous, const Physics::BodyPose& current,
                                                    float alpha);

    // 今の速度のまま seconds 秒進んだ姿勢。center_of_mass はワールドの値で、体はその周りを回る。
    [[nodiscard]] Physics::BodyPose ExtrapolatePose(const Physics::BodyPose& current,
                                                    const Physics::BodyVelocity& velocity,
                                                    const Vector3& center_of_mass, float seconds);
}
