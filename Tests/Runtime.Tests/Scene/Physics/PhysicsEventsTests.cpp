#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/PhysicsManagerFile.h"
#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/FrameTiming.h"
#include "Core/Reflection/FieldJson.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/System.h"

namespace
{
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;

    using Types = std::vector<PhysicsEventType>;

    constexpr float TOLERANCE = 0.001f;
    constexpr PhysicsEventType ENTER = PhysicsEventType::Enter;
    constexpr PhysicsEventType STAY = PhysicsEventType::Stay;
    constexpr PhysicsEventType EXIT = PhysicsEventType::Exit;

    enum class Kind
    {
        Static,
        Dynamic,
        Kinematic
    };

    // 一覧の写し。接触点の並びは、次の刻みで書き換わるので、一緒に写す。
    struct CollisionCopy
    {
        CollisionEvent event;
        std::vector<ContactPoint> contacts;
    };

    struct Recorded
    {
        std::vector<CollisionCopy> collisions;
        std::vector<TriggerEvent> triggers;

        [[nodiscard]] Types CollisionTypes() const
        {
            Types types;
            for (const CollisionCopy& collision : this->collisions)
            {
                types.push_back(collision.event.type);
            }
            return types;
        }

        [[nodiscard]] Types TriggerTypes() const
        {
            Types types;
            for (const TriggerEvent& trigger : this->triggers)
            {
                types.push_back(trigger.type);
            }
            return types;
        }

        [[nodiscard]] size_t Count(PhysicsEventType type) const
        {
            return static_cast<size_t>(std::ranges::count(this->CollisionTypes(), type) +
                                       std::ranges::count(this->TriggerTypes(), type));
        }
    };

    [[nodiscard]] Recorded ReadEvents(Scene& scene)
    {
        Recorded recorded;
        for (const CollisionEvent& event : GetCollisionEvents(scene))
        {
            recorded.collisions.push_back(CollisionCopy{event, {event.contacts.begin(), event.contacts.end()}});
        }
        const std::span<const TriggerEvent> triggers = GetTriggerEvents(scene);
        recorded.triggers.assign(triggers.begin(), triggers.end());
        return recorded;
    }

    // 3 つの段階で読んだ一覧。
    struct EventLog
    {
        Recorded initial;
        // FixedUpdate で読んだ一覧。1 刻みに 1 つ。
        std::vector<Recorded> fixed;
        // Simulation で読んだ一覧。フレームごとに書き換える。
        Recorded frame;
        // Initialization で、一覧を読む前に呼ぶ。
        std::function<void(SystemContext&)> on_initialization;
    };

    struct CallbackSystem final : ISystem
    {
        explicit CallbackSystem(std::function<void(SystemContext&)> callback) : function(std::move(callback))
        {
        }

        void Update(SystemContext& context) override
        {
            this->function(context);
        }

        std::function<void(SystemContext&)> function;
    };

    [[nodiscard]] SystemDesc MakeProbe(const char* name, SDEngine::FrameTiming timing,
                                       std::function<void(SystemContext&)> function)
    {
        SystemDesc desc;
        desc.name = name;
        desc.timing = timing;
        desc.run_mode = SystemRunMode::Always;
        desc.factory = [function] { return std::make_unique<CallbackSystem>(function); };
        return desc;
    }

    [[nodiscard]] std::vector<SystemDesc> MakeProbes(const std::shared_ptr<EventLog>& log)
    {
        return {MakeProbe("EventProbeInitialization", SDEngine::FrameTiming::Initialization,
                          [log](SystemContext& context) {
                              if (log->on_initialization)
                              {
                                  log->on_initialization(context);
                              }
                              log->initial = ReadEvents(context.scene);
                          }),
                MakeProbe("EventProbeFixedUpdate", SDEngine::FrameTiming::FixedUpdate,
                          [log](SystemContext& context) { log->fixed.push_back(ReadEvents(context.scene)); }),
                MakeProbe("EventProbeSimulation", SDEngine::FrameTiming::Simulation,
                          [log](SystemContext& context) { log->frame = ReadEvents(context.scene); })};
    }

    // 重力も減衰も無い Rigidbody。
    [[nodiscard]] Rigidbody MakeFree(bool is_kinematic = false)
    {
        return Rigidbody{.mass = 1.0f, .angular_damping = 0.0f, .use_gravity = false, .is_kinematic = is_kinematic};
    }

    // 位置と回転の 6 つを固定した Dynamic の Rigidbody。
    [[nodiscard]] Rigidbody MakeFrozen()
    {
        Rigidbody rigidbody = MakeFree();
        rigidbody.freeze_position_x = true;
        rigidbody.freeze_position_y = true;
        rigidbody.freeze_position_z = true;
        rigidbody.freeze_rotation_x = true;
        rigidbody.freeze_rotation_y = true;
        rigidbody.freeze_rotation_z = true;
        return rigidbody;
    }

    class EventScene : public PhysicsTestScene
    {
      public:
        explicit EventScene(const std::shared_ptr<EventLog>& shared = std::make_shared<EventLog>())
            : PhysicsTestScene(MakeProbes(shared)), log(shared)
        {
        }

        Entity AddShape(const std::string& name, const Vector3& position, Kind kind, bool is_trigger = false,
                        const Vector3& size = {1.0f, 1.0f, 1.0f})
        {
            const Entity entity = this->Create(name, position);
            BoxCollider collider;
            collider.is_trigger = is_trigger;
            collider.size = size;
            entity.Add(collider);
            if (kind != Kind::Static)
            {
                entity.Add(MakeFree(kind == Kind::Kinematic));
            }
            return entity;
        }

        // 1 刻みの 1 フレームを回して、Simulation で読んだ一覧を返す。
        [[nodiscard]] Recorded StepOnce()
        {
            this->Step();
            return this->log->frame;
        }

        [[nodiscard]] RigidbodyControl Control(Entity entity)
        {
            return RigidbodyControl(this->GetScene(), entity);
        }

        std::shared_ptr<EventLog> log;
    };

    [[nodiscard]] Vector3 Negate(const Vector3& value)
    {
        return {-value.x, -value.y, -value.z};
    }

    // 床と箱を、box_is_first の順で作る。先に作ったほうの GUID が小さい。
    struct FloorAndBox
    {
        Entity floor;
        Entity box;
    };

