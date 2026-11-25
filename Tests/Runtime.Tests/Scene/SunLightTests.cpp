#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/ReflectionProbe.h"
#include "Scene/RenderSettings.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SunLight.h"
#include "Scene/TimeOfDay.h"

using SDEngine::Tests::TestGuid;
using namespace SDEngine::Scene;

namespace
{
    Entity AddLight(Scene& scene, uint32_t id, LightType type, float intensity, SDEngine::Color color = {1, 1, 1, 1})
    {
        auto entity = scene.CreateEntity(TestGuid(id));
        REQUIRE(entity.has_value());
        entity->Add(Light{.type = type, .color = color, .intensity = intensity});
        return *entity;
    }

    Entity AddTimeOfDay(Scene& scene, uint32_t id, const Entity& sun_source)
    {
        auto entity = scene.CreateEntity(TestGuid(id));
        REQUIRE(entity.has_value());
        entity->Add(TimeOfDay{.sun_source = SDEngine::EntityRef{sun_source.GetGuid()}});
        return *entity;
    }

    // TimeOfDay の警告の件数を数える（ログの受け口を差し替える）。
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
}

// 受け入れ条件（FR-RND-05 の太陽の決め方）
TEST_CASE("ResolveSunLight picks the brightest directional light when no sun source is set")
{
    Scene scene;
    CHECK_FALSE(ResolveSunLight(scene).has_value());
    AddLight(scene, 1, LightType::Directional, 1.0f);
    const Entity bright = AddLight(scene, 2, LightType::Directional, 3.0f);
    AddLight(scene, 3, LightType::Point, 100.0f); // Directional でないものは選ばない
    const auto sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == bright.GetGuid());
}

TEST_CASE("ResolveSunLight compares luminance of intensity times color")
{
    Scene scene;
    // 輝度は 1 * 0.0722 と 0.5 * 0.7152。緑の弱い光の方が明るい。
    AddLight(scene, 1, LightType::Directional, 1.0f, {0, 0, 1, 1});
    const Entity green = AddLight(scene, 2, LightType::Directional, 0.5f, {0, 1, 0, 1});
    const auto sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == green.GetGuid());
}

TEST_CASE("ResolveSunLight prefers the earlier light on a tie and skips disabled lights")
{
    Scene scene;
    const Entity first = AddLight(scene, 1, LightType::Directional, 2.0f);
    AddLight(scene, 2, LightType::Directional, 2.0f);
    auto sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == first.GetGuid());

    Scene other;
    auto off = other.CreateEntity(TestGuid(1));
    off->Add(Light{.enabled = false, .intensity = 10.0f});
    const Entity on = AddLight(other, 2, LightType::Directional, 1.0f);
    auto inactive = other.CreateEntity(TestGuid(3));
    inactive->Add(Light{.intensity = 10.0f});
    inactive->Add(EntityInfo{.is_active = false});
    sun = ResolveSunLight(other);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == on.GetGuid());
}

TEST_CASE("ReflectionProbe has the Unity defaults")
{
    const ReflectionProbe probe;
    CHECK(probe.box_size.x == 10.0f);
    CHECK(probe.box_size.y == 10.0f);
    CHECK(probe.box_size.z == 10.0f);
    CHECK(probe.box_offset.x == 0.0f);
    CHECK_FALSE(probe.box_projection);
}

// 受け入れ条件（FR-LGT-01 の Sun Source）
TEST_CASE("ResolveSunLight uses the sun source even when another light is brighter")
{
    Scene scene;
    const Entity dim = AddLight(scene, 1, LightType::Directional, 1.0f);
    AddLight(scene, 2, LightType::Directional, 3.0f);
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(dim.GetGuid())});
    const auto sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == dim.GetGuid());
}

TEST_CASE("ResolveSunLight falls back to the brightest light when the sun source is dangling or unusable")
{
    Scene scene;
    AddLight(scene, 1, LightType::Directional, 1.0f);
    const Entity bright = AddLight(scene, 2, LightType::Directional, 3.0f);
    const Entity point = AddLight(scene, 3, LightType::Point, 100.0f);

    // 参照先が無い（消えた）。
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(TestGuid(99))});
    auto sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == bright.GetGuid());

    // 参照先が Directional でない。
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(point.GetGuid())});
    sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == bright.GetGuid());

    // 参照先が無効なライト。
    auto off = scene.CreateEntity(TestGuid(4));
    off->Add(Light{.enabled = false, .intensity = 10.0f});
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(off->GetGuid())});
    sun = ResolveSunLight(scene);
    REQUIRE(sun.has_value());
    CHECK(sun->GetGuid() == bright.GetGuid());
}

TEST_CASE("ResolveSunLight resolves a deleted sun source again when the entity comes back")
{
    Scene scene;
    const Entity first = AddLight(scene, 1, LightType::Directional, 1.0f);
    const SDEngine::Guid first_guid = first.GetGuid();
    const Entity bright = AddLight(scene, 2, LightType::Directional, 3.0f);
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(first_guid)});
    scene.DestroyEntity(first);
    CHECK(ResolveSunLight(scene)->GetGuid() == bright.GetGuid());
    AddLight(scene, 1, LightType::Directional, 1.0f);
    CHECK(ResolveSunLight(scene)->GetGuid() == first_guid);
}

// 受け入れ条件（FR-TOD-03 の Sun Source の食い違い。D-TOD-04）
TEST_CASE("a mismatch between the lighting sun source and the time of day sun source is warned once")
{
    Scene scene;
    const Entity lighting_sun = AddLight(scene, 1, LightType::Directional, 1.0f);
    const Entity rotated_sun = AddLight(scene, 2, LightType::Directional, 1.0f);
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(lighting_sun.GetGuid())});
    AddTimeOfDay(scene, 3, rotated_sun);
    WarningCounter log;
    SunSourceMismatchState state;
    for (int frame = 0; frame < 3; ++frame)
    {
        CheckSunSourceMismatch(scene, state);
    }
    CHECK(log.count == 1);
    // 直したら出ない。もう一度ずらすと、また 1 回出る。
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(rotated_sun.GetGuid())});
    CheckSunSourceMismatch(scene, state);
    CHECK(log.count == 1);
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(lighting_sun.GetGuid())});
    CheckSunSourceMismatch(scene, state);
    CHECK(log.count == 2);
}

TEST_CASE("no warning when both sun sources are the same light or there is no time of day")
{
    Scene scene;
    const Entity sun = AddLight(scene, 1, LightType::Directional, 1.0f);
    scene.SetRenderSettings(RenderSettings{.sun_file_id = EntityFileId(sun.GetGuid())});
    WarningCounter log;
    SunSourceMismatchState state;
    CheckSunSourceMismatch(scene, state); // Time Of Day が無い
    AddTimeOfDay(scene, 3, sun);
    CheckSunSourceMismatch(scene, state); // 同じライト
    CHECK(log.count == 0);
}
