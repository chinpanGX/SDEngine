#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Physics/MeshShape.h"
#include "Physics/ContactOrder.h"
#include "Physics/PhysicsContact.h"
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

    constexpr uint32_t FLOOR_GUID = 50;
    struct Part
    {
        uint32_t guid;
        Vector3 position;
    };
    // 知らせごとの、2 つの Entity と、点と法線の並び。
    using Numbers = std::vector<float>;
    using Row = std::tuple<SDEngine::Guid, SDEngine::Guid, Numbers>;

    // parts を、この順か逆の順で作って、step_count 回刻む。刻みごとの知らせを返す。FLOOR_GUID は Mesh Collider の床、
    // ほかは箱になる。場面は、同時に 1 つしか作れないので、呼ぶたびに作って壊す。
    std::vector<std::vector<Row>> RunParts(std::span<const Part> parts, bool has_second_collider, bool is_reversed,
                                           int step_count)
    {
        PhysicsTestScene test;
        for (size_t index = 0; index < parts.size(); ++index)
        {
            const Part& part = parts[is_reversed ? parts.size() - 1 - index : index];
            const auto entity = test.GetScene().CreateEntity(TestGuid(part.guid));
            REQUIRE(entity.has_value());
            entity->Add(EntityInfo{});
            entity->Add(Transform{part.position, {}, {1.0f, 1.0f, 1.0f}});
            if (part.guid == FLOOR_GUID)
            {
                MeshCollider collider;
                collider.mesh.file_id = 1;
                entity->Add(collider);
                if (has_second_collider)
                {
                    BoxCollider far_box;
                    far_box.center = {0.0f, -50.0f, 0.0f};
                    entity->Add(far_box);
                }
            }
            else
            {
                entity->Add(BoxCollider{});
                entity->Add(MakeRigidbody(false));
            }
        }
        std::vector<std::vector<Row>> steps;
        for (int step = 0; step < step_count; ++step)
        {
            test.Step(1);
            std::vector<Row> rows;
            for (const CollisionEvent& event : GetCollisionEvents(test.GetScene()))
            {
                Numbers numbers;
                for (const ContactPoint& contact : event.contacts)
                {
                    numbers.insert(numbers.end(), {contact.point.x, contact.point.y, contact.point.z, contact.normal.x,
                                                   contact.normal.y, contact.normal.z});
                }
                rows.emplace_back(event.entity_a, event.entity_b, numbers);
            }
            steps.push_back(rows);
        }
        return steps;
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

TEST_CASE("mesh collider contacts: the order of the points does not depend on the creation order")
{
    // 角の箱は、床と壁に同じ深さで触れる。2 つの面の組は、深さも、位置の順でいちばん小さい点も同じになる。
    // ほかの箱で接触を 33 件より多くする。少ないと、並べ替えが入力の順を保って、順の違いが出ないため。
    constexpr uint32_t CORNER_GUID = 10;
    constexpr uint32_t OTHER_COUNT = 34;
    std::vector<Part> parts{{FLOOR_GUID, {0.0f, 0.0f, 0.0f}}, {CORNER_GUID, {0.5f - DEPTH, 0.5f - DEPTH, 0.0f}}};
    for (uint32_t index = 0; index < OTHER_COUNT; ++index)
    {
        parts.push_back({CORNER_GUID + 1 + index, {2.0f + 2.0f * static_cast<float>(index), 0.5f - DEPTH, 0.0f}});
    }
    Triangles triangles;
    AddFloor(triangles, 0.0f, -5.0f, 80.0f, 5.0f);
    AddWallX(triangles);
    const MeshProvider provider(triangles);

    const std::vector<std::vector<Row>> forward = RunParts(parts, false, false, 2);
    const std::vector<std::vector<Row>> backward = RunParts(parts, false, true, 2);
    for (size_t step = 0; step < forward.size(); ++step)
    {
        CAPTURE(step);
        REQUIRE(forward[step].size() == OTHER_COUNT + 1);
        // 角の箱は、GUID がいちばん小さいので、先頭に来る。点は、床の 4 つと壁の 4 つ。
        CHECK(std::get<2>(forward[step][0]).size() == 8 * 6);
        CHECK(forward[step] == backward[step]);
    }
}

TEST_CASE("mesh collider contacts: the normal of a symmetric valley does not depend on the creation order")
{
    // 谷の真ん中の箱は、両側の面に同じ深さで触れる。法線の差が 5 度より小さいので、2 つの面は 1 つの組になる。
    // 組の法線は、先頭の面のもの。体を作る順を逆にすると、世界の中で 2 つの体が入れ替わり、法線の向きも
    // 逆になる。形が 2 つの床は、世界が面をまとめずに渡すので、先頭の面をこちらで決める。
    const std::vector<Part> parts{{FLOOR_GUID, {0.0f, 0.0f, 0.0f}}, {10, {0.0f, 0.5f, 0.0f}}};
    const MeshProvider provider(MakeValley(4.0f));

    // 1 回だけ刻む。体が入れ替わると、世界の解く順が変わって、箱が左右の逆の側へわずかに動く。
    // 2 回目からは、深い面が実際に入れ替わる。
    const std::vector<std::vector<Row>> forward = RunParts(parts, true, false, 1);
    const std::vector<std::vector<Row>> backward = RunParts(parts, true, true, 1);

    REQUIRE(forward[0].size() == 1);
    REQUIRE(backward[0].size() == 1);
    CHECK(std::get<0>(forward[0][0]) == std::get<0>(backward[0][0]));
    CHECK(std::get<1>(forward[0][0]) == std::get<1>(backward[0][0]));
    const Numbers& forward_numbers = std::get<2>(forward[0][0]);
    const Numbers& backward_numbers = std::get<2>(backward[0][0]);
    REQUIRE(!forward_numbers.empty());
    REQUIRE(forward_numbers.size() == backward_numbers.size());
    // 体が入れ替わると、世界が点を別の体の座標で計算するので、最後の桁は変わる。2 つの面の法線の差は 0.07。
    for (size_t index = 0; index < forward_numbers.size(); ++index)
    {
        CAPTURE(index);
        CHECK(std::abs(forward_numbers[index] - backward_numbers[index]) <= TOLERANCE);
    }
}

TEST_CASE("mesh collider contacts: the order of two faces does not change when the two bodies are swapped")
{
    using SDEngine::Physics::ContactInfo;
    using SDEngine::Physics::IsContactBefore;
    // 世界は、先に作った体を a にする。体を作る順を逆にすると、どの接触も、2 つの面の点が入れ替わり、
    // 法線が逆を向く。実際の谷では、2 つの面の深さが最後の桁で違うので、同じ深さの接触を手で作る。
    const auto make = [](float normal_x, float min_x, float max_x) {
        ContactInfo contact;
        contact.point_count = 4;
        contact.points_on_a = {
            Vector3{min_x, 0.0f, -0.5f}, {min_x, 0.0f, 0.5f}, {max_x, 0.0f, 0.5f}, {max_x, 0.0f, -0.5f}};
        contact.points_on_b = contact.points_on_a;
        for (Vector3& point : contact.points_on_b)
        {
            point.y = 0.25f;
        }
        contact.normal = {normal_x, std::sqrt(1.0f - normal_x * normal_x), 0.0f};
        contact.penetration_depth = 0.01f;
        return contact;
    };
    const auto swap_bodies = [](ContactInfo contact) {
        std::swap(contact.points_on_a, contact.points_on_b);
        contact.normal = {-contact.normal.x, -contact.normal.y, -contact.normal.z};
        return contact;
    };
    struct Case
    {
        ContactInfo left;
        ContactInfo right;
    };
    // 4 度の谷の 2 つの面。次は、点も同じで、法線だけが違う 2 つの接触。
    for (const Case& faces : {Case{make(0.0349f, -0.5f, 0.0f), make(-0.0349f, 0.0f, 0.5f)},
                              Case{make(0.0349f, -0.5f, 0.5f), make(-0.0349f, -0.5f, 0.5f)}})
    {
        const bool is_left_before = IsContactBefore(faces.left, faces.right);
        CHECK(is_left_before != IsContactBefore(faces.right, faces.left));
        CHECK(IsContactBefore(swap_bodies(faces.left), swap_bodies(faces.right)) == is_left_before);
        CHECK(IsContactBefore(swap_bodies(faces.right), swap_bodies(faces.left)) != is_left_before);
    }
}