    [[nodiscard]] FloorAndBox AddFloorAndBox(EventScene& test, bool box_is_first, const Vector3& position,
                                             const Rigidbody& rigidbody)
    {
        const auto add_box = [&] {
            const Entity box = test.Create("Box", position);
            box.Add(BoxCollider{});
            box.Add(rigidbody);
            return box;
        };
        if (box_is_first)
        {
            const Entity box = add_box();
            return {test.AddFloor(), box};
        }
        const Entity floor = test.AddFloor();
        return {floor, add_box()};
    }
}

TEST_CASE("physics events: every pair of kinds")
{
    struct KindDesc
    {
        Kind kind;
        bool is_trigger;
    };
    constexpr std::array<KindDesc, 6> KINDS{{{Kind::Static, false},
                                             {Kind::Dynamic, false},
                                             {Kind::Kinematic, false},
                                             {Kind::Static, true},
                                             {Kind::Dynamic, true},
                                             {Kind::Kinematic, true}}};
    for (size_t first = 0; first < KINDS.size(); ++first)
    {
        for (size_t second = first; second < KINDS.size(); ++second)
        {
            CAPTURE(first);
            CAPTURE(second);
            const KindDesc& a = KINDS[first];
            const KindDesc& b = KINDS[second];
            EventScene test;
            test.AddShape("A", {}, a.kind, a.is_trigger);
            test.AddShape("B", {0.95f, 0.0f, 0.0f}, b.kind, b.is_trigger);
            const Recorded recorded = test.StepOnce();

            const bool has_trigger = a.is_trigger || b.is_trigger;
            const bool has_rigidbody = a.kind != Kind::Static || b.kind != Kind::Static;
            const bool has_dynamic = a.kind == Kind::Dynamic || b.kind == Kind::Dynamic;
            CHECK(recorded.CollisionTypes() == (!has_trigger && has_dynamic ? Types{ENTER} : Types{}));
            CHECK(recorded.TriggerTypes() == (has_trigger && has_rigidbody ? Types{ENTER, STAY} : Types{}));
        }
    }
}

TEST_CASE("physics events: a fully frozen body still collides")
{
    EventScene test;
    const Entity frozen = test.Create("Frozen", {});
    frozen.Add(BoxCollider{});
    frozen.Add(MakeFrozen());
    const Entity other = test.Create("Other", {0.95f, 0.0f, 0.0f});
    other.Add(BoxCollider{});
    SUBCASE("a static box")
    {
    }
    SUBCASE("a kinematic box")
    {
        other.Add(MakeFree(true));
    }
    SUBCASE("a fully frozen box")
    {
        other.Add(MakeFrozen());
    }
    for (const PhysicsEventType expected : {ENTER, STAY, STAY})
    {
        const Recorded recorded = test.StepOnce();
        CHECK(recorded.CollisionTypes() == Types{expected});
        CHECK(recorded.triggers.empty());
    }
    test.Local(frozen).local_position = {-5.0f, 0.0f, 0.0f};
    CHECK(test.StepOnce().CollisionTypes() == Types{EXIT});
}

TEST_CASE("physics events: colliders of one body and disabled layers are silent")
{
    EventScene test;
    SDEngine::Asset::PhysicsManagerSettings settings;
    settings.layer_collision_matrix[8] &= ~(1u << 9);
    settings.layer_collision_matrix[9] &= ~(1u << 8);
    test.GetRunner().SetPhysicsSettings(settings);

    const Entity body = test.AddShape("Body", {}, Kind::Dynamic);
    const Entity child = test.CreateChild(body, "Child", {0.25f, 0.0f, 0.0f});
    BoxCollider trigger;
    trigger.is_trigger = true;
    child.Add(trigger);

    const auto add_pair = [&test](float x, bool is_trigger) {
        const Entity moving = test.AddShape("Moving", {x, 0.0f, 0.0f}, Kind::Dynamic);
        moving.Get<EntityInfo>().layer = 8;
        const Entity fixed = test.AddShape("Fixed", {x + 0.95f, 0.0f, 0.0f}, Kind::Static, is_trigger);
        fixed.Get<EntityInfo>().layer = 9;
    };
    add_pair(10.0f, true);
    add_pair(20.0f, false);

    for (int step = 0; step < 3; ++step)
    {
        const Recorded recorded = test.StepOnce();
        CHECK(recorded.collisions.empty());
        CHECK(recorded.triggers.empty());
    }
}

TEST_CASE("physics events: a collision enters, stays and exits")
{
    EventScene test;
    test.AddShape("Wall", {}, Kind::Static);
    const Entity box = test.AddShape("Box", {1.1f, 0.0f, 0.0f}, Kind::Dynamic);
    test.Control(box).SetLinearVelocity({-1.0f, 0.0f, 0.0f});

    std::vector<Types> steps;
    int enter_step = -1;
    for (int step = 0; step < 40 && enter_step < 0; ++step)
    {
        steps.push_back(test.StepOnce().CollisionTypes());
        if (steps.back() == Types{ENTER})
        {
            enter_step = step;
        }
    }
    REQUIRE(enter_step >= 0);
    for (int step = 0; step < 5; ++step)
    {
        steps.push_back(test.StepOnce().CollisionTypes());
    }
    test.SetVelocity(box, {1.0f, 0.0f, 0.0f});
    for (int step = 0; step < 20; ++step)
    {
        steps.push_back(test.StepOnce().CollisionTypes());
    }

    int exit_step = -1;
    size_t enter_count = 0;
    size_t exit_count = 0;
    for (size_t step = 0; step < steps.size(); ++step)
    {
        enter_count += static_cast<size_t>(std::ranges::count(steps[step], ENTER));
        exit_count += static_cast<size_t>(std::ranges::count(steps[step], EXIT));
        if (steps[step] == Types{EXIT})
        {
            exit_step = static_cast<int>(step);
        }
    }
    CHECK(enter_count == 1);
    CHECK(exit_count == 1);
    REQUIRE(exit_step > enter_step);
    for (int step = 0; step < static_cast<int>(steps.size()); ++step)
    {
        CAPTURE(step);
        const bool is_touching = step > enter_step && step < exit_step;
        if (step != enter_step && step != exit_step)
        {
            CHECK(steps[static_cast<size_t>(step)] == (is_touching ? Types{STAY} : Types{}));
        }
    }
}

