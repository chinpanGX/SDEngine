#include "pch.h"
#include "Scene/TimeOfDaySystem.h"

#include <DirectXMath.h>

#include "Core/Log.h"
#include "Scene/Entity.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/TimeOfDay.h"
#include "Scene/TimeOfDayMath.h"
#include "Scene/Transform.h"

namespace SDEngine::Scene
{
    namespace
    {
        DirectX::XMVECTOR Load(const Quaternion& q)
        {
            return DirectX::XMVectorSet(q.x, q.y, q.z, q.w);
        }

        // 親のワールドの回転（Transform を持たない親は回転なし。スケールは無視する）。
        DirectX::XMVECTOR ParentWorldRotation(Scene& scene, const Entity& entity)
        {
            using namespace DirectX;
            XMVECTOR accumulated = XMQuaternionIdentity();
            Entity current = entity;
            while (current.Has<Parent>())
            {
                const std::optional<Entity> parent = scene.FindEntity(current.Read<Parent>().parent);
                if (!parent.has_value())
                {
                    break;
                }
                if (parent->Has<Transform>())
                {
                    // 行ベクトルの規約: 子の回転を先に、親の回転をあとに適用する。
                    accumulated = XMQuaternionMultiply(accumulated, Load(parent->Read<Transform>().local_rotation));
                }
                current = *parent;
            }
            return accumulated;
        }
    }

    std::optional<Entity> FindFirstTimeOfDay(Scene& scene, std::vector<Guid>& stack)
    {
        // Hierarchy の順（根から深さ優先）で、最初の Time Of Day を探す。
        std::optional<Entity> clock;
        stack.clear();
        stack.reserve(scene.GetEntityCount());
        const std::span<const Guid> roots = scene.GetRootGuids();
        for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        {
            stack.push_back(*it);
        }
        while (!stack.empty() && !clock.has_value())
        {
            const Guid guid = stack.back();
            stack.pop_back();
            const std::optional<Entity> found = scene.FindEntity(guid);
            if (!found.has_value())
            {
                continue;
            }
            if (found->Has<TimeOfDay>())
            {
                clock = found;
                break;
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
        return clock;
    }

    void SetFixedTimeOfDay(Scene& scene, float time)
    {
        scene.ForEach<TimeOfDay>([time](Entity entity) { entity.Get<TimeOfDay>().time = time; });
        scene.SetFixedTimeOfDay(time);
    }

    void TimeOfDaySystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;

        CheckSunSourceMismatch(scene, this->sun_mismatch); // 停止中も出す
        const std::optional<Entity> clock = FindFirstTimeOfDay(scene, this->stack);
        if (!clock.has_value())
        {
            return;
        }

        uint32_t count = 0;
        scene.ForEach<TimeOfDay>([&count](Entity) { ++count; });
        if (count > 1 && !this->warned_multiple)
        {
            LogWarning("TimeOfDay", "Time Of Day が 2 つ以上ある。Hierarchy の順で最初の 1 つだけを使う");
        }
        this->warned_multiple = count > 1;

        const std::optional<float> fixed = scene.GetFixedTimeOfDay();
        if (fixed.has_value())
        {
            // 時刻の固定（--time-of-day。FR-DEMO-02）はヘッドレスの実行だけが使う。再生しても進めず、
            // 停止中でも太陽の向きを合わせる（エディタの digest は関係しない）。
            clock->Get<TimeOfDay>().time = *fixed;
        }
        else if (!context.is_playing)
        {
            // 停止中のワールドのドキュメント由来の値（ライトの回転）の書き手はエディタの命令だけ。
            // ここで書くと digest が合わず、全体の送り直しがくり返される。エディタが時刻の変更と一緒に回転を送る。
            return;
        }
        else
        {
            TimeOfDay& advancing = clock->Get<TimeOfDay>();
            advancing.time = AdvanceTimeOfDay(advancing.time, context.time.delta_seconds, advancing.day_length);
        }
        const TimeOfDay data = clock->Read<TimeOfDay>();

        const std::optional<Entity> light = scene.FindEntity(data.sun_source.guid);
        if (!light.has_value() || !light->Has<Transform>())
        {
            return;
        }
        const bool directional = light->Has<Light>() && light->Read<Light>().type == LightType::Directional;
        if (!directional && !this->warned_not_directional)
        {
            LogWarning("TimeOfDay", "Sun Source が Directional Light でない。向きを変えない");
        }
        this->warned_not_directional = !directional;
        if (!directional)
        {
            return;
        }

        using namespace DirectX;
        const Quaternion world = ComputeSunLightRotation(ComputeSunDirection(data.time, data.orbit_tilt));
        // ワールドの回転 = ローカル × 親なので、ローカル = ワールド × 親の逆。
        const XMVECTOR local = XMQuaternionNormalize(
            XMQuaternionMultiply(Load(world), XMQuaternionInverse(ParentWorldRotation(scene, *light))));
        XMFLOAT4 stored;
        XMStoreFloat4(&stored, local);
        light->Get<Transform>().local_rotation = Quaternion{stored.x, stored.y, stored.z, stored.w};
    }

    // 停止中の編集も画面に出すので Always。ワールド行列に今のフレームの向きを入れるため、TransformSystem
    // の前。
    SDENGINE_SYSTEM(TimeOfDaySystem, FrameTiming::Simulation, .before = {"TransformSystem"},
                    .run_mode = SystemRunMode::Always)
}
