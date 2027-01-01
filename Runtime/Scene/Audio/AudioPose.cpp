#include "pch.h"
#include "Scene/Audio/AudioPose.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <optional>

#include <DirectXMath.h>

#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // Scene::SetParent は輪を作らない。壊れた階層で、たどるのが終わらなくなるのを防ぐためだけの上限。
        constexpr uint32_t MAX_PARENT_DEPTH = 1024;
        constexpr int32_t UP_ROW = 1;
        constexpr int32_t FORWARD_ROW = 2;
        constexpr int32_t POSITION_ROW = 3;

        [[nodiscard]] DirectX::XMFLOAT4X4 MakeLocalMatrix(Entity entity)
        {
            if (!entity.Has<Transform>())
            {
                return LocalToWorld{}.matrix;
            }
            const Transform& transform = entity.Read<Transform>();
            return ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position);
        }

        [[nodiscard]] DirectX::XMFLOAT4X4 GetWorldMatrix(Scene& scene, Entity entity)
        {
            if (entity.Has<LocalToWorld>())
            {
                return entity.Read<LocalToWorld>().matrix;
            }
            DirectX::XMFLOAT4X4 world = MakeLocalMatrix(entity);
            for (uint32_t depth = 0; depth < MAX_PARENT_DEPTH && entity.Has<Parent>(); ++depth)
            {
                const std::optional<Entity> parent = scene.FindEntity(entity.Read<Parent>().parent);
                if (!parent.has_value())
                {
                    break;
                }
                // 親の行列は、その先の親を全部含んでいる。
                if (parent->Has<LocalToWorld>())
                {
                    return MultiplyMatrices(world, parent->Read<LocalToWorld>().matrix);
                }
                world = MultiplyMatrices(world, MakeLocalMatrix(*parent));
                entity = *parent;
            }
            return world;
        }

        [[nodiscard]] Vector3 GetRow(const DirectX::XMFLOAT4X4& matrix, int32_t row)
        {
            return Vector3{matrix.m[row][0], matrix.m[row][1], matrix.m[row][2]};
        }

        // 長さが 0 か、有限でなければ、fallback。
        [[nodiscard]] Vector3 NormalizeOr(double x, double y, double z, const Vector3& fallback)
        {
            const double length = std::hypot(x, y, z);
            if (!std::isfinite(length) || length <= 0.0)
            {
                return fallback;
            }
            return Vector3{static_cast<float>(x / length), static_cast<float>(y / length),
                           static_cast<float>(z / length)};
        }

        [[nodiscard]] double Dot(const Vector3& axis, double x, double y, double z)
        {
            return static_cast<double>(axis.x) * x + static_cast<double>(axis.y) * y + static_cast<double>(axis.z) * z;
        }
    }

    AudioListenerPose GetAudioListenerPose(Scene& scene, Entity listener)
    {
        const DirectX::XMFLOAT4X4 world = GetWorldMatrix(scene, listener);
        const AudioListenerPose default_pose;
        const Vector3 up_row = GetRow(world, UP_ROW);
        const Vector3 forward_row = GetRow(world, FORWARD_ROW);
        AudioListenerPose pose;
        pose.position = GetRow(world, POSITION_ROW);
        pose.up = NormalizeOr(up_row.x, up_row.y, up_row.z, default_pose.up);
        pose.forward = NormalizeOr(forward_row.x, forward_row.y, forward_row.z, default_pose.forward);
        // 右は、上と前から求める。逆立ちの Audio Listener で、左右が入れ替わる。
        const double up_x = pose.up.x;
        const double up_y = pose.up.y;
        const double up_z = pose.up.z;
        const double forward_x = pose.forward.x;
        const double forward_y = pose.forward.y;
        const double forward_z = pose.forward.z;
        pose.right = NormalizeOr(up_y * forward_z - up_z * forward_y, up_z * forward_x - up_x * forward_z,
                                 up_x * forward_y - up_y * forward_x, default_pose.right);
        return pose;
    }

    Vector3 GetAudioSourcePosition(Scene& scene, Entity source)
    {
        return GetRow(GetWorldMatrix(scene, source), POSITION_ROW);
    }

    AudioSpatialState ComputeAudioSpatialState(const AudioSource& source, const AudioListenerPose& listener,
                                               const Vector3& source_position,
                                               const AudioVelocityTracker& listener_velocity,
                                               const AudioVelocityTracker& source_velocity)
    {
        // float の差と 2 乗は、大きな座標で無限大になる。
        const double x = static_cast<double>(source_position.x) - static_cast<double>(listener.position.x);
        const double y = static_cast<double>(source_position.y) - static_cast<double>(listener.position.y);
        const double z = static_cast<double>(source_position.z) - static_cast<double>(listener.position.z);
        const double distance = std::hypot(x, y, z);
        AudioSpatialState state;
        if (!std::isfinite(distance))
        {
            state.rolloff = 0.0f;
            state.gains = ComputeSpreadGains(Vector3{}, source.spread);
            return state;
        }
        state.rolloff = ComputeRolloff(source, static_cast<float>(std::min(distance, static_cast<double>(FLT_MAX))));
        if (distance <= 0.0)
        {
            state.gains = ComputeSpreadGains(Vector3{}, source.spread);
            return state;
        }
        // 左右は向きだけで決まる。長さ 1 にしてから渡すと、float に収まる。
        state.gains = ComputeSpreadGains(Vector3{static_cast<float>(Dot(listener.right, x, y, z) / distance),
                                                 static_cast<float>(Dot(listener.up, x, y, z) / distance),
                                                 static_cast<float>(Dot(listener.forward, x, y, z) / distance)},
                                         source.spread);
        if (!listener_velocity.HasJumped() && !source_velocity.HasJumped())
        {
            const double listener_speed = Dot(listener_velocity.GetVelocity(), x, y, z) / distance;
            const double source_speed = -Dot(source_velocity.GetVelocity(), x, y, z) / distance;
            state.pitch = ComputeDopplerPitch(GetDopplerStrength(source), static_cast<float>(listener_speed),
                                              static_cast<float>(source_speed));
        }
        return state;
    }
}
