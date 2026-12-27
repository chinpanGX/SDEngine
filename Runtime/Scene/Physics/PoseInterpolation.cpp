#include "pch.h"
#include "Scene/Physics/PoseInterpolation.h"

#include "Scene/CameraBlendMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // ラジアン毎秒。これより遅いと、長さで割って回る軸を求められない。
        constexpr float MIN_ANGULAR_SPEED = 1.0e-6f;
    }

    Physics::BodyPose InterpolatePose(const Physics::BodyPose& previous, const Physics::BodyPose& current, float alpha)
    {
        return {LerpPosition(previous.position, current.position, alpha),
                SlerpRotation(previous.rotation, current.rotation, alpha)};
    }

    Physics::BodyPose ExtrapolatePose(const Physics::BodyPose& current, const Physics::BodyVelocity& velocity,
                                      const Vector3& center_of_mass, float seconds)
    {
        using namespace DirectX;

        const XMVECTOR position = XMVectorSet(current.position.x, current.position.y, current.position.z, 0.0f);
        const XMVECTOR moved =
            XMVectorScale(XMVectorSet(velocity.linear.x, velocity.linear.y, velocity.linear.z, 0.0f), seconds);
        const XMVECTOR angular = XMVectorSet(velocity.angular.x, velocity.angular.y, velocity.angular.z, 0.0f);
        const float angular_speed = XMVectorGetX(XMVector3Length(angular));

        Physics::BodyPose result = current;
        XMVECTOR new_position = XMVectorAdd(position, moved);
        if (angular_speed >= MIN_ANGULAR_SPEED)
        {
            const XMVECTOR turn =
                XMQuaternionRotationNormal(XMVectorScale(angular, 1.0f / angular_speed), angular_speed * seconds);
            const XMVECTOR center = XMVectorSet(center_of_mass.x, center_of_mass.y, center_of_mass.z, 0.0f);
            new_position =
                XMVectorAdd(XMVectorAdd(center, moved), XMVector3Rotate(XMVectorSubtract(position, center), turn));
            // 左の回転を先に掛ける。turn はワールドの軸なので、あとに掛ける。
            XMFLOAT4 rotation;
            XMStoreFloat4(&rotation, XMQuaternionMultiply(XMVectorSet(current.rotation.x, current.rotation.y,
                                                                      current.rotation.z, current.rotation.w),
                                                          turn));
            result.rotation = {rotation.x, rotation.y, rotation.z, rotation.w};
        }
        result.position = {XMVectorGetX(new_position), XMVectorGetY(new_position), XMVectorGetZ(new_position)};
        return result;
    }
}
