#include "pch.h"

#include "Core/Math.h"

#include <cmath>
#include <cstring>

#include <DirectXMath.h>

namespace SDEngine
{
    namespace
    {
        static_assert(sizeof(Matrix4x4) == sizeof(DirectX::XMFLOAT4X4));
        static_assert(sizeof(Float3) == sizeof(DirectX::XMFLOAT3));
        static_assert(sizeof(Float4) == sizeof(DirectX::XMFLOAT4));

        DirectX::XMMATRIX Load(const Matrix4x4& matrix) noexcept
        {
            DirectX::XMFLOAT4X4 stored;
            std::memcpy(&stored, &matrix, sizeof(stored));
            return DirectX::XMLoadFloat4x4(&stored);
        }

        Matrix4x4 Store(DirectX::FXMMATRIX matrix) noexcept
        {
            DirectX::XMFLOAT4X4 stored;
            DirectX::XMStoreFloat4x4(&stored, matrix);
            Matrix4x4 result;
            std::memcpy(&result, &stored, sizeof(result));
            return result;
        }

        DirectX::XMVECTOR LoadVector(const Float3& value) noexcept
        {
            return DirectX::XMVectorSet(value.x, value.y, value.z, 0);
        }

        DirectX::XMVECTOR LoadVector(const Float4& value) noexcept
        {
            return DirectX::XMVectorSet(value.x, value.y, value.z, value.w);
        }

