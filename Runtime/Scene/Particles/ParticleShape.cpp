#include "pch.h"
#include "Scene/Particles/ParticleShape.h"

#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleSystem.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr Vector3 FORWARD{0.0f, 0.0f, 1.0f};
        constexpr float MIN_DIRECTION_LENGTH = 0.000001f;

        [[nodiscard]] Vector3 Limit(const Vector3& value, const ParticleLimit& limit) noexcept
        {
            return {LimitParticleValue(value.x, limit), LimitParticleValue(value.y, limit),
                    LimitParticleValue(value.z, limit)};
        }

        [[nodiscard]] Vector3 Multiply(const Vector3& a, const Vector3& b) noexcept
        {
            return {a.x * b.x, a.y * b.y, a.z * b.z};
        }

        // 長さを 1 にする。向きの決まらない長さなら +Z。
        [[nodiscard]] Vector3 NormalizeDirection(const Vector3& direction) noexcept
        {
            const float length = std::hypot(direction.x, direction.y, direction.z);
            if (length < MIN_DIRECTION_LENGTH)
            {
                return FORWARD;
            }
            return {direction.x / length, direction.y / length, direction.z / length};
        }

        // Z、X、Y の順に回す。Transform の角度の順と同じ。
        [[nodiscard]] DirectX::XMVECTOR MakeShapeRotation(const Vector3& degrees) noexcept
        {
            return DirectX::XMQuaternionRotationRollPitchYaw(DirectX::XMConvertToRadians(degrees.x),
                                                             DirectX::XMConvertToRadians(degrees.y),
                                                             DirectX::XMConvertToRadians(degrees.z));
        }

        [[nodiscard]] Vector3 Rotate(const Vector3& value, DirectX::FXMVECTOR rotation) noexcept
        {
            DirectX::XMFLOAT3 result;
            DirectX::XMStoreFloat3(
                &result, DirectX::XMVector3Rotate(DirectX::XMVectorSet(value.x, value.y, value.z, 0.0f), rotation));
            return {result.x, result.y, result.z};
        }
    }

    Vector3 TransformParticleShapePoint(const ParticleSystem& system, const Vector3& point)
    {
        const Vector3 scale = Limit(system.shape_scale, PARTICLE_SHAPE_SCALE);
        const Vector3 offset = Limit(system.shape_position, PARTICLE_SHAPE_POSITION);
        const DirectX::XMVECTOR rotation = MakeShapeRotation(Limit(system.shape_rotation, PARTICLE_SHAPE_ROTATION));
        const Vector3 position = Rotate(Multiply(point, scale), rotation);
        return {position.x + offset.x, position.y + offset.y, position.z + offset.z};
    }

    ParticleShapeSample SampleParticleShape(const ParticleSystem& system, ParticleRandom& random)
    {
        if (!system.shape_enabled)
        {
            return {.position = {}, .direction = FORWARD};
        }

        const float radius = LimitParticleValue(system.shape_radius, PARTICLE_SHAPE_RADIUS);
        // 粒の出ない、内側の半径の割合。
        const float inner = 1.0f - LimitParticleValue(system.shape_radius_thickness, PARTICLE_SHAPE_RADIUS_THICKNESS);
        const float angle = DirectX::XMConvertToRadians(LimitParticleValue(system.shape_angle, PARTICLE_SHAPE_ANGLE));
        const float arc = DirectX::XMConvertToRadians(LimitParticleValue(system.shape_arc, PARTICLE_SHAPE_ARC));

        // 使わない形でも 3 つ引く。形を変えても、次の粒の乱数がずれないようにするため。
        const float u1 = random.NextFloat();
        const float u2 = random.NextFloat();
        const float u3 = random.NextFloat();
        const float around_x = std::cos(u1 * arc);
        const float around_y = std::sin(u1 * arc);

        ParticleShapeSample sample{.position = {}, .direction = FORWARD};
        switch (system.shape_type)
        {
        case ParticleShapeType::Cone:
        case ParticleShapeType::Circle: {
            // 平方根は、面積でむらなく出すため。
            const float ratio = std::sqrt(std::lerp(inner, 1.0f, u2));
            sample.position = {around_x * radius * ratio, around_y * radius * ratio, 0.0f};
            if (system.shape_type == ParticleShapeType::Circle)
            {
                sample.direction = {around_x, around_y, 0.0f};
                break;
            }
            // tan を使わないのは、90 度で値が決まらないため。
            const float outward = std::sin(angle) * ratio;
            sample.direction = NormalizeDirection({around_x * outward, around_y * outward, std::cos(angle)});
            break;
        }
        case ParticleShapeType::Sphere:
        case ParticleShapeType::Hemisphere: {
            const float z = 1.0f - 2.0f * u2;
            const float flat_length = std::sqrt(1.0f - z * z);
            sample.direction = {around_x * flat_length, around_y * flat_length,
                                system.shape_type == ParticleShapeType::Hemisphere ? std::abs(z) : z};
            // 立方根は、体積でむらなく出すため。
            const float distance = radius * std::cbrt(std::lerp(inner * inner * inner, 1.0f, u3));
            sample.position = Multiply(sample.direction, {distance, distance, distance});
            break;
        }
        case ParticleShapeType::Box:
            sample.position = {u1 - 0.5f, u2 - 0.5f, u3 - 0.5f};
            break;
        case ParticleShapeType::Edge:
            sample.position = {radius * (2.0f * u1 - 1.0f), 0.0f, 0.0f};
            sample.direction = {0.0f, 1.0f, 0.0f};
            break;
        }

        const Vector3 scale = Limit(system.shape_scale, PARTICLE_SHAPE_SCALE);
        const DirectX::XMVECTOR rotation = MakeShapeRotation(Limit(system.shape_rotation, PARTICLE_SHAPE_ROTATION));
        return {.position = TransformParticleShapePoint(system, sample.position),
                .direction = Rotate(NormalizeDirection(Multiply(sample.direction, scale)), rotation)};
    }

    Vector3 GetParticleRotationAxis(const ParticleSystem& system, const Vector3& direction, uint32_t seed)
    {
        constexpr float MIN_FLAT_LENGTH = 0.0001f;
        if (system.shape_enabled && system.shape_type == ParticleShapeType::Box)
        {
            // Box の粒は、どれも同じ向きに出る。回り方がそろわないように、軸を粒ごとに変える。
            const float angle = DirectX::XM_2PI * GetParticleRatio(seed, ParticleRandomItem::RotationAxis);
            return {std::cos(angle), std::sin(angle), 0.0f};
        }
        const float length = std::hypot(direction.x, direction.y);
        if (length < MIN_FLAT_LENGTH)
        {
            return FORWARD;
        }
        return {-direction.y / length, direction.x / length, 0.0f};
    }
}
