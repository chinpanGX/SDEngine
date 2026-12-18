#include "pch.h"
#include "Scene/CameraBrainSystem.h"

#include "Scene/Camera.h"
#include "Scene/CameraBrain.h"
#include "Scene/CameraBrainState.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/VirtualCamera.h"

namespace SDEngine::Scene
{
    SDENGINE_RUNTIME_ONLY_COMPONENT(VirtualCameraState, ClassId::Script)
    SDENGINE_RUNTIME_ONLY_COMPONENT(CameraBrainState, ClassId::Script)

    // 仮想カメラの動きのコンポーネントのシステムは、OrbitCameraSystem と同じ並び（AnimatorSystem のあと）に置き、
    // このシステムの after に足す。
    SDENGINE_SYSTEM(CameraBrainSystem, FrameTiming::Simulation, .before = {"TransformSystem"},
                    .after = {"AnimatorSystem"})

    namespace
    {
        struct LiveCamera
        {
            Guid guid;
            int32_t priority = 0;
            uint64_t activation_order = 0;
            Vector3 position;
            Quaternion rotation;
        };

        bool IsActive(Entity entity)
        {
            return !entity.Has<EntityInfo>() || entity.Read<EntityInfo>().is_active;
        }
    }

    void CameraBrainSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;

        // ForEach の中では追加できないので、状態の無いものを先に集めてから付ける（再生の最初のフレームだけ）。
        this->missing_virtual_cameras.clear();
        scene.ForEach<VirtualCamera>([this](Entity entity) {
            if (!entity.Has<VirtualCameraState>())
            {
                this->missing_virtual_cameras.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->missing_virtual_cameras)
        {
            scene.FindEntity(guid)->Add(VirtualCameraState{});
        }
        this->missing_brains.clear();
        scene.ForEach<CameraBrain>([this](Entity entity) {
            if (!entity.Has<CameraBrainState>())
            {
                this->missing_brains.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->missing_brains)
        {
            scene.FindEntity(guid)->Add(CameraBrainState{});
        }

        bool found = false;
        LiveCamera best;
        scene.ForEach<VirtualCamera>([&](Entity entity) {
            const bool active = IsActive(entity);
            const VirtualCameraState& state = entity.Read<VirtualCameraState>();
            if (active != state.was_active)
            {
                // 同じ値なら Get しない（世代番号を進めない）。
                VirtualCameraState& changed = entity.Get<VirtualCameraState>();
                changed.was_active = active;
                if (active)
                {
                    changed.activation_order = ++this->activation_counter;
                }
            }
            if (!active || !entity.Has<Transform>())
            {
                return;
            }
            const int32_t priority = entity.Read<VirtualCamera>().priority;
            const uint64_t order = entity.Read<VirtualCameraState>().activation_order;
            if (found && (priority < best.priority || (priority == best.priority && order < best.activation_order)))
            {
                return;
            }
            // 仮想カメラが根にある前提でローカルの値を使う。親を持つ仮想カメラを使うときは、ワールドの値にする。
            const Transform& transform = entity.Read<Transform>();
            best = LiveCamera{entity.GetGuid(), priority, order, transform.local_position, transform.local_rotation};
            found = true;
        });
        if (!found)
        {
            return;
        }

        const float delta_seconds = context.time.delta_seconds;
        scene.ForEach<CameraBrain>([&](Entity entity) {
            if (!entity.Has<Camera>() || !entity.Has<Transform>())
            {
                return;
            }
            const Transform& current = entity.Read<Transform>();
            CameraBrainState state = entity.Read<CameraBrainState>();
            if (state.live != best.guid)
            {
                const CameraBrain& brain = entity.Read<CameraBrain>();
                // 再生の最初のカメラは補間しない（前のカメラが無い）。
                state.blending = state.live != Guid{} && brain.default_blend_style != CameraBlendStyle::Cut &&
                                 brain.default_blend_time > 0.0f;
                state.blend = BlendDefinition{brain.default_blend_style, brain.default_blend_time};
                state.from_position = current.local_position;
                state.from_rotation = current.local_rotation;
                state.elapsed_seconds = 0.0f;
                state.live = best.guid;
            }
            else if (state.blending)
            {
                state.elapsed_seconds += delta_seconds;
            }

            Vector3 position = best.position;
            Quaternion rotation = best.rotation;
            if (state.blending)
            {
                if (state.elapsed_seconds >= state.blend.time)
                {
                    state.blending = false;
                }
                else
                {
                    const float weight = BlendWeight(state.blend.style, state.elapsed_seconds / state.blend.time);
                    position = LerpPosition(state.from_position, best.position, weight);
                    rotation = SlerpRotation(state.from_rotation, best.rotation, weight);
                }
            }
            entity.Get<CameraBrainState>() = state;

            // Camera が根にある前提でローカルに書く。親を持つ Camera を使うときは、親の逆行列を掛ける。
            if (current.local_position != position || current.local_rotation != rotation)
            {
                Transform& transform = entity.Get<Transform>();
                transform.local_position = position;
                transform.local_rotation = rotation;
            }
        });
    }
}
