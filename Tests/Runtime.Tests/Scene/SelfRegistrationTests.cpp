#include <algorithm>

#include <doctest/doctest.h>

#include "Scene/ComponentRegistry.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemSchedule.h"

TEST_CASE("a system defined only in the test executable is found by self-registration at the specified position")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto transform = std::ranges::find(order, "TransformSystem");
    const auto dummy = std::ranges::find(order, "TestDummySystem");
    REQUIRE(transform != order.end());
    REQUIRE(dummy != order.end());
    CHECK(transform < dummy);
}

TEST_CASE("components and systems added for later features are listed by self-registration")
{
    // 既存の一覧を書き換えずに、各機能のファイルのマクロだけで型情報と実行順に載っていること。
    const auto& components = SDEngine::Scene::ComponentRegistry::Get();
    for (const char* name : {"Light", "Volume", "ReflectionProbe", "Animator", "SkinnedMeshRenderer", "TimeOfDay"})
    {
        CAPTURE(name);
        CHECK(components.Find(name).has_value());
    }

    const auto& systems = SDEngine::Scene::SystemRegistry::Get();
    const auto skinning = systems.Find("SkinningPoseSystem");
    REQUIRE(skinning.has_value());
    CHECK(skinning->get().timing == SDEngine::FrameTiming::Presentation);
    CHECK(skinning->get().run_mode == SDEngine::Scene::SystemRunMode::Always);

    const auto schedule = SDEngine::Scene::BuildSchedule(systems.GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto transform = std::ranges::find(order, "TransformSystem");
    REQUIRE(transform != order.end());
    for (const char* name : {"AnimatorSystem", "TimeOfDaySystem"})
    {
        CAPTURE(name);
        const auto found = std::ranges::find(order, name);
        REQUIRE(found != order.end());
        CHECK(found < transform);
    }
}
