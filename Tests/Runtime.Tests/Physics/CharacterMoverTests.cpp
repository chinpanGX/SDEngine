#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Physics/CharacterMover.h"
#include "Physics/MeshShape.h"
#include "Physics/PhysicsWorld.h"

namespace
{
    using SDEngine::Float3;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Physics;

    constexpr float PI = std::numbers::pi_v<float>;
    // 既定の大きさ（Radius 0.5、Height 2）で、平らな床に立つ中心の高さ。Skin Width は別に足す。
    constexpr float STANDING_HEIGHT = 1.0f;
    constexpr float RADIUS = 0.5f;
    constexpr float SKIN_WIDTH = 0.08f;
    // 重力の代わりに足す、下向きの速さ。
    constexpr float FALL_SPEED = 3.0f;
    constexpr std::array<float, 3> FRAME_SECONDS{1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f};

    [[nodiscard]] Quaternion RotateZ(float degrees)
    {
        const float half = degrees * PI / 360.0f;
        return {0.0f, 0.0f, std::sin(half), std::cos(half)};
    }

    // 世界は、動かす物よりあとに壊す。
    struct Stage
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        CharacterMover mover{world};

        explicit Stage(const CharacterDesc& desc = {})
        {
            this->mover.SetDesc(desc);
        }

        BodyId AddBox(const Vector3& center, const Vector3& half_extents, const Quaternion& rotation = {})
        {
            BodyDesc body;
            body.pose = {center, rotation};
            ShapeDesc shape;
            shape.type = ShapeType::Box;
            shape.half_extents = half_extents;
            const auto added = this->world.AddBody(body, std::span<const ShapeDesc>(&shape, 1));
            REQUIRE(added.has_value());
            return *added;
        }

        // 箱と同じ大きさの、三角形 12 枚の形。
        BodyId AddTriangleBox(const Vector3& center, const Vector3& half_extents)
        {
            std::vector<Float3> vertices;
            for (uint32_t i = 0; i < 8; ++i)
            {
                vertices.push_back(
                    {(i & 1u) != 0 ? 0.5f : -0.5f, (i & 2u) != 0 ? 0.5f : -0.5f, (i & 4u) != 0 ? 0.5f : -0.5f});
            }
            std::vector<uint32_t> indices;
            for (uint32_t axis = 0; axis < 3; ++axis)
            {
                const uint32_t bit = 1u << axis;
                const uint32_t u = 1u << ((axis + 1) % 3);
                const uint32_t v = 1u << ((axis + 2) % 3);
                // 軸を x、y、z の順に回すと、u × v が軸の正の向きになる。表から見て時計回りにする。
                for (const uint32_t base : {bit, 0u})
                {
                    const std::array<uint32_t, 4> quad{base, base | u, base | u | v, base | v};
                    const bool is_positive = base != 0;
                    for (const std::array<uint32_t, 3>& corner :
                         {std::array<uint32_t, 3>{0, 1, 2}, std::array<uint32_t, 3>{0, 2, 3}})
                    {
                        indices.push_back(quad[corner[0]]);
                        indices.push_back(quad[corner[is_positive ? 1 : 2]]);
                        indices.push_back(quad[corner[is_positive ? 2 : 1]]);
                    }
                }
            }
            const Vector3 scale{half_extents.x * 2.0f, half_extents.y * 2.0f, half_extents.z * 2.0f};
            const auto mesh = MeshShape::Create(vertices, indices, scale, false);
            REQUIRE(mesh.has_value());
            BodyDesc body;
            body.pose.position = center;
            ShapeDesc shape;
            shape.type = ShapeType::Mesh;
            shape.mesh = *mesh;
            const auto added = this->world.AddBody(body, std::span<const ShapeDesc>(&shape, 1));
            REQUIRE(added.has_value());
            return *added;
        }

        // 上の面が y = 0 の床。
        void AddFloor()
        {
            this->AddBox({0.0f, -0.5f, 0.0f}, {20.0f, 0.5f, 20.0f});
        }