TEST_CASE("physics events: a trigger enters, stays and exits")
{
    EventScene test;
    test.AddShape("Trigger", {}, Kind::Static, true);
    const Entity box = test.AddShape("Box", {-1.25f, 0.0f, 0.0f}, Kind::Dynamic);
    test.Control(box).SetLinearVelocity({5.0f, 0.0f, 0.0f});
    for (int step = 1; step <= 27; ++step)
    {
        CAPTURE(step);
        const Recorded recorded = test.StepOnce();
        Types expected;
        if (step == 4)
        {
            expected = {ENTER, STAY};
        }
        else if (step > 4 && step <= 23)
        {
            expected = {STAY};
        }
        else if (step == 24)
        {
            expected = {EXIT};
        }
        CHECK(recorded.TriggerTypes() == expected);
        CHECK(recorded.collisions.empty());
    }
    CHECK(IsNear(test.GetVelocity(box).linear, {5.0f, 0.0f, 0.0f}, TOLERANCE));
}

TEST_CASE("physics events: a collision has contacts and a velocity")
{
    for (const bool box_is_first : {true, false})
    {
        CAPTURE(box_is_first);
        EventScene test;
        const FloorAndBox pair = AddFloorAndBox(test, box_is_first, {0.0f, 0.6f, 0.0f}, MakeFree());
        test.Control(pair.box).SetLinearVelocity({0.0f, -1.0f, 0.0f});
        const Vector3 up{0.0f, 1.0f, 0.0f};

        std::optional<CollisionCopy> enter;
        for (int step = 0; step < 10 && !enter.has_value(); ++step)
        {
            const Recorded recorded = test.StepOnce();
            if (!recorded.collisions.empty())
            {
                REQUIRE(recorded.CollisionTypes() == Types{ENTER});
                enter = recorded.collisions[0];
            }
        }
        REQUIRE(enter.has_value());
        CHECK(enter->event.entity_a == (box_is_first ? pair.box : pair.floor).GetGuid());
        CHECK(enter->event.entity_b == (box_is_first ? pair.floor : pair.box).GetGuid());
        REQUIRE(enter->contacts.size() == 4);
        const std::array<Vector3, 4> expected{
            {{-0.5f, 0.0f, -0.5f}, {-0.5f, 0.0f, 0.5f}, {0.5f, 0.0f, -0.5f}, {0.5f, 0.0f, 0.5f}}};
        for (size_t index = 0; index < expected.size(); ++index)
        {
            CAPTURE(index);
            CHECK(IsNear(enter->contacts[index].point, expected[index], TOLERANCE));
            CHECK(IsNear(enter->contacts[index].normal, box_is_first ? up : Negate(up), TOLERANCE));
        }
        CHECK(IsNear(enter->event.relative_velocity, box_is_first ? up : Negate(up), TOLERANCE));

        test.SetVelocity(pair.box, {0.0f, 5.0f, 0.0f});
        std::optional<CollisionCopy> exit;
        for (int step = 0; step < 5 && !exit.has_value(); ++step)
        {
            const Recorded recorded = test.StepOnce();
            if (recorded.CollisionTypes() == Types{EXIT})
            {
                exit = recorded.collisions[0];
            }
        }
        REQUIRE(exit.has_value());
        CHECK(exit->contacts.empty());
        const Vector3 leaving{0.0f, -5.0f, 0.0f};
        CHECK(IsNear(exit->event.relative_velocity, box_is_first ? leaving : Negate(leaving), TOLERANCE));
    }
}

TEST_CASE("physics events: the relative velocity is the one at the start of the step")
{
    int mode = 0;
    SUBCASE("gravity")
    {
        mode = 1;
    }
    SUBCASE("an angular velocity")
    {
        mode = 2;
    }
    SUBCASE("a force")
    {
        mode = 3;
    }
    SUBCASE("an impulse")
    {
        mode = 4;
    }
    for (const bool box_is_first : {true, false})
    {
        CAPTURE(box_is_first);
        EventScene test;
        Rigidbody rigidbody = MakeFree();
        rigidbody.use_gravity = mode == 1;
        const FloorAndBox pair = AddFloorAndBox(test, box_is_first, {0.0f, 0.51f, 0.0f}, rigidbody);
        RigidbodyControl control = test.Control(pair.box);
        control.SetLinearVelocity({0.0f, -1.0f, 0.0f});
        if (mode == 2)
        {
            control.SetAngularVelocity({0.0f, 0.0f, 1.0f});
        }
        else if (mode == 3)
        {
            control.AddForce({50.0f, 0.0f, 0.0f}, ForceMode::Force);
        }
        else if (mode == 4)
        {
            control.AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        }
        const float sign = box_is_first ? 1.0f : -1.0f;

        Recorded recorded = test.StepOnce();
        REQUIRE(recorded.CollisionTypes() == Types{ENTER});
        CHECK(IsNear(recorded.collisions[0].event.relative_velocity, {0.0f, sign, 0.0f}, TOLERANCE));
        if (mode != 1)
        {
            continue;
        }
        test.SetVelocity(pair.box, {0.0f, 5.0f, 0.0f});
        recorded = test.StepOnce();
        REQUIRE(recorded.CollisionTypes() == Types{STAY});
        CHECK(IsNear(recorded.collisions[0].event.relative_velocity, {0.0f, -5.0f * sign, 0.0f}, TOLERANCE));
        recorded = test.StepOnce();
        REQUIRE(recorded.CollisionTypes() == Types{EXIT});
        CHECK(IsNear(recorded.collisions[0].event.relative_velocity, {0.0f, -4.8038f * sign, 0.0f}, TOLERANCE));
    }
}

TEST_CASE("physics events: a gap below 0.02 is a collision")
{
    bool is_frozen = false;
    SUBCASE("a dynamic box")
    {
    }
    SUBCASE("a fully frozen box")
    {
        is_frozen = true;
    }
    for (const bool is_near : {true, false})
    {
        CAPTURE(is_near);
        EventScene test;
        static_cast<void>(
            AddFloorAndBox(test, true, {0.0f, is_near ? 0.519f : 0.521f, 0.0f}, is_frozen ? MakeFrozen() : MakeFree()));
        const Recorded recorded = test.StepOnce();
        CHECK(recorded.CollisionTypes() == (is_near ? Types{ENTER} : Types{}));
    }
}

