#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Asset/ModelData.h"
#include "Core/FrameTiming.h"
#include "Physics/MeshShape.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsMeshProvider.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/System.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Float3;
    using SDEngine::Guid;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;

    constexpr Vector3 DOWN{0.0f, -1.0f, 0.0f};

    // 内蔵のメッシュから形を作る入口。同じメッシュ、Convex、拡大には、同じ形を返す。
    class BuiltinMeshProvider final : public IPhysicsMeshProvider
    {
      public:
        BuiltinMeshProvider() : model(SDEngine::Asset::BuiltinAssets::CreateModelData())
        {
            SetPhysicsMeshProvider(this);
        }

        ~BuiltinMeshProvider() override
        {
            SetPhysicsMeshProvider(nullptr);
        }

        BuiltinMeshProvider(const BuiltinMeshProvider&) = delete;
        BuiltinMeshProvider& operator=(const BuiltinMeshProvider&) = delete;

        [[nodiscard]] static AssetRef Ref(std::string_view name)
        {
            for (const SDEngine::Asset::BuiltinAssetInfo& info : SDEngine::Asset::BuiltinAssets::GetAssets())
            {
                if (info.name == name)
                {
                    std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
                    bytes[0] = 1;
                    return AssetRef{Guid(bytes), info.file_id};
                }
            }
            FAIL("no builtin mesh has this name");
            return {};
        }

        std::shared_ptr<const SDEngine::Physics::MeshShape> Find(const AssetRef& mesh, bool is_convex,
                                                                 const Vector3& scale) override
        {
            for (const Entry& entry : this->entries)
            {
                if (entry.file_id == mesh.file_id && entry.is_convex == is_convex &&
                    IsNear(entry.scale, scale, 1.0e-4f))
                {
                    return entry.shape;
                }
            }
            const auto assets = SDEngine::Asset::BuiltinAssets::GetAssets();
            for (size_t index = 0; index < this->model.meshes.size(); ++index)
            {
                if (assets[index].file_id != mesh.file_id)
                {
                    continue;
                }
                std::vector<Float3> vertices;
                std::vector<uint32_t> indices;
                for (const SDEngine::Asset::MeshPrimitive& primitive : this->model.meshes[index].primitives)
                {
                    const uint32_t base = static_cast<uint32_t>(vertices.size());
                    for (const SDEngine::Asset::Vertex& vertex : primitive.vertices)
                    {
                        vertices.push_back(vertex.position);
                    }
                    for (const uint32_t vertex_index : primitive.indices)
                    {
                        indices.push_back(base + vertex_index);
                    }
                }
                auto created = SDEngine::Physics::MeshShape::Create(vertices, indices, scale, is_convex);
                this->entries.push_back(
                    Entry{mesh.file_id, is_convex, scale, created.has_value() ? *created : nullptr});
                return this->entries.back().shape;
            }
            return nullptr;
        }

      private:
        struct Entry
        {
            int64_t file_id = 0;
            bool is_convex = false;
            Vector3 scale;
            std::shared_ptr<const SDEngine::Physics::MeshShape> shape;
        };

        SDEngine::Asset::ModelData model;
        std::vector<Entry> entries;
    };

    Entity AddMesh(PhysicsTestScene& test, const std::string& name, const Vector3& position, std::string_view mesh,
                   bool is_convex = false, bool is_trigger = false)
    {
        const Entity entity = test.Create(name, position);
        MeshCollider collider;
        collider.mesh = BuiltinMeshProvider::Ref(mesh);
        collider.convex = is_convex;
        collider.is_trigger = is_trigger;
        entity.Add(collider);
        return entity;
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

    // x の位置で、上から下へ線を飛ばす。
    std::optional<RaycastHit> RayDown(PhysicsTestScene& test, float x)
    {
        return Raycast(test.GetScene(), Vector3{x + 1.0f, 100.0f, 2.0f}, DOWN);
    }
}

TEST_CASE("mesh collider: a kinematic mesh carries the contact")
{
    BuiltinMeshProvider provider;
    PhysicsTestScene test;
    const Entity floor = AddMesh(test, "Floor", {0.0f, 0.0f, 0.0f}, "Plane");
    Rigidbody rigidbody;
    rigidbody.is_kinematic = true;
    floor.Add(rigidbody);
    const Entity box = test.AddBox("Box", {0.0f, 5.0f, 0.0f});

    test.Step(200);

    CHECK(IsNear(test.World(box).y, 0.5f, 0.02f));
    CHECK(GetLength(test.GetVelocity(box).linear) < 0.01f);
    CHECK(IsNear(test.World(floor).y, 0.0f, 0.001f));
}

