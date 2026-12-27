#include <array>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"

using SDEngine::FrameTiming;
using SDEngine::Scene::ScheduleError;
using SDEngine::Tests::MakeDesc;

namespace
{
    using Names = std::vector<std::string>;

    bool Contains(const std::string& text, const std::string& part)
    {
        return text.find(part) != std::string::npos;
    }
}

TEST_CASE("systems are ordered by before/after and then by name")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("Zeta", FrameTiming::Simulation, {}, {}),
        MakeDesc("Alpha", FrameTiming::Simulation, {}, {.after = {"Zeta"}}),
        MakeDesc("Beta", FrameTiming::Simulation, {}, {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"Beta", "Zeta", "Alpha"});
}

TEST_CASE("the order does not depend on the order of the table")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("Beta", FrameTiming::Simulation, {}, {}),
        MakeDesc("Alpha", FrameTiming::Simulation, {}, {.after = {"Zeta"}}),
        MakeDesc("Zeta", FrameTiming::Simulation, {}, {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"Beta", "Zeta", "Alpha"});
}

TEST_CASE("before moves a system in front of its target")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("A", FrameTiming::Simulation, {}, {}),
        MakeDesc("B", FrameTiming::Simulation, {}, {}),
        MakeDesc("Z", FrameTiming::Simulation, {}, {.before = {"A"}}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"B", "Z", "A"});
}

TEST_CASE("system schedule: runs first wins over the name")
{
    const std::array<SDEngine::Scene::SystemDesc, 4> table = {{
        MakeDesc("A", FrameTiming::Initialization, {}, {.after = {"Z"}}),
        MakeDesc("B", FrameTiming::Initialization, {}, {}),
        MakeDesc("Y", FrameTiming::Initialization, {}, {.after = {"Z"}, .runs_first = true}),
        MakeDesc("Z", FrameTiming::Initialization, {}, {.runs_first = true}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Initialization) == Names{"Z", "Y", "A", "B"});
}

TEST_CASE("each stage has its own order")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("P", FrameTiming::Presentation, {}, {}),
        MakeDesc("S", FrameTiming::Simulation, {}, {}),
        MakeDesc("I", FrameTiming::Initialization, {}, {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Initialization) == Names{"I"});
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"S"});
    CHECK(schedule->GetOrder(FrameTiming::Presentation) == Names{"P"});
}

TEST_CASE("a cycle, a missing target and a target in another stage are startup errors naming both systems")
{
    SUBCASE("cycle")
    {
        const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
            MakeDesc("A", FrameTiming::Simulation, {}, {.after = {"B"}}),
            MakeDesc("B", FrameTiming::Simulation, {}, {.after = {"A"}}),
        }};
        const auto schedule = SDEngine::Scene::BuildSchedule(table);
        REQUIRE_FALSE(schedule.has_value());
        CHECK(schedule.error().kind == ScheduleError::Kind::Cycle);
        CHECK(Contains(schedule.error().message, "A"));
        CHECK(Contains(schedule.error().message, "B"));
    }
    SUBCASE("missing target")
    {
        const std::array<SDEngine::Scene::SystemDesc, 1> table = {{
            MakeDesc("A", FrameTiming::Simulation, {}, {.after = {"Nothing"}}),
        }};
        const auto schedule = SDEngine::Scene::BuildSchedule(table);
        REQUIRE_FALSE(schedule.has_value());
        CHECK(schedule.error().kind == ScheduleError::Kind::MissingTarget);
        CHECK(schedule.error().system == "A");
        CHECK(schedule.error().target == "Nothing");
        CHECK(Contains(schedule.error().message, "A"));
        CHECK(Contains(schedule.error().message, "Nothing"));
    }
    SUBCASE("target in another stage")
    {
        const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
            MakeDesc("A", FrameTiming::Simulation, {}, {.after = {"C"}}),
            MakeDesc("C", FrameTiming::Presentation, {}, {}),
        }};
        const auto schedule = SDEngine::Scene::BuildSchedule(table);
        REQUIRE_FALSE(schedule.has_value());
        CHECK(schedule.error().kind == ScheduleError::Kind::TargetInOtherStage);
        CHECK(schedule.error().system == "A");
        CHECK(schedule.error().target == "C");
    }
    SUBCASE("duplicate name")
    {
        const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
            MakeDesc("A", FrameTiming::Simulation, {}, {}),
            MakeDesc("A", FrameTiming::Presentation, {}, {}),
        }};
        const auto schedule = SDEngine::Scene::BuildSchedule(table);
        REQUIRE_FALSE(schedule.has_value());
        CHECK(schedule.error().kind == ScheduleError::Kind::DuplicateName);
    }
}

TEST_CASE("system schedule: runs last goes behind the others")
{
    const std::array<SDEngine::Scene::SystemDesc, 4> table = {{
        MakeDesc("A", FrameTiming::Simulation, {}, {.runs_last = true}),
        MakeDesc("B", FrameTiming::Simulation, {}, {.after = {"A"}}),
        MakeDesc("Y", FrameTiming::Simulation, {}, {.after = {"Z"}}),
        MakeDesc("Z", FrameTiming::Simulation, {}, {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    // 明示の指定（B は A のあと）は、印より優先する。
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"Z", "Y", "A", "B"});
}

TEST_CASE("system schedule: runs first wins over the name")
{
    const std::array<SDEngine::Scene::SystemDesc, 4> table = {{
        MakeDesc("A", FrameTiming::Simulation, {}, {.after = {"Z"}}),
        MakeDesc("B", FrameTiming::Simulation, {}, {}),
        MakeDesc("Y", FrameTiming::Simulation, {}, {.after = {"Z"}, .runs_first = true}),
        MakeDesc("Z", FrameTiming::Simulation, {}, {.runs_first = true}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"Z", "Y", "A", "B"});
}

TEST_CASE("system schedule: first and last marks work together")
{
    const std::array<SDEngine::Scene::SystemDesc, 3> table = {{
        MakeDesc("A", FrameTiming::Simulation, {}, {.runs_last = true}),
        MakeDesc("M", FrameTiming::Simulation, {}, {}),
        MakeDesc("Z", FrameTiming::Simulation, {}, {.runs_first = true}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    CHECK(schedule->GetOrder(FrameTiming::Simulation) == Names{"Z", "M", "A"});
}
