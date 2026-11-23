#include <algorithm>

#include <doctest/doctest.h>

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