TEST_CASE("mesh collider: a scene with only a mesh collider is hit")
{
    BuiltinMeshProvider provider;

    SUBCASE("before the first step")
    {
        // 最初の刻みより前に動くシステムから調べる。物理の世界は、この検索が作る。
        std::optional<RaycastHit> hit;
        uint32_t calls = 0;
        SystemDesc probe;
        probe.name = "MeshColliderProbeSystem";
        probe.timing = SDEngine::FrameTiming::Initialization;
        probe.run_mode = SystemRunMode::PlayingOnly;
        probe.factory = [&] {
            return std::make_unique<CallbackSystem>([&](SystemContext& context) {
                if (calls++ == 0)
                {
                    hit = Raycast(context.scene, Vector3{1.0f, 100.0f, 2.0f}, DOWN);
                }
            });
        };
        PhysicsTestScene test({probe});
        const Entity plane = AddMesh(test, "Plane", {0.0f, 0.0f, 0.0f}, "Plane");
        test.Step();
        CHECK(calls == 1);
        REQUIRE(hit.has_value());
        CHECK(hit->collider == plane.GetGuid());
        CHECK(IsNear(hit->point.y, 0.0f, 0.001f));
    }

    SUBCASE("after one step")
    {
        PhysicsTestScene test;
        const Entity plane = AddMesh(test, "Plane", {0.0f, 0.0f, 0.0f}, "Plane");
        test.Step();
        const std::optional<RaycastHit> hit = RayDown(test, 0.0f);
        REQUIRE(hit.has_value());
        CHECK(hit->collider == plane.GetGuid());
        CHECK(IsNear(hit->point.y, 0.0f, 0.001f));
        CHECK(IsNear(hit->normal, Vector3{0.0f, 1.0f, 0.0f}, 0.001f));
        // 裏からは当たらない。
        CHECK_FALSE(Raycast(test.GetScene(), Vector3{1.0f, -100.0f, 2.0f}, Vector3{0.0f, 1.0f, 0.0f}).has_value());
    }
}

TEST_CASE("mesh collider: one collider gives one hit")
{
    BuiltinMeshProvider provider;
    PhysicsTestScene test;
    const Entity plane = AddMesh(test, "Plane", {0.0f, 0.0f, 0.0f}, "Plane");
    const Entity cube = AddMesh(test, "Cube", {0.0f, 3.0f, 0.0f}, "Cube");
    test.Step();

    // 面の真ん中は、2 つの三角形の境。どちらの三角形にも当たる。
    std::array<RaycastHit, 8> hits;
    const uint32_t count = RaycastAll(test.GetScene(), Vector3{0.0f, 10.0f, 0.0f}, DOWN, hits);
    REQUIRE(count == 2);
    CHECK(hits[0].collider == cube.GetGuid());
    CHECK(IsNear(hits[0].distance, 6.5f, 0.001f));
    CHECK(hits[1].collider == plane.GetGuid());
    CHECK(IsNear(hits[1].distance, 10.0f, 0.001f));

    const std::optional<RaycastHit> cast = SphereCast(test.GetScene(), Vector3{0.0f, 10.0f, 0.0f}, 0.5f, DOWN);
    REQUIRE(cast.has_value());
    CHECK(cast->collider == cube.GetGuid());
    CHECK(IsNear(cast->distance, 6.0f, 0.01f));

    std::array<ColliderHit, 8> overlaps;
    const uint32_t overlap_count =
        OverlapBox(test.GetScene(), Vector3{0.0f, 0.0f, 0.0f}, Vector3{2.0f, 0.5f, 2.0f}, {}, overlaps);
    REQUIRE(overlap_count == 1);
    CHECK(overlaps[0].collider == plane.GetGuid());
}

