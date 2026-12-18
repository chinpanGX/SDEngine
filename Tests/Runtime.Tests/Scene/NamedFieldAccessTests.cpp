#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/Scene.h"
#include "Scene/TimeOfDay.h"
#include "Scene/Transform.h"

using SDEngine::Tests::TestGuid;

namespace
{
    namespace Sc = SDEngine::Scene;

    Sc::Entity AddClock(Sc::Scene& scene, uint32_t guid, float time)
    {
        const Sc::Entity entity = *scene.CreateEntity(TestGuid(guid));
        Sc::TimeOfDay time_of_day;
        time_of_day.time = time;
        entity.Add(time_of_day);
        return entity;
    }
}

TEST_SUITE("NamedFieldAccess")
{
    TEST_CASE("named field access reads and writes a float field of TimeOfDay")
    {
        Sc::Scene scene;
        const Sc::Entity clock = AddClock(scene, 1, 0.25f);

        const std::optional<float> time = Sc::ReadFloatField(clock, "TimeOfDay", "time");
        REQUIRE(time.has_value());
        CHECK(*time == 0.25f);

        // 下限（1 秒）より小さい値も、C++ の代入と同じくそのまま入る。
        CHECK(Sc::WriteFloatField(clock, "TimeOfDay", "dayLength", 0.5f));
        CHECK(clock.Read<Sc::TimeOfDay>().day_length == 0.5f);
        CHECK(clock.Read<Sc::TimeOfDay>().time == 0.25f);
    }

    TEST_CASE("named field access rejects unknown names, missing components and non-float fields of TimeOfDay")
    {
        Sc::Scene scene;
        const Sc::Entity clock = AddClock(scene, 1, 0.25f);
        const Sc::Entity other = *scene.CreateEntity(TestGuid(2));

        CHECK_FALSE(Sc::ReadFloatField(clock, "NoSuchType", "time").has_value());
        CHECK_FALSE(Sc::ReadFloatField(clock, "TimeOfDay", "noSuchField").has_value());
        CHECK_FALSE(Sc::ReadFloatField(clock, "TimeOfDay", "sunSource").has_value());
        CHECK_FALSE(Sc::ReadFloatField(other, "TimeOfDay", "time").has_value());
        CHECK_FALSE(Sc::WriteFloatField(clock, "TimeOfDay", "sunSource", 1.0f));
        CHECK_FALSE(Sc::WriteFloatField(other, "TimeOfDay", "time", 1.0f));
        CHECK(clock.Read<Sc::TimeOfDay>().time == 0.25f);
    }

    TEST_CASE("named field access finds the first TimeOfDay in hierarchy order and collects in added order")
    {
        Sc::Scene scene;
        // 追加の順は second、first。Hierarchy の順は first（根 1 の子）、second（根 2）。
        const Sc::Entity root1 = *scene.CreateEntity(TestGuid(1));
        const Sc::Entity second = AddClock(scene, 2, 0.75f);
        const Sc::Entity first = AddClock(scene, 3, 0.1f);
        REQUIRE(scene.SetParent(first, root1, 0).has_value());

        std::vector<SDEngine::Guid> stack;
        const std::optional<Sc::Entity> found = Sc::FindFirstWithComponent(scene, "TimeOfDay", stack);
        REQUIRE(found.has_value());
        CHECK(found->GetGuid() == first.GetGuid());
        CHECK_FALSE(Sc::FindFirstWithComponent(scene, "NoSuchType", stack).has_value());

        std::vector<Sc::Entity> entities{root1};
        Sc::CollectWithComponent(scene, "TimeOfDay", entities);
        REQUIRE(entities.size() == 2);
        CHECK(entities[0].GetGuid() == second.GetGuid());
        CHECK(entities[1].GetGuid() == first.GetGuid());

        Sc::CollectWithComponent(scene, "NoSuchType", entities);
        CHECK(entities.empty());
    }

    TEST_CASE("named field access returns the minimum of the TimeOfDay day length")
    {
        const std::optional<float> minimum = Sc::FindFloatFieldMin("TimeOfDay", "dayLength");
        REQUIRE(minimum.has_value());
        CHECK(*minimum == Sc::TimeOfDay::MIN_DAY_LENGTH);
        CHECK_FALSE(Sc::FindFloatFieldMin("TimeOfDay", "orbitTilt").has_value());
        CHECK_FALSE(Sc::FindFloatFieldMin("NoSuchType", "dayLength").has_value());
    }

    TEST_CASE("named field access fixes the TimeOfDay time on every entity and on the scene")
    {
        Sc::Scene scene;
        const Sc::Entity a = AddClock(scene, 1, 0.1f);
        const Sc::Entity b = AddClock(scene, 2, 0.9f);
        CHECK_FALSE(scene.GetFixedFloatField("TimeOfDay", "time").has_value());

        Sc::SetFixedFloatField(scene, "TimeOfDay", "time", 0.25f);

        CHECK(a.Read<Sc::TimeOfDay>().time == 0.25f);
        CHECK(b.Read<Sc::TimeOfDay>().time == 0.25f);
        const std::optional<float> fixed = scene.GetFixedFloatField("TimeOfDay", "time");
        REQUIRE(fixed.has_value());
        CHECK(*fixed == 0.25f);
        CHECK_FALSE(scene.GetFixedFloatField("TimeOfDay", "dayLength").has_value());

        // 同じ名前にもう一度固定すると、値が替わる。
        Sc::SetFixedFloatField(scene, "TimeOfDay", "time", 0.5f);
        CHECK(*scene.GetFixedFloatField("TimeOfDay", "time") == 0.5f);
    }
}