        // 右手系と左手系の入れ替え（Z を反転）。M' = F * M * F（F = diag(1, 1, -1,
        // 1)）。符号を替えるだけなので誤差は出ない。
        Matrix4x4 FlipZ(const Matrix4x4& matrix) noexcept
        {
            constexpr float SIGNS[4] = {1, 1, -1, 1};
            Matrix4x4 result;
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    result.m[row][column] = matrix.m[row][column] * (SIGNS[row] * SIGNS[column]);
                }
            }
            return result;
        }
    }

    void Bounds::Expand(const Float3& point) noexcept
    {
        this->min = {std::min(this->min.x, point.x), std::min(this->min.y, point.y), std::min(this->min.z, point.z)};
        this->max = {std::max(this->max.x, point.x), std::max(this->max.y, point.y), std::max(this->max.z, point.z)};
    }

    void Bounds::Expand(const Bounds& other) noexcept
    {
        if (other.IsEmpty())
        {
            return;
        }
        this->Expand(other.min);
        this->Expand(other.max);
    }

    Matrix4x4 Multiply(const Matrix4x4& a, const Matrix4x4& b) noexcept
    {
        return Store(DirectX::XMMatrixMultiply(Load(a), Load(b)));
    }

    Matrix4x4 Transpose(const Matrix4x4& matrix) noexcept
    {
        return Store(DirectX::XMMatrixTranspose(Load(matrix)));
    }

    Matrix4x4 MakeTranslation(const Float3& translation) noexcept
    {
        return Store(DirectX::XMMatrixTranslation(translation.x, translation.y, translation.z));
    }

    Matrix4x4 MakeScaling(const Float3& scale) noexcept
    {
        return Store(DirectX::XMMatrixScaling(scale.x, scale.y, scale.z));
    }

    Matrix4x4 MakeRotation(const Float4& quaternion) noexcept
    {
        return Store(DirectX::XMMatrixRotationQuaternion(LoadVector(quaternion)));
    }

    Float4 MakeLookRotation(const Float3& forward, const Float3& up) noexcept
    {
        using namespace DirectX;
        const XMVECTOR z = XMVector3Normalize(LoadVector(forward));
        const XMVECTOR x = XMVector3Normalize(XMVector3Cross(LoadVector(up), z));
        const XMVECTOR y = XMVector3Cross(z, x);
        XMMATRIX basis;
        basis.r[0] = x;
        basis.r[1] = y;
        basis.r[2] = z;
        basis.r[3] = XMVectorSet(0, 0, 0, 1);
        const XMVECTOR quaternion = XMQuaternionNormalize(XMQuaternionRotationMatrix(basis));
        XMFLOAT4 stored;
        XMStoreFloat4(&stored, quaternion);
        return {stored.x, stored.y, stored.z, stored.w};
    }

    Float4 MakeSunLightRotation(const Float3& to_sun) noexcept
    {
        // 上の基準を +Z に切り替える、-to_sun と +Y の内積の絶対値の境目。
        constexpr float UP_SWITCH_DOT = 0.9999f;
        const Float3 forward{-to_sun.x, -to_sun.y, -to_sun.z};
        const float length = std::sqrt(forward.x * forward.x + forward.y * forward.y + forward.z * forward.z);
        const float up_dot = length > 0.0f ? forward.y / length : 0.0f;
        const Float3 up = std::abs(up_dot) > UP_SWITCH_DOT ? Float3{0.0f, 0.0f, 1.0f} : Float3{0.0f, 1.0f, 0.0f};
        return MakeLookRotation(forward, up);
    }

    Matrix4x4 MakeLookAtLH(const Float3& eye, const Float3& target, const Float3& up) noexcept
    {
        return Store(DirectX::XMMatrixLookAtLH(LoadVector(eye), LoadVector(target), LoadVector(up)));
    }

    Matrix4x4 MakePerspectiveReverseZ(float fov_y, float aspect, float near_plane, float far_plane) noexcept
    {
        // 近さと遠さを入れ替えて渡すと、near が深度 1、far が深度 0 になる。
        return Store(DirectX::XMMatrixPerspectiveFovLH(fov_y, aspect, far_plane, near_plane));
    }

    Float3 TransformPoint(const Float3& point, const Matrix4x4& matrix) noexcept
    {
        float result[3];
        for (int column = 0; column < 3; ++column)
        {
            result[column] = point.x * matrix.m[0][column] + point.y * matrix.m[1][column] +
                             point.z * matrix.m[2][column] + matrix.m[3][column];
        }
        return {result[0], result[1], result[2]};
    }

    Bounds TransformBounds(const Bounds& bounds, const Matrix4x4& matrix) noexcept
    {
        Bounds result;
        if (bounds.IsEmpty())
        {
            return result;
        }
        for (int corner = 0; corner < 8; ++corner)
        {
            const Float3 point = {(corner & 1) ? bounds.max.x : bounds.min.x,
                                  (corner & 2) ? bounds.max.y : bounds.min.y,
                                  (corner & 4) ? bounds.max.z : bounds.min.z};
            result.Expand(TransformPoint(point, matrix));
        }
        return result;
    }

    Matrix4x4 FromGltfMatrix(const float column_major[16]) noexcept
    {
        // 列優先の配列を行優先として読むと、転置した行列（行ベクトルの形）になる。
        Matrix4x4 row_vector_form;
        std::memcpy(&row_vector_form, column_major, sizeof(row_vector_form));
        return FlipZ(row_vector_form);
    }

    Matrix4x4 FromGltfTrs(const Float3& translation, const Float4& rotation, const Float3& scale) noexcept
    {
        const Matrix4x4 scaled_and_rotated = Multiply(MakeScaling(scale), MakeRotation(rotation));
        return FlipZ(Multiply(scaled_and_rotated, MakeTranslation(translation)));
    }

    Float3 Add(const Float3& a, const Float3& b) noexcept
    {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    }

    Float3 Subtract(const Float3& a, const Float3& b) noexcept
    {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }

    Float3 Scale(const Float3& value, float factor) noexcept
    {
        return {value.x * factor, value.y * factor, value.z * factor};
    }

    float Dot(const Float3& a, const Float3& b) noexcept
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    float Length(const Float3& value) noexcept
    {
        return std::sqrt(Dot(value, value));
    }

    Float3 Normalize(const Float3& value, const Float3& fallback, float epsilon) noexcept
    {
        const float length = Length(value);
        if (length <= epsilon)
        {
            return fallback;
        }
        return {value.x / length, value.y / length, value.z / length};
    }
}
