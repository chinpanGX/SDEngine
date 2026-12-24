#include "../Scripts/TimeOfDay.h"
#include "Core/Math.h"
#include "DemoTestHelpers.h"
#include "Scene/ScriptTest.h"
#include "Scene/Transform.h"

using namespace SDEngine;
using SDEngine::Scene::TimeOfDay;
using SDEngine::Scene::Transform;

namespace
{
    // ライトの前の向き。回転 × +Z。
    Float3 Forward(const Quaternion& q)
    {
        return {2.0f * (q.x * q.z + q.w * q.y), 2.0f * (q.y * q.z - q.w * q.x), 1.0f - 2.0f * (q.x * q.x + q.y * q.y)};
    }
}

SDENGINE_PLAY_TEST(TimeOfDayAdvancesByDayLength, "Assets/Tests/Scenes/TimeOfDayTest.scene")
{
    const auto clock = FindFirst<TimeOfDay>(ctx.GetScene());
    SDENGINE_CHECK(clock.has_value());
    if (!clock.has_value())
    {
        return;
    }
    ctx.Step(60);
    SDENGINE_CHECK_NEAR(clock->Read<TimeOfDay>().time, 0.5f + 1.0f / 60.0f, 1e-5f);
}

SDENGINE_PLAY_TEST(TimeOfDayWrapsAtMidnight, "Assets/Tests/Scenes/TimeOfDayTest.scene")
{
    const auto clock = FindFirst<TimeOfDay>(ctx.GetScene());
    SDENGINE_CHECK(clock.has_value());
    if (!clock.has_value())
    {
        return;
    }
    clock->Get<TimeOfDay>().time = 0.99f;
    ctx.Step(60);
    SDENGINE_CHECK_NEAR(clock->Read<TimeOfDay>().time, 0.99f + 1.0f / 60.0f - 1.0f, 1e-5f);
}

SDENGINE_PLAY_TEST(TimeOfDayTurnsSunSource, "Assets/Tests/Scenes/TimeOfDayTest.scene")
{
    const auto clock = FindFirst<TimeOfDay>(ctx.GetScene());
    SDENGINE_CHECK(clock.has_value());
    if (!clock.has_value())
    {
        return;
    }
    const auto sun = ctx.GetScene().FindEntity(clock->Read<TimeOfDay>().sun_source.guid);
    SDENGINE_CHECK(sun.has_value());
    if (!sun.has_value())
    {
        return;
    }

    // 東の地平。光は西（−X）へ向かう。
    clock->Get<TimeOfDay>().time = 0.25f;
    ctx.Step(1);
    const Float3 sunrise = Forward(sun->Read<Transform>().local_rotation);
    SDENGINE_CHECK_NEAR(sunrise.x, -1.0f, 0.01f);
    SDENGINE_CHECK_NEAR(sunrise.y, 0.0f, 0.01f);
    SDENGINE_CHECK_NEAR(sunrise.z, 0.0f, 0.01f);

    // 南中。軌道の傾き 35 度の分だけ、真下から傾く（−cos 35°、sin 35°）。
    clock->Get<TimeOfDay>().time = 0.5f;
    ctx.Step(1);
    const Float3 noon = Forward(sun->Read<Transform>().local_rotation);
    SDENGINE_CHECK_NEAR(noon.x, 0.0f, 0.01f);
    SDENGINE_CHECK_NEAR(noon.y, -0.8192f, 0.01f);
    SDENGINE_CHECK_NEAR(noon.z, 0.5736f, 0.01f);
}