TEST_CASE("physics events: a fast body hits a thin wall once")
{
    bool is_trigger = false;
    SUBCASE("a wall")
    {
    }
    SUBCASE("a trigger")
    {
        is_trigger = true;
    }
    EventScene test;
    test.AddShape("Wall", {}, Kind::Static, is_trigger, {0.1f, 4.0f, 4.0f});
    const Entity box = test.Create("Box", {-3.0f, 0.0f, 0.0f});
    box.Add(BoxCollider{});
    Rigidbody rigidbody = MakeFree();
    rigidbody.collision_detection = CollisionDetectionMode::Continuous;
    box.Add(rigidbody);
    test.Control(box).SetLinearVelocity({100.0f, 0.0f, 0.0f});

    size_t enter_count = 0;
    size_t exit_count = 0;
    for (int step = 1; step <= 5; ++step)
    {
        CAPTURE(step);
        const Recorded recorded = test.StepOnce();
        CHECK(recorded.triggers.empty());
        if (is_trigger)
        {
            CHECK(recorded.collisions.empty());
        }
        else if (step == 2)
        {
            CHECK(recorded.CollisionTypes() == Types{ENTER});
        }
        enter_count += recorded.Count(ENTER);
        exit_count += recorded.Count(EXIT);
    }
    if (is_trigger)
    {
        CHECK(IsNear(test.GetVelocity(box).linear, {100.0f, 0.0f, 0.0f}, TOLERANCE));
    }
    else
    {
        CHECK(enter_count == 1);
        CHECK(exit_count == 0);
        CHECK(test.World(box).x < 0.0f);
    }
}

TEST_CASE("physics events: the number of contacts matches the shape")
{
    constexpr float DEPTH = 0.01f;
    constexpr float HALF_DIAGONAL = 0.70710678f;
    EventScene test;
    std::optional<Entity> shape;
    size_t expected = 0;
    bool has_floor = true;
    const auto add_box = [&](const Vector3& position, const Quaternion& rotation, const Rigidbody& rigidbody) {
        shape = test.Create("Shape", position, rotation);
        shape->Add(BoxCollider{});
        shape->Add(rigidbody);
    };
    SUBCASE("a box")
    {
        add_box({0.0f, 0.5f - DEPTH, 0.0f}, {}, MakeFree());
        expected = 4;
    }
    SUBCASE("a box turned 45 degrees around Y")
    {
        add_box({0.0f, 0.5f - DEPTH, 0.0f}, AxisAngle({0.0f, 1.0f, 0.0f}, 45.0f), MakeFree());
        expected = 4;
    }
    SUBCASE("a fully frozen box")
    {
        add_box({0.0f, 0.5f - DEPTH, 0.0f}, {}, MakeFrozen());
        expected = 4;
    }
    SUBCASE("a box standing on an edge")
    {
        add_box({0.0f, HALF_DIAGONAL - DEPTH, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f), MakeFree());
        expected = 2;
    }
    SUBCASE("a fully frozen box standing on an edge")
    {
        add_box({0.0f, HALF_DIAGONAL - DEPTH, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f), MakeFrozen());
        expected = 2;
    }
    SUBCASE("a sphere")
    {
        shape = test.Create("Shape", {0.0f, 0.5f - DEPTH, 0.0f});
        shape->Add(SphereCollider{});
        shape->Add(MakeFree());
        expected = 1;
    }
    SUBCASE("a standing capsule")
    {
        shape = test.Create("Shape", {0.0f, 1.0f - DEPTH, 0.0f});
        shape->Add(CapsuleCollider{.height = 2.0f});
        shape->Add(MakeFree());
        expected = 1;
    }
    SUBCASE("a lying capsule")
    {
        shape = test.Create("Shape", {0.0f, 0.5f - DEPTH, 0.0f});
        shape->Add(CapsuleCollider{.height = 2.0f, .direction = CapsuleDirection::XAxis});
        shape->Add(MakeFree());
        expected = 2;
    }
    SUBCASE("a box on a shifted box")
    {
        add_box({0.5f, 1.0f - DEPTH, 0.25f}, {}, MakeFree());
        test.AddShape("Base", {}, Kind::Static);
        has_floor = false;
        expected = 4;
    }
    if (has_floor)
    {
        static_cast<void>(test.AddFloor());
    }
    REQUIRE(test.StepOnce().CollisionTypes() == Types{ENTER});
    const Recorded recorded = test.StepOnce();
    REQUIRE(recorded.CollisionTypes() == Types{STAY});
    // 形を先に作ったので、形が a。法線は、床から形への向き。
    CHECK(recorded.collisions[0].event.entity_a == shape->GetGuid());
    CHECK(recorded.collisions[0].contacts.size() == expected);
    for (const ContactPoint& contact : recorded.collisions[0].contacts)
    {
        CHECK(IsNear(contact.normal, {0.0f, 1.0f, 0.0f}, TOLERANCE));
    }
}

TEST_CASE("physics events: each collider pair is one event")
{
    EventScene test;
    const Entity floor = test.AddFloor();
    const Entity body = test.Create("Body", {0.0f, 0.5f, 0.0f});
    body.Add(MakeFree());
    Guid first;
    Guid second;
    SUBCASE("two child boxes")
    {
        const Entity left = test.CreateChild(body, "Left", {-1.0f, 0.0f, 0.0f});
        left.Add(BoxCollider{});
        const Entity right = test.CreateChild(body, "Right", {1.0f, 0.0f, 0.0f});
        right.Add(BoxCollider{});
        first = left.GetGuid();
        second = right.GetGuid();
    }
    SUBCASE("a box and a sphere on one entity")
    {
        body.Add(BoxCollider{});
        body.Add(SphereCollider{});
        first = body.GetGuid();
        second = body.GetGuid();
    }
    const Recorded recorded = test.StepOnce();
    REQUIRE(recorded.CollisionTypes() == Types{ENTER, ENTER});
    // 床を先に作ったので、床が a。
    for (const CollisionCopy& collision : recorded.collisions)
    {
        CHECK(collision.event.entity_a == floor.GetGuid());
        CHECK(collision.event.collider_a == floor.GetGuid());
        CHECK(collision.event.entity_b == body.GetGuid());
    }
    CHECK(recorded.collisions[0].event.collider_b == first);
    CHECK(recorded.collisions[1].event.collider_b == second);
}