TEST_CASE("mesh collider: unusable pairs warn once")
{
    BuiltinMeshProvider provider;
    PhysicsLogCapture capture;
    PhysicsTestScene test;
    const Entity dynamic = AddMesh(test, "OnDynamic", {0.0f, 0.0f, 0.0f}, "Plane");
    dynamic.Add(Rigidbody{});
    const Entity parent = test.Create("Parent", {30.0f, 0.0f, 0.0f});
    parent.Add(Rigidbody{});
    const Entity child = test.CreateChild(parent, "UnderDynamic", {0.0f, 0.0f, 0.0f});
    MeshCollider child_collider;
    child_collider.mesh = BuiltinMeshProvider::Ref("Plane");
    child.Add(child_collider);
    static_cast<void>(AddMesh(test, "TriangleTrigger", {60.0f, 0.0f, 0.0f}, "Plane", false, true));

    test.Step(10);

    CHECK_FALSE(RayDown(test, 0.0f).has_value());
    CHECK_FALSE(RayDown(test, 30.0f).has_value());
    CHECK_FALSE(RayDown(test, 60.0f).has_value());
    CHECK(capture.Count("OnDynamic の MeshCollider", "Is Kinematic がオフの Rigidbody に使えない") == 1);
    CHECK(capture.Count("UnderDynamic の MeshCollider", "Is Kinematic がオフの Rigidbody に使えない") == 1);
    CHECK(capture.Count("TriangleTrigger の MeshCollider", "Trigger にできない") == 1);
    CHECK(capture.warnings.size() == 3);
    CHECK(capture.errors.empty());
}

TEST_CASE("mesh collider: usable pairs do not warn")
{
    BuiltinMeshProvider provider;
    PhysicsLogCapture capture;
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Static", {0.0f, 0.0f, 0.0f}, "Plane"));
    const Entity kinematic = AddMesh(test, "Kinematic", {30.0f, 0.0f, 0.0f}, "Plane");
    Rigidbody kinematic_body;
    kinematic_body.is_kinematic = true;
    kinematic.Add(kinematic_body);
    const Entity convex = AddMesh(test, "ConvexDynamic", {60.0f, 0.0f, 0.0f}, "Plane", true);
    convex.Add(Rigidbody{});
    static_cast<void>(AddMesh(test, "ConvexTrigger", {90.0f, 0.0f, 0.0f}, "Plane", true, true));
    const Entity disabled = AddMesh(test, "Disabled", {120.0f, 0.0f, 0.0f}, "Plane");
    disabled.Get<MeshCollider>().enabled = false;
    // 空の Mesh は、形が無いだけで、警告しない。
    test.Create("Empty", {150.0f, 0.0f, 0.0f}).Add(MeshCollider{});

    test.Step(10);

    CHECK(RayDown(test, 0.0f).has_value());
    CHECK(RayDown(test, 30.0f).has_value());
    CHECK(RayDown(test, 60.0f).has_value());
    CHECK(RayDown(test, 90.0f).has_value());
    CHECK_FALSE(RayDown(test, 120.0f).has_value());
    CHECK_FALSE(RayDown(test, 150.0f).has_value());
    CHECK(capture.warnings.empty());
    CHECK(capture.errors.empty());
}

TEST_CASE("mesh collider: a pair can be fixed and broken again")
{
    BuiltinMeshProvider provider;
    PhysicsLogCapture capture;
    PhysicsTestScene test;
    const Entity plane = AddMesh(test, "Plane", {0.0f, 0.0f, 0.0f}, "Plane");
    Rigidbody rigidbody;
    rigidbody.is_kinematic = true;
    plane.Add(rigidbody);
    test.Step(2);
    CHECK(RayDown(test, 0.0f).has_value());

    plane.Get<Rigidbody>().is_kinematic = false;
    test.Step(2);
    CHECK_FALSE(RayDown(test, 0.0f).has_value());
    CHECK(capture.warnings.size() == 1);

    plane.Get<Rigidbody>().is_kinematic = true;
    test.Step(2);
    CHECK(RayDown(test, 0.0f).has_value());

    plane.Get<Rigidbody>().is_kinematic = false;
    test.Step(2);
    CHECK_FALSE(RayDown(test, 0.0f).has_value());
    CHECK(capture.Count("Plane の MeshCollider", "Is Kinematic がオフの Rigidbody に使えない") == 2);
    CHECK(capture.warnings.size() == 2);
}

