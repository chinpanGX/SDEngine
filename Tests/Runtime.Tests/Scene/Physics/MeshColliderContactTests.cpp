#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Physics/MeshShape.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsMeshProvider.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/SphereCollider.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Float3;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;

    constexpr float TOLERANCE = 0.002f;
    // 形を、面にめり込ませる深さ。
    constexpr float DEPTH = 0.01f;

    struct Triangles
    {
        std::vector<Float3> vertices;
        std::vector<uint32_t> indices;
    };

    // 三角形 2 枚の四角。表は、(p1 - p0) × (p2 - p0) の向き。
    void AddQuad(Triangles& triangles, const Float3& p0, const Float3& p1, const Float3& p2, const Float3& p3)
    {
        const uint32_t base = static_cast<uint32_t>(triangles.vertices.size());
        triangles.vertices.insert(triangles.vertices.end(), {p0, p1, p2, p3});
        triangles.indices.insert(triangles.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    // y = 0 の床。表は +Y。
    void AddFloor(Triangles& triangles, float x0, float z0, float x1, float z1)
    {
        AddQuad(triangles, {x0, 0.0f, z0}, {x0, 0.0f, z1}, {x1, 0.0f, z1}, {x1, 0.0f, z0});
    }

    // x = 0 の壁。表は +X。
    void AddWallX(Triangles& triangles)
    {
        AddQuad(triangles, {0.0f, 0.0f, -5.0f}, {0.0f, 5.0f, -5.0f}, {0.0f, 5.0f, 5.0f}, {0.0f, 0.0f, 5.0f});
    }

    // z = 0 の壁。表は +Z。
    void AddWallZ(Triangles& triangles)
    {
        AddQuad(triangles, {0.0f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f}, {5.0f, 5.0f, 0.0f}, {0.0f, 5.0f, 0.0f});
    }

    // x = 0 の線で折れた谷。2 つの面の法線の差が degrees。
    Triangles MakeValley(float degrees)
    {
        const float height = 5.0f * std::tan(degrees * 0.5f * std::numbers::pi_v<float> / 180.0f);
        Triangles triangles;
        AddQuad(triangles, {-5.0f, height, -5.0f}, {-5.0f, height, 5.0f}, {0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -5.0f});
        AddQuad(triangles, {0.0f, 0.0f, -5.0f}, {0.0f, 0.0f, 5.0f}, {5.0f, height, 5.0f}, {5.0f, height, -5.0f});
        return triangles;
    }

    // どの参照にも、渡した三角形の形を返す入口。
    class MeshProvider final : public IPhysicsMeshProvider
    {
      public:
        explicit MeshProvider(const Triangles& triangles)
        {
            auto created = SDEngine::Physics::MeshShape::Create(triangles.vertices, triangles.indices,
                                                                Vector3{1.0f, 1.0f, 1.0f}, false);
            REQUIRE(created.has_value());
            this->shape = *created;
            SetPhysicsMeshProvider(this);
        }

        ~MeshProvider() override
        {
            SetPhysicsMeshProvider(nullptr);
        }

        MeshProvider(const MeshProvider&) = delete;
        MeshProvider& operator=(const MeshProvider&) = delete;

        [[nodiscard]] std::shared_ptr<const SDEngine::Physics::MeshShape> Find(const AssetRef&, bool,
                                                                               const Vector3&) override
        {
            return this->shape;
        }

      private:
        std::shared_ptr<const SDEngine::Physics::MeshShape> shape;
    };

    // Mesh Collider の床。箱より先に作るので、知らせの a になる。法線は、箱から床への向き。
    // has_second_collider なら、離れた所に Box Collider を足す。形が 2 つの体は、世界が面をまとめずに渡す。
    Entity AddMeshFloor(PhysicsTestScene& test, bool has_second_collider)
    {
        const Entity floor = test.Create("Floor", {0.0f, 0.0f, 0.0f});
        MeshCollider collider;
        collider.mesh.file_id = 1;
        floor.Add(collider);
        if (has_second_collider)
        {
            BoxCollider far_box;
            far_box.center = {0.0f, -50.0f, 0.0f};
            floor.Add(far_box);
        }
        return floor;
    }

    // 重力を受けない体。is_frozen なら、6 つを固定する。
    Rigidbody MakeRigidbody(bool is_frozen)
    {
        Rigidbody rigidbody;
        rigidbody.use_gravity = false;
        rigidbody.freeze_position_x = is_frozen;
        rigidbody.freeze_position_y = is_frozen;
        rigidbody.freeze_position_z = is_frozen;
        rigidbody.freeze_rotation_x = is_frozen;
        rigidbody.freeze_rotation_y = is_frozen;
        rigidbody.freeze_rotation_z = is_frozen;
        return rigidbody;
    }

    Entity AddBox(PhysicsTestScene& test, const Vector3& position, bool is_frozen = false)
    {
        const Entity box = test.Create("Box", position);
        box.Add(BoxCollider{});
        box.Add(MakeRigidbody(is_frozen));
        return box;
    }

    Entity AddSphere(PhysicsTestScene& test, const Vector3& position)
    {
        const Entity sphere = test.Create("Sphere", position);
        sphere.Add(SphereCollider{});
        sphere.Add(MakeRigidbody(false));
        return sphere;
    }

    // 1 件だけの Collision の知らせの、接触点。
    std::vector<ContactPoint> ReadContacts(PhysicsTestScene& test, PhysicsEventType type)
    {
        const std::span<const CollisionEvent> events = GetCollisionEvents(test.GetScene());
        REQUIRE(events.size() == 1);
        REQUIRE(events[0].type == type);
        return {events[0].contacts.begin(), events[0].contacts.end()};
    }

    size_t CountNormal(std::span<const ContactPoint> contacts, const Vector3& normal)
    {
        return static_cast<size_t>(std::ranges::count_if(
            contacts, [&normal](const ContactPoint& contact) { return IsNear(contact.normal, normal, TOLERANCE); }));
    }

    bool HasPoint(std::span<const ContactPoint> contacts, const Vector3& point)
    {
        return std::ranges::any_of(
            contacts, [&point](const ContactPoint& contact) { return IsNear(contact.point, point, TOLERANCE); });
    }

    // 2 つの点が、同じ場所に無いこと。
    bool HasNoRepeatedPoint(std::span<const ContactPoint> contacts)
    {
        for (size_t i = 0; i < contacts.size(); ++i)
        {
            for (size_t j = i + 1; j < contacts.size(); ++j)
            {
                if (IsNear(contacts[i].point, contacts[j].point, TOLERANCE) &&
                    IsNear(contacts[i].normal, contacts[j].normal, TOLERANCE))
                {
                    return false;
                }
            }
        }
        return true;
    }
}

TEST_CASE("mesh collider contacts: a box in a corner gets the points of both faces")
{
    bool has_second_collider = false;
    bool is_frozen = false;
    SUBCASE("the floor has one collider")
    {
    }
    SUBCASE("the floor has two colliders")
    {
        has_second_collider = true;
    }
    SUBCASE("the box is fully frozen")
    {
        is_frozen = true;
    }
    SUBCASE("the box is fully frozen and the floor has two colliders")
    {
        has_second_collider = true;
        is_frozen = true;
    }
    Triangles triangles;
    AddFloor(triangles, 0.0f, -5.0f, 5.0f, 5.0f);
    AddWallX(triangles);
    const MeshProvider provider(triangles);
    PhysicsTestScene test;
    static_cast<void>(AddMeshFloor(test, has_second_collider));
    static_cast<void>(AddBox(test, {0.5f - DEPTH, 0.5f - DEPTH, 0.0f}, is_frozen));

    test.Step(1);

    const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
    CHECK(contacts.size() == 8);
    CHECK(CountNormal(contacts, {0.0f, -1.0f, 0.0f}) == 4);
    CHECK(CountNormal(contacts, {-1.0f, 0.0f, 0.0f}) == 4);
    CHECK(HasNoRepeatedPoint(contacts));
    // 点は、床と壁の面の上。
    for (const float z : {-0.5f, 0.5f})
    {
        CHECK(HasPoint(contacts, {0.0f, 0.0f, z}));
        CHECK(HasPoint(contacts, {1.0f - DEPTH, 0.0f, z}));
        CHECK(HasPoint(contacts, {0.0f, 1.0f - DEPTH, z}));
    }

    // 触れているあいだも、組ごとに 1 件で、点は全部の面のもの。
    test.Step(1);
    CHECK(ReadContacts(test, PhysicsEventType::Stay).size() == 8);
}

TEST_CASE("mesh collider contacts: a sphere in a corner gets one point for each face")
{
    Triangles triangles;
    AddFloor(triangles, 0.0f, 0.0f, 5.0f, 5.0f);
    AddWallX(triangles);
    AddWallZ(triangles);
    const MeshProvider provider(triangles);
    for (const bool has_second_collider : {false, true})
    {
        CAPTURE(has_second_collider);
        {
            PhysicsTestScene test;
            static_cast<void>(AddMeshFloor(test, has_second_collider));
            static_cast<void>(AddSphere(test, {0.5f - DEPTH, 0.5f - DEPTH, 2.0f}));
            test.Step(1);
            const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
            CHECK(contacts.size() == 2);
            CHECK(CountNormal(contacts, {0.0f, -1.0f, 0.0f}) == 1);
            CHECK(CountNormal(contacts, {-1.0f, 0.0f, 0.0f}) == 1);
        }
        {
            PhysicsTestScene test;
            static_cast<void>(AddMeshFloor(test, has_second_collider));
            static_cast<void>(AddSphere(test, {0.5f - DEPTH, 0.5f - DEPTH, 0.5f - DEPTH}));
            test.Step(1);
            const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
            CHECK(contacts.size() == 3);
            CHECK(CountNormal(contacts, {0.0f, -1.0f, 0.0f}) == 1);
            CHECK(CountNormal(contacts, {-1.0f, 0.0f, 0.0f}) == 1);
            CHECK(CountNormal(contacts, {0.0f, 0.0f, -1.0f}) == 1);
        }
    }
}

TEST_CASE("mesh collider contacts: a box in a corner of three faces gets 12 points")
{
    Triangles triangles;
    AddFloor(triangles, 0.0f, 0.0f, 5.0f, 5.0f);
    AddWallX(triangles);
    AddWallZ(triangles);
    const MeshProvider provider(triangles);
    PhysicsTestScene test;
    static_cast<void>(AddMeshFloor(test, false));
    static_cast<void>(AddBox(test, {0.5f - DEPTH, 0.5f - DEPTH, 0.5f - DEPTH}));

    test.Step(1);

    const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
    CHECK(contacts.size() == 12);
    CHECK(CountNormal(contacts, {0.0f, -1.0f, 0.0f}) == 4);
    CHECK(CountNormal(contacts, {-1.0f, 0.0f, 0.0f}) == 4);
    CHECK(CountNormal(contacts, {0.0f, 0.0f, -1.0f}) == 4);
    CHECK(HasNoRepeatedPoint(contacts));
}

TEST_CASE("mesh collider contacts: faces of a flat floor are one group")
{
    bool has_second_collider = false;
    bool is_frozen = false;
    SUBCASE("the floor has one collider")
    {
    }
    SUBCASE("the floor has two colliders")
    {
        has_second_collider = true;
    }
    SUBCASE("the box is fully frozen")
    {
        is_frozen = true;
    }
    // 1 m の格子。箱は、4 つのますにまたがる。
    Triangles triangles;
    for (int x = -3; x < 3; ++x)
    {
        for (int z = -3; z < 3; ++z)
        {
            AddFloor(triangles, static_cast<float>(x), static_cast<float>(z), static_cast<float>(x + 1),
                     static_cast<float>(z + 1));
        }
    }
    const MeshProvider provider(triangles);
    PhysicsTestScene test;
    static_cast<void>(AddMeshFloor(test, has_second_collider));
    static_cast<void>(AddBox(test, {0.0f, 0.5f - DEPTH, 0.0f}, is_frozen));

    test.Step(1);

    // 三角形ごとの点を足した数にはならない。底の 4 隅だけ。
    const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
    CHECK(contacts.size() == 4);
    CHECK(CountNormal(contacts, {0.0f, -1.0f, 0.0f}) == 4);
    for (const float x : {-0.5f, 0.5f})
    {
        for (const float z : {-0.5f, 0.5f})
        {
            CHECK(HasPoint(contacts, {x, 0.0f, z}));
        }
    }
}

TEST_CASE("mesh collider contacts: a sphere on a flat floor gets one point")
{
    Triangles triangles;
    for (int x = -3; x < 3; ++x)
    {
        for (int z = -3; z < 3; ++z)
        {
            AddFloor(triangles, static_cast<float>(x), static_cast<float>(z), static_cast<float>(x + 1),
                     static_cast<float>(z + 1));
        }
    }
    const MeshProvider provider(triangles);
    // 面の上、辺の上、頂点の上、辺のすぐ横。
    const std::vector<Vector3> positions = {{0.3f, 0.5f - DEPTH, 0.6f},
                                            {0.0f, 0.5f - DEPTH, 0.5f},
                                            {0.0f, 0.5f - DEPTH, 0.0f},
                                            {0.05f, 0.5f - DEPTH, 0.5f}};
    for (const bool has_second_collider : {false, true})
    {
        for (const Vector3& position : positions)
        {
            CAPTURE(has_second_collider);
            CAPTURE(position.x);
            CAPTURE(position.z);
            PhysicsTestScene test;
            static_cast<void>(AddMeshFloor(test, has_second_collider));
            static_cast<void>(AddSphere(test, position));

            test.Step(1);

            const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
            REQUIRE(contacts.size() == 1);
            CHECK(IsNear(contacts[0].normal, {0.0f, -1.0f, 0.0f}, TOLERANCE));
            // 点は、球の真下。
            CHECK(IsNear(contacts[0].point.x, position.x, TOLERANCE));
            CHECK(IsNear(contacts[0].point.z, position.z, TOLERANCE));
        }
    }
}

TEST_CASE("mesh collider contacts: faces of a valley are grouped by the normal")
{
    struct Case
    {
        float degrees;
        size_t normal_count;
    };
    // 境目は 5 度。
    for (const Case& valley : {Case{4.0f, 1}, Case{5.5f, 2}})
    {
        for (const bool has_second_collider : {false, true})
        {
            CAPTURE(valley.degrees);
            CAPTURE(has_second_collider);
            const MeshProvider provider(MakeValley(valley.degrees));
            PhysicsTestScene test;
            static_cast<void>(AddMeshFloor(test, has_second_collider));
            static_cast<void>(AddBox(test, {0.0f, 0.5f, 0.0f}));

            test.Step(1);

            const std::vector<ContactPoint> contacts = ReadContacts(test, PhysicsEventType::Enter);
            REQUIRE(!contacts.empty());
            std::vector<Vector3> normals;
            for (const ContactPoint& contact : contacts)
            {
                if (std::ranges::none_of(
                        normals, [&contact](const Vector3& normal) { return IsNear(contact.normal, normal, 1.0e-4f); }))
                {
                    normals.push_back(contact.normal);
                }
            }
            CHECK(normals.size() == valley.normal_count);
            CHECK(contacts.size() <= 4 * valley.normal_count);
        }
    }
}
