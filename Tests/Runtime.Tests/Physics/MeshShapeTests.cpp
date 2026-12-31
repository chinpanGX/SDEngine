#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Asset/ModelData.h"
#include "Physics/MeshShape.h"
#include "Physics/PhysicsWorld.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Float3;
    using SDEngine::Vector3;
    using namespace SDEngine::Physics;

    constexpr float STEP_SECONDS = 0.02f;

    struct Triangles
    {
        std::vector<Float3> vertices;
        std::vector<uint32_t> indices;
    };

    // 10 m 四方の床。表は +Y。
    Triangles MakeFloor()
    {
        return {{{-5.0f, 0.0f, -5.0f}, {5.0f, 0.0f, -5.0f}, {5.0f, 0.0f, 5.0f}, {-5.0f, 0.0f, 5.0f}},
                {0, 3, 2, 0, 2, 1}};
    }

    Triangles MakeBuiltin(size_t mesh_index)
    {
        const SDEngine::Asset::ModelData model = SDEngine::Asset::BuiltinAssets::CreateModelData();
        Triangles result;
        for (const SDEngine::Asset::MeshPrimitive& primitive : model.meshes[mesh_index].primitives)
        {
            const uint32_t base = static_cast<uint32_t>(result.vertices.size());
            for (const SDEngine::Asset::Vertex& vertex : primitive.vertices)
            {
                result.vertices.push_back(vertex.position);
            }
            for (const uint32_t index : primitive.indices)
            {
                result.indices.push_back(base + index);
            }
        }
        return result;
    }

    Bounds MakeBounds(const Triangles& triangles, const Vector3& scale)
    {
        Bounds bounds;
        for (const uint32_t index : triangles.indices)
        {
            const Float3& vertex = triangles.vertices[index];
            const Float3 position{vertex.x * scale.x, vertex.y * scale.y, vertex.z * scale.z};
            bounds.min = {std::min(bounds.min.x, position.x), std::min(bounds.min.y, position.y),
                          std::min(bounds.min.z, position.z)};
            bounds.max = {std::max(bounds.max.x, position.x), std::max(bounds.max.y, position.y),
                          std::max(bounds.max.z, position.z)};
        }
        return bounds;
    }

    void CheckBounds(const Bounds& actual, const Bounds& expected)
    {
        CHECK(std::abs(actual.min.x - expected.min.x) <= 0.01f);
        CHECK(std::abs(actual.min.y - expected.min.y) <= 0.01f);
        CHECK(std::abs(actual.min.z - expected.min.z) <= 0.01f);
        CHECK(std::abs(actual.max.x - expected.max.x) <= 0.01f);
        CHECK(std::abs(actual.max.y - expected.max.y) <= 0.01f);
        CHECK(std::abs(actual.max.z - expected.max.z) <= 0.01f);
    }

    ShapeDesc MakeMesh(std::shared_ptr<const MeshShape> mesh, uint32_t layer = 0)
    {
        ShapeDesc shape;
        shape.type = ShapeType::Mesh;
        shape.mesh = std::move(mesh);
        shape.layer = layer;
        return shape;
    }

    std::shared_ptr<const MeshShape> CreateMesh(const Triangles& triangles, const Vector3& scale, bool is_convex)
    {
        auto created = MeshShape::Create(triangles.vertices, triangles.indices, scale, is_convex);
        REQUIRE(created.has_value());
        return *created;
    }

    std::vector<QueryHit> CastRay(const PhysicsWorld& world, const Vector3& origin, const Vector3& direction,
                                  uint32_t layer_mask = 0xffffffffu)
    {
        std::vector<QueryHit> hits;
        QueryFilter filter;
        filter.layer_mask = layer_mask;
        world.CastRay(origin, direction, 100.0f, filter, hits);
        return hits;
    }
}

TEST_CASE("mesh shape: convex bounds match the vertices")
{
    for (size_t mesh_index = 0; mesh_index < 3; ++mesh_index)
    {
        const Triangles triangles = MakeBuiltin(mesh_index);
        for (const Vector3& scale : {Vector3{1.0f, 1.0f, 1.0f}, Vector3{2.0f, 0.5f, 1.0f}, Vector3{-1.0f, 1.0f, 1.0f}})
        {
            CAPTURE(mesh_index);
            CAPTURE(scale.x);
            const auto created = MeshShape::Create(triangles.vertices, triangles.indices, scale, true);
            REQUIRE(created.has_value());
            CHECK((*created)->IsConvex());
            CheckBounds((*created)->GetBounds(), MakeBounds(triangles, scale));
        }
    }
}