TEST_CASE("physics events: two steps in one frame")
{
    EventScene test;
    test.AddShape("Trigger", {}, Kind::Static, true);
    test.AddShape("Box", {0.25f, 0.0f, 0.0f}, Kind::Dynamic);

    test.RunFrame(0.02f);
    CHECK(test.log->initial.Count(ENTER) + test.log->initial.Count(STAY) == 0);
    CHECK(test.log->frame.TriggerTypes() == Types{ENTER, STAY});

    test.log->fixed.clear();
    test.RunFrame(0.041f);
    CHECK(test.log->initial.triggers.empty());
    REQUIRE(test.log->fixed.size() == 2);
    CHECK(test.log->fixed[0].TriggerTypes() == Types{ENTER, STAY});
    CHECK(test.log->fixed[1].TriggerTypes() == Types{STAY});
    REQUIRE(test.log->frame.TriggerTypes() == Types{STAY, STAY});
    CHECK(test.log->frame.triggers[0].step == 0);
    CHECK(test.log->frame.triggers[1].step == 1);

    test.log->fixed.clear();
    test.RunFrame(0.004f);
    CHECK(test.log->fixed.empty());
    CHECK(test.log->initial.triggers.empty());
    CHECK(test.log->frame.triggers.empty());
    CHECK(test.log->frame.collisions.empty());
}

TEST_CASE("physics events: a sleeping body is silent until it leaves")
{
    EventScene test;
    const Entity floor = test.AddFloor();
    SUBCASE("a static floor")
    {
    }
    SUBCASE("a fully frozen floor")
    {
        floor.Add(MakeFrozen());
    }
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step();
    for (int step = 0; step < 200 && !test.Control(box).IsSleeping(); ++step)
    {
        test.Step();
    }
    REQUIRE(test.Control(box).IsSleeping());
    for (int step = 0; step < 10; ++step)
    {
        const Recorded recorded = test.StepOnce();
        CHECK(recorded.collisions.empty());
    }
    test.Control(box).WakeUp();
    for (int step = 0; step < 2; ++step)
    {
        CHECK(test.StepOnce().CollisionTypes() == Types{STAY});
    }
    test.SetVelocity(box, {0.0f, 5.0f, 0.0f});
    size_t exit_count = 0;
    size_t enter_count = 0;
    for (int step = 0; step < 5; ++step)
    {
        const Recorded recorded = test.StepOnce();
        exit_count += recorded.Count(EXIT);
        enter_count += recorded.Count(ENTER);
    }
    CHECK(exit_count == 1);
    CHECK(enter_count == 0);
}

TEST_CASE("physics events: a sleeping body keeps its trigger stay")
{
    EventScene test;
    const Entity trigger = test.AddShape("Trigger", {}, Kind::Static, true);
    const Entity box = test.AddShape("Box", {0.25f, 0.0f, 0.0f}, Kind::Dynamic);
    test.Step();
    test.Control(box).Sleep();
    for (int step = 0; step < 3; ++step)
    {
        CHECK(test.StepOnce().TriggerTypes() == Types{STAY});
    }
    test.Local(trigger).local_position = {50.0f, 0.0f, 0.0f};
    CHECK(test.StepOnce().TriggerTypes() == Types{EXIT});
    CHECK(test.Control(box).IsSleeping());
}

TEST_CASE("physics events: removing a collider does not exit")
{
    enum class Removal
    {
        Disable,
        Deactivate,
        Destroy,
        RemoveCollider,
        RemoveRigidbody
    };
    for (const bool is_trigger : {false, true})
    {
        for (const Removal removal : {Removal::Disable, Removal::Deactivate, Removal::Destroy, Removal::RemoveCollider,
                                      Removal::RemoveRigidbody})
        {
            CAPTURE(is_trigger);
            CAPTURE(static_cast<int>(removal));
            EventScene test;
            if (is_trigger)
            {
                test.AddShape("Trigger", {0.0f, 0.5f, 0.0f}, Kind::Static, true);
            }
            else
            {
                static_cast<void>(test.AddFloor());
            }
            const Entity box = test.AddShape("Box", {0.0f, 0.5f, 0.0f}, Kind::Dynamic);
            const Guid box_guid = box.GetGuid();
            test.Step(2);
            const Recorded before = test.log->frame;
            REQUIRE(before.Count(STAY) == 1);

            switch (removal)
            {
            case Removal::Disable:
                box.Get<BoxCollider>().enabled = false;
                break;
            case Removal::Deactivate:
                box.Get<EntityInfo>().is_active = false;
                break;
            case Removal::Destroy:
                test.GetScene().DestroyEntity(box);
                break;
            case Removal::RemoveCollider:
                box.Remove<BoxCollider>();
                break;
            case Removal::RemoveRigidbody:
                box.Remove<Rigidbody>();
                break;
            }
            for (int step = 0; step < 2; ++step)
            {
                const Recorded recorded = test.StepOnce();
                CHECK(recorded.Count(EXIT) == 0);
                CHECK(recorded.Count(ENTER) == 0);
            }
            if (removal == Removal::Destroy)
            {
                // 前に読んだ一覧の GUID は、消えたエンティティを指す。引いても落ちない。
                const Guid a = is_trigger ? before.triggers[0].entity_a : before.collisions[0].event.entity_a;
                const Guid b = is_trigger ? before.triggers[0].entity_b : before.collisions[0].event.entity_b;
                CHECK((a == box_guid || b == box_guid));
                CHECK_FALSE(test.GetScene().FindEntity(box_guid).has_value());
            }
            if (removal == Removal::Disable)
            {
                box.Get<BoxCollider>().enabled = true;
                const Recorded recorded = test.StepOnce();
                CHECK(recorded.Count(ENTER) == 1);
                CHECK(recorded.Count(EXIT) == 0);
            }
        }
    }
}

