#include "pch.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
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
}