        // 上の面が (start_x, 0) から +X へ上る坂。90 度を超えると、+X の側へかぶさる面になる。
        void AddSlope(float degrees, float start_x)
        {
            constexpr float HALF_LENGTH = 10.0f;
            constexpr float HALF_THICKNESS = 0.5f;
            const float radians = degrees * PI / 180.0f;
            const float c = std::cos(radians);
            const float s = std::sin(radians);
            // 回したあとの、上の面の低い端 (-HALF_LENGTH, HALF_THICKNESS) を (start_x, 0) に合わせる。
            const float corner_x = -HALF_LENGTH * c - HALF_THICKNESS * s;
            const float corner_y = -HALF_LENGTH * s + HALF_THICKNESS * c;
            this->AddBox({start_x - corner_x, -corner_y, 0.0f}, {HALF_LENGTH, HALF_THICKNESS, 20.0f}, RotateZ(degrees));
        }

        // x が face_x から先の、高さ height の段。
        void AddStep(float height, float face_x, bool is_triangles = false)
        {
            const Vector3 center{face_x + 3.0f, height * 0.5f, 0.0f};
            const Vector3 half_extents{3.0f, height * 0.5f, 10.0f};
            if (is_triangles)
            {
                this->AddTriangleBox(center, half_extents);
            }
            else
            {
                this->AddBox(center, half_extents);
            }
        }

        [[nodiscard]] Vector3 Move(const Vector3& position, const Vector3& displacement)
        {
            return this->mover.Move(position, displacement, {}, {});
        }

        // 真下の面まで下ろす。
        [[nodiscard]] Vector3 Land(const Vector3& position)
        {
            return this->Move(position, {0.0f, -5.0f, 0.0f});
        }

        [[nodiscard]] bool Has(CharacterContactSide side) const
        {
            const std::span<const CharacterContact> contacts = this->mover.GetContacts();
            return std::any_of(contacts.begin(), contacts.end(),
                               [side](const CharacterContact& contact) { return contact.side == side; });
        }

        // 横の速さに、下向きの速さを足して歩く。
        [[nodiscard]] Vector3 Walk(Vector3 position, float speed_x, float speed_z, float frame_seconds, float seconds)
        {
            const int frame_count = static_cast<int>(std::lround(seconds / frame_seconds));
            for (int frame = 0; frame < frame_count; ++frame)
            {
                position = this->Move(position,
                                      {speed_x * frame_seconds, -FALL_SPEED * frame_seconds, speed_z * frame_seconds});
            }
            return position;
        }
    };

    // 床から、段へ 2 m/s で 2 秒歩いたときに、足元が上がった高さ。
    [[nodiscard]] float ClimbStep(const CharacterDesc& desc, float height, float frame_seconds, float degrees,
                                  bool is_triangles)
    {
        Stage stage(desc);
        stage.AddFloor();
        stage.AddStep(height, 2.0f, is_triangles);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        const float radians = degrees * PI / 180.0f;
        const Vector3 end = stage.Walk(start, 2.0f * std::cos(radians), 2.0f * std::sin(radians), frame_seconds, 2.0f);
        return end.y - start.y;
    }

    void CheckSteps(bool is_triangles)
    {
        for (const float frame_seconds : FRAME_SECONDS)
        {
            for (const float degrees : {0.0f, 30.0f})
            {
                CAPTURE(frame_seconds);
                CAPTURE(degrees);
                CHECK(std::abs(ClimbStep({}, 0.35f, frame_seconds, degrees, is_triangles) - (0.35f)) <= 0.02f);
                CHECK(ClimbStep({}, 0.45f, frame_seconds, degrees, is_triangles) < 0.1f);
            }
        }
    }
}

TEST_CASE("character mover: steps up to the offset plus the skin")
{
    CheckSteps(false);
}

TEST_CASE("character mover: steps on triangles")
{
    CheckSteps(true);
}

TEST_CASE("character mover: a zero step offset does not climb")
{
    CharacterDesc desc;
    desc.step_offset = 0.0f;
    for (const float frame_seconds : FRAME_SECONDS)
    {
        CAPTURE(frame_seconds);
        CHECK(ClimbStep(desc, 0.35f, frame_seconds, 0.0f, false) < 0.1f);
    }
}

TEST_CASE("character mover: slope limit")
{
    const auto climb = [](float degrees) {
        Stage stage;
        stage.AddFloor();
        stage.AddSlope(degrees, 1.0f);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        return stage.Walk(start, 2.0f, 0.0f, 1.0f / 60.0f, 2.0f).y - start.y;
    };
    CHECK(climb(44.0f) >= 1.0f);
    CHECK(climb(46.0f) < 0.1f);
}

