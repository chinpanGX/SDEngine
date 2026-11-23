#include <algorithm>
#include <cmath>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/TimeOfDay.h"
#include "Scene/TimeOfDayMath.h"
#include "Scene/TimeOfDaySystem.h"
#include "Scene/Transform.h"

using SDEngine::Tests::TestGuid;

namespace
{
    namespace Sc = SDEngine::Scene;

    // 警告の件数を数える（ログの受け口を差し替える。FR-EDT-12）。
    class WarningCounter
    {
      public:
        WarningCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning && entry.category == "TimeOfDay")
                {
                    ++this->count;
                }
            });
        }
        ~WarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
        WarningCounter(const WarningCounter&) = delete;
        WarningCounter& operator=(const WarningCounter&) = delete;
        int count = 0;

      private:
        SDEngine::LogSinkHandle handle{};
    };

    Sc::Entity AddLight(Sc::Scene& scene, uint32_t id, Sc::LightType type)
    {
        Sc::Entity entity = *scene.CreateEntity(TestGuid(id));
        entity.Add(Sc::Transform{});
        Sc::Light light;
        light.type = type;
        entity.Add(light);
        return entity;
    }

    Sc::Entity AddClock(Sc::Scene& scene, uint32_t id, const Sc::Entity& light, float time)
    {
        Sc::Entity entity = *scene.CreateEntity(TestGuid(id));
        Sc::TimeOfDay data;
        data.time = time;
        data.sun_source = SDEngine::EntityRef{light.GetGuid()};
        entity.Add(data);
        return entity;
    }

    // システムを 1 フレーム回す。警告の状態は system が持つので、複数フレームは同じ system で回す。
    void Run(Sc::TimeOfDaySystem& system, Sc::Scene& scene, bool playing, float delta = 1.0f)
    {
        Sc::SystemContext context{scene, {delta, 0}, playing};
        system.Update(context);
    }

    SDEngine::Float3 Forward(const SDEngine::Quaternion& q)
    {
        return {2.0f * (q.x * q.z + q.w * q.y), 2.0f * (q.y * q.z - q.w * q.x), 1.0f - 2.0f * (q.x * q.x + q.y * q.y)};
    }

    // forward と -s の差の最大成分。
    float MaxAbsDifferenceToNegated(const SDEngine::Float3& forward, const SDEngine::Float3& s)
    {
        return std::max({std::abs(forward.x + s.x), std::abs(forward.y + s.y), std::abs(forward.z + s.z)});
    }
}

TEST_CASE("while playing the system advances time and points the sun source's +Z along -s")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    const auto light = AddLight(scene, 1, Sc::LightType::Directional);
    const auto clock = AddClock(scene, 2, light, 0.5f);
    Run(system, scene, true, 12.0f); // 12 / 120 = 0.1
    const float time = clock.Read<Sc::TimeOfDay>().time;
    CHECK(time == doctest::Approx(0.6f).epsilon(1e-4));
    const SDEngine::Float3 later = Sc::ComputeSunDirection(time, 35.0f);
    CHECK(MaxAbsDifferenceToNegated(Forward(light.Read<Sc::Transform>().local_rotation), later) <= 1e-5f);
}

TEST_CASE("while stopped the system neither advances time nor writes the sun source (editor is the only writer)")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    const auto light = AddLight(scene, 1, Sc::LightType::Directional);
    const auto clock = AddClock(scene, 2, light, 0.5f);
    const auto before = light.Read<Sc::Transform>().local_rotation;
    Run(system, scene, false, 12.0f);
    CHECK(clock.Read<Sc::TimeOfDay>().time == 0.5f);
    CHECK(light.Read<Sc::Transform>().local_rotation == before);
}

TEST_CASE("the scene digest does not change while stopped, so DigestCheck keeps matching")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    const auto light = AddLight(scene, 1, Sc::LightType::Directional);
    AddClock(scene, 2, light, 0.5f);
    const Sc::SceneDigest before = Sc::ComputeSceneDigest(scene, nullptr, nullptr);
    for (int frame = 0; frame < 3; ++frame)
    {
        Run(system, scene, false, 12.0f);
    }
    CHECK(Sc::ComputeSceneDigest(scene, nullptr, nullptr) == before);
}

TEST_CASE("a parented sun source gets a local rotation that cancels the parent's rotation")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    Sc::Entity parent = *scene.CreateEntity(TestGuid(10));
    Sc::Transform parent_transform;
    parent_transform.local_rotation = {0.0f, 0.70710678f, 0.0f, 0.70710678f}; // Y 軸まわりに 90 度
    parent.Add(parent_transform);
    const auto light = AddLight(scene, 1, Sc::LightType::Directional);
    REQUIRE(scene.SetParent(light, parent, 0).has_value());
    AddClock(scene, 2, light, 0.3f);
    Run(system, scene, true, 0.0f);

    // ワールドの前方 = 子の前方を親で回したもの。Y 軸まわり 90 度（左手系）: (x, y, z) -> (z, y, -x)。
    const SDEngine::Float3 local_forward = Forward(light.Read<Sc::Transform>().local_rotation);
    const SDEngine::Float3 world_forward{local_forward.z, local_forward.y, -local_forward.x};
    CHECK(MaxAbsDifferenceToNegated(world_forward, Sc::ComputeSunDirection(0.3f, 35.0f)) <= 1e-5f);
}

TEST_CASE("only the first time of day in hierarchy order is used and a warning is logged once")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    const auto light_a = AddLight(scene, 1, Sc::LightType::Directional);
    const auto light_b = AddLight(scene, 2, Sc::LightType::Directional);
    // 根の並びは作った順。clock_a が先なので、light_a だけが回る。
    AddClock(scene, 3, light_a, 0.5f);
    AddClock(scene, 4, light_b, 0.25f);

    WarningCounter counter;
    for (int frame = 0; frame < 3; ++frame)
    {
        Run(system, scene, true, 0.0f);
    }
    CHECK(light_a.Read<Sc::Transform>().local_rotation != Sc::Transform{}.local_rotation);
    CHECK(light_b.Read<Sc::Transform>().local_rotation == Sc::Transform{}.local_rotation);
    CHECK(counter.count == 1);
}

TEST_CASE("a sun source that is not a directional light is left unchanged and warned once")
{
    Sc::Scene scene;
    Sc::TimeOfDaySystem system;
    auto light = AddLight(scene, 1, Sc::LightType::Point);
    AddClock(scene, 2, light, 0.5f);
    WarningCounter counter;
    for (int frame = 0; frame < 3; ++frame)
    {
        Run(system, scene, true, 0.0f);
    }
    CHECK(light.Read<Sc::Transform>().local_rotation == Sc::Transform{}.local_rotation);
    CHECK(counter.count == 1);

    // Directional に替えると回り始める
    light.Get<Sc::Light>().type = Sc::LightType::Directional;
    Run(system, scene, true, 0.0f);
    CHECK(light.Read<Sc::Transform>().local_rotation != Sc::Transform{}.local_rotation);
}
