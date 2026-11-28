#include "pch.h"
#include "Scene/OrbitCameraSystem.h"

#include <optional>
#include <span>

#include "Core/Log.h"
#include "Scene/Animator.h"
#include "Scene/Camera.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/OrbitCamera.h"
#include "Scene/OrbitCameraMath.h"
#include "Scene/OrbitCameraState.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(OrbitCameraState, ClassId::Script)

    SDENGINE_SYSTEM(OrbitCameraSystem, FrameTiming::Simulation, .before = {"TransformSystem"},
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

        // 中心 = Target（空なら最初の Animator）のワールドの位置 + 上へ pivot_height。決まらなければ空。
        // 中心の決め方を変えるときは、ここだけを変える。
        std::optional<Float3> FindOrbitCenter(Scene& scene, const OrbitCamera& orbit,
                                              const std::optional<Entity>& first_animator,
                                              const OrbitSettings& settings)
        {
            const std::optional<Entity> target =
                orbit.target.guid == Guid{} ? first_animator : scene.FindEntity(orbit.target.guid);
            if (!target.has_value() || !target->Has<LocalToWorld>())
            {
                return std::nullopt;
            }
            const DirectX::XMFLOAT4X4& matrix = target->Read<LocalToWorld>().matrix;
            return Float3{matrix._41, matrix._42 + settings.pivot_height, matrix._43};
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
            if (!entity.Has<Camera>() || !entity.Has<Transform>())
            {
                return;
            }
            const OrbitCamera& orbit = entity.Read<OrbitCamera>();
            if (orbit.target.guid == Guid{} && !searched)
            {
                first_animator = FindFirstAnimator(scene, this->stack);
                searched = true;
            }
            const std::optional<Float3> center = FindOrbitCenter(scene, orbit, first_animator, settings);
            if (!center.has_value())
            {
                no_center = true;
                return;
            }

            const Transform& current = entity.Read<Transform>();
            OrbitCameraState state = entity.Read<OrbitCameraState>();
            if (!state.initialized)
            {
                const Vector3& position = current.local_position;
                state.angles = ComputeInitialOrbit({position.x, position.y, position.z}, *center, settings);
                state.initialized = true;
            }
            state.angles = ApplyOrbitInput(state.angles, drag, wheel, settings);
            entity.Get<OrbitCameraState>() = state;

            // shortcut: カメラが根にある前提でローカルに書く。親を持つカメラを回すときは、親の逆行列を掛ける。
            const OrbitTransform placed = ComputeOrbitTransform(*center, state.angles);
            // 同じ値なら Get しない（世代番号を進めない）。
            if (current.local_position != placed.position || current.local_rotation != placed.rotation)
            {
                Transform& transform = entity.Get<Transform>();
                transform.local_position = placed.position;
                transform.local_rotation = placed.rotation;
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