TEST_CASE("physics events: other changes exit")
{
    enum class Change
    {
        Move,
        Layer,
        ToggleTrigger
    };
    for (const bool is_trigger : {false, true})
    {
        for (const Change change : {Change::Move, Change::Layer, Change::ToggleTrigger})
        {
            CAPTURE(is_trigger);
            CAPTURE(static_cast<int>(change));
            EventScene test;
            const Entity other =
                is_trigger ? test.AddShape("Trigger", {0.0f, 0.5f, 0.0f}, Kind::Static, true) : test.AddFloor();
            other.Get<EntityInfo>().layer = 9;
            // 床には、少しめり込ませる。箱を Trigger にしたときに、重なっているようにするため。
            const Entity box = test.AddShape("Box", {0.0f, is_trigger ? 0.5f : 0.49f, 0.0f}, Kind::Dynamic);
            box.Get<EntityInfo>().layer = 8;
            test.Step(2);
            REQUIRE(test.log->frame.Count(STAY) == 1);

            switch (change)
            {
            case Change::Move:
                test.Local(box).local_position = {0.0f, 50.0f, 0.0f};
                break;
            case Change::Layer: {
                SDEngine::Asset::PhysicsManagerSettings settings;
                settings.layer_collision_matrix[8] &= ~(1u << 9);
                settings.layer_collision_matrix[9] &= ~(1u << 8);
                test.GetRunner().SetPhysicsSettings(settings);
                break;
            }
            case Change::ToggleTrigger:
                // Collision の組は、箱を Trigger にする。Trigger の組は、相手を Trigger でなくする。
                (is_trigger ? other : box).Get<BoxCollider>().is_trigger = !is_trigger;
                break;
            }
            const Recorded recorded = test.StepOnce();
            const Types exits{EXIT};
            const Types none;
            if (change != Change::ToggleTrigger)
            {
                CHECK(recorded.CollisionTypes() == (is_trigger ? none : exits));
                CHECK(recorded.TriggerTypes() == (is_trigger ? exits : none));
            }
            else if (is_trigger)
            {
                CHECK(recorded.TriggerTypes() == exits);
                CHECK(recorded.CollisionTypes() == Types{ENTER});
            }
            else
            {
                CHECK(recorded.CollisionTypes() == exits);
                CHECK(recorded.TriggerTypes() == Types{ENTER, STAY});
            }
        }
    }
}

TEST_CASE("physics events: turning a collider off and on enters again")
{
    enum class Toggle
    {
        OwnEnabled,
        OtherEnabled,
        OwnActive,
        ParentActive,
        OtherActive,
        OwnCollider
    };
    for (const bool is_trigger : {false, true})
    {
        for (const Toggle toggle : {Toggle::OwnEnabled, Toggle::OtherEnabled, Toggle::OwnActive, Toggle::ParentActive,
                                    Toggle::OtherActive, Toggle::OwnCollider})
        {
            for (const bool uses_query : {false, true})
            {
                CAPTURE(is_trigger);
                CAPTURE(static_cast<int>(toggle));
                CAPTURE(uses_query);
                EventScene test;
                const Entity other =
                    is_trigger ? test.AddShape("Trigger", {0.0f, 0.5f, 0.0f}, Kind::Static, true, {4.0f, 4.0f, 4.0f})
                               : test.AddFloor();
                const Entity parent = test.Create("Parent", {});
                const Entity box = test.CreateChild(parent, "Box", {0.0f, 0.5f, 0.0f});
                box.Add(BoxCollider{});
                box.Add(MakeFree());
                test.Step();
                const Vector3 velocity{is_trigger ? 1.0f : 0.0f, 0.0f, 0.0f};
                test.SetVelocity(box, velocity);
                test.Step();
                REQUIRE(test.log->frame.Count(STAY) == 1);

                const auto apply = [&](bool value) {
                    switch (toggle)
                    {
                    case Toggle::OwnEnabled:
                        box.Get<BoxCollider>().enabled = value;
                        break;
                    case Toggle::OtherEnabled:
                        other.Get<BoxCollider>().enabled = value;
                        break;
                    case Toggle::OwnActive:
                        box.Get<EntityInfo>().is_active = value;
                        break;
                    case Toggle::ParentActive:
                        parent.Get<EntityInfo>().is_active = value;
                        break;
                    case Toggle::OtherActive:
                        other.Get<EntityInfo>().is_active = value;
                        break;
                    case Toggle::OwnCollider:
                        if (value)
                        {
                            box.Add(BoxCollider{});
                        }
                        else
                        {
                            box.Remove<BoxCollider>();
                        }
                        break;
                    }
                };
                apply(false);
                if (uses_query)
                {
                    static_cast<void>(Raycast(test.GetScene(), {0.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f}));
                }
                apply(true);

                Recorded recorded = test.StepOnce();
                CHECK(recorded.CollisionTypes() == (is_trigger ? Types{} : Types{ENTER}));
                CHECK(recorded.TriggerTypes() == (is_trigger ? Types{ENTER, STAY} : Types{}));
                recorded = test.StepOnce();
                CHECK(recorded.CollisionTypes() == (is_trigger ? Types{} : Types{STAY}));
                CHECK(recorded.TriggerTypes() == (is_trigger ? Types{STAY} : Types{}));
                if (is_trigger)
                {
                    CHECK(IsNear(test.GetVelocity(box).linear, velocity, TOLERANCE));
                }
            }
        }
    }
}

TEST_CASE("physics events: turning a collider off and on wakes the body")
{
    EventScene test;
    const Entity floor = test.AddFloor();
    const Entity box = test.AddShape("Box", {0.0f, 0.5f, 0.0f}, Kind::Dynamic);
    Entity toggled = box;
    SUBCASE("the box")
    {
    }
    SUBCASE("the floor")
    {
        toggled = floor;
    }
    test.Step(2);
    test.Control(box).Sleep();
    test.Step(2);
    REQUIRE(test.Control(box).IsSleeping());
    CHECK(test.log->frame.collisions.empty());

    toggled.Get<BoxCollider>().enabled = false;
    toggled.Get<BoxCollider>().enabled = true;
    CHECK(test.StepOnce().CollisionTypes() == Types{ENTER});
    CHECK(test.StepOnce().CollisionTypes() == Types{STAY});
}

TEST_CASE("physics events: writing through JSON is seen too")
{
    EventScene test;
    static_cast<void>(test.AddFloor());
    const Entity box = test.AddShape("Box", {0.0f, 0.5f, 0.0f}, Kind::Dynamic);
    test.Step(2);
    REQUIRE(test.log->frame.CollisionTypes() == Types{STAY});
    const auto found = ComponentRegistry::Get().Find("BoxCollider");
    REQUIRE(found.has_value());
    const ComponentOps& ops = found->get();
    SUBCASE("enabled is turned off and on")
    {
        REQUIRE(ops.SetFromJson(box, nlohmann::json{{"enabled", false}}).has_value());
        REQUIRE(ops.SetFromJson(box, nlohmann::json{{"enabled", true}}).has_value());
        CHECK(test.StepOnce().CollisionTypes() == Types{ENTER});
    }
    SUBCASE("only the size is written")
    {
        REQUIRE(ops.SetFromJson(box, nlohmann::json{{"enabled", true},
                                                    {"size", SDEngine::FieldToJson(Vector3{1.2f, 1.0f, 1.0f})}})
                    .has_value());
        CHECK(test.StepOnce().CollisionTypes() == Types{STAY});
    }
    CHECK(test.StepOnce().CollisionTypes() == Types{STAY});
}

