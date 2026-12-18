#include "pch.h"
#include "Scene/CameraMotionSystem.h"

#include <algorithm>
#include <optional>

#include "Scene/CameraMotionMath.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/VirtualCamera.h"
#include "Scene/VirtualCameraFollow.h"
#include "Scene/VirtualCameraLookAt.h"
#include "Scene/VirtualCameraOrbit.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(VirtualCameraMotionState, ClassId::Script)

    // Orbit Camera と同じく、アニメーションで動いたあとの目標を追う。
    SDENGINE_SYSTEM(CameraMotionSystem, FrameTiming::Simulation, .before = {"TransformSystem"},
                    .after = {"AnimatorSystem"})

    namespace
    {
        // 参照先のワールドの位置。空か、消えたか、LocalToWorld が無ければ空。
        std::optional<Vector3> FindWorldPosition(Scene& scene, const EntityRef& ref)
        {
            if (ref.guid == Guid{})
            {
                return std::nullopt;
            }
            const std::optional<Entity> target = scene.FindEntity(ref.guid);
            if (!target.has_value() || !target->Has<LocalToWorld>())
            {
                return std::nullopt;
            }
            const DirectX::XMFLOAT4X4& matrix = target->Read<LocalToWorld>().matrix;
            return Vector3{matrix._41, matrix._42, matrix._43};
        }

        Vector3 Add(const Vector3& a, const Vector3& b)
        {
            return Vector3{a.x + b.x, a.y + b.y, a.z + b.z};
        }

        // スクリプトが範囲の外に書いた軸を収める。同じ値なら Get しない（世代番号を進めない）。
        VirtualCameraOrbit NormalizeOrbit(Entity entity)
        {
            VirtualCameraOrbit orbit = entity.Read<VirtualCameraOrbit>();
            const float horizontal = WrapAxis(orbit.horizontal_axis, ORBIT_HORIZONTAL_MIN, ORBIT_HORIZONTAL_MAX);
            // min が max より大きい範囲では std::clamp が使えないので、max を min まで上げる。
            const float vertical = std::clamp(orbit.vertical_axis, orbit.vertical_axis_min,
                                              std::max(orbit.vertical_axis_min, orbit.vertical_axis_max));
            const float radial = std::clamp(orbit.radial_axis, ORBIT_RADIAL_MIN, ORBIT_RADIAL_MAX);
            if (horizontal != orbit.horizontal_axis || vertical != orbit.vertical_axis || radial != orbit.radial_axis)
            {
                orbit.horizontal_axis = horizontal;
                orbit.vertical_axis = vertical;
                orbit.radial_axis = radial;
                entity.Get<VirtualCameraOrbit>() = orbit;
            }
            return orbit;
        }
    }

    void CameraMotionSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;

        // ForEach の中では追加できないので、状態の無いものを先に集めてから付ける（再生の最初のフレームだけ）。
        this->missing.clear();
        scene.ForEach<VirtualCamera>([this](Entity entity) {
            if (!entity.Has<VirtualCameraMotionState>())
            {
                this->missing.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->missing)
        {
            scene.FindEntity(guid)->Add(VirtualCameraMotionState{});
        }

        const float delta_seconds = context.time.delta_seconds;
        scene.ForEach<VirtualCamera>([&](Entity entity) {
            if (!entity.Has<Transform>())
            {
                return;
            }
            const VirtualCamera& camera = entity.Read<VirtualCamera>();
            const Transform& current = entity.Read<Transform>();
            Vector3 position = current.local_position;
            Quaternion rotation = current.local_rotation;

            // Cinemachine と同じく位置の動きは 1 つだけ使う。両方あれば回すものを使う。
            const bool has_orbit = entity.Has<VirtualCameraOrbit>();
            const std::optional<VirtualCameraOrbit> orbit =
                has_orbit ? std::optional<VirtualCameraOrbit>(NormalizeOrbit(entity)) : std::nullopt;
            if (has_orbit || entity.Has<VirtualCameraFollow>())
            {
                const std::optional<Vector3> target = FindWorldPosition(scene, camera.tracking_target);
                if (target.has_value())
                {
                    Vector3 goal;
                    Vector3 damping;
                    if (orbit.has_value())
                    {
                        goal = ComputeOrbitalPosition(*target, orbit->target_offset, orbit->radius,
                                                      orbit->horizontal_axis, orbit->vertical_axis, orbit->radial_axis);
                        damping = orbit->position_damping;
                    }
                    else
                    {
                        const VirtualCameraFollow& follow = entity.Read<VirtualCameraFollow>();
                        goal = Add(*target, follow.follow_offset);
                        damping = follow.position_damping;
                    }
                    if (entity.Read<VirtualCameraMotionState>().placed)
                    {
                        position = DampPosition(position, goal, damping, delta_seconds);
                    }
                    else
                    {
                        position = goal;
                        entity.Get<VirtualCameraMotionState>().placed = true;
                    }
                }
            }

            if (entity.Has<VirtualCameraLookAt>())
            {
                const std::optional<Vector3> target = FindWorldPosition(scene, camera.look_at_target);
                if (target.has_value())
                {
                    const Vector3 look_at = Add(*target, entity.Read<VirtualCameraLookAt>().look_at_offset);
                    rotation = LookRotation(position, look_at, rotation);
                }
            }

            // 仮想カメラが根にある前提でローカルに書く。親を持つ仮想カメラを動かすときは、親の逆行列を掛ける。
            if (current.local_position != position || current.local_rotation != rotation)
            {
                Transform& transform = entity.Get<Transform>();
                transform.local_position = position;
                transform.local_rotation = rotation;
            }
        });
    }
}