TEST_CASE("mesh shape: convex works past the vertex limit")
{
    constexpr uint32_t POINT_COUNT = 10000;
    constexpr float RADIUS = 50.0f;
    Triangles triangles;
    // 球の面に、らせんで点を並べる。端の点は、軸の上に乗らない。
    const float golden_angle = std::numbers::pi_v<float> * (3.0f - std::sqrt(5.0f));
    for (uint32_t i = 0; i < POINT_COUNT; ++i)
    {
        const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(POINT_COUNT);
        const float ring = std::sqrt(1.0f - y * y);
        const float angle = golden_angle * static_cast<float>(i);
        triangles.vertices.push_back({RADIUS * ring * std::cos(angle), RADIUS * y, RADIUS * ring * std::sin(angle)});
        triangles.indices.push_back(i);
        triangles.indices.push_back((i + 1) % POINT_COUNT);
        triangles.indices.push_back((i + 2) % POINT_COUNT);
    }
    const Vector3 scale{1.0f, 1.0f, 1.0f};
    const auto created = MeshShape::Create(triangles.vertices, triangles.indices, scale, true);
    REQUIRE(created.has_value());
    CheckBounds((*created)->GetBounds(), MakeBounds(triangles, scale));
}

TEST_CASE("mesh shape: bad input gives no shape")
{
    const Triangles floor = MakeFloor();
    const Vector3 one{1.0f, 1.0f, 1.0f};
    const std::vector<uint32_t> no_indices;
    const std::vector<uint32_t> collapsed{0, 0, 1, 1, 1, 1};
    const std::vector<uint32_t> outside{0, 1, 9};
    for (const bool is_convex : {false, true})
    {
        CAPTURE(is_convex);
        CHECK_FALSE(MeshShape::Create(floor.vertices, no_indices, one, is_convex).has_value());
        CHECK_FALSE(MeshShape::Create(floor.vertices, collapsed, one, is_convex).has_value());
        CHECK_FALSE(MeshShape::Create(floor.vertices, outside, one, is_convex).has_value());
        CHECK_FALSE(MeshShape::Create(floor.vertices, floor.indices, Vector3{0.0f, 1.0f, 1.0f}, is_convex).has_value());
    }
    // 平らなメッシュも、凸の形にできる。
    CHECK(MeshShape::Create(floor.vertices, floor.indices, one, true).has_value());

    PhysicsWorld world{PhysicsWorldDesc{}};
    ShapeDesc empty;
    empty.type = ShapeType::Mesh;
    const auto body = world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&empty, 1));
    REQUIRE_FALSE(body.has_value());
    CHECK(body.error() == PhysicsError::InvalidShape);
}

TEST_CASE("mesh shape: triangles are hit from the front only")
{
    const Triangles floor = MakeFloor();
    const Vector3 up{0.0f, 1.0f, 0.0f};
    const Vector3 down{0.0f, -1.0f, 0.0f};

    SUBCASE("not mirrored")
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        const ShapeDesc shape = MakeMesh(CreateMesh(floor, Vector3{1.0f, 1.0f, 1.0f}, false));
        REQUIRE(world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&shape, 1)).has_value());
        const std::vector<QueryHit> from_above = CastRay(world, Vector3{1.0f, 3.0f, 2.0f}, down);
        REQUIRE(from_above.size() == 1);
        CHECK(from_above[0].point.y == doctest::Approx(0.0f).epsilon(0.001));
        CHECK(from_above[0].normal.y == doctest::Approx(1.0f).epsilon(0.001));
        CHECK(CastRay(world, Vector3{1.0f, -3.0f, 2.0f}, up).empty());
    }

    SUBCASE("mirrored")
    {
        // 鏡写しにすると、表は下を向く。
        PhysicsWorld world{PhysicsWorldDesc{}};
        const ShapeDesc shape = MakeMesh(CreateMesh(floor, Vector3{1.0f, -1.0f, 1.0f}, false));
        REQUIRE(world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&shape, 1)).has_value());
        CHECK(CastRay(world, Vector3{1.0f, 3.0f, 2.0f}, down).empty());
        const std::vector<QueryHit> from_below = CastRay(world, Vector3{1.0f, -3.0f, 2.0f}, up);
        REQUIRE(from_below.size() == 1);
        CHECK(from_below[0].normal.y == doctest::Approx(-1.0f).epsilon(0.001));
    }

    SUBCASE("mirrored on a flat axis keeps the front")
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        const ShapeDesc shape = MakeMesh(CreateMesh(floor, Vector3{-1.0f, 1.0f, 1.0f}, false));
        REQUIRE(world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&shape, 1)).has_value());
        CHECK(CastRay(world, Vector3{1.0f, 3.0f, 2.0f}, down).size() == 1);
        CHECK(CastRay(world, Vector3{1.0f, -3.0f, 2.0f}, up).empty());
    }
}