TEST_CASE("character mover: stands still on a slope")
{
    const auto check_still = [](Stage& stage, const Vector3& above) {
        Vector3 position = stage.Land(above);
        REQUIRE(stage.Has(CharacterContactSide::Below));
        const Vector3 start = position;
        int below_count = 0;
        for (int frame = 0; frame < 300; ++frame)
        {
            position = stage.Move(position, {0.0f, -FALL_SPEED / 60.0f, 0.0f});
            below_count += stage.Has(CharacterContactSide::Below) ? 1 : 0;
        }
        CHECK(below_count == 300);
        CHECK(std::abs(position.x - start.x) <= 0.001f);
        CHECK(std::abs(position.y - start.y) <= 0.001f);
        CHECK(std::abs(position.z - start.z) <= 0.001f);
    };
    for (const float degrees : {30.0f, 46.0f, 60.0f})
    {
        CAPTURE(degrees);
        Stage stage;
        stage.AddSlope(degrees, 0.0f);
        check_still(stage, {2.0f, 6.0f, 0.0f});
    }
    SUBCASE("on a ledge")
    {
        Stage stage;
        stage.AddFloor();
        // 床の端は x = 20。
        check_still(stage, {20.3f, 2.0f, 0.0f});
    }
}

TEST_CASE("character mover: floats by the skin width")
{
    for (const float skin_width : {0.01f, 0.08f, 0.2f})
    {
        CAPTURE(skin_width);
        CharacterDesc desc;
        desc.skin_width = skin_width;
        Stage stage(desc);
        stage.AddFloor();
        const Vector3 position = stage.Land({0.0f, 2.0f, 0.0f});
        CHECK(std::abs(position.y - (STANDING_HEIGHT + skin_width)) <= 0.005f);
    }
}

TEST_CASE("character mover: sides follow the motion")
{
    SUBCASE("a steep slope")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddSlope(46.0f, 1.0f);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        static_cast<void>(stage.Move(start, {1.0f, 0.0f, 0.0f}));
        CHECK(stage.Has(CharacterContactSide::Sides));
        CHECK_FALSE(stage.Has(CharacterContactSide::Below));
        CHECK_FALSE(stage.Has(CharacterContactSide::Above));
        static_cast<void>(stage.Land({4.0f, 8.0f, 0.0f}));
        CHECK(stage.Has(CharacterContactSide::Below));
        CHECK_FALSE(stage.Has(CharacterContactSide::Sides));
    }
    SUBCASE("an overhang")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddSlope(120.0f, 2.0f);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        static_cast<void>(stage.Move(start, {2.0f, 0.0f, 0.0f}));
        CHECK(stage.Has(CharacterContactSide::Sides));
        CHECK_FALSE(stage.Has(CharacterContactSide::Above));
        static_cast<void>(stage.Move(start, {0.0f, 5.0f, 0.0f}));
        CHECK(stage.Has(CharacterContactSide::Above));
        CHECK_FALSE(stage.Has(CharacterContactSide::Sides));
    }
    SUBCASE("a walkable slope")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddSlope(30.0f, 1.0f);
        Vector3 position = stage.Land({0.0f, 2.0f, 0.0f});
        // 先に坂へ着ける。
        position = stage.Move(position, {1.5f, 0.0f, 0.0f});
        static_cast<void>(stage.Move(position, {0.1f, 0.0f, 0.0f}));
        CHECK(stage.Has(CharacterContactSide::Below));
        CHECK_FALSE(stage.Has(CharacterContactSide::Sides));
    }
}

TEST_CASE("character mover: short downward moves find the floor")
{
    const auto check_down = [](Stage& stage, const Vector3& above, float amount) {
        Vector3 position = stage.Land(above);
        int below_count = 0;
        for (int frame = 0; frame < 50; ++frame)
        {
            position = stage.Move(position, {0.0f, -amount, 0.0f});
            below_count += stage.Has(CharacterContactSide::Below) ? 1 : 0;
        }
        CHECK(below_count == 50);
        return position;
    };
    for (const float amount : {0.0001f, 0.0005f})
    {
        CAPTURE(amount);
        Stage floor;
        floor.AddFloor();
        const Vector3 on_floor = check_down(floor, {0.0f, 2.0f, 0.0f}, amount);
        CHECK(std::abs(on_floor.y - (STANDING_HEIGHT + SKIN_WIDTH)) <= 0.0005f);
        Stage slope;
        slope.AddSlope(60.0f, 0.0f);
        static_cast<void>(check_down(slope, {2.0f, 8.0f, 0.0f}, amount));
    }
    Stage stage;
    stage.AddFloor();
    Vector3 position = stage.Land({-5.0f, 2.0f, 0.0f});
    int below_count = 0;
    for (int frame = 0; frame < 50; ++frame)
    {
        position = stage.Move(position, {0.1f, -0.0001f, 0.0f});
        below_count += stage.Has(CharacterContactSide::Below) ? 1 : 0;
    }
    CHECK(below_count == 50);
    CHECK(std::abs(position.y - (STANDING_HEIGHT + SKIN_WIDTH)) <= 0.0005f);
    CHECK(std::abs(position.x - (0.0f)) <= 0.001f);
}

