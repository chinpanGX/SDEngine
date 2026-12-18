#include "OrbitCameraSystem.h"

#include <optional>
#include <span>

#include "Core/Log.h"
#include "Scene/Animator.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "OrbitCamera.h"
#include "OrbitCameraMath.h"
#include "OrbitCameraState.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/VirtualCamera.h"
#include "Scene/VirtualCameraOrbit.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(OrbitCameraState, ClassId::Script)

    // 書いた軸を、同じフレームの CameraMotionSystem が使う。
    SDENGINE_SYSTEM(OrbitCameraSystem, FrameTiming::Simulation, .before = {"CameraMotionSystem", "TransformSystem"},
                    .after = {"AnimatorSystem"})

    namespace
    {
        // Hierarchy の順（根から深さ優先）で、最初の Animator を持つエンティティ。
        std::optional<Entity> FindFirstAnimator(Scene& scene, std::vector<Guid>& stack)
        {
            stack.clear();
            stack.reserve(scene.GetEntityCount());
            const std::span<const Guid> roots = scene.GetRootGuids();
            for (auto it = roots.rbegin(); it != roots.rend(); ++it)
            {
                stack.push_back(*it);
            }
            while (!stack.empty())
            {
                const Guid guid = stack.back();
                stack.pop_back();
                const std::optional<Entity> found = scene.FindEntity(guid);
                if (!found.has_value())
                {
                    continue;
                }
                if (found->Has<Animator>())
                {
                    return found;
                }
                if (found->Has<Children>())
                {
                    const std::vector<Guid>& children = found->Read<Children>().children;
                    for (auto it = children.rbegin(); it != children.rend(); ++it)
                    {
                        stack.push_back(*it);
                    }
                }
            }
            return std::nullopt;
        }

        // 中心 = target のワールドの位置 + offset。target が無いか、LocalToWorld が無ければ空。
        std::optional<Float3> FindOrbitCenter(const std::optional<Entity>& target, const Vector3& offset)
        {
            if (!target.has_value() || !target->Has<LocalToWorld>())
            {
                return std::nullopt;
            }
            const DirectX::XMFLOAT4X4& matrix = target->Read<LocalToWorld>().matrix;
            return Float3{matrix._41 + offset.x, matrix._42 + offset.y, matrix._43 + offset.z};
        }
    }

    void OrbitCameraSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        const OrbitSettings settings;

        // ForEach の中では追加できないので、状態の無いカメラを先に集めてから付ける（再生の最初のフレームだけ）。
        this->missing.clear();
        scene.ForEach<OrbitCamera>([this](Entity entity) {
            if (!entity.Has<OrbitCameraState>())
            {
                this->missing.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->missing)
        {
            scene.FindEntity(guid)->Add(OrbitCameraState{});
        }

        const PlayInput* input = context.play_input;
        const Int2 drag = input != nullptr && input->right_button ? input->mouse_delta : Int2{};
        const float wheel = input != nullptr ? input->wheel_steps : 0.0f;

        // Target が空のカメラが出たときに 1 回だけ探す。
        std::optional<Entity> first_animator;
        bool searched = false;
        bool no_center = false;
        scene.ForEach<OrbitCamera>([&](Entity entity) {
            if (!entity.Has<VirtualCamera>() || !entity.Has<VirtualCameraOrbit>() || !entity.Has<Transform>())
            {
                return;
            }
            const OrbitCamera& orbit = entity.Read<OrbitCamera>();
            if (orbit.target.guid == Guid{} && !searched)
            {
                first_animator = FindFirstAnimator(scene, this->stack);
                searched = true;
            }
            const std::optional<Entity> target =
                orbit.target.guid == Guid{} ? first_animator : scene.FindEntity(orbit.target.guid);

            // 仮想カメラの追う先と向く先を Target に合わせる。Target が決まらないときも書いて、前の Target を
            // 追い続けないようにする（指す先が無ければ、CameraMotionSystem は Transform を書かない）。
            // 同じ値なら Get しない（世代番号を進めない）。
            const Guid target_guid = target.has_value() ? target->GetGuid() : orbit.target.guid;
            const VirtualCamera& camera = entity.Read<VirtualCamera>();
            if (camera.tracking_target.guid != target_guid || camera.look_at_target.guid != target_guid)
            {
                VirtualCamera& written = entity.Get<VirtualCamera>();
                written.tracking_target.guid = target_guid;
                written.look_at_target.guid = target_guid;
            }

            const VirtualCameraOrbit& axes = entity.Read<VirtualCameraOrbit>();
            const std::optional<Float3> center = FindOrbitCenter(target, axes.target_offset);
            if (!center.has_value())
            {
                no_center = true;
                return;
            }

            // 今の角度と距離は、回すコンポーネントの軸から読む（Inspector で変えた値もそのまま使う）。
            OrbitAngles angles{
                .yaw_degrees = axes.horizontal_axis, .pitch_degrees = axes.vertical_axis, .distance = axes.radius};
            if (!entity.Read<OrbitCameraState>().initialized)
            {
                const Vector3& position = entity.Read<Transform>().local_position;
                angles = ComputeInitialOrbit({position.x, position.y, position.z}, *center, settings);
                entity.Get<OrbitCameraState>().initialized = true;
            }
            angles = ApplyOrbitInput(angles, drag, wheel, settings);
            if (axes.horizontal_axis != angles.yaw_degrees || axes.vertical_axis != angles.pitch_degrees ||
                axes.radius != angles.distance)
            {
                VirtualCameraOrbit& written = entity.Get<VirtualCameraOrbit>();
                written.horizontal_axis = angles.yaw_degrees;
                written.vertical_axis = angles.pitch_degrees;
                written.radius = angles.distance;
            }
        });

        if (no_center && !this->warned_no_center)
        {
            LogWarning("OrbitCamera",
                       "Orbit Camera の中心が決まらない（Target が無く、Animator も無い）。カメラを動かさない");
        }
        this->warned_no_center = no_center;
    }
}
