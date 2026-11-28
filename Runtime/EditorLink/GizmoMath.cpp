#include "pch.h"

#include "EditorLink/GizmoMath.h"

#include <cstring>

namespace SDEngine::EditorLink
{
    DirectX::XMMATRIX Load(const Matrix4x4& matrix)
    {
        DirectX::XMFLOAT4X4 stored;
        std::memcpy(&stored, &matrix, sizeof(stored));
        return DirectX::XMLoadFloat4x4(&stored);
    }

    Matrix4x4 Store(DirectX::FXMMATRIX matrix)
    {
        DirectX::XMFLOAT4X4 stored;
        DirectX::XMStoreFloat4x4(&stored, matrix);
        Matrix4x4 result;
        std::memcpy(&result, &stored, sizeof(result));
        return result;
    }

    Matrix4x4 Inverse(const Matrix4x4& matrix)
    {
        return Store(DirectX::XMMatrixInverse(nullptr, Load(matrix)));
    }

    Matrix4x4 FromXm(const DirectX::XMFLOAT4X4& matrix)
    {
        Matrix4x4 result;
        std::memcpy(&result, &matrix, sizeof(result));
        return result;
    }

    Float3 Row(const Matrix4x4& matrix, int32_t row)
    {
        return {matrix.m[row][0], matrix.m[row][1], matrix.m[row][2]};
    }
}