TEST_CASE("character mover: a step needs a floor contact")
{
    const auto walk = [](Stage& stage, Vector3 position) {
        for (int frame = 0; frame < 80; ++frame)
        {
            position = stage.Move(position, {0.03f, 0.0f, 0.0f});
        }
        return position;
    };
    SUBCASE("a step from the floor")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddStep(0.35f, 1.0f);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        const Vector3 end = walk(stage, start);
        CHECK(std::abs(end.y - start.y - (0.35f)) <= 0.02f);
        CHECK(end.x > 1.5f);
    }
    CharacterDesc tall_step;
    tall_step.step_offset = 1.0f;
    SUBCASE("in the air")
    {
        Stage stage(tall_step);
        stage.AddFloor();
        stage.AddStep(1.3f, 1.0f);
        const Vector3 start{0.0f, STANDING_HEIGHT + SKIN_WIDTH + 0.5f, 0.0f};
        const Vector3 end = walk(stage, start);
        CHECK(std::abs(end.y - start.y) <= 0.001f);
        CHECK(std::abs(end.x - (1.0f - RADIUS - SKIN_WIDTH)) <= 0.01f);
    }
    SUBCASE("a tall step from the floor")
    {
        Stage stage(tall_step);
        stage.AddFloor();
        stage.AddStep(0.8f, 1.0f);
        const Vector3 start = stage.Land({0.0f, 2.0f, 0.0f});
        const Vector3 end = walk(stage, start);
        CHECK(std::abs(end.y - start.y - (0.8f)) <= 0.02f);
        CHECK(end.x > 1.5f);
    }
}

TEST_CASE("character mover: climbing a step reports only below")
{
    SUBCASE("a low step")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddStep(0.2f, 1.0f);
        Vector3 position = stage.Land({0.0f, 2.0f, 0.0f});
        const float floor_y = position.y;
        int rise_count = 0;
        for (int frame = 0; frame < 40 && position.y - floor_y < 0.19f; ++frame)
        {
            const Vector3 next = stage.Move(position, {0.05f, 0.0f, 0.0f});
            if (next.y - position.y >= 0.01f)
            {
                ++rise_count;
                CHECK(stage.Has(CharacterContactSide::Below));
                CHECK_FALSE(stage.Has(CharacterContactSide::Sides));
            }
            position = next;
        }
        CHECK(rise_count >= 1);
        CHECK(position.y - floor_y >= 0.19f);
    }
    SUBCASE("a high step")
    {
        Stage stage;
        stage.AddFloor();
        stage.AddStep(0.45f, 1.0f);
        Vector3 position = stage.Land({0.0f, 2.0f, 0.0f});
        const float floor_y = position.y;
        for (int frame = 0; frame < 40; ++frame)
        {
            position = stage.Move(position, {0.05f, 0.0f, 0.0f});
        }
        CHECK(position.y - floor_y < 0.1f);
        CHECK(stage.Has(CharacterContactSide::Sides));
    }
}

TEST_CASE("character mover: slides along a wall")
{
    Stage stage;
    // 面が x = 3 の壁。
    stage.AddBox({3.5f, 2.0f, 0.0f}, {0.5f, 4.0f, 20.0f});
    const float amount = 2.0f * std::sqrt(0.5f);
    const Vector3 end = stage.Move({2.0f, 2.0f, 0.0f}, {amount, 0.0f, amount});
    CHECK(std::abs(end.z - (amount)) <= 0.02f);
    CHECK(std::abs(end.x - (3.0f - RADIUS - SKIN_WIDTH)) <= 0.01f);
    CHECK(stage.Has(CharacterContactSide::Sides));
}
