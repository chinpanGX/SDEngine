#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>

#include "Asset/PhysicsManagerFile.h"
#include "Common/AllocationCounter.h"
#include "Core/FrameTiming.h"
#include "Scene/Physics/PhysicsMaterialProvider.h"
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

    constexpr float TOLERANCE = 0.001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr Vector3 ORIGIN{0.0f, 0.0f, 0.0f};
    constexpr Vector3 RIGHT{1.0f, 0.0f, 0.0f};
    constexpr Vector3 HALF{0.5f, 0.5f, 0.5f};
    constexpr Vector3 CAPSULE_BOTTOM{0.0f, -1.0f, 0.0f};
    constexpr Vector3 CAPSULE_TOP{0.0f, 1.0f, 0.0f};

    // 重力も減衰も無い Rigidbody。
    [[nodiscard]] Rigidbody MakeFree(float mass = 1.0f)
    {
        return Rigidbody{.mass = mass, .angular_damping = 0.0f, .use_gravity = false};
    }

    // テストが渡した関数を呼ぶだけのシステム。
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

    [[nodiscard]] std::vector<SystemDesc> MakeProbe(SDEngine::FrameTiming timing, SystemRunMode run_mode,
                                                    std::function<void(SystemContext&)> function)
    {
        SystemDesc desc;
        desc.name = "QueryProbeSystem";
        desc.timing = timing;
        desc.run_mode = run_mode;
        desc.factory = [function] { return std::make_unique<CallbackSystem>(function); };
        return {desc};
    }

    class QueryScene : public PhysicsTestScene
    {
      public:
        using PhysicsTestScene::PhysicsTestScene;

        // 動かない箱。
        [[nodiscard]] Entity AddTarget(const Vector3& position = {5.0f, 0.0f, 0.0f})
        {
            const Entity entity = this->Create("Target", position);
            entity.Add(BoxCollider{});
            return entity;
        }

        // 半径 0.5 の動かない球。
        [[nodiscard]] Entity AddBall(const Vector3& position = {5.0f, 0.0f, 0.0f})
        {
            const Entity entity = this->Create("Ball", position);
            entity.Add(SphereCollider{});
            return entity;
        }

        // 原点から +X への線。
        [[nodiscard]] std::optional<RaycastHit> Ray(const QueryOptions& options = {})
        {
            return Raycast(this->GetScene(), ORIGIN, RIGHT, INFINITE_QUERY_DISTANCE, options);
        }

        // 原点から +X への線が、最初に当たる距離。当たらなければ -1。
        [[nodiscard]] float RayDistance(const QueryOptions& options = {})
        {
            const std::optional<RaycastHit> hit = this->Ray(options);
            return hit.has_value() ? hit->distance : -1.0f;
        }
    };

    [[nodiscard]] bool IsHitAt(const std::optional<RaycastHit>& hit, float distance)
    {
        return hit.has_value() && IsNear(hit->distance, distance, TOLERANCE);
    }

    // 8 つの関数のうち、当たったものの数。重なりの検索は、原点の半径 100 の形で調べる。
    [[nodiscard]] uint32_t CountHittingQueries(Scene& scene, const QueryOptions& options = {})
    {
        std::array<RaycastHit, 8> hits;
        std::array<ColliderHit, 8> overlaps;
        const float reach = INFINITE_QUERY_DISTANCE;
        uint32_t count = 0;
        count += Raycast(scene, ORIGIN, RIGHT, reach, options).has_value() ? 1u : 0u;
        count += RaycastAll(scene, ORIGIN, RIGHT, hits, reach, options) != 0 ? 1u : 0u;
        count += SphereCast(scene, ORIGIN, 0.5f, RIGHT, reach, options).has_value() ? 1u : 0u;
        count += BoxCast(scene, ORIGIN, HALF, RIGHT, {}, reach, options).has_value() ? 1u : 0u;
        count += CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 0.5f, RIGHT, reach, options).has_value() ? 1u : 0u;
        count += OverlapSphere(scene, ORIGIN, 100.0f, overlaps, options) != 0 ? 1u : 0u;
        count += OverlapBox(scene, ORIGIN, {100.0f, 100.0f, 100.0f}, {}, overlaps, options) != 0 ? 1u : 0u;
        count +=
            OverlapCapsule(scene, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 100.0f, overlaps, options) != 0 ? 1u : 0u;
        return count;
    }

    [[nodiscard]] Entity CreateWithGuid(Scene& scene, uint64_t number, const Vector3& position)
    {
        std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
        std::memcpy(bytes.data(), &number, sizeof(number));
        const auto entity = scene.CreateEntity(Guid(bytes));
        REQUIRE(entity.has_value());
        entity->Add(EntityInfo{});
        entity->Add(Transform{position, {}, {1.0f, 1.0f, 1.0f}});
        return *entity;
    }
}