TEST_CASE("physics events: changing kinematic in a trigger exits and enters")
{
    enum class Change
    {
        On,
        Off,
        OnAndBack,
        Replace
    };
    for (const Kind partner : {Kind::Static, Kind::Dynamic, Kind::Kinematic})
    {
        for (const bool partner_is_trigger : {true, false})
        {
            for (const Change change : {Change::On, Change::Off, Change::OnAndBack, Change::Replace})
            {
                CAPTURE(static_cast<int>(partner));
                CAPTURE(partner_is_trigger);
                CAPTURE(static_cast<int>(change));
                EventScene test;
                const Entity body = test.AddShape("Body", {}, change == Change::Off ? Kind::Kinematic : Kind::Dynamic,
                                                  !partner_is_trigger);
                test.AddShape("Partner", {0.5f, 0.0f, 0.0f}, partner, partner_is_trigger);
                test.Step(2);
                REQUIRE(test.log->frame.TriggerTypes() == Types{STAY});

                switch (change)
                {
                case Change::On:
                    body.Get<Rigidbody>().is_kinematic = true;
                    break;
                case Change::Off:
                    body.Get<Rigidbody>().is_kinematic = false;
                    break;
                case Change::OnAndBack:
                    body.Get<Rigidbody>().is_kinematic = true;
                    body.Get<Rigidbody>().is_kinematic = false;
                    break;
                case Change::Replace:
                    // 部品をまるごと置き換える。変わった時の番号は付かず、値だけが変わる。
                    body.Get<Rigidbody>() =
                        Rigidbody{.mass = 1.0f, .angular_damping = 0.0f, .use_gravity = false, .is_kinematic = true};
                    break;
                }
                Recorded recorded = test.StepOnce();
                CHECK(recorded.TriggerTypes() == Types{EXIT, ENTER, STAY});
                CHECK(recorded.collisions.empty());
                recorded = test.StepOnce();
                CHECK(recorded.TriggerTypes() == Types{STAY});
            }
        }
    }
}

TEST_CASE("physics events: changing kinematic in a collision")
{
    for (const Kind partner : {Kind::Static, Kind::Dynamic, Kind::Kinematic})
    {
        for (const bool becomes_kinematic : {true, false})
        {
            CAPTURE(static_cast<int>(partner));
            CAPTURE(becomes_kinematic);
            EventScene test;
            const Entity body = test.AddShape("Body", {}, becomes_kinematic ? Kind::Dynamic : Kind::Kinematic);
            test.AddShape("Partner", {1.0f, 0.0f, 0.0f}, partner);
            test.Step(2);
            const bool was_touching = becomes_kinematic || partner == Kind::Dynamic;
            REQUIRE(test.log->frame.CollisionTypes() == (was_touching ? Types{STAY} : Types{}));

            body.Get<Rigidbody>().is_kinematic = becomes_kinematic;
            Types expected;
            if (partner == Kind::Dynamic)
            {
                expected = {EXIT, ENTER};
            }
            else
            {
                expected = {becomes_kinematic ? EXIT : ENTER};
            }
            CHECK(test.StepOnce().CollisionTypes() == expected);
        }
    }
}

TEST_CASE("physics events: a world made by a query starts with enter")
{
    EventScene test;
    static_cast<void>(test.AddFloor());
    test.AddShape("Box", {0.0f, 0.5f, 0.0f}, Kind::Dynamic);
    test.AddShape("Trigger", {0.0f, 0.5f, 0.0f}, Kind::Static, true);
    bool has_world = false;
    test.log->on_initialization = [&has_world](SystemContext& context) {
        if (!has_world)
        {
            static_cast<void>(Raycast(context.scene, {0.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f}));
            has_world = context.scene.GetPhysicsScene() != nullptr;
        }
    };
    Recorded recorded = test.StepOnce();
    REQUIRE(has_world);
    // 刻みの前に読んだ一覧。
    CHECK(test.log->initial.collisions.empty());
    CHECK(test.log->initial.triggers.empty());
    CHECK(recorded.CollisionTypes() == Types{ENTER});
    CHECK(recorded.TriggerTypes() == Types{ENTER, STAY});
    recorded = test.StepOnce();
    CHECK(recorded.CollisionTypes() == Types{STAY});
    CHECK(recorded.TriggerTypes() == Types{STAY});
}

TEST_CASE("physics events: the order does not depend on the creation order")
{
    struct Part
    {
        uint32_t guid;
        Vector3 position;
        Vector3 size;
        bool is_trigger;
        bool has_rigidbody;
    };
    std::vector<Part> parts{{50, {0.0f, -0.5f, 0.0f}, {20.0f, 1.0f, 20.0f}, false, false},
                            {20, {0.5f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f}, true, false},
                            {21, {2.5f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f}, true, false}};
    for (uint32_t index = 0; index < 5; ++index)
    {
        parts.push_back({10 + index, {static_cast<float>(index), 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f}, false, true});
    }
    const auto build = [&parts](EventScene& test, bool is_reversed) {
        for (size_t index = 0; index < parts.size(); ++index)
        {
            const Part& part = parts[is_reversed ? parts.size() - 1 - index : index];
            const auto entity = test.GetScene().CreateEntity(SDEngine::Tests::TestGuid(part.guid));
            REQUIRE(entity.has_value());
            entity->Add(EntityInfo{});
            entity->Add(Transform{part.position, {}, {1.0f, 1.0f, 1.0f}});
            BoxCollider collider;
            collider.size = part.size;
            collider.is_trigger = part.is_trigger;
            entity->Add(collider);
            if (part.has_rigidbody)
            {
                entity->Add(MakeFree());
            }
        }
    };
    using Row = std::tuple<PhysicsEventType, Guid, Guid, Guid, Guid>;
    const auto flatten = [](const Recorded& recorded) {
        std::vector<Row> rows;
        for (const CollisionCopy& collision : recorded.collisions)
        {
            rows.emplace_back(collision.event.type, collision.event.entity_a, collision.event.entity_b,
                              collision.event.collider_a, collision.event.collider_b);
        }
        for (const TriggerEvent& trigger : recorded.triggers)
        {
            rows.emplace_back(trigger.type, trigger.entity_a, trigger.entity_b, trigger.collider_a, trigger.collider_b);
        }
        return rows;
    };
    // 場面は、同時に 1 つしか作れない。
    const auto run = [&build](bool is_reversed) {
        EventScene test;
        build(test, is_reversed);
        std::vector<Recorded> steps;
        for (int step = 0; step < 3; ++step)
        {
            steps.push_back(test.StepOnce());
        }
        return steps;
    };
    const std::vector<Recorded> forward = run(false);
    const std::vector<Recorded> backward = run(true);
    for (size_t step = 0; step < forward.size(); ++step)
    {
        CAPTURE(step);
        const Recorded& first = forward[step];
        const Recorded& second = backward[step];
        CHECK_FALSE(first.collisions.empty());
        CHECK_FALSE(first.triggers.empty());
        CHECK(flatten(first) == flatten(second));
        const auto is_ordered = [](const auto& a, const auto& b) {
            return std::tie(a.entity_a, a.entity_b) < std::tie(b.entity_a, b.entity_b);
        };
        CHECK(std::ranges::is_sorted(
            first.triggers, [&is_ordered](const TriggerEvent& a, const TriggerEvent& b) { return is_ordered(a, b); }));
        CHECK(std::ranges::is_sorted(first.collisions, [&is_ordered](const CollisionCopy& a, const CollisionCopy& b) {
            return is_ordered(a.event, b.event);
        }));
        for (const CollisionCopy& collision : first.collisions)
        {
            CHECK(collision.event.entity_a < collision.event.entity_b);
        }
    }
}

