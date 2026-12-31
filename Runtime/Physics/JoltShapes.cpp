#include "pch.h"

#include <algorithm>

#include "Core/Assert.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexShape.h>
#include <Jolt/Physics/Collision/Shape/EmptyShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#pragma warning(pop)

#include "Physics/MeshShapeImpl.h"
#include "Physics/PhysicsWorldImpl.h"

namespace SDEngine::Physics
{
    namespace
    {
        // Jolt の Quat::IsNormalized の既定の誤差。これ以下の差なら、Jolt がそのまま受ける。
        constexpr double NORMALIZED_TOLERANCE = 1e-5;
        // これ以下の half_height は球にする。Jolt のカプセルは 0 を受けないため。
        constexpr float MIN_CAPSULE_HALF_HEIGHT = 1e-5f;

        [[nodiscard]] bool IsValidLength(float value)
        {
            return std::isfinite(value) && value > 0.0f;
        }

        [[nodiscard]] bool IsValidShape(const ShapeDesc& shape)
        {
            if (!IsFinite(shape.position) || !IsFinite(shape.rotation))
            {
                return false;
            }
            switch (shape.type)
            {
            case ShapeType::Box:
                return IsValidLength(shape.half_extents.x) && IsValidLength(shape.half_extents.y) &&
                       IsValidLength(shape.half_extents.z);
            case ShapeType::Sphere:
                return IsValidLength(shape.radius);
            case ShapeType::Capsule:
                return IsValidLength(shape.radius) && std::isfinite(shape.half_height) && shape.half_height >= 0.0f;
            case ShapeType::Mesh:
                return shape.mesh != nullptr;
            }
            return false;
        }

        [[nodiscard]] JPH::RefConst<JPH::Shape> CreateLeaf(const ShapeDesc& desc, size_t shape_index)
        {
            if (desc.type == ShapeType::Mesh)
            {
                // ほかの体と共有する形。体ごとの値と密度を書き込まない。
                return desc.mesh->GetImpl().GetShape(desc.is_trigger);
            }
            JPH::Ref<JPH::Shape> shape;
            if (desc.type == ShapeType::Box)
            {
                const JPH::Vec3 half_extents = ToJolt(desc.half_extents);
                // 丸みは、いちばん短い半分の長さを超えられない。
                shape = new JPH::BoxShape(half_extents, std::min(JPH::cDefaultConvexRadius, half_extents.ReduceMin()));
            }
            else if (desc.type == ShapeType::Sphere || desc.half_height <= MIN_CAPSULE_HALF_HEIGHT)
            {
                shape = new JPH::SphereShape(desc.radius);
            }
            else
            {
                shape = new JPH::CapsuleShape(desc.half_height, desc.radius);
            }
            // 接触のリスナが、形の番号から表面の値を引く。
            shape->SetUserData(MakeShapeData(desc, shape_index));
            if (desc.is_trigger)
            {
                // 重心と慣性に入れない。
                static_cast<JPH::ConvexShape&>(*shape).SetDensity(0.0f);
            }
            return shape;
        }
    }

    JPH::uint64 FindShapeData(const ShapeDataTable& shape_data, const JPH::Body& body, JPH::uint64 user_data,
                              const JPH::SubShapeID& sub_shape_id)
    {
        if (user_data != SHARED_SHAPE)
        {
            return user_data;
        }
        const std::vector<JPH::uint64>& list = shape_data[body.GetID().GetIndex()];
        size_t shape_index = 0;
        const JPH::Shape* const root = body.GetShape();
        if (root->GetSubType() == JPH::EShapeSubType::StaticCompound)
        {
            // まとめる形は、子を渡した順に持つ。子の番号が、形の番号になる。
            JPH::SubShapeID remainder;
            shape_index =
                static_cast<const JPH::StaticCompoundShape&>(*root).GetSubShapeIndexFromID(sub_shape_id, remainder);
        }
        // 表に無い番号は、形をまとめる形と同じ扱いにする。
        return shape_index < list.size() ? list[shape_index] : 0;
    }

    JPH::Quat ToNormalizedJolt(const Quaternion& rotation)
    {
        const double x = rotation.x;
        const double y = rotation.y;
        const double z = rotation.z;
        const double w = rotation.w;
        const double length_squared = x * x + y * y + z * z + w * w;
        if (length_squared == 0.0)
        {
            return JPH::Quat::sIdentity();
        }
        if (std::abs(length_squared - 1.0) <= NORMALIZED_TOLERANCE)
        {
            return JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w);
        }
        const double length = std::sqrt(length_squared);
        return JPH::Quat(static_cast<float>(x / length), static_cast<float>(y / length), static_cast<float>(z / length),
                         static_cast<float>(w / length));
    }

    Result<PhysicsWorld::Impl::CreatedShape, PhysicsError> PhysicsWorld::Impl::CreateShape(
        std::span<const ShapeDesc> shapes)
    {
        for (const ShapeDesc& shape : shapes)
        {
            // 32 以上は、ObjectLayer の印のビットとぶつかり、行列の外を読む。
            Check(shape.layer < LAYER_COUNT, "the layer of a physics shape must be less than 32");
        }
        for (const ShapeDesc& shape : shapes)
        {
            if (!IsValidShape(shape))
            {
                return std::unexpected(PhysicsError::InvalidShape);
            }
        }
        if (shapes.empty())
        {
            return CreatedShape{new JPH::EmptyShape(), 0};
        }

        JPH::ObjectLayer layer = static_cast<JPH::ObjectLayer>(shapes[0].layer);
        for (const ShapeDesc& shape : shapes)
        {
            if (shape.layer != shapes[0].layer)
            {
                layer = MIXED_LAYER;
            }
        }

        const bool is_trigger_only = std::ranges::all_of(shapes, &ShapeDesc::is_trigger);
        // Trigger だけの体は、下で空の形と一緒にまとめる。
        if (shapes.size() == 1 && !is_trigger_only)
        {
            const JPH::RefConst<JPH::Shape> leaf = CreateLeaf(shapes[0], 0);
            const JPH::Vec3 position = ToJolt(shapes[0].position);
            const JPH::Quat rotation = ToNormalizedJolt(shapes[0].rotation);
            if (position == JPH::Vec3::sZero() && rotation == JPH::Quat::sIdentity())
            {
                return CreatedShape{leaf.GetPtr(), layer};
            }
            return CreatedShape{new JPH::RotatedTranslatedShape(position, rotation, leaf), layer};
        }

        JPH::StaticCompoundShapeSettings settings;
        // スタックに置いた設定を、参照の数が 0 になったときに delete させない。
        settings.SetEmbedded();
        for (size_t i = 0; i < shapes.size(); ++i)
        {
            settings.AddShape(ToJolt(shapes[i].position), ToNormalizedJolt(shapes[i].rotation),
                              CreateLeaf(shapes[i], i));
        }
        if (is_trigger_only)
        {
            // 全部の形の質量が 0 だと、重心が決まらない。質量を持つ空の形を原点に足して、重心を体の原点にする。
            settings.AddShape(JPH::Vec3::sZero(), JPH::Quat::sIdentity(), new JPH::EmptyShape());
        }
        const JPH::ShapeSettings::ShapeResult result = settings.Create();
        if (result.HasError())
        {
            return std::unexpected(PhysicsError::InvalidShape);
        }
        return CreatedShape{result.Get().GetPtr(), layer, is_trigger_only};
    }
}
