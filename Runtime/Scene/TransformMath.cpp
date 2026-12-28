#include "pch.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] DirectX::XMVECTOR Load(const Quaternion& value)
        {
            return DirectX::XMVectorSet(value.x, value.y, value.z, value.w);
        }

        [[nodiscard]] Quaternion Store(DirectX::XMVECTOR value)
        {
            DirectX::XMFLOAT4 stored;
            DirectX::XMStoreFloat4(&stored, value);
            return {stored.x, stored.y, stored.z, stored.w};
        }
    }

    DirectX::XMFLOAT4X4 ComposeLocalMatrix(const Vector3& scale, const Quaternion& rotation, const Vector3& position)
    {
        const DirectX::XMVECTOR scale_vector = DirectX::XMVectorSet(scale.x, scale.y, scale.z, 0.0f);
        const DirectX::XMVECTOR rotation_vector =
            DirectX::XMQuaternionNormalize(DirectX::XMVectorSet(rotation.x, rotation.y, rotation.z, rotation.w));
        const DirectX::XMVECTOR position_vector = DirectX::XMVectorSet(position.x, position.y, position.z, 0.0f);
        DirectX::XMFLOAT4X4 result;
        DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixAffineTransformation(scale_vector, DirectX::XMVectorZero(),
                                                                                rotation_vector, position_vector));
        return result;
    }

    DirectX::XMFLOAT4X4 MultiplyMatrices(const DirectX::XMFLOAT4X4& a, const DirectX::XMFLOAT4X4& b)
    {
        DirectX::XMFLOAT4X4 result;
        DirectX::XMStoreFloat4x4(&result,
                                 DirectX::XMMatrixMultiply(DirectX::XMLoadFloat4x4(&a), DirectX::XMLoadFloat4x4(&b)));
        return result;
    }

    Quaternion MirrorRotation(const Quaternion& rotation, const Vector3& sign)
    {
        return {rotation.x * sign.y * sign.z, rotation.y * sign.x * sign.z, rotation.z * sign.x * sign.y, rotation.w};
    }

    Quaternion NormalizeRotation(const Quaternion& rotation)
    {
        const Quaternion normalized = Store(DirectX::XMQuaternionNormalize(Load(rotation)));
        if (normalized.x == 0.0f && normalized.y == 0.0f && normalized.z == 0.0f && normalized.w == 0.0f)
        {
            return Quaternion{0.0f, 0.0f, 0.0f, 1.0f};
        }
        return normalized;
    }

    Quaternion ToWorldRotation(const Quaternion& local_rotation, const Quaternion& parent_rotation,
                               const Vector3& parent_sign)
    {
        const Quaternion mirrored = MirrorRotation(NormalizeRotation(local_rotation), parent_sign);
        return Store(DirectX::XMQuaternionMultiply(Load(mirrored), Load(parent_rotation)));
    }
}