TEST_CASE("mesh shape: bodies that share a shape keep their own data")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const std::shared_ptr<const MeshShape> mesh = CreateMesh(MakeFloor(), Vector3{1.0f, 1.0f, 1.0f}, false);

    // 同じ形を、レイヤーの違う 2 つの体と、形が 2 つある体で使う。
    const ShapeDesc low = MakeMesh(mesh, 1);
    const ShapeDesc high = MakeMesh(mesh, 2);
    BodyDesc high_desc;
    high_desc.pose.position = {0.0f, 10.0f, 0.0f};
    const auto low_body = world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&low, 1));
    const auto high_body = world.AddBody(high_desc, std::span<const ShapeDesc>(&high, 1));
    REQUIRE(low_body.has_value());
    REQUIRE(high_body.has_value());

    ShapeDesc far_box;
    far_box.position = {100.0f, 0.0f, 0.0f};
    far_box.layer = 3;
    ShapeDesc second = MakeMesh(mesh, 4);
    second.position = {0.0f, 20.0f, 0.0f};
    const std::vector<ShapeDesc> pair{far_box, second};
    const auto pair_body = world.AddBody(BodyDesc{}, pair);
    REQUIRE(pair_body.has_value());

    const Vector3 origin{1.0f, 30.0f, 2.0f};
    const Vector3 down{0.0f, -1.0f, 0.0f};
    CHECK(CastRay(world, origin, down).size() == 3);
    const std::vector<QueryHit> low_hits = CastRay(world, origin, down, 1u << 1);
    REQUIRE(low_hits.size() == 1);
    CHECK(low_hits[0].body == *low_body);
    CHECK(low_hits[0].shape_index == 0);
    const std::vector<QueryHit> high_hits = CastRay(world, origin, down, 1u << 2);
    REQUIRE(high_hits.size() == 1);
    CHECK(high_hits[0].body == *high_body);
    const std::vector<QueryHit> pair_hits = CastRay(world, origin, down, 1u << 4);
    REQUIRE(pair_hits.size() == 1);
    CHECK(pair_hits[0].body == *pair_body);
    CHECK(pair_hits[0].shape_index == 1);

    // 動く箱は、いちばん下の床で止まる。接触は、床の形の番号を持つ。
    ShapeDesc box;
    box.layer = 1;
    BodyDesc box_desc;
    box_desc.motion = BodyMotion::Dynamic;
    box_desc.pose.position = {0.0f, 2.0f, 0.0f};
    const auto box_body = world.AddBody(box_desc, std::span<const ShapeDesc>(&box, 1));
    REQUIRE(box_body.has_value());
    // 眠った体は接触を出さないので、刻みごとに見る。
    bool has_floor_contact = false;
    for (int i = 0; i < 200; ++i)
    {
        world.Step(STEP_SECONDS);
        for (const ContactInfo& contact : world.GetContacts())
        {
            const bool is_floor_a = contact.body_a == *low_body && contact.body_b == *box_body;
            const bool is_floor_b = contact.body_b == *low_body && contact.body_a == *box_body;
            has_floor_contact = has_floor_contact || is_floor_a || is_floor_b;
            CHECK(contact.shape_a == 0);
            CHECK(contact.shape_b == 0);
        }
    }
    CHECK(world.GetBodyPose(*box_body).position.y == doctest::Approx(0.5f).epsilon(0.04));
    CHECK(has_floor_contact);
}

TEST_CASE("mesh shape: a kinematic body can carry triangles")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const ShapeDesc shape = MakeMesh(CreateMesh(MakeFloor(), Vector3{1.0f, 1.0f, 1.0f}, false));
    BodyDesc floor_desc;
    floor_desc.motion = BodyMotion::Kinematic;
    const auto floor_body = world.AddBody(floor_desc, std::span<const ShapeDesc>(&shape, 1));
    REQUIRE(floor_body.has_value());

    ShapeDesc box;
    BodyDesc box_desc;
    box_desc.motion = BodyMotion::Dynamic;
    box_desc.pose.position = {0.0f, 2.0f, 0.0f};
    const auto box_body = world.AddBody(box_desc, std::span<const ShapeDesc>(&box, 1));
    REQUIRE(box_body.has_value());
    for (int i = 0; i < 200; ++i)
    {
        world.Step(STEP_SECONDS);
    }
    CHECK(world.GetBodyPose(*box_body).position.y == doctest::Approx(0.5f).epsilon(0.04));
    CHECK(world.GetBodyPose(*floor_body).position.y == doctest::Approx(0.0f));
}
