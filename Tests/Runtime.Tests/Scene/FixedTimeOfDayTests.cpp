#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Runtime/CommandLine.h"
#include "Scene/Light.h"
#include "Scene/Scene.h"
#include "Scene/TimeOfDay.h"
#include "Scene/TimeOfDaySystem.h"
#include "Scene/Transform.h"

using SDEngine::Tests::TestGuid;

namespace
{
    namespace Sc = SDEngine::Scene;

    // 太陽のライトと、それを Sun Source に持つ Time Of Day を 1 つずつ置いたシーン。
    struct SunScene
    {
        Sc::Scene scene;
        Sc::Entity light;
        Sc::Entity clock;

        SunScene() : light(*scene.CreateEntity(TestGuid(1))), clock(*scene.CreateEntity(TestGuid(2)))
        {
            this->light.Add(Sc::Transform{});
            Sc::Light data;
            data.type = Sc::LightType::Directional;
            this->light.Add(data);
            Sc::TimeOfDay time_of_day;
            time_of_day.time = 0.5f;
            time_of_day.day_length = 10.0f;
            time_of_day.sun_source = SDEngine::EntityRef{this->light.GetGuid()};
            this->clock.Add(time_of_day);
        }
    };

    SDEngine::Result<SDEngine::CommandLineOptions, std::string> Parse(std::vector<std::string_view> arguments)
    {
        return SDEngine::ParseCommandLine(arguments);
    }

    void Run(Sc::TimeOfDaySystem& system, Sc::Scene& scene, bool playing, float delta)
    {
        Sc::SystemContext context{scene, {delta, 0}, playing};
        system.Update(context);
    }
}

// FR-DEMO-02: --time-of-day で時刻を固定し、再生しても進まない。
TEST_CASE("time of day argument fixes the time and playing does not advance it")
{
    const auto options = Parse({"--scene", "a.scene", "--time-of-day", "0.25", "--play"});
    REQUIRE(options.has_value());
    REQUIRE(options->fixed_time_of_day.has_value());
    CHECK(*options->fixed_time_of_day == doctest::Approx(0.25));

    SunScene sun;
    Sc::SetFixedTimeOfDay(sun.scene, 0.25f);
    CHECK(sun.clock.Read<Sc::TimeOfDay>().time == doctest::Approx(0.25f));

    Sc::TimeOfDaySystem system;
    for (int frame = 0; frame < 120; ++frame)
    {
        Run(system, sun.scene, true, 1.0f / 30.0f);
    }
    CHECK(sun.clock.Read<Sc::TimeOfDay>().time == doctest::Approx(0.25f));
}

// FR-DEMO-02: 固定した時刻に、停止中でも太陽の向きを合わせる（ヘッドレスの静止画は再生しないで描くため）。
TEST_CASE("fixed time of day turns the sun even while stopped")
{
    SunScene sun;
    const SDEngine::Quaternion before = sun.light.Read<Sc::Transform>().local_rotation;
    Sc::SetFixedTimeOfDay(sun.scene, 0.25f);
    Sc::TimeOfDaySystem system;
    Run(system, sun.scene, false, 1.0f / 30.0f);
    const SDEngine::Quaternion after = sun.light.Read<Sc::Transform>().local_rotation;
    const bool changed = before.x != after.x || before.y != after.y || before.z != after.z || before.w != after.w;
    CHECK(changed);
    CHECK(sun.clock.Read<Sc::TimeOfDay>().time == doctest::Approx(0.25f));
}

TEST_CASE("time of day argument outside 0 to 1 is an argument error")
{
    CHECK_FALSE(Parse({"--scene", "a.scene", "--time-of-day", "1.5"}).has_value());
    CHECK_FALSE(Parse({"--scene", "a.scene", "--time-of-day", "-0.1"}).has_value());
    CHECK_FALSE(Parse({"--scene", "a.scene", "--time-of-day", "noon"}).has_value());
    CHECK_FALSE(Parse({"--time-of-day", "0.5"}).has_value());
}