TEST_CASE("mesh collider: a fully frozen dynamic body is still unusable")
{
    BuiltinMeshProvider provider;
    PhysicsLogCapture capture;
    PhysicsTestScene test;
    const Entity frozen = AddMesh(test, "Frozen", {0.0f, 0.0f, 0.0f}, "Plane");
    Rigidbody rigidbody;
    rigidbody.freeze_position_x = true;
    rigidbody.freeze_position_y = true;
    rigidbody.freeze_position_z = true;
    rigidbody.freeze_rotation_x = true;
    rigidbody.freeze_rotation_y = true;
    rigidbody.freeze_rotation_z = true;
    frozen.Add(rigidbody);

    test.Step(10);

    CHECK_FALSE(RayDown(test, 0.0f).has_value());
    CHECK(capture.Count("Frozen の MeshCollider", "Is Kinematic がオフの Rigidbody に使えない") == 1);
    CHECK(capture.warnings.size() == 1);
    CHECK(capture.errors.empty());
}

TEST_CASE("mesh collider: a convex trigger does not change the mass")
{
    BuiltinMeshProvider provider;
    PhysicsTestScene test;
    const Entity plain = test.AddBox("Plain", {0.0f, 5.0f, 0.0f});
    plain.Get<Rigidbody>().use_gravity = false;
    const Entity with_trigger = test.AddBox("WithTrigger", {30.0f, 5.0f, 0.0f});
    with_trigger.Get<Rigidbody>().use_gravity = false;
    const Entity child = test.CreateChild(with_trigger, "Trigger", {5.0f, 0.0f, 0.0f});
    MeshCollider collider;
    collider.mesh = BuiltinMeshProvider::Ref("Cube");
    collider.convex = true;
    collider.is_trigger = true;
    child.Add(collider);

    test.Step(2);

    const Vector3 plain_center = test.GetWorld().GetBodyCenterOfMass(test.Body(plain));
    const Vector3 trigger_center = test.GetWorld().GetBodyCenterOfMass(test.Body(with_trigger));
    CHECK(IsNear(plain_center, Vector3{0.0f, 5.0f, 0.0f}, 0.001f));
    CHECK(IsNear(trigger_center, Vector3{30.0f, 5.0f, 0.0f}, 0.001f));
    // Trigger の形は、体に入っている。
    const auto hit = Raycast(test.GetScene(), Vector3{35.0f, 50.0f, 0.0f}, DOWN);
    REQUIRE(hit.has_value());
    CHECK(hit->collider == child.GetGuid());
}

