#include "pch.h"
#include "Scene/Physics/ColliderShape.h"

#include "Scene/Physics/PhysicsMeshProvider.h"

namespace SDEngine::Scene
{
    namespace
    {
        using DirectX::XMVECTOR;

        struct Frame
        {
            // 3 本の軸の長さ（拡大の絶対値）。
            Vector3 scale;
            Quaternion rotation;
            Vector3 position;
            bool is_finite = false;
        };

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] bool IsFinite(const Quaternion& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
        }

        [[nodiscard]] bool IsFinite(const DirectX::XMFLOAT4X4& matrix)
        {
            for (const auto& row : matrix.m)
            {
                for (const float value : row)
                {
                    if (!std::isfinite(value))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        [[nodiscard]] Vector3 ToVector3(XMVECTOR value)
        {
            DirectX::XMFLOAT3 stored;
            DirectX::XMStoreFloat3(&stored, value);
            return {stored.x, stored.y, stored.z};
        }

        // base に垂直な、長さ 1 のベクトル。base は長さ 1。
        [[nodiscard]] XMVECTOR MakePerpendicular(XMVECTOR base)
        {
            // base といちばん平行でない座標軸を選ぶ。平行に近い軸だと、外積が 0 に近づくため。
            const float x = std::abs(DirectX::XMVectorGetX(base));
            const float y = std::abs(DirectX::XMVectorGetY(base));
            const float z = std::abs(DirectX::XMVectorGetZ(base));
            XMVECTOR other = DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
            if (x <= y && x <= z)
            {
                other = DirectX::XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
            }
            else if (y <= z)
            {
                other = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
            }
            return DirectX::XMVector3Normalize(DirectX::XMVector3Cross(base, other));
        }

        // 行列を、軸の長さ、回転、位置に分ける。回転は、X、Y の順の Gram–Schmidt で作る。
        // Z は X と Y の外積にする。鏡写しの行列でも、回転として正しい向きになる。
        [[nodiscard]] Frame MakeFrame(const DirectX::XMFLOAT4X4& matrix, const Vector3& center)
        {
            Frame frame;
            if (!IsFinite(matrix) || !IsFinite(center))
            {
                return frame;
            }
            const XMVECTOR row_x = DirectX::XMVectorSet(matrix._11, matrix._12, matrix._13, 0.0f);
            const XMVECTOR row_y = DirectX::XMVectorSet(matrix._21, matrix._22, matrix._23, 0.0f);
            const XMVECTOR row_z = DirectX::XMVectorSet(matrix._31, matrix._32, matrix._33, 0.0f);
            frame.scale = {DirectX::XMVectorGetX(DirectX::XMVector3Length(row_x)),
                           DirectX::XMVectorGetX(DirectX::XMVector3Length(row_y)),
                           DirectX::XMVectorGetX(DirectX::XMVector3Length(row_z))};

            // 長さ 0 の軸は、向きが決まらない。残りの軸に垂直な向きで代える。
            const bool has_x = frame.scale.x > 0.0f;
            XMVECTOR axis_x = has_x ? DirectX::XMVectorScale(row_x, 1.0f / frame.scale.x) : DirectX::XMVectorZero();
            XMVECTOR axis_y = DirectX::XMVectorSubtract(
                row_y, DirectX::XMVectorScale(axis_x, DirectX::XMVectorGetX(DirectX::XMVector3Dot(row_y, axis_x))));
            const float length_y = DirectX::XMVectorGetX(DirectX::XMVector3Length(axis_y));
            const bool has_y = length_y > frame.scale.y * 1.0e-6f && length_y > 0.0f;
            if (has_y)
            {
                axis_y = DirectX::XMVectorScale(axis_y, 1.0f / length_y);
            }
            if (!has_x && !has_y)
            {
                axis_x = DirectX::XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f);
                axis_y = DirectX::XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
            }
            else if (!has_y)
            {
                axis_y = MakePerpendicular(axis_x);
            }
            else if (!has_x)
            {
                axis_x = MakePerpendicular(axis_y);
            }
            const XMVECTOR axis_z = DirectX::XMVector3Cross(axis_x, axis_y);

            DirectX::XMMATRIX rotation = DirectX::XMMatrixIdentity();
            rotation.r[0] = axis_x;
            rotation.r[1] = axis_y;
            rotation.r[2] = axis_z;
            DirectX::XMFLOAT4 stored;
            DirectX::XMStoreFloat4(&stored,
                                   DirectX::XMQuaternionNormalize(DirectX::XMQuaternionRotationMatrix(rotation)));
            frame.rotation = {stored.x, stored.y, stored.z, stored.w};

            frame.position = ToVector3(DirectX::XMVector3Transform(
                DirectX::XMVectorSet(center.x, center.y, center.z, 0.0f), DirectX::XMLoadFloat4x4(&matrix)));
            frame.is_finite = IsFinite(frame.scale) && IsFinite(frame.rotation) && IsFinite(frame.position);
            return frame;
        }

        [[nodiscard]] Result<Physics::ShapeDesc, ColliderProblem> Finish(const Physics::ShapeDesc& shape)
        {
            if (!IsFinite(shape.half_extents) || !std::isfinite(shape.radius) || !std::isfinite(shape.half_height))
            {
                return std::unexpected(ColliderProblem::NotFinite);
            }
            return shape;
        }

        [[nodiscard]] Result<Vector3, ColliderProblem> FindMeshScale(const DirectX::XMFLOAT4X4& matrix,
                                                                     const Frame& frame)
        {
            if (!frame.is_finite)
            {
                return std::unexpected(ColliderProblem::NotFinite);
            }
            if (frame.scale.x <= 0.0f || frame.scale.y <= 0.0f || frame.scale.z <= 0.0f)
            {
                return std::unexpected(ColliderProblem::NotPositive);
            }
            // MakeFrame の回転の Z は、X と Y の外積。鏡写しの行列では、行列の Z の軸と逆を向く。
            // その符号を Z の拡大に付けて、鏡写しを形に入れる。
            const XMVECTOR axis_z = DirectX::XMVector3Rotate(
                DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
                DirectX::XMVectorSet(frame.rotation.x, frame.rotation.y, frame.rotation.z, frame.rotation.w));
            const XMVECTOR row_z = DirectX::XMVectorSet(matrix._31, matrix._32, matrix._33, 0.0f);
            const bool is_mirrored = DirectX::XMVectorGetX(DirectX::XMVector3Dot(row_z, axis_z)) < 0.0f;
            return Vector3{frame.scale.x, frame.scale.y, is_mirrored ? -frame.scale.z : frame.scale.z};
        }
    }

    Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const BoxCollider& collider,
                                                              const DirectX::XMFLOAT4X4& matrix)
    {
        const Frame frame = MakeFrame(matrix, collider.center);
        if (!frame.is_finite || !IsFinite(collider.size))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        Physics::ShapeDesc shape;
        shape.type = Physics::ShapeType::Box;
        shape.half_extents = {collider.size.x * frame.scale.x * 0.5f, collider.size.y * frame.scale.y * 0.5f,
                              collider.size.z * frame.scale.z * 0.5f};
        shape.position = frame.position;
        shape.rotation = frame.rotation;
        if (!IsFinite(shape.half_extents))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        if (shape.half_extents.x <= 0.0f || shape.half_extents.y <= 0.0f || shape.half_extents.z <= 0.0f)
        {
            return std::unexpected(ColliderProblem::NotPositive);
        }
        return Finish(shape);
    }

    Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const SphereCollider& collider,
                                                              const DirectX::XMFLOAT4X4& matrix)
    {
        const Frame frame = MakeFrame(matrix, collider.center);
        if (!frame.is_finite || !std::isfinite(collider.radius))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        Physics::ShapeDesc shape;
        shape.type = Physics::ShapeType::Sphere;
        shape.radius = collider.radius * std::max({frame.scale.x, frame.scale.y, frame.scale.z});
        shape.position = frame.position;
        if (!std::isfinite(shape.radius))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        if (shape.radius <= 0.0f)
        {
            return std::unexpected(ColliderProblem::NotPositive);
        }
        return Finish(shape);
    }

    Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const CapsuleCollider& collider,
                                                              const DirectX::XMFLOAT4X4& matrix)
    {
        const Frame frame = MakeFrame(matrix, collider.center);
        if (!frame.is_finite || !std::isfinite(collider.radius) || !std::isfinite(collider.height))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        float axis_scale = frame.scale.y;
        float radius_scale = std::max(frame.scale.x, frame.scale.z);
        // 形のローカルの Y を、direction の軸に向ける回転。
        XMVECTOR to_axis = DirectX::XMQuaternionIdentity();
        if (collider.direction == CapsuleDirection::XAxis)
        {
            axis_scale = frame.scale.x;
            radius_scale = std::max(frame.scale.y, frame.scale.z);
            to_axis =
                DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), -DirectX::XM_PIDIV2);
        }
        else if (collider.direction == CapsuleDirection::ZAxis)
        {
            axis_scale = frame.scale.z;
            radius_scale = std::max(frame.scale.x, frame.scale.y);
            to_axis =
                DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f), DirectX::XM_PIDIV2);
        }

        Physics::ShapeDesc shape;
        shape.type = Physics::ShapeType::Capsule;
        shape.radius = collider.radius * radius_scale;
        // 直径より短い高さ（0 と負の値を含む）は、球にする。
        shape.half_height = std::max(0.0f, collider.height * axis_scale * 0.5f - shape.radius);
        shape.position = frame.position;
        DirectX::XMFLOAT4 stored;
        DirectX::XMStoreFloat4(&stored, DirectX::XMQuaternionNormalize(DirectX::XMQuaternionMultiply(
                                            to_axis, DirectX::XMVectorSet(frame.rotation.x, frame.rotation.y,
                                                                          frame.rotation.z, frame.rotation.w))));
        shape.rotation = {stored.x, stored.y, stored.z, stored.w};
        if (!std::isfinite(shape.radius) || !std::isfinite(shape.half_height) || !IsFinite(shape.rotation))
        {
            return std::unexpected(ColliderProblem::NotFinite);
        }
        if (shape.radius <= 0.0f)
        {
            return std::unexpected(ColliderProblem::NotPositive);
        }
        return Finish(shape);
    }

    Result<Vector3, ColliderProblem> FindMeshScale(const DirectX::XMFLOAT4X4& matrix)
    {
        return FindMeshScale(matrix, MakeFrame(matrix, Vector3{}));
    }

    Result<Physics::ShapeDesc, ColliderProblem> MakeShapeDesc(const MeshCollider& collider,
                                                              const DirectX::XMFLOAT4X4& matrix)
    {
        const Frame frame = MakeFrame(matrix, Vector3{});
        const auto scale = FindMeshScale(matrix, frame);
        if (!scale)
        {
            return std::unexpected(scale.error());
        }

        IPhysicsMeshProvider* const provider = GetPhysicsMeshProvider();
        if (provider == nullptr || collider.mesh == AssetRef{})
        {
            return std::unexpected(ColliderProblem::NoShape);
        }
        Physics::ShapeDesc shape;
        shape.type = Physics::ShapeType::Mesh;
        shape.mesh = provider->Find(collider.mesh, collider.convex, *scale);
        if (shape.mesh == nullptr)
        {
            return std::unexpected(ColliderProblem::NoShape);
        }
        shape.position = frame.position;
        shape.rotation = frame.rotation;
        return Finish(shape);
    }
}