TEST_CASE("physics events: steady steps do not allocate")
{
    PhysicsTestScene test;
    static_cast<void>(test.AddFloor());
    std::vector<Entity> boxes;
    for (int index = 0; index < 100; ++index)
    {
        // 床は、x と z が -10 から 10 まで。
        const Vector3 position{static_cast<float>(index % 10) * 1.8f - 8.1f, 0.5f,
                               static_cast<float>(index / 10) * 1.8f - 8.1f};
        boxes.push_back(test.AddBox("Box", position));
        if (index < 10)
        {
            const Entity trigger = test.Create("Trigger", position);
            BoxCollider collider;
            collider.is_trigger = true;
            trigger.Add(collider);
        }
    }
    test.Step();
    std::vector<SDEngine::Physics::BodyId> bodies;
    for (const Entity& box : boxes)
    {
        bodies.push_back(test.Body(box));
    }
    SDEngine::Physics::PhysicsWorld& world = test.GetWorld();
    size_t collision_stay_count = 0;
    size_t trigger_stay_count = 0;
    size_t other_count = 0;
    float point_sum = 0.0f;
    int frame_index = 0;
    const auto frame = [&] {
        // 眠ると接触が来なくなるので、毎刻み、左右に揺らす。
        const float speed = (frame_index++ % 2) == 0 ? 0.1f : -0.1f;
        for (const SDEngine::Physics::BodyId body : bodies)
        {
            world.SetBodyVelocity(body, {.linear = {speed, 0.0f, 0.0f}});
        }
        test.Step();
        const std::span<const CollisionEvent> collisions = GetCollisionEvents(test.GetScene());
        const std::span<const TriggerEvent> triggers = GetTriggerEvents(test.GetScene());
        for (const TriggerEvent& trigger : triggers)
        {
            ++(trigger.type == STAY ? trigger_stay_count : other_count);
        }
        for (const CollisionEvent& collision : collisions)
        {
            ++(collision.type == STAY ? collision_stay_count : other_count);
            for (const ContactPoint& contact : collision.contacts)
            {
                point_sum += contact.point.y;
            }
        }
    };
    for (int index = 0; index < 60; ++index)
    {
        frame();
    }
    collision_stay_count = 0;
    trigger_stay_count = 0;
    other_count = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        frame();
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    // 箱と床の Collision が 100 件、箱と Trigger が 10 件、毎刻み出る。
    CHECK(collision_stay_count == 100u * 100u);
    CHECK(trigger_stay_count == 100u * 10u);
    CHECK(other_count == 0);
    CHECK(std::isfinite(point_sum));
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}

TEST_CASE("physics events: a step with many bodies is measured in a recorded time")
{
    PhysicsTestScene test;
    const Entity floor = test.Create("Floor", {0.0f, -0.5f, 0.0f});
    BoxCollider floor_collider;
    floor_collider.size = {200.0f, 1.0f, 200.0f};
    floor.Add(floor_collider);
    for (int index = 0; index < 1000; ++index)
    {
        const Vector3 position{static_cast<float>(index % 32) * 1.5f - 24.0f, 0.5f,
                               static_cast<float>(index / 32) * 1.5f - 24.0f};
        static_cast<void>(test.AddBox("Box", position));
        if (index < 100)
        {
            const Entity trigger = test.Create("Trigger", position);
            BoxCollider collider;
            collider.is_trigger = true;
            trigger.Add(collider);
        }
    }
    test.Step(10);
    const auto start = std::chrono::steady_clock::now();
    // 箱が眠ると Stay が出なくなるので、眠る前（0.5 秒より前）に測り終える。
    constexpr int STEP_COUNT = 10;
    test.Step(STEP_COUNT);
    const double microseconds =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / STEP_COUNT;
    CHECK(GetTriggerEvents(test.GetScene()).size() == 100);
    CHECK(GetCollisionEvents(test.GetScene()).size() == 1000);
    MESSAGE("箱 1000 個と Trigger 100 個の 1 フレーム（1 刻み）: ", microseconds, " マイクロ秒");
}

TEST_CASE("physics events: a script DLL can read the events")
{
    // DLL の登録は 1 回だけ。読んだあとに、登録済みのシステムから場面を作る。
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    for (const bool is_trigger : {true, false})
    {
        for (const bool has_box : {true, false})
        {
            CAPTURE(is_trigger);
            CAPTURE(has_box);
            PhysicsTestScene test;
            const Entity reader = test.Create("FixtureContacts", {0.0f, -0.5f, 0.0f});
            BoxCollider collider;
            collider.is_trigger = is_trigger;
            collider.size = {20.0f, 1.0f, 20.0f};
            reader.Add(collider);
            if (has_box)
            {
                const Entity box = test.Create("Box", {0.0f, is_trigger ? 0.0f : 0.5f, 0.0f});
                box.Add(BoxCollider{});
                box.Add(MakeFree());
            }
            test.Step();
            std::string expected = "FixtureContacts";
            if (has_box)
            {
                expected = is_trigger ? "FixtureContacts:Enter" : "FixtureContacts:Enter4";
            }
            CHECK(reader.Read<EntityInfo>().name == expected);
        }
    }
}