TEST_CASE("mesh collider: layers and triggers stay with each body")
{
    BuiltinMeshProvider provider;
    PhysicsTestScene test;
    const auto add_cube = [&](const std::string& name, float x, int32_t layer, bool is_trigger) {
        const Entity entity = AddMesh(test, name, {x, 0.0f, 0.0f}, "Cube", true, is_trigger);
        entity.Get<EntityInfo>().layer = layer;
        return entity;
    };
    // 同じ形を、値の違う体が共有する。最後に作った体の値が、前の体に移らないこと。
    const Entity plain = add_cube("Plain", 0.0f, 0, false);
    const Entity layered = add_cube("Layered", 30.0f, 5, false);
    const Entity trigger = add_cube("Trigger", 60.0f, 0, true);
    // 1 つの体に、値の違う Collider が 2 つ。
    const Entity body = test.Create("Body", {90.0f, 0.0f, 0.0f});
    Rigidbody rigidbody;
    rigidbody.is_kinematic = true;
    body.Add(rigidbody);
    const auto add_child = [&](const std::string& name, float x, int32_t layer, bool is_trigger) {
        const Entity child = test.CreateChild(body, name, {x, 0.0f, 0.0f});
        child.Get<EntityInfo>().layer = layer;
        MeshCollider collider;
        collider.mesh = BuiltinMeshProvider::Ref("Cube");
        collider.convex = true;
        collider.is_trigger = is_trigger;
        child.Add(collider);
        return child;
    };
    const Entity child_layered = add_child("ChildLayered", 0.0f, 5, false);
    const Entity child_trigger = add_child("ChildTrigger", 5.0f, 0, true);
    // Trigger と Plain に重ねた箱。
    const Entity in_trigger = test.AddBox("InTrigger", {60.0f, 0.0f, 0.0f});
    in_trigger.Get<Rigidbody>().use_gravity = false;
    const Entity on_plain = test.AddBox("OnPlain", {0.0f, 0.99f, 0.0f});

    test.Step(3);

    const auto ray = [&](float x, const QueryOptions& options) -> std::optional<Guid> {
        const auto hit =
            Raycast(test.GetScene(), Vector3{x + 0.3f, 100.0f, 0.3f}, DOWN, INFINITE_QUERY_DISTANCE, options);
        return hit ? std::optional<Guid>(hit->collider) : std::nullopt;
    };
    const QueryOptions only_layer_5{.layer_mask = 1u << 5};
    const QueryOptions only_layer_0{.layer_mask = 1u << 0};
    const QueryOptions no_triggers{.hits_triggers = false};
    CHECK(ray(30.0f, only_layer_5) == layered.GetGuid());
    CHECK_FALSE(ray(30.0f, only_layer_0).has_value());
    CHECK_FALSE(ray(60.0f, only_layer_5).has_value());
    CHECK(ray(90.0f, only_layer_5) == child_layered.GetGuid());
    CHECK_FALSE(ray(90.0f, only_layer_0).has_value());
    CHECK(ray(95.0f, only_layer_0) == child_trigger.GetGuid());
    CHECK_FALSE(ray(95.0f, only_layer_5).has_value());
    CHECK_FALSE(ray(95.0f, no_triggers).has_value());
    CHECK(ray(90.0f, no_triggers) == child_layered.GetGuid());
    CHECK(ray(30.0f, no_triggers) == layered.GetGuid());

    // Trigger の知らせは Trigger の体だけ、当たった知らせは Trigger でない体だけ。
    bool has_trigger_event = false;
    for (const TriggerEvent& event : GetTriggerEvents(test.GetScene()))
    {
        const bool is_expected = (event.collider_a == trigger.GetGuid() && event.collider_b == in_trigger.GetGuid()) ||
                                 (event.collider_b == trigger.GetGuid() && event.collider_a == in_trigger.GetGuid());
        CHECK(is_expected);
        has_trigger_event = has_trigger_event || is_expected;
    }
    CHECK(has_trigger_event);
    bool has_collision_event = false;
    for (const CollisionEvent& event : GetCollisionEvents(test.GetScene()))
    {
        const bool is_expected = (event.collider_a == plain.GetGuid() && event.collider_b == on_plain.GetGuid()) ||
                                 (event.collider_b == plain.GetGuid() && event.collider_a == on_plain.GetGuid());
        CHECK(is_expected);
        has_collision_event = has_collision_event || is_expected;
    }
    CHECK(has_collision_event);
    // Trigger は押し返さない。
    CHECK(IsNear(test.World(in_trigger), Vector3{60.0f, 0.0f, 0.0f}, 0.001f));
}

TEST_CASE("mesh collider: a trigger and a mesh on one body")
{
    BuiltinMeshProvider provider;
    PhysicsLogCapture capture;
    PhysicsTestScene test;
    const Entity floor = AddMesh(test, "Floor", {0.0f, 0.0f, 0.0f}, "Plane");
    const Entity body = AddMesh(test, "Body", {0.0f, 0.0f, 0.0f}, "Cube", true, true);
    Rigidbody rigidbody;
    rigidbody.is_kinematic = true;
    body.Add(rigidbody);
    const Entity child = test.CreateChild(body, "Child", {0.0f, 0.0f, 0.0f});
    MeshCollider collider;
    collider.mesh = BuiltinMeshProvider::Ref("Plane");
    child.Add(collider);

    test.Step(5);

    // 三角形どうしの組（Floor と Child）は、Jolt が扱えないので通さない。
    CHECK(GetCollisionEvents(test.GetScene()).empty());
    bool has_trigger_event = false;
    for (const TriggerEvent& event : GetTriggerEvents(test.GetScene()))
    {
        const bool is_expected = (event.collider_a == body.GetGuid() && event.collider_b == floor.GetGuid()) ||
                                 (event.collider_b == body.GetGuid() && event.collider_a == floor.GetGuid());
        CHECK(is_expected);
        has_trigger_event = has_trigger_event || is_expected;
    }
    CHECK(has_trigger_event);
    CHECK(capture.warnings.empty());
    CHECK(capture.errors.empty());
}