TEST_CASE("physics queries: casts match the values by hand")
{
    const Quaternion turned = AxisAngle({0.0f, 1.0f, 0.0f}, 45.0f);
    SUBCASE("box")
    {
        QueryScene test;
        const Entity target = test.AddTarget();
        test.Step();
        Scene& scene = test.GetScene();

        const auto ray = Raycast(scene, ORIGIN, RIGHT);
        REQUIRE(ray.has_value());
        CHECK(ray->entity == target.GetGuid());
        CHECK(ray->collider == target.GetGuid());
        CHECK(IsNear(ray->point, {4.5f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(ray->normal, {-1.0f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(ray->distance, 4.5f, TOLERANCE));

        const auto sphere = SphereCast(scene, ORIGIN, 0.5f, RIGHT);
        REQUIRE(sphere.has_value());
        CHECK(IsNear(sphere->point, {4.5f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(sphere->normal, {-1.0f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(sphere->distance, 4.0f, TOLERANCE));

        const auto box = BoxCast(scene, ORIGIN, HALF, RIGHT);
        REQUIRE(box.has_value());
        CHECK(IsNear(box->point.x, 4.5f, TOLERANCE));
        CHECK(IsNear(box->normal, {-1.0f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(box->distance, 4.0f, TOLERANCE));

        const auto turned_box = BoxCast(scene, ORIGIN, HALF, RIGHT, turned);
        REQUIRE(turned_box.has_value());
        CHECK(IsNear(turned_box->point.x, 4.5f, TOLERANCE));
        CHECK(IsNear(turned_box->normal, {-1.0f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(turned_box->distance, 3.79289f, TOLERANCE));

        const auto capsule = CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 0.5f, RIGHT);
        REQUIRE(capsule.has_value());
        CHECK(IsNear(capsule->point.x, 4.5f, TOLERANCE));
        CHECK(IsNear(capsule->normal, {-1.0f, 0.0f, 0.0f}, TOLERANCE));
        CHECK(IsNear(capsule->distance, 4.0f, TOLERANCE));
    }
    SUBCASE("sphere")
    {
        QueryScene test;
        static_cast<void>(test.AddBall());
        test.Step();
        const Vector3 start{0.0f, 0.3f, 0.0f};

        const auto ray = Raycast(test.GetScene(), start, RIGHT);
        REQUIRE(ray.has_value());
        CHECK(IsNear(ray->point, {4.6f, 0.3f, 0.0f}, TOLERANCE));
        CHECK(IsNear(ray->normal, {-0.8f, 0.6f, 0.0f}, TOLERANCE));
        CHECK(IsNear(ray->distance, 4.6f, TOLERANCE));

        const auto sphere = SphereCast(test.GetScene(), start, 0.5f, RIGHT);
        REQUIRE(sphere.has_value());
        CHECK(IsNear(sphere->point, {4.52303f, 0.15f, 0.0f}, TOLERANCE));
        CHECK(IsNear(sphere->normal, {-0.95394f, 0.3f, 0.0f}, TOLERANCE));
        CHECK(IsNear(sphere->distance, 4.04606f, TOLERANCE));
    }
    SUBCASE("capsule")
    {
        QueryScene test;
        const Entity target = test.Create("Capsule", {0.0f, 0.0f, 5.0f});
        target.Add(CapsuleCollider{.radius = 0.5f, .height = 2.0f});
        test.Step();

        const auto ray = Raycast(test.GetScene(), {0.0f, 0.8f, 0.0f}, {0.0f, 0.0f, 1.0f});
        REQUIRE(ray.has_value());
        CHECK(IsNear(ray->point, {0.0f, 0.8f, 4.6f}, TOLERANCE));
        CHECK(IsNear(ray->normal, {0.0f, 0.6f, -0.8f}, TOLERANCE));
        CHECK(IsNear(ray->distance, 4.6f, TOLERANCE));
    }
}

TEST_CASE("physics queries: the direction is normalized")
{
    QueryScene test;
    static_cast<void>(test.AddTarget());
    test.Step();
    Scene& scene = test.GetScene();
    const Vector3 long_direction{3.0f, 0.0f, 0.0f};
    CHECK(IsHitAt(Raycast(scene, ORIGIN, long_direction, 4.6f), 4.5f));
    CHECK_FALSE(Raycast(scene, ORIGIN, long_direction, 4.4f).has_value());
    CHECK_FALSE(Raycast(scene, ORIGIN, {0.0f, 0.0f, 0.0f}).has_value());
    CHECK_FALSE(Raycast(scene, ORIGIN, RIGHT, 0.0f).has_value());
    CHECK_FALSE(Raycast(scene, ORIGIN, RIGHT, -1.0f).has_value());
    CHECK_FALSE(Raycast(scene, {NOT_A_NUMBER, 0.0f, 0.0f}, RIGHT).has_value());
    CHECK_FALSE(Raycast(scene, {POSITIVE_INFINITY, 0.0f, 0.0f}, RIGHT).has_value());
    CHECK_FALSE(SphereCast(scene, ORIGIN, -0.5f, RIGHT).has_value());
}

TEST_CASE("physics queries: a huge distance is limited to the world")
{
    const PhysicsLogCapture log;
    QueryScene test;
    static_cast<void>(test.AddBall());
    static_cast<void>(test.AddTarget({9.0f, 0.0f, 0.0f}));
    test.Step();
    Scene& scene = test.GetScene();
    for (const float distance : {std::numeric_limits<float>::max(), 1.0e30f, POSITIVE_INFINITY})
    {
        CAPTURE(distance);
        CHECK(IsHitAt(Raycast(scene, ORIGIN, RIGHT, distance), 4.5f));
        CHECK(IsHitAt(SphereCast(scene, ORIGIN, 0.5f, RIGHT, distance), 4.0f));
        CHECK(IsHitAt(BoxCast(scene, ORIGIN, HALF, RIGHT, {}, distance), 4.0f));
        CHECK(IsHitAt(CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 0.5f, RIGHT, distance), 4.0f));
        std::array<RaycastHit, 4> hits;
        REQUIRE(RaycastAll(scene, ORIGIN, RIGHT, hits, distance) == 2);
        CHECK(IsNear(hits[0].distance, 4.5f, TOLERANCE));
        CHECK(IsNear(hits[1].distance, 8.5f, TOLERANCE));
    }
    CHECK(IsHitAt(Raycast(scene, ORIGIN, RIGHT), 4.5f));
    CHECK(IsHitAt(SphereCast(scene, ORIGIN, 0.5f, RIGHT), 4.0f));
    CHECK(IsHitAt(BoxCast(scene, ORIGIN, HALF, RIGHT), 4.0f));
    CHECK(IsHitAt(CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 0.5f, RIGHT), 4.0f));
    std::array<RaycastHit, 4> hits;
    CHECK(RaycastAll(scene, ORIGIN, RIGHT, hits) == 2);
    CHECK(log.Count("Jolt assert") == 0);
}

TEST_CASE("physics queries: sizes and rotations are checked")
{
    const PhysicsLogCapture log;
    QueryScene test;
    static_cast<void>(test.AddTarget());
    test.Step();
    Scene& scene = test.GetScene();
    std::array<ColliderHit, 4> overlaps;
    const Vector3 near_target{3.85f, 0.0f, 0.0f};

    CHECK_FALSE(SphereCast(scene, ORIGIN, POSITIVE_INFINITY, RIGHT).has_value());
    CHECK_FALSE(CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, POSITIVE_INFINITY, RIGHT).has_value());
    CHECK(OverlapSphere(scene, ORIGIN, POSITIVE_INFINITY, overlaps) == 0);
    CHECK(OverlapCapsule(scene, CAPSULE_BOTTOM, CAPSULE_TOP, POSITIVE_INFINITY, overlaps) == 0);
    const Vector3 endless{0.5f, POSITIVE_INFINITY, 0.5f};
    CHECK_FALSE(BoxCast(scene, ORIGIN, endless, RIGHT).has_value());
    CHECK(OverlapBox(scene, near_target, endless, {}, overlaps) == 0);
    const std::array<Quaternion, 2> broken_rotations{Quaternion{NOT_A_NUMBER, 0.0f, 0.0f, 1.0f},
                                                     Quaternion{0.0f, 0.0f, POSITIVE_INFINITY, 1.0f}};
    for (const Quaternion& broken : broken_rotations)
    {
        CHECK_FALSE(BoxCast(scene, ORIGIN, HALF, RIGHT, broken).has_value());
        CHECK(OverlapBox(scene, near_target, HALF, broken, overlaps) == 0);
    }

    // Y 軸に 45 度の回転 (0, sin 22.5°, 0, cos 22.5°) の、4 つの値を 2 倍したもの。
    // AxisAngle の結果に掛け算で作らない。Release の ARM64 のコンパイラが、その式で落ちるため。
    const Quaternion doubled{0.0f, 0.76536686f, 0.0f, 1.84775906f};
    const Quaternion zero{0.0f, 0.0f, 0.0f, 0.0f};
    CHECK(IsHitAt(BoxCast(scene, ORIGIN, HALF, RIGHT, doubled), 3.79289f));
    CHECK(IsHitAt(BoxCast(scene, ORIGIN, HALF, RIGHT, zero), 4.0f));
    CHECK(OverlapBox(scene, near_target, HALF, doubled, overlaps) == 1);
    CHECK(OverlapBox(scene, near_target, HALF, zero, overlaps) == 0);
    CHECK(log.Count("Jolt assert") == 0);
}

TEST_CASE("physics queries: overlaps list the colliders")
{
    QueryScene test;
    const Entity target = test.AddTarget();
    test.Step();
    Scene& scene = test.GetScene();
    std::array<ColliderHit, 4> hits;

    REQUIRE(OverlapSphere(scene, {4.1f, 0.0f, 0.0f}, 0.5f, hits) == 1);
    CHECK(hits[0].entity == target.GetGuid());
    CHECK(hits[0].collider == target.GetGuid());
    CHECK(OverlapSphere(scene, {3.9f, 0.0f, 0.0f}, 0.5f, hits) == 0);
    CHECK(OverlapBox(scene, {4.1f, 0.0f, 0.0f}, HALF, {}, hits) == 1);
    CHECK(OverlapBox(scene, {3.9f, 0.0f, 0.0f}, HALF, {}, hits) == 0);
    CHECK(OverlapBox(scene, {3.85f, 0.0f, 0.0f}, HALF, AxisAngle({0.0f, 1.0f, 0.0f}, 45.0f), hits) == 1);
    CHECK(OverlapBox(scene, {3.85f, 0.0f, 0.0f}, HALF, {}, hits) == 0);
    CHECK(OverlapCapsule(scene, {4.1f, -1.0f, 0.0f}, {4.1f, 1.0f, 0.0f}, 0.5f, hits) == 1);
    CHECK(OverlapCapsule(scene, {3.9f, -1.0f, 0.0f}, {3.9f, 1.0f, 0.0f}, 0.5f, hits) == 0);
}

TEST_CASE("physics queries: layers and triggers are filtered")
{
    QueryScene test;
    const Entity trigger = test.AddTarget({3.0f, 0.0f, 0.0f});
    trigger.Get<BoxCollider>().is_trigger = true;
    trigger.Get<EntityInfo>().layer = 9;
    const Entity ignored = test.AddTarget({5.0f, 0.0f, 0.0f});
    ignored.Get<EntityInfo>().layer = 2;
    const Entity plain = test.AddTarget({7.0f, 0.0f, 0.0f});
    test.Step();
    Scene& scene = test.GetScene();

    // 8 つの関数が、どれも expected だけを先頭に返す。空なら、どれも当たらない。
    const auto check = [&scene](const QueryOptions& options, const std::optional<Entity>& expected, uint32_t count) {
        const float reach = INFINITE_QUERY_DISTANCE;
        std::array<RaycastHit, 8> hits;
        std::array<ColliderHit, 8> overlaps;
        const std::array<std::optional<RaycastHit>, 4> nearest{
            Raycast(scene, ORIGIN, RIGHT, reach, options), SphereCast(scene, ORIGIN, 0.5f, RIGHT, reach, options),
            BoxCast(scene, ORIGIN, HALF, RIGHT, {}, reach, options),
            CapsuleCast(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 0.5f, RIGHT, reach, options)};
        for (const std::optional<RaycastHit>& hit : nearest)
        {
            REQUIRE(hit.has_value() == expected.has_value());
            if (expected.has_value())
            {
                CHECK(hit->entity == expected->GetGuid());
            }
        }
        CHECK(RaycastAll(scene, ORIGIN, RIGHT, hits, reach, options) == count);
        CHECK(OverlapSphere(scene, ORIGIN, 100.0f, overlaps, options) == count);
        CHECK(OverlapBox(scene, ORIGIN, {100.0f, 100.0f, 100.0f}, {}, overlaps, options) == count);
        CHECK(OverlapCapsule(scene, CAPSULE_BOTTOM, CAPSULE_TOP, 100.0f, overlaps, options) == count);
    };
    check({}, trigger, 2);
    check({.hits_triggers = false}, plain, 1);
    check({.layer_mask = 1u << 2}, ignored, 1);
    check({.layer_mask = 1u << 9, .hits_triggers = false}, std::nullopt, 0);
}

TEST_CASE("physics queries: the layer of the collider is used")
{
    QueryScene test;
    const Entity body = test.Create("Body", {5.0f, 0.0f, 0.0f});
    body.Add(MakeFree());
    const Entity child = test.CreateChild(body, "Child", {0.0f, 0.0f, 0.0f});
    child.Add(BoxCollider{});
    child.Get<EntityInfo>().layer = 9;
    test.Step();
    const auto hit = test.Ray({.layer_mask = 1u << 9});
    REQUIRE(hit.has_value());
    CHECK(hit->entity == body.GetGuid());
    CHECK(hit->collider == child.GetGuid());
    CHECK_FALSE(test.Ray({.layer_mask = 1u << 0}).has_value());
}

TEST_CASE("physics queries: a start inside a shape is skipped")
{
    for (const bool has_far_box : {false, true})
    {
        CAPTURE(has_far_box);
        QueryScene test;
        static_cast<void>(test.AddBall());
        std::optional<Entity> far_box;
        if (has_far_box)
        {
            far_box = test.AddTarget({9.0f, 0.0f, 0.0f});
        }
        test.Step();
        Scene& scene = test.GetScene();
        const Vector3 start{4.2f, 0.0f, 0.0f};
        const std::array<std::optional<RaycastHit>, 4> hits{
            Raycast(scene, {5.0f, 0.0f, 0.0f}, RIGHT), SphereCast(scene, start, 0.5f, RIGHT),
            BoxCast(scene, start, HALF, RIGHT),
            CapsuleCast(scene, {4.2f, -1.0f, 0.0f}, {4.2f, 1.0f, 0.0f}, 0.5f, RIGHT)};
        for (const std::optional<RaycastHit>& hit : hits)
        {
            REQUIRE(hit.has_value() == has_far_box);
            if (has_far_box)
            {
                CHECK(hit->entity == far_box->GetGuid());
            }
        }
    }
}

TEST_CASE("physics queries: the order does not depend on the creation order")
{
    struct Result
    {
        std::vector<RaycastHit> rays;
        std::vector<ColliderHit> overlaps;
    };
    const auto run = [](bool is_reversed) {
        QueryScene test;
        Scene& scene = test.GetScene();
        const std::array<Vector3, 6> positions{Vector3{5.0f, 0.0f, 0.0f},  Vector3{5.0f, 0.0f, 0.0f},
                                               Vector3{12.0f, 0.0f, 0.0f}, Vector3{3.0f, 0.0f, 0.0f},
                                               Vector3{7.0f, 0.0f, 0.0f},  Vector3{9.0f, 0.0f, 0.0f}};
        for (uint64_t step = 0; step < positions.size(); ++step)
        {
            const uint64_t index = is_reversed ? positions.size() - 1 - step : step;
            const Entity entity = CreateWithGuid(scene, index + 1, positions[index]);
            entity.Add(BoxCollider{});
            if (index == 2)
            {
                entity.Add(SphereCollider{});
                entity.Add(MakeFree());
            }
        }
        test.Step();
        Result result;
        result.rays.resize(16);
        result.rays.resize(RaycastAll(scene, ORIGIN, RIGHT, result.rays));
        result.overlaps.resize(16);
        result.overlaps.resize(OverlapSphere(scene, {6.0f, 0.0f, 0.0f}, 20.0f, result.overlaps));
        return result;
    };
    const Result forward = run(false);
    const Result reversed = run(true);
    REQUIRE(forward.rays.size() == 7);
    REQUIRE(reversed.rays.size() == 7);
    REQUIRE(forward.overlaps.size() == 7);
    REQUIRE(reversed.overlaps.size() == 7);
    for (size_t index = 0; index < 7; ++index)
    {
        CAPTURE(index);
        CHECK(forward.rays[index].entity == reversed.rays[index].entity);
        CHECK(forward.rays[index].collider == reversed.rays[index].collider);
        CHECK(forward.rays[index].distance == reversed.rays[index].distance);
        CHECK(forward.overlaps[index].entity == reversed.overlaps[index].entity);
    }
    // Box と Sphere を持つ体は、同じ距離で、Box、Sphere の順に 2 件。
    CHECK(forward.rays[5].entity == forward.rays[6].entity);
    CHECK(IsNear(forward.rays[5].distance, 11.5f, TOLERANCE));
    CHECK(IsNear(forward.rays[6].distance, 11.5f, TOLERANCE));
    CHECK(forward.rays[0].distance <= forward.rays[1].distance);
    CHECK(forward.rays[1].entity < forward.rays[2].entity);
}

TEST_CASE("physics queries: a short buffer keeps the nearest")
{
    QueryScene test;
    const Entity reach = test.AddTarget({9.0f, 0.0f, 0.0f});
    static_cast<void>(test.AddTarget({7.0f, 0.0f, 0.0f}));
    const Entity second = test.AddTarget({5.0f, 0.0f, 0.0f});
    const Entity first = test.AddTarget({3.0f, 0.0f, 0.0f});
    static_cast<void>(reach);
    test.Step();
    std::array<RaycastHit, 2> hits;
    REQUIRE(RaycastAll(test.GetScene(), ORIGIN, RIGHT, hits) == 2);
    CHECK(hits[0].entity == first.GetGuid());
    CHECK(hits[1].entity == second.GetGuid());
    CHECK(RaycastAll(test.GetScene(), ORIGIN, RIGHT, std::span<RaycastHit>()) == 0);
    std::array<ColliderHit, 2> overlaps;
    CHECK(OverlapSphere(test.GetScene(), ORIGIN, 100.0f, overlaps) == 2);
    CHECK(OverlapSphere(test.GetScene(), ORIGIN, 100.0f, std::span<ColliderHit>()) == 0);
}

TEST_CASE("physics queries: steady queries do not allocate")
{
    QueryScene test;
    std::vector<Entity> boxes;
    for (int index = 0; index < 100; ++index)
    {
        boxes.push_back(test.AddTarget({5.0f + static_cast<float>(index) * 2.0f, 0.0f, 0.0f}));
    }
    bool touches_collider = false;
    SUBCASE("no change")
    {
    }
    SUBCASE("a collider is taken with Get")
    {
        touches_collider = true;
    }
    uint32_t hit_count = 0;
    const auto frame = [&] {
        test.Step();
        if (touches_collider)
        {
            // 値は変えない。検索のたびに階層を回る。
            static_cast<void>(boxes[50].Get<BoxCollider>());
        }
        hit_count += CountHittingQueries(test.GetScene());
    };
    for (int index = 0; index < 10; ++index)
    {
        frame();
    }
    const uint64_t sync_count = test.GetScene().GetPhysicsScene()->GetQuerySyncCount();
    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        frame();
    }
    const uint64_t after = GetThreadAllocationCount();
    CHECK(hit_count == 110u * 8u);
    CHECK((test.GetScene().GetPhysicsScene()->GetQuerySyncCount() - sync_count >= 100) == touches_collider);
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}

TEST_CASE("physics queries: a written transform is seen after the step")
{
    QueryScene test;
    const Entity target = test.AddTarget();
    test.Step();
    test.Local(target).local_position = {5.0f, 50.0f, 0.0f};
    CHECK(IsNear(test.RayDistance(), 4.5f, TOLERANCE));
    test.Step();
    CHECK_FALSE(test.Ray().has_value());
}

TEST_CASE("physics queries: removed colliders are skipped at once")
{
    QueryScene test;
    const Entity target = test.AddTarget();
    const Entity reach = test.AddTarget({9.0f, 0.0f, 0.0f});
    test.Step();
    SUBCASE("destroyed")
    {
        test.GetScene().DestroyEntity(target);
    }
    SUBCASE("inactive")
    {
        target.Get<EntityInfo>().is_active = false;
    }
    SUBCASE("disabled")
    {
        target.Get<BoxCollider>().enabled = false;
    }
    SUBCASE("removed")
    {
        target.Remove<BoxCollider>();
    }
    const auto hit = test.Ray();
    REQUIRE(hit.has_value());
    CHECK(hit->entity == reach.GetGuid());
    CHECK(IsNear(hit->distance, 8.5f, TOLERANCE));
}

TEST_CASE("physics queries: a changed collider is seen at once")
{
    QueryScene test;
    const Entity target = test.AddTarget();
    static_cast<void>(test.AddTarget({9.0f, 0.0f, 0.0f}));
    const Entity disabled = test.AddTarget({3.0f, 0.0f, 0.0f});
    disabled.Get<BoxCollider>().enabled = false;
    const Entity inactive = test.AddTarget({3.0f, 0.0f, 0.0f});
    inactive.Get<EntityInfo>().is_active = false;
    test.Step();
    REQUIRE(IsNear(test.RayDistance(), 4.5f, TOLERANCE));
    float expected = 0.0f;
    QueryOptions options;
    SUBCASE("a new collider")
    {
        static_cast<void>(test.AddTarget({3.0f, 0.0f, 0.0f}));
        expected = 2.5f;
    }
    SUBCASE("an enabled collider")
    {
        disabled.Get<BoxCollider>().enabled = true;
        expected = 2.5f;
    }
    SUBCASE("an activated entity")
    {
        inactive.Get<EntityInfo>().is_active = true;
        expected = 2.5f;
    }
    SUBCASE("size")
    {
        target.Get<BoxCollider>().size = {2.0f, 2.0f, 2.0f};
        expected = 4.0f;
    }
    SUBCASE("center")
    {
        target.Get<BoxCollider>().center = {-1.0f, 0.0f, 0.0f};
        expected = 3.5f;
    }
    SUBCASE("layer")
    {
        target.Get<EntityInfo>().layer = 2;
        expected = 8.5f;
    }
    SUBCASE("trigger")
    {
        target.Get<BoxCollider>().is_trigger = true;
        options.hits_triggers = false;
        expected = 8.5f;
    }
    CHECK(IsNear(test.RayDistance(options), expected, TOLERANCE));
    test.Step();
    CHECK(IsNear(test.RayDistance(options), expected, TOLERANCE));
}

TEST_CASE("physics queries: a changed owner is seen at once")
{
    QueryScene test;
    Scene& scene = test.GetScene();
    std::array<RaycastHit, 4> hits;
    SUBCASE("a rigidbody is added to the target")
    {
        const Entity target = test.AddTarget();
        test.Step();
        target.Add(MakeFree());
        REQUIRE(RaycastAll(scene, ORIGIN, RIGHT, hits) == 1);
        CHECK(IsNear(hits[0].distance, 4.5f, TOLERANCE));
        CHECK(hits[0].entity == target.GetGuid());
        CHECK(hits[0].collider == target.GetGuid());
        const auto body = scene.GetPhysicsScene()->FindRigidbody(target.GetGuid());
        REQUIRE(body.has_value());
        CHECK(body->motion == SDEngine::Physics::BodyMotion::Dynamic);
        CHECK(test.GetVelocity(target).linear == Vector3{});
    }
    SUBCASE("a child collider is added")
    {
        const Entity body = test.Create("Body", {5.0f, 0.0f, 0.0f});
        body.Add(MakeFree());
        test.Step();
        const SDEngine::Physics::BodyId id = test.Body(body);
        test.SetVelocity(body, {0.0f, 1.0f, 0.0f});
        const Entity child = test.CreateChild(body, "Child", {2.0f, 0.0f, 0.0f});
        child.Add(BoxCollider{});
        REQUIRE(RaycastAll(scene, ORIGIN, RIGHT, hits) == 1);
        CHECK(IsNear(hits[0].distance, 6.5f, TOLERANCE));
        CHECK(hits[0].entity == body.GetGuid());
        CHECK(hits[0].collider == child.GetGuid());
        CHECK(test.Body(body).value == id.value);
        CHECK(test.GetVelocity(body).linear == Vector3{0.0f, 1.0f, 0.0f});
        CHECK(IsNear(test.GetWorld().GetBodyPose(id).position, {5.0f, 0.0f, 0.0f}, TOLERANCE));
    }
    SUBCASE("the target moves under a rigidbody")
    {
        const Entity target = test.AddTarget();
        const Entity body = test.Create("Body", {5.0f, 3.0f, 0.0f});
        body.Add(MakeFree());
        test.Step();
        const SDEngine::Physics::BodyId id = test.Body(body);
        test.SetVelocity(body, {0.0f, 1.0f, 0.0f});
        REQUIRE(scene.SetParent(target, body, 0xffffffffu).has_value());
        test.Local(target).local_position = {0.0f, -3.0f, 0.0f};
        REQUIRE(RaycastAll(scene, ORIGIN, RIGHT, hits) == 1);
        CHECK(IsNear(hits[0].distance, 4.5f, TOLERANCE));
        CHECK(hits[0].entity == body.GetGuid());
        CHECK(hits[0].collider == target.GetGuid());
        CHECK(test.Body(body).value == id.value);
        CHECK(test.GetVelocity(body).linear == Vector3{0.0f, 1.0f, 0.0f});
        CHECK_FALSE(test.FindBody(target).has_value());
        CHECK(test.GetWorld().GetBodyCount() == 1);
    }
}

TEST_CASE("physics queries: parts with unusable values")
{
    const PhysicsLogCapture log;
    QueryScene test;
    const Entity target = test.AddTarget();
    static_cast<void>(test.AddTarget({9.0f, 0.0f, 0.0f}));
    SUBCASE("a size is broken and repaired")
    {
        test.Step();
        target.Get<BoxCollider>().size = {0.0f, 1.0f, 1.0f};
        CHECK(IsNear(test.RayDistance(), 8.5f, TOLERANCE));
        target.Get<BoxCollider>().size = {NOT_A_NUMBER, 1.0f, 1.0f};
        CHECK(IsNear(test.RayDistance(), 8.5f, TOLERANCE));
        target.Get<BoxCollider>().size = {1.0f, 1.0f, 1.0f};
        CHECK(IsNear(test.RayDistance(), 4.5f, TOLERANCE));
        CHECK(log.Count("使わない") == 0);
    }
    SUBCASE("a broken size is reported by the step")
    {
        test.Step();
        target.Get<BoxCollider>().size = {0.0f, 1.0f, 1.0f};
        CHECK(IsNear(test.RayDistance(), 8.5f, TOLERANCE));
        CHECK(log.Count("使わない") == 0);
        test.Step();
        CHECK(IsNear(test.RayDistance(), 8.5f, TOLERANCE));
        CHECK(log.Count("使わない") == 1);
    }
    SUBCASE("a broken mass keeps the body for the query")
    {
        target.Add(MakeFree());
        test.Step();
        const SDEngine::Physics::BodyId id = test.Body(target);
        test.SetVelocity(target, {0.0f, 1.0f, 0.0f});
        target.Get<Rigidbody>().mass = 0.0f;
        const auto hit = test.Ray();
        REQUIRE(hit.has_value());
        CHECK(IsNear(hit->distance, 4.5f, TOLERANCE));
        CHECK(hit->entity == target.GetGuid());
        CHECK(test.Body(target).value == id.value);
        SUBCASE("repaired")
        {
            target.Get<Rigidbody>().mass = 1.0f;
            test.Step();
            CHECK(IsNear(test.GetVelocity(target).linear, {0.0f, 1.0f, 0.0f}, TOLERANCE));
            CHECK(IsNear(test.World(target).y, 0.02f, TOLERANCE));
        }
        SUBCASE("left broken")
        {
            test.Step();
            CHECK(IsNear(test.RayDistance(), 4.5f, TOLERANCE));
            CHECK_FALSE(test.GetScene().GetPhysicsScene()->FindRigidbody(target.GetGuid()).has_value());
        }
    }
}

TEST_CASE("physics queries: a transform stays for the step when a collider changes")
{
    QueryScene test;
    const Entity target = test.AddTarget();
    test.Step();
    test.Local(target).local_position = {9.0f, 0.0f, 0.0f};
    test.Local(target).local_scale = {3.0f, 3.0f, 3.0f};
    float expected = 4.5f;
    float expected_after_step = 7.5f;
    SUBCASE("nothing")
    {
    }
    SUBCASE("size")
    {
        target.Get<BoxCollider>().size = {2.0f, 2.0f, 2.0f};
        expected = 4.0f;
        expected_after_step = 6.0f;
    }
    SUBCASE("layer")
    {
        target.Get<EntityInfo>().layer = 9;
    }
    SUBCASE("disabled and enabled")
    {
        target.Get<BoxCollider>().enabled = false;
        target.Get<BoxCollider>().enabled = true;
    }
    SUBCASE("a new collider elsewhere")
    {
        static_cast<void>(test.AddTarget({0.0f, 20.0f, 0.0f}));
    }
    CHECK(IsNear(test.RayDistance(), expected, TOLERANCE));
    test.Step();
    CHECK(IsNear(test.RayDistance(), expected_after_step, TOLERANCE));
}

TEST_CASE("physics queries: a query does not change the simulation")
{
    QueryScene test;
    const Entity box = test.AddTarget();
    box.Add(MakeFree());
    test.Step();
    test.SetVelocity(box, {1.0f, 0.0f, 0.0f});
    SUBCASE("disabled")
    {
        box.Get<BoxCollider>().enabled = false;
        CHECK_FALSE(test.Ray().has_value());
        box.Get<BoxCollider>().enabled = true;
    }
    SUBCASE("inactive")
    {
        box.Get<EntityInfo>().is_active = false;
        CHECK_FALSE(test.Ray().has_value());
        box.Get<EntityInfo>().is_active = true;
    }
    test.Step();
    CHECK(IsNear(test.GetVelocity(box).linear, {1.0f, 0.0f, 0.0f}, TOLERANCE));
    CHECK(IsNear(test.World(box).x, 5.02f, TOLERANCE));
}

namespace
{
    // どの参照にも同じ値を返す入口。値を変えたら、版を進める。
    class FixedMaterialProvider final : public IPhysicsMaterialProvider
    {
      public:
        FixedMaterialProvider()
        {
            SetPhysicsMaterialProvider(this);
        }

        ~FixedMaterialProvider() override
        {
            SetPhysicsMaterialProvider(nullptr);
        }

        FixedMaterialProvider(const FixedMaterialProvider&) = delete;
        FixedMaterialProvider& operator=(const FixedMaterialProvider&) = delete;

        [[nodiscard]] SDEngine::Physics::SurfaceMaterial Find(const SDEngine::AssetRef&) override
        {
            return this->value;
        }

        [[nodiscard]] uint64_t GetRevision() const noexcept override
        {
            return this->revision;
        }

        void SetBounciness(float bounciness)
        {
            this->value.bounciness = bounciness;
            ++this->revision;
        }

      private:
        SDEngine::Physics::SurfaceMaterial value;
        uint64_t revision = 1;
    };
}

TEST_CASE("physics queries: a material changed while a collider is off reaches the next step")
{
    // 入口は、世界を持つ Scene より後に外す。
    FixedMaterialProvider provider;
    PhysicsTestScene test;
    static_cast<void>(test.AddFloor());
    const Entity ball = test.Create("Ball", {0.0f, 2.0f, 0.0f});
    ball.Add(SphereCollider{});
    ball.Add(Rigidbody{});
    test.Step();
    const auto turn_off_and_on = [&](const std::function<void(bool)>& set_on) {
        set_on(false);
        provider.SetBounciness(1.0f);
        // 切った形は検索で集まらないので、検索が版を覚えると、次の刻みが前の値を使い続ける。
        static_cast<void>(Raycast(test.GetScene(), ORIGIN, RIGHT));
        set_on(true);
    };
    SUBCASE("disabled")
    {
        turn_off_and_on([&](bool is_on) { ball.Get<SphereCollider>().enabled = is_on; });
    }
    SUBCASE("inactive")
    {
        turn_off_and_on([&](bool is_on) { ball.Get<EntityInfo>().is_active = is_on; });
    }
    float highest_speed_up = 0.0f;
    for (int step = 0; step < 60; ++step)
    {
        test.Step();
        highest_speed_up = std::max(highest_speed_up, test.GetVelocity(ball).linear.y);
    }
    // 1.5 m 落ちて約 5.4 m/s で当たる。床は検索で新しい値になるので、球が前の値（0）のままだと、
    // 2 つの平均の 0.5 で約 2.7 m/s しか返らない。
    CHECK(highest_speed_up > 4.0f);
}

TEST_CASE("physics queries: unchanged frames do not walk the scene")
{
    QueryScene test;
    std::vector<Entity> boxes;
    for (int index = 0; index < 100; ++index)
    {
        boxes.push_back(test.AddTarget({5.0f + static_cast<float>(index) * 2.0f, 0.0f, 0.0f}));
    }
    test.Step();
    Scene& scene = test.GetScene();
    const PhysicsScene& physics = *scene.GetPhysicsScene();
    const uint64_t start = physics.GetQuerySyncCount();
    CHECK(test.Ray().has_value());
    CHECK(test.Ray().has_value());
    CHECK(physics.GetQuerySyncCount() - start == 0);

    const uint64_t revision = scene.GetPhysicsRevision();
    static_cast<void>(boxes[3].Read<BoxCollider>());
    test.Local(boxes[3]).local_position.y = 1.0f;
    CHECK(scene.GetPhysicsRevision() == revision);
    CHECK(test.Ray().has_value());
    CHECK(physics.GetQuerySyncCount() - start == 0);

    boxes[3].Get<BoxCollider>().size = {2.0f, 2.0f, 2.0f};
    CHECK(scene.GetPhysicsRevision() != revision);
    CHECK(test.Ray().has_value());
    CHECK(test.Ray().has_value());
    CHECK(physics.GetQuerySyncCount() - start == 1);
}

TEST_CASE("physics queries: triggers do not change the mass")
{
    QueryScene test;
    const auto add_trigger_child = [&test](Entity parent) {
        const Entity child = test.CreateChild(parent, "Trigger", {2.0f, 0.0f, 0.0f});
        child.Add(BoxCollider{.is_trigger = true});
    };
    const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f});
    box.Add(BoxCollider{});
    box.Add(MakeFree(2.0f));
    add_trigger_child(box);
    const Entity trigger_only = test.Create("TriggerOnly", {0.0f, 10.0f, 0.0f});
    trigger_only.Add(MakeFree(2.0f));
    add_trigger_child(trigger_only);
    const Entity empty = test.Create("Empty", {0.0f, 20.0f, 0.0f});
    empty.Add(MakeFree(2.0f));
    test.Step();

    const std::array<Entity, 3> bodies{box, trigger_only, empty};
    const std::array<float, 3> speeds{3.0f, 1.0f, 0.5f};
    for (size_t index = 0; index < bodies.size(); ++index)
    {
        CAPTURE(index);
        const Entity body = bodies[index];
        CHECK(IsNear(test.GetWorld().GetBodyCenterOfMass(test.Body(body)), test.World(body), TOLERANCE));
        RigidbodyControl(test.GetScene(), body).AddTorque({0.0f, 1.0f, 0.0f}, ForceMode::Impulse);
    }
    test.Step();
    for (size_t index = 0; index < bodies.size(); ++index)
    {
        CAPTURE(index);
        CHECK(IsNear(test.GetVelocity(bodies[index]).angular.y, speeds[index], TOLERANCE));
    }
}

TEST_CASE("physics queries: triggers do not wake the bodies around")
{
    QueryScene test;
    const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f});
    box.Add(BoxCollider{});
    box.Add(MakeFree());
    enum class Change
    {
        Move,
        Resize,
        Destroy,
        MakeSolid,
        MakeTrigger
    };
    Change change = Change::Move;
    SUBCASE("moved")
    {
        change = Change::Move;
    }
    SUBCASE("resized")
    {
        change = Change::Resize;
    }
    SUBCASE("destroyed")
    {
        change = Change::Destroy;
    }
    SUBCASE("made solid")
    {
        change = Change::MakeSolid;
    }
    SUBCASE("made a trigger")
    {
        change = Change::MakeTrigger;
    }
    const bool is_trigger_at_first = change != Change::MakeTrigger;
    const bool expected = change != Change::MakeSolid && change != Change::MakeTrigger;
    const Entity other = test.AddTarget({is_trigger_at_first ? 0.9f : 1.0f, 0.0f, 0.0f});
    other.Get<BoxCollider>().is_trigger = is_trigger_at_first;
    test.Step();
    RigidbodyControl control(test.GetScene(), box);
    control.Sleep();
    REQUIRE(control.IsSleeping());
    switch (change)
    {
    case Change::Move:
        test.Local(other).local_position = {3.0f, 0.0f, 0.0f};
        break;
    case Change::Resize:
        other.Get<BoxCollider>().size = {2.0f, 2.0f, 2.0f};
        break;
    case Change::Destroy:
        test.GetScene().DestroyEntity(other);
        break;
    case Change::MakeSolid:
        other.Get<BoxCollider>().is_trigger = false;
        break;
    case Change::MakeTrigger:
        other.Get<BoxCollider>().is_trigger = true;
        break;
    }
    test.Step();
    CHECK(control.IsSleeping() == expected);
}

TEST_CASE("physics queries: a script DLL can call Raycast")
{
    // DLL の登録は 1 回だけ。読んだあとに、登録済みのシステムから場面を作る。
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    for (const bool has_target : {true, false})
    {
        CAPTURE(has_target);
        QueryScene test;
        const Entity caster = test.Create("FixtureRaycast", {0.0f, 0.0f, 0.0f});
        if (has_target)
        {
            static_cast<void>(test.AddTarget());
        }
        test.Step(2);
        CHECK(caster.Read<EntityInfo>().name == (has_target ? "FixtureRaycast:Hit" : "FixtureRaycast"));
    }
}

TEST_CASE("physics queries: a scene without physics parts has no hit")
{
    uint32_t calls = 0;
    uint32_t hits = 0;
    QueryScene test(
        MakeProbe(SDEngine::FrameTiming::Simulation, SystemRunMode::PlayingOnly, [&](SystemContext& context) {
            ++calls;
            hits += CountHittingQueries(context.scene);
        }));
    static_cast<void>(test.Create("Empty", {5.0f, 0.0f, 0.0f}));
    test.RunFrame(0.004f);
    test.RunFrame(PHYSICS_STEP_SECONDS);
    CHECK(calls == 2);
    CHECK(hits == 0);
    CHECK(test.GetScene().GetPhysicsScene() == nullptr);
}

TEST_CASE("physics queries: nothing is hit while stopped")
{
    uint32_t calls = 0;
    uint32_t hits = 0;
    std::optional<RaycastHit> ray;
    QueryScene test(MakeProbe(SDEngine::FrameTiming::Simulation, SystemRunMode::Always, [&](SystemContext& context) {
        ++calls;
        hits += CountHittingQueries(context.scene);
        ray = Raycast(context.scene, ORIGIN, RIGHT);
    }));
    static_cast<void>(test.AddTarget());
    test.RunFrame(PHYSICS_STEP_SECONDS, false);
    CHECK(calls == 1);
    CHECK(hits == 0);
    CHECK(CountHittingQueries(test.GetScene()) == 0);
    CHECK(test.GetScene().GetPhysicsScene() == nullptr);

    test.RunFrame(0.004f);
    CHECK(calls == 2);
    CHECK(hits == 8);
    CHECK(IsHitAt(ray, 4.5f));
    // 世界ができたあとは、Run の外でも調べられる。
    CHECK(CountHittingQueries(test.GetScene()) == 8);
}

TEST_CASE("physics queries: the first frame hits before any step")
{
    SDEngine::FrameTiming timing = SDEngine::FrameTiming::Initialization;
    float seconds = PHYSICS_STEP_SECONDS;
    SUBCASE("initialization")
    {
    }
    SUBCASE("fixed update")
    {
        timing = SDEngine::FrameTiming::FixedUpdate;
    }
    SUBCASE("simulation without a step")
    {
        timing = SDEngine::FrameTiming::Simulation;
        seconds = 0.004f;
    }
    uint32_t calls = 0;
    uint32_t hits = 0;
    std::optional<RaycastHit> ray;
    QueryScene test(MakeProbe(timing, SystemRunMode::PlayingOnly, [&](SystemContext& context) {
        ++calls;
        hits += CountHittingQueries(context.scene);
        ray = Raycast(context.scene, ORIGIN, RIGHT);
    }));
    static_cast<void>(test.AddTarget());
    const Entity falling = test.AddBox("Falling", {0.0f, 10.0f, 0.0f});
    test.RunFrame(seconds);
    CHECK(calls == 1);
    CHECK(hits == 8);
    CHECK(IsHitAt(ray, 4.5f));
    if (seconds < PHYSICS_STEP_SECONDS)
    {
        // 検索は、世界を進めない。
        CHECK(test.GetWorld().GetBodyPose(test.Body(falling)).position == Vector3{0.0f, 10.0f, 0.0f});
        CHECK(test.GetVelocity(falling).linear == Vector3{});
    }
}

TEST_CASE("physics queries: a world made by a query uses the project settings")
{
    bool pushes_first = false;
    SUBCASE("the query makes the world")
    {
    }
    SUBCASE("a force makes the physics scene first")
    {
        pushes_first = true;
    }
    std::optional<Entity> pushed;
    uint32_t calls = 0;
    QueryScene test(
        MakeProbe(SDEngine::FrameTiming::Initialization, SystemRunMode::PlayingOnly, [&](SystemContext& context) {
            if (calls++ != 0)
            {
                return;
            }
            if (pushes_first)
            {
                RigidbodyControl(context.scene, *pushed).AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
            }
            static_cast<void>(Raycast(context.scene, ORIGIN, RIGHT));
        }));
    SDEngine::Asset::PhysicsManagerSettings settings;
    settings.gravity = {0.0f, -1.0f, 0.0f};
    settings.layer_collision_matrix[8] &= ~(1u << 9);
    settings.layer_collision_matrix[9] &= ~(1u << 8);
    test.GetRunner().SetPhysicsSettings(settings);

    const Entity ground = test.AddTarget({0.0f, 0.0f, 0.0f});
    ground.Get<EntityInfo>().layer = 8;
    const Entity inside = test.AddBox("Inside", {0.0f, 0.0f, 0.0f});
    inside.Get<EntityInfo>().layer = 9;
    const Entity apart = test.AddBox("Apart", {20.0f, 0.0f, 0.0f});
    pushed = apart;
    test.RunFrame(PHYSICS_STEP_SECONDS);
    CHECK(calls == 1);
    CHECK(IsNear(test.GetVelocity(inside).linear, {0.0f, -0.02f, 0.0f}, 0.0001f));
    CHECK(IsNear(test.GetVelocity(apart).linear, {pushes_first ? 1.0f : 0.0f, -0.02f, 0.0f}, 0.0001f));
}

TEST_CASE("physics queries: a query before the first step keeps the result")
{
    const auto run = [](bool does_query) {
        std::optional<Entity> pushed;
        uint32_t calls = 0;
        QueryScene test(
            MakeProbe(SDEngine::FrameTiming::Initialization, SystemRunMode::PlayingOnly, [&](SystemContext& context) {
                if (calls++ != 0)
                {
                    return;
                }
                RigidbodyControl(context.scene, *pushed).AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
                if (does_query)
                {
                    CHECK(Raycast(context.scene, {-10.0f, 0.5f, 0.0f}, RIGHT).has_value());
                }
                RigidbodyControl(context.scene, *pushed).AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
            }));
        std::vector<Entity> entities;
        entities.push_back(test.AddFloor());
        for (int index = 0; index < 5; ++index)
        {
            entities.push_back(test.AddBox("Box", {0.0f, 0.5f + static_cast<float>(index), 0.0f}));
        }
        pushed = entities[3];
        const Entity body = test.AddBox("Body", {4.0f, 0.5f, 0.0f});
        const Entity child = test.CreateChild(body, "Child", {0.0f, 1.0f, 0.0f});
        child.Add(SphereCollider{});
        entities.push_back(body);
        entities.push_back(child);
        test.Step(60);
        std::vector<Transform> transforms;
        for (const Entity entity : entities)
        {
            transforms.push_back(entity.Read<Transform>());
        }
        return transforms;
    };
    const std::vector<Transform> plain = run(false);
    const std::vector<Transform> queried = run(true);
    REQUIRE(plain.size() == queried.size());
    for (size_t index = 0; index < plain.size(); ++index)
    {
        CAPTURE(index);
        CHECK(IsSameBits(plain[index], queried[index]));
    }
}

TEST_CASE("physics queries: a query between steps does not change the shown pose")
{
    const auto run = [](bool does_query) {
        QueryScene test;
        const Entity box = test.AddTarget({0.0f, 5.0f, 0.0f});
        Rigidbody rigidbody = MakeFree();
        rigidbody.interpolate = RigidbodyInterpolation::Interpolate;
        box.Add(rigidbody);
        test.Step();
        test.SetVelocity(box, {1.0f, 0.0f, 0.0f});
        test.Step(2);
        // 刻みの無いフレームの前に、新しい Collider を作る。
        static_cast<void>(test.AddTarget());
        if (does_query)
        {
            CHECK(IsNear(test.RayDistance(), 4.5f, TOLERANCE));
        }
        test.RunFrame(0.004f);
        return box.Read<Transform>();
    };
    const Transform plain = run(false);
    const Transform queried = run(true);
    CHECK(IsSameBits(plain, queried));
    CHECK(plain.local_position.x > 0.0f);
}

TEST_CASE("physics queries: a changed frame is synced in a recorded time")
{
    QueryScene test;
    std::vector<Entity> boxes;
    for (int index = 0; index < 1000; ++index)
    {
        boxes.push_back(test.AddTarget({5.0f + static_cast<float>(index) * 2.0f, 0.0f, 0.0f}));
    }
    test.Step();
    constexpr int FRAME_COUNT = 100;
    uint32_t hit_count = 0;
    const auto begin = std::chrono::steady_clock::now();
    for (int index = 0; index < FRAME_COUNT; ++index)
    {
        // 毎回 1 つの箱の大きさを変えて、検索の前に階層を回らせる。
        boxes[500].Get<BoxCollider>().size.y = index % 2 == 0 ? 1.5f : 1.0f;
        hit_count += test.Ray().has_value() ? 1u : 0u;
    }
    const std::chrono::duration<double, std::micro> elapsed = std::chrono::steady_clock::now() - begin;
    CHECK(hit_count == FRAME_COUNT);
    MESSAGE("箱 1000 個で 1 つを変えたあとの Raycast 1 回: ", elapsed.count() / FRAME_COUNT, " マイクロ秒");
}
