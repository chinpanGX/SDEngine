#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/ChildProcess.h"
#include "Core/Assert.h"
#include "Core/Log.h"
#include "Physics/PhysicsWorld.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Physics;

    constexpr float STEP_SECONDS = 0.02f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr uint32_t STACK_COLUMNS = 10;
    constexpr uint32_t STACK_ROWS = 10;
    constexpr uint32_t STACK_BOX_COUNT = STACK_COLUMNS * STACK_ROWS;
    constexpr Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    ShapeDesc MakeBox(const Vector3& half_extents, uint32_t layer = 0)
    {
        ShapeDesc shape;
        shape.type = ShapeType::Box;
        shape.half_extents = half_extents;
        shape.layer = layer;
        return shape;
    }

    ShapeDesc MakeSphere(float radius)
    {
        ShapeDesc shape;
        shape.type = ShapeType::Sphere;
        shape.radius = radius;
        return shape;
    }

    ShapeDesc MakeCapsule(float radius, float half_height)
    {
        ShapeDesc shape;
        shape.type = ShapeType::Capsule;
        shape.radius = radius;
        shape.half_height = half_height;
        return shape;
    }

    BodyDesc MakeBody(BodyMotion motion, const Vector3& position)
    {
        BodyDesc desc;
        desc.motion = motion;
        desc.pose.position = position;
        return desc;
    }

    BodyId Add(PhysicsWorld& world, const BodyDesc& desc, const ShapeDesc& shape)
    {
        const auto result = world.AddBody(desc, std::span<const ShapeDesc>(&shape, 1));
        REQUIRE(result.has_value());
        return *result;
    }

    BodyId Add(PhysicsWorld& world, BodyMotion motion, const Vector3& position, const ShapeDesc& shape)
    {
        return Add(world, MakeBody(motion, position), shape);
    }

    void StepTimes(PhysicsWorld& world, uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            world.Step(STEP_SECONDS);
        }
    }

    BodyId AddFloor(PhysicsWorld& world)
    {
        return Add(world, BodyMotion::Static, {0.0f, -0.5f, 0.0f}, MakeBox({20.0f, 0.5f, 20.0f}));
    }

    Vector3 StackBoxCenter(uint32_t column, uint32_t row)
    {
        return {(static_cast<float>(column) - 4.5f) * 1.02f, 0.51f + static_cast<float>(row) * 1.01f, 0.0f};
    }

    // 床と、10 列 10 段の箱。箱の番号は、段 × 10 + 列。
    std::array<BodyId, STACK_BOX_COUNT> AddStackedBoxes(PhysicsWorld& world)
    {
        AddFloor(world);
        std::array<BodyId, STACK_BOX_COUNT> boxes;
        for (uint32_t row = 0; row < STACK_ROWS; ++row)
        {
            for (uint32_t column = 0; column < STACK_COLUMNS; ++column)
            {
                boxes[row * STACK_COLUMNS + column] =
                    Add(world, BodyMotion::Dynamic, StackBoxCenter(column, row), MakeBox({0.5f, 0.5f, 0.5f}));
            }
        }
        return boxes;
    }

    // 体が眠るまで進める。上限まで進めても眠らなければ、偽を返す。
    bool StepUntilSleeping(PhysicsWorld& world, std::span<const BodyId> bodies)
    {
        for (uint32_t i = 0; i < 200; ++i)
        {
            bool is_all_sleeping = true;
            for (const BodyId body : bodies)
            {
                is_all_sleeping = is_all_sleeping && world.IsBodySleeping(body);
            }
            if (is_all_sleeping)
            {
                return true;
            }
            world.Step(STEP_SECONDS);
        }
        return false;
    }

    bool IsFinite(const Vector3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    void CheckBoundsNear(const Bounds& bounds, const Vector3& center, const Vector3& half_size)
    {
        CHECK(std::abs(bounds.min.x - (center.x - half_size.x)) <= 0.001f);
        CHECK(std::abs(bounds.min.y - (center.y - half_size.y)) <= 0.001f);
        CHECK(std::abs(bounds.min.z - (center.z - half_size.z)) <= 0.001f);
        CHECK(std::abs(bounds.max.x - (center.x + half_size.x)) <= 0.001f);
        CHECK(std::abs(bounds.max.y - (center.y + half_size.y)) <= 0.001f);
        CHECK(std::abs(bounds.max.z - (center.z + half_size.z)) <= 0.001f);
    }

    void CheckRotationNear(const Quaternion& actual, const Quaternion& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= 1e-6f);
        CHECK(std::abs(actual.y - expected.y) <= 1e-6f);
        CHECK(std::abs(actual.z - expected.z) <= 1e-6f);
        CHECK(std::abs(actual.w - expected.w) <= 1e-6f);
    }

    bool IsSamePose(const BodyPose& a, const BodyPose& b)
    {
        const std::array<float, 7> left{a.position.x, a.position.y, a.position.z, a.rotation.x,
                                        a.rotation.y, a.rotation.z, a.rotation.w};
        const std::array<float, 7> right{b.position.x, b.position.y, b.position.z, b.rotation.x,
                                         b.rotation.y, b.rotation.z, b.rotation.w};
        for (uint32_t i = 0; i < 7; ++i)
        {
            if (std::bit_cast<uint32_t>(left[i]) != std::bit_cast<uint32_t>(right[i]))
            {
                return false;
            }
        }
        return true;
    }

    // Physics のエラーのログを数える。
    class PhysicsErrorCounter
    {
      public:
        PhysicsErrorCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Error && entry.category == "Physics")
                {
                    ++this->count;
                }
            });
        }

        ~PhysicsErrorCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        PhysicsErrorCounter(const PhysicsErrorCounter&) = delete;
        PhysicsErrorCounter& operator=(const PhysicsErrorCounter&) = delete;

        uint32_t count = 0;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    uint32_t assertion_count = 0;

    void ThrowOnAssertion(std::string_view, const std::source_location&)
    {
        ++assertion_count;
        throw std::runtime_error("assertion");
    }

    // テストの間で、差し替えた処理が残らないようにする。
    class ScopedThrowingAssertionHandler
    {
      public:
        ScopedThrowingAssertionHandler() : previous(SDEngine::SetAssertionHandler(ThrowOnAssertion))
        {
            assertion_count = 0;
        }

        ~ScopedThrowingAssertionHandler()
        {
            SDEngine::SetAssertionHandler(this->previous);
        }

        ScopedThrowingAssertionHandler(const ScopedThrowingAssertionHandler&) = delete;
        ScopedThrowingAssertionHandler& operator=(const ScopedThrowingAssertionHandler&) = delete;

      private:
        SDEngine::AssertionHandler previous;
    };

    // w が 0 以上になる向きのクォータニオンから、回転ベクトルを求める。
    Vector3 ToRotationVector(Quaternion rotation)
    {
        if (rotation.w < 0.0f)
        {
            rotation = {-rotation.x, -rotation.y, -rotation.z, -rotation.w};
        }
        const float length = std::sqrt(rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z);
        if (length == 0.0f)
        {
            return {};
        }
        const float scale = 2.0f * std::atan2(length, rotation.w) / length;
        return {rotation.x * scale, rotation.y * scale, rotation.z * scale};
    }

    // 床に載る箱（レイヤー 0）と、その下に付いたレイヤー 8 の箱を持つ体。
    BodyId AddMixedLayerBody(PhysicsWorld& world, const Vector3& position)
    {
        std::array<ShapeDesc, 2> shapes{MakeBox({0.5f, 0.5f, 0.5f}, 0), MakeBox({0.5f, 0.5f, 0.5f}, 8)};
        shapes[1].position = {0.0f, -1.0f, 0.0f};
        const auto result = world.AddBody(MakeBody(BodyMotion::Dynamic, position), shapes);
        REQUIRE(result.has_value());
        return *result;
    }

    std::array<uint32_t, 32> MakeFullMatrix()
    {
        std::array<uint32_t, 32> matrix;
        matrix.fill(0xffffffffu);
        return matrix;
    }
}

TEST_CASE("physics world: a falling sphere matches the measured steps")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const BodyId sphere = Add(world, BodyMotion::Dynamic, {}, MakeSphere(0.5f));

    world.Step(STEP_SECONDS);
    CHECK(std::abs(world.GetBodyPose(sphere).position.y - -0.003924f) <= 0.0005f);

    StepTimes(world, 49);
    const Vector3 position = world.GetBodyPose(sphere).position;
    CHECK(std::abs(position.y - -5.0031f) <= 0.0005f);
    CHECK(position.x == 0.0f);
    CHECK(position.z == 0.0f);
    CHECK(std::abs(world.GetBodyVelocity(sphere).linear.y - -9.81f) <= 0.001f);
}

TEST_CASE("physics world: two equal worlds stay bit identical")
{
    PhysicsWorld first{PhysicsWorldDesc{}};
    PhysicsWorld second{PhysicsWorldDesc{}};
    const auto first_boxes = AddStackedBoxes(first);
    const auto second_boxes = AddStackedBoxes(second);

    for (uint32_t i = 0; i < 300; ++i)
    {
        first.Step(STEP_SECONDS);
        second.Step(STEP_SECONDS);
    }

    uint32_t different_count = 0;
    bool has_moved = false;
    for (uint32_t i = 0; i < STACK_BOX_COUNT; ++i)
    {
        const BodyPose pose = first.GetBodyPose(first_boxes[i]);
        if (!IsSamePose(pose, second.GetBodyPose(second_boxes[i])))
        {
            ++different_count;
        }
        const Vector3 start = StackBoxCenter(i % STACK_COLUMNS, i / STACK_COLUMNS);
        const float dx = pose.position.x - start.x;
        const float dy = pose.position.y - start.y;
        const float dz = pose.position.z - start.z;
        has_moved = has_moved || std::sqrt(dx * dx + dy * dy + dz * dz) >= 0.005f;
    }
    CHECK(different_count == 0);
    CHECK(has_moved);
}

TEST_CASE("physics world: adding past the body limit returns an error")
{
    PhysicsErrorCounter errors;
    PhysicsWorldDesc world_desc;
    world_desc.max_bodies = 8;
    PhysicsWorld world{world_desc};
    const ShapeDesc shape = MakeSphere(0.5f);
    const std::span<const ShapeDesc> shapes(&shape, 1);

    std::array<BodyId, 8> bodies;
    for (uint32_t i = 0; i < 8; ++i)
    {
        const auto result =
            world.AddBody(MakeBody(BodyMotion::Dynamic, {static_cast<float>(i) * 2.0f, 0.0f, 0.0f}), shapes);
        REQUIRE(result.has_value());
        bodies[i] = *result;
    }
    for (uint32_t i = 0; i < 2; ++i)
    {
        const auto result = world.AddBody(MakeBody(BodyMotion::Dynamic, {0.0f, 10.0f, 0.0f}), shapes);
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == PhysicsError::BodyLimitExceeded);
    }
    world.Step(STEP_SECONDS);
    CHECK(errors.count == 1);
    CHECK(world.GetBodyCount() == 8);

    world.RemoveBody(bodies[3]);
    CHECK(world.AddBody(MakeBody(BodyMotion::Dynamic, {0.0f, 10.0f, 0.0f}), shapes).has_value());
    CHECK(world.GetBodyCount() == 8);
}

TEST_CASE("physics world: running out of contacts does not crash")
{
    PhysicsErrorCounter errors;
    PhysicsWorldDesc world_desc;
    world_desc.max_contacts = 4;
    PhysicsWorld world{world_desc};
    const auto boxes = AddStackedBoxes(world);

    StepTimes(world, 60);

    CHECK(errors.count >= 1);
    CHECK(errors.count <= 3);
    for (const BodyId box : boxes)
    {
        CHECK(IsFinite(world.GetBodyPose(box).position));
    }
}

TEST_CASE("physics world: queried contacts do not take the room of solver contacts")
{
    constexpr uint32_t MAX_CONTACTS = 16;
    PhysicsErrorCounter errors;
    PhysicsWorldDesc world_desc;
    world_desc.max_contacts = MAX_CONTACTS;
    PhysicsWorld world{world_desc};
    AddFloor(world);
    const BodyId box = Add(world, BodyMotion::Dynamic, {0.0f, 0.5f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}));
    // 調べて見つける組だけで、上限と同じ数にする。床と箱からは離す。
    ShapeDesc trigger = MakeBox({20.0f, 0.5f, 0.5f});
    trigger.is_trigger = true;
    Add(world, BodyMotion::Kinematic, {0.0f, 50.0f, 0.0f}, trigger);
    for (uint32_t i = 0; i < MAX_CONTACTS; ++i)
    {
        Add(world, BodyMotion::Static, {static_cast<float>(i) * 2.0f - 15.0f, 50.0f, 0.0f},
            MakeBox({0.25f, 0.25f, 0.25f}));
    }

    for (uint32_t step = 0; step < 3; ++step)
    {
        world.Step(STEP_SECONDS);
        uint32_t trigger_count = 0;
        uint32_t box_count = 0;
        for (const ContactInfo& contact : world.GetContacts())
        {
            trigger_count += contact.is_trigger ? 1 : 0;
            box_count +=
                !contact.is_trigger && (contact.body_a.value == box.value || contact.body_b.value == box.value) ? 1 : 0;
        }
        CAPTURE(step);
        CHECK(trigger_count == MAX_CONTACTS);
        CHECK(box_count == 1);
    }
    CHECK(errors.count == 0);
}

TEST_CASE("physics world: moving boxes do not allocate")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const auto boxes = AddStackedBoxes(world);
    StepTimes(world, 60);

    // 結果は、先に確保した配列に記録する。測るあいだに、テストが確保しないようにするため。
    std::array<uint8_t, STACK_COLUMNS - 1> gap_states{};
    uint32_t gap_change_count = 0;
    bool is_bottom_row_on_floor = true;

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t i = 0; i < 100; ++i)
    {
        for (uint32_t index = 0; index < STACK_BOX_COUNT; ++index)
        {
            const uint32_t column = index % STACK_COLUMNS;
            const uint32_t row = index / STACK_COLUMNS;
            BodyVelocity velocity = world.GetBodyVelocity(boxes[index]);
            velocity.linear.x = (column + row + i / 5) % 2 == 1 ? 2.0f : -2.0f;
            world.SetBodyVelocity(boxes[index], velocity);
        }
        world.Step(STEP_SECONDS);

        float previous_x = 0.0f;
        for (uint32_t column = 0; column < STACK_COLUMNS; ++column)
        {
            const Vector3 position = world.GetBodyPose(boxes[column]).position;
            is_bottom_row_on_floor = is_bottom_row_on_floor && position.y >= 0.4f && position.y <= 0.55f;
            if (column > 0)
            {
                const float gap = position.x - previous_x - 1.0f;
                const uint8_t state = gap > 0.05f ? 1 : (gap < 0.02f ? 2 : 0);
                uint8_t& last_state = gap_states[column - 1];
                if (state != 0 && state != last_state)
                {
                    gap_change_count += last_state != 0 ? 1 : 0;
                    last_state = state;
                }
            }
            previous_x = position.x;
        }
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    uint32_t sleeping_count = 0;
    for (const BodyId box : boxes)
    {
        sleeping_count += world.IsBodySleeping(box) ? 1 : 0;
    }
    INFO("allocations in 100 steps: " << (after - before));
    INFO("gap changes: " << gap_change_count);
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
    CHECK(sleeping_count == 0);
    CHECK(is_bottom_row_on_floor);
    CHECK(gap_change_count >= 10);
}

TEST_CASE("physics world: the first steps do not allocate")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const auto boxes = AddStackedBoxes(world);
    static_cast<void>(boxes);

    // 慣らしの刻みを置かない。固定の刻みは、描くフレームよりまれに来るので、最初の刻みも毎フレームの処理に入る。
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    StepTimes(world, 10);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    INFO("allocations in the first 10 steps: " << (after - before));
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
}

TEST_CASE("physics world: library allocations are counted")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    std::vector<ShapeDesc> shapes;
    for (uint32_t k = 0; k < 34; ++k)
    {
        ShapeDesc shape = MakeSphere(0.1f + 0.01f * static_cast<float>(k));
        shape.position = {static_cast<float>(k), 0.0f, 0.0f};
        shapes.push_back(shape);
    }
    const BodyDesc desc;
    const std::span<const ShapeDesc> few(shapes.data(), 2);
    const std::span<const ShapeDesc> many(shapes.data(), 34);

    const uint64_t start = SDEngine::Tests::GetThreadAllocationCount();
    const bool is_few_added = world.AddBody(desc, few).has_value();
    const uint64_t middle = SDEngine::Tests::GetThreadAllocationCount();
    const bool is_many_added = world.AddBody(desc, many).has_value();
    const uint64_t end = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(is_few_added);
    CHECK(is_many_added);
    INFO("few: " << (middle - start) << " many: " << (end - middle));
    CHECK(end - middle >= middle - start + 32);
}

TEST_CASE("physics world: bounds match the shapes")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const BodyDesc desc;

    CheckBoundsNear(world.GetBodyBounds(Add(world, desc, MakeBox({0.5f, 1.0f, 1.5f}))), {}, {0.5f, 1.0f, 1.5f});
    CheckBoundsNear(world.GetBodyBounds(Add(world, desc, MakeSphere(0.7f))), {}, {0.7f, 0.7f, 0.7f});
    CheckBoundsNear(world.GetBodyBounds(Add(world, desc, MakeCapsule(0.5f, 1.0f))), {}, {0.5f, 1.5f, 0.5f});

    ShapeDesc moved = MakeCapsule(0.5f, 1.0f);
    moved.position = {1.0f, 2.0f, 3.0f};
    moved.rotation = QUARTER_TURN_Z;
    CheckBoundsNear(world.GetBodyBounds(Add(world, desc, moved)), {1.0f, 2.0f, 3.0f}, {1.5f, 0.5f, 0.5f});

    CheckBoundsNear(world.GetBodyBounds(Add(world, desc, MakeCapsule(0.5f, 0.0f))), {}, {0.5f, 0.5f, 0.5f});
}

TEST_CASE("physics world: an invalid shape returns an error")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    std::vector<ShapeDesc> invalid_shapes;
    for (const float value : {0.0f, -1.0f, NOT_A_NUMBER, POSITIVE_INFINITY})
    {
        invalid_shapes.push_back(MakeSphere(value));
        invalid_shapes.push_back(MakeBox({value, 0.5f, 0.5f}));
    }
    ShapeDesc bad_position = MakeSphere(0.5f);
    bad_position.position.x = NOT_A_NUMBER;
    invalid_shapes.push_back(bad_position);
    ShapeDesc bad_rotation = MakeBox({0.5f, 0.5f, 0.5f});
    bad_rotation.rotation.x = NOT_A_NUMBER;
    invalid_shapes.push_back(bad_rotation);
    REQUIRE(invalid_shapes.size() == 10);

    for (const ShapeDesc& shape : invalid_shapes)
    {
        const auto result = world.AddBody(BodyDesc{}, std::span<const ShapeDesc>(&shape, 1));
        REQUIRE_FALSE(result.has_value());
        CHECK(result.error() == PhysicsError::InvalidShape);
    }
    CHECK(world.GetBodyCount() == 0);

    const BodyId body = Add(world, BodyMotion::Dynamic, {1.0f, 2.0f, 3.0f}, MakeSphere(0.5f));
    world.SetBodyVelocity(body, {{1.0f, 0.0f, 0.0f}, {}});
    const Bounds bounds_before = world.GetBodyBounds(body);
    const BodyPose pose_before = world.GetBodyPose(body);
    const BodyVelocity velocity_before = world.GetBodyVelocity(body);

    const ShapeDesc invalid = MakeSphere(NOT_A_NUMBER);
    const auto result = world.SetBodyShapes(body, std::span<const ShapeDesc>(&invalid, 1));
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error() == PhysicsError::InvalidShape);

    const Bounds bounds_after = world.GetBodyBounds(body);
    CHECK(bounds_after.min == bounds_before.min);
    CHECK(bounds_after.max == bounds_before.max);
    CHECK(IsSamePose(world.GetBodyPose(body), pose_before));
    const BodyVelocity velocity_after = world.GetBodyVelocity(body);
    CHECK(velocity_after.linear.x == velocity_before.linear.x);
    CHECK(velocity_after.linear.y == velocity_before.linear.y);
    CHECK(velocity_after.linear.z == velocity_before.linear.z);
    CHECK(velocity_after.angular.x == velocity_before.angular.x);
    CHECK(velocity_after.angular.y == velocity_before.angular.y);
    CHECK(velocity_after.angular.z == velocity_before.angular.z);
}

TEST_CASE("physics world: invalid arguments are reported")
{
    const ScopedThrowingAssertionHandler handler;
    PhysicsWorld world{PhysicsWorldDesc{}};
    const BodyId body = Add(world, BodyMotion::Dynamic, {}, MakeSphere(0.5f));
    const ShapeDesc sphere = MakeSphere(0.5f);
    const std::span<const ShapeDesc> shapes(&sphere, 1);
    BodyDesc desc = MakeBody(BodyMotion::Dynamic, {0.0f, 5.0f, 0.0f});

    SUBCASE("a shape on layer 32")
    {
        const ShapeDesc shape = MakeBox({0.5f, 0.5f, 0.5f}, 32);
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, std::span<const ShapeDesc>(&shape, 1))));
    }
    SUBCASE("a zero mass")
    {
        desc.mass = 0.0f;
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, shapes)));
    }
    SUBCASE("a negative mass")
    {
        desc.mass = -1.0f;
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, shapes)));
    }
    SUBCASE("a mass that is not a number")
    {
        desc.mass = NOT_A_NUMBER;
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, shapes)));
    }
    SUBCASE("a negative linear damping")
    {
        desc.linear_damping = -1.0f;
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, shapes)));
    }
    SUBCASE("a position that is not a number")
    {
        desc.pose.position.x = NOT_A_NUMBER;
        CHECK_THROWS(static_cast<void>(world.AddBody(desc, shapes)));
    }
    SUBCASE("a velocity that is not a number")
    {
        CHECK_THROWS(world.SetBodyVelocity(body, {{NOT_A_NUMBER, 0.0f, 0.0f}, {}}));
    }
    SUBCASE("a gravity that is not a number")
    {
        CHECK_THROWS(world.SetGravity({0.0f, NOT_A_NUMBER, 0.0f}));
    }
    SUBCASE("a layer matrix with 31 elements")
    {
        const std::array<uint32_t, 31> matrix{};
        CHECK_THROWS(world.SetLayerCollisionMatrix(matrix));
    }
    SUBCASE("a zero step")
    {
        CHECK_THROWS(world.Step(0.0f));
    }

    CHECK(assertion_count == 1);
    CHECK(world.GetBodyCount() == 1);
}

TEST_CASE("physics world: rotations are normalized")
{
    PhysicsErrorCounter errors;
    PhysicsWorld world{PhysicsWorldDesc{}};
    const Quaternion zero{0.0f, 0.0f, 0.0f, 0.0f};
    const Quaternion doubled{0.0f, 0.0f, 1.41421356f, 1.41421356f};
    const Quaternion identity{0.0f, 0.0f, 0.0f, 1.0f};

    BodyDesc desc = MakeBody(BodyMotion::Dynamic, {});
    desc.pose.rotation = zero;
    CheckRotationNear(world.GetBodyPose(Add(world, desc, MakeSphere(0.5f))).rotation, identity);
    desc.pose.position = {5.0f, 0.0f, 0.0f};
    desc.pose.rotation = doubled;
    CheckRotationNear(world.GetBodyPose(Add(world, desc, MakeSphere(0.5f))).rotation, QUARTER_TURN_Z);

    const BodyId moved = Add(world, BodyMotion::Dynamic, {10.0f, 0.0f, 0.0f}, MakeSphere(0.5f));
    world.SetBodyPose(moved, {{10.0f, 0.0f, 0.0f}, zero});
    CheckRotationNear(world.GetBodyPose(moved).rotation, identity);
    world.SetBodyPose(moved, {{10.0f, 0.0f, 0.0f}, doubled});
    CheckRotationNear(world.GetBodyPose(moved).rotation, QUARTER_TURN_Z);

    ShapeDesc upright = MakeCapsule(0.5f, 1.0f);
    upright.rotation = zero;
    ShapeDesc lying = MakeCapsule(0.5f, 1.0f);
    lying.rotation = doubled;
    const Vector3 upright_half{0.5f, 1.5f, 0.5f};
    const Vector3 lying_half{1.5f, 0.5f, 0.5f};

    const Vector3 first_center{15.0f, 0.0f, 0.0f};
    const BodyId first = Add(world, BodyMotion::Dynamic, first_center, upright);
    CheckBoundsNear(world.GetBodyBounds(first), first_center, upright_half);
    const Vector3 second_center{20.0f, 0.0f, 0.0f};
    const BodyId second = Add(world, BodyMotion::Dynamic, second_center, lying);
    CheckBoundsNear(world.GetBodyBounds(second), second_center, lying_half);

    const Vector3 third_center{25.0f, 0.0f, 0.0f};
    const BodyId third = Add(world, BodyMotion::Dynamic, third_center, MakeSphere(0.5f));
    CHECK(world.SetBodyShapes(third, std::span<const ShapeDesc>(&upright, 1)).has_value());
    CheckBoundsNear(world.GetBodyBounds(third), third_center, upright_half);
    CHECK(world.SetBodyShapes(third, std::span<const ShapeDesc>(&lying, 1)).has_value());
    CheckBoundsNear(world.GetBodyBounds(third), third_center, lying_half);

    world.Step(STEP_SECONDS);
    CHECK(errors.count == 0);
}

TEST_CASE("physics world: pose and velocity can be written and read")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    BodyDesc desc = MakeBody(BodyMotion::Dynamic, {});
    desc.use_gravity = false;
    const BodyId body = Add(world, desc, MakeSphere(0.5f));
    const Quaternion quarter_turn_y{0.0f, 0.70710678f, 0.0f, 0.70710678f};

    world.SetBodyPose(body, {{1.0f, 2.0f, 3.0f}, quarter_turn_y});
    world.SetBodyVelocity(body, {{1.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f}});

    const BodyPose pose = world.GetBodyPose(body);
    CHECK(pose.position.x == 1.0f);
    CHECK(pose.position.y == 2.0f);
    CHECK(pose.position.z == 3.0f);
    CheckRotationNear(pose.rotation, quarter_turn_y);
    const BodyVelocity velocity = world.GetBodyVelocity(body);
    CHECK(velocity.linear.x == 1.0f);
    CHECK(velocity.linear.y == 0.0f);
    CHECK(velocity.linear.z == 0.0f);
    CHECK(velocity.angular.x == 0.0f);
    CHECK(velocity.angular.y == 2.0f);
    CHECK(velocity.angular.z == 0.0f);

    world.Step(STEP_SECONDS);
    CHECK(std::abs(world.GetBodyPose(body).position.x - 1.02f) <= 0.0001f);

    const BodyVelocity before_move = world.GetBodyVelocity(body);
    world.SetBodyPose(body, {{4.0f, 5.0f, 6.0f}, quarter_turn_y});
    const BodyVelocity after_move = world.GetBodyVelocity(body);
    CHECK(after_move.linear.x == before_move.linear.x);
    CHECK(after_move.linear.x == doctest::Approx(1.0f));
    CHECK(after_move.angular.y == before_move.angular.y);
    CHECK(after_move.angular.y > 1.9f);
}

TEST_CASE("physics world: only the frozen axes stop")
{
    for (uint32_t frozen = 0; frozen < 6; ++frozen)
    {
        CAPTURE(frozen);
        PhysicsWorldDesc world_desc;
        world_desc.gravity = {};
        PhysicsWorld world{world_desc};
        BodyDesc desc = MakeBody(BodyMotion::Dynamic, {});
        desc.angular_damping = 0.0f;
        if (frozen < 3)
        {
            desc.freeze_position[frozen] = true;
        }
        else
        {
            desc.freeze_rotation[frozen - 3] = true;
        }
        const BodyId body = Add(world, desc, MakeBox({0.5f, 0.5f, 0.5f}));
        world.SetBodyVelocity(body, {{1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}});

        StepTimes(world, 10);

        const BodyPose pose = world.GetBodyPose(body);
        const Vector3 turned = ToRotationVector(pose.rotation);
        const std::array<float, 6> values{pose.position.x, pose.position.y, pose.position.z,
                                          turned.x,        turned.y,        turned.z};
        for (uint32_t i = 0; i < 6; ++i)
        {
            CAPTURE(i);
            if (i == frozen)
            {
                CHECK(std::abs(values[i]) <= 1e-5f);
            }
            else
            {
                CHECK(std::abs(values[i] - 0.2f) <= 0.001f);
            }
        }
    }
}

TEST_CASE("physics world: freezing every rotation axis stops a spinning body")
{
    for (const BodyMotion motion : {BodyMotion::Dynamic, BodyMotion::Kinematic})
    {
        CAPTURE(static_cast<int>(motion));
        PhysicsWorldDesc world_desc;
        world_desc.gravity = {};
        PhysicsWorld world{world_desc};
        BodyDesc desc = MakeBody(motion, {});
        desc.angular_damping = 0.0f;
        const BodyId body = Add(world, desc, MakeBox({0.5f, 0.5f, 0.5f}));
        world.SetBodyVelocity(body, {{}, {1.0f, 2.0f, 3.0f}});
        StepTimes(world, 3);
        const Quaternion before = world.GetBodyPose(body).rotation;

        desc.freeze_rotation = {true, true, true};
        world.SetBodyProperties(body, desc);
        StepTimes(world, 5);

        const Vector3 angular = world.GetBodyVelocity(body).angular;
        CHECK(angular.x == 0.0f);
        CHECK(angular.y == 0.0f);
        CHECK(angular.z == 0.0f);
        const Quaternion after = world.GetBodyPose(body).rotation;
        CHECK(after.x == before.x);
        CHECK(after.y == before.y);
        CHECK(after.z == before.z);
        CHECK(after.w == before.w);
    }
}

TEST_CASE("physics world: continuous bodies do not pass a thin wall")
{
    // 0: 連続の判定なし。1: 足すときに付ける。2: 足したあとに付ける。
    for (uint32_t variant = 0; variant < 3; ++variant)
    {
        CAPTURE(variant);
        PhysicsWorldDesc world_desc;
        world_desc.gravity = {};
        PhysicsWorld world{world_desc};
        Add(world, BodyMotion::Static, {}, MakeBox({0.05f, 5.0f, 5.0f}));

        BodyDesc desc = MakeBody(BodyMotion::Dynamic, {-1.0f, 0.0f, 0.0f});
        desc.is_continuous = variant == 1;
        const BodyId sphere = Add(world, desc, MakeSphere(0.5f));
        if (variant == 2)
        {
            desc.is_continuous = true;
            world.SetBodyProperties(sphere, desc);
        }
        world.SetBodyVelocity(sphere, {{100.0f, 0.0f, 0.0f}, {}});

        StepTimes(world, 5);

        const float x = world.GetBodyPose(sphere).position.x;
        if (variant == 0)
        {
            CHECK(x > 1.0f);
        }
        else
        {
            CHECK(x < -0.5f);
        }
    }
}

TEST_CASE("physics world: disabled layer pairs do not collide")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    AddFloor(world);
    const BodyId box_on_layer_8 = Add(world, BodyMotion::Dynamic, {-5.0f, 0.6f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}, 8));
    const BodyId box_on_layer_0 = Add(world, BodyMotion::Dynamic, {0.0f, 0.6f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}, 0));
    const BodyId mixed = AddMixedLayerBody(world, {5.0f, 1.6f, 0.0f});

    std::array<uint32_t, 32> matrix = MakeFullMatrix();
    SUBCASE("the bit of layer 8 in the row of layer 0")
    {
        matrix[0] &= ~(1u << 8);
    }
    SUBCASE("the bit of layer 0 in the row of layer 8")
    {
        matrix[8] &= ~(1u << 0);
    }
    world.SetLayerCollisionMatrix(matrix);

    StepTimes(world, 100);

    CHECK(world.GetBodyPose(box_on_layer_8).position.y < -1.0f);
    CHECK(std::abs(world.GetBodyPose(box_on_layer_0).position.y - 0.5f) <= 0.02f);
    CHECK(std::abs(world.GetBodyPose(mixed).position.y - 0.5f) <= 0.02f);
}

TEST_CASE("physics world: disabling a layer pair drops a resting body")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    AddFloor(world);
    const BodyId mixed = AddMixedLayerBody(world, {0.0f, 1.6f, 0.0f});
    const BodyId box_on_layer_8 = Add(world, BodyMotion::Dynamic, {5.0f, 0.6f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}, 8));
    const std::array<BodyId, 2> bodies{mixed, box_on_layer_8};

    REQUIRE(StepUntilSleeping(world, bodies));
    CHECK(std::abs(world.GetBodyPose(mixed).position.y - 1.5f) <= 0.02f);

    std::array<uint32_t, 32> matrix = MakeFullMatrix();
    world.SetLayerCollisionMatrix(matrix);
    CHECK(world.IsBodySleeping(mixed));
    CHECK(world.IsBodySleeping(box_on_layer_8));

    matrix[0] &= ~(1u << 8);
    world.SetLayerCollisionMatrix(matrix);
    StepTimes(world, 60);

    CHECK(std::abs(world.GetBodyPose(mixed).position.y - 0.5f) <= 0.02f);
    CHECK(world.GetBodyPose(box_on_layer_8).position.y < -1.0f);
}

TEST_CASE("physics world: changing the motion type updates the collisions")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    AddFloor(world);
    BodyDesc static_desc = MakeBody(BodyMotion::Static, {0.0f, 2.0f, 0.0f});
    const BodyId released = Add(world, static_desc, MakeBox({0.5f, 0.5f, 0.5f}));
    const BodyId kinematic = Add(world, BodyMotion::Kinematic, {5.0f, 2.0f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}));

    StepTimes(world, 10);
    CHECK(std::abs(world.GetBodyPose(released).position.y - 2.0f) <= 0.0001f);
    CHECK(std::abs(world.GetBodyPose(kinematic).position.y - 2.0f) <= 0.0001f);

    static_desc.motion = BodyMotion::Dynamic;
    world.SetBodyProperties(released, static_desc);
    world.SetBodyVelocity(kinematic, {{1.0f, 0.0f, 0.0f}, {}});
    StepTimes(world, 100);

    CHECK(std::abs(world.GetBodyPose(released).position.y - 0.5f) <= 0.02f);
    const Vector3 kinematic_position = world.GetBodyPose(kinematic).position;
    CHECK(std::abs(kinematic_position.x - 7.0f) <= 0.001f);
    CHECK(std::abs(kinematic_position.y - 2.0f) <= 0.001f);
}

TEST_CASE("physics world: a fully frozen body acts as static until released")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    AddFloor(world);
    const BodyDesc free_desc = MakeBody(BodyMotion::Dynamic, {0.0f, 2.0f, 0.0f});
    BodyDesc frozen_desc = free_desc;
    frozen_desc.freeze_position = {true, true, true};
    frozen_desc.freeze_rotation = {true, true, true};
    const ShapeDesc box = MakeBox({0.5f, 0.5f, 0.5f});

    BodyId lower;
    SUBCASE("frozen when added")
    {
        lower = Add(world, frozen_desc, box);
    }
    SUBCASE("frozen right after it is added")
    {
        lower = Add(world, free_desc, box);
        world.SetBodyProperties(lower, frozen_desc);
    }
    const BodyId upper = Add(world, BodyMotion::Dynamic, {0.0f, 3.1f, 0.0f}, box);
    const BodyPose start = world.GetBodyPose(lower);
    world.SetBodyVelocity(lower, {{1.0f, 1.0f, 1.0f}, {}});

    StepTimes(world, 50);
    CHECK(IsSamePose(world.GetBodyPose(lower), start));
    CHECK(std::abs(world.GetBodyPose(upper).position.y - 3.0f) <= 0.02f);

    world.SetBodyProperties(lower, free_desc);
    StepTimes(world, 100);
    CHECK(std::abs(world.GetBodyPose(lower).position.y - 0.5f) <= 0.02f);
    CHECK(std::abs(world.GetBodyPose(upper).position.y - 1.5f) <= 0.02f);
}

TEST_CASE("physics world: removing the support wakes a sleeping box")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const BodyId floor = AddFloor(world);
    const BodyId box = Add(world, BodyMotion::Dynamic, {0.0f, 0.6f, 0.0f}, MakeBox({0.5f, 0.5f, 0.5f}));

    REQUIRE(StepUntilSleeping(world, std::span<const BodyId>(&box, 1)));
    CHECK(world.IsBodySleeping(box));
    const float resting_y = world.GetBodyPose(box).position.y;

    world.RemoveBody(floor);
    StepTimes(world, 10);

    CHECK(world.GetBodyPose(box).position.y <= resting_y - 0.05f);
}

TEST_CASE("physics world: changed properties wake the body itself")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    BodyDesc desc = MakeBody(BodyMotion::Dynamic, {0.0f, 5.0f, 0.0f});

    SUBCASE("gravity is turned on")
    {
        desc.use_gravity = false;
        const BodyId sphere = Add(world, desc, MakeSphere(0.5f));
        REQUIRE(StepUntilSleeping(world, std::span<const BodyId>(&sphere, 1)));
        CHECK(std::abs(world.GetBodyPose(sphere).position.y - 5.0f) <= 0.0001f);

        world.SetBodyProperties(sphere, desc);
        CHECK(world.IsBodySleeping(sphere));

        desc.use_gravity = true;
        world.SetBodyProperties(sphere, desc);
        StepTimes(world, 10);
        CHECK(std::abs(world.GetBodyPose(sphere).position.y - 4.7842f) <= 0.001f);
    }
    SUBCASE("the frozen axis is released")
    {
        desc.freeze_position[1] = true;
        const BodyId sphere = Add(world, desc, MakeSphere(0.5f));
        REQUIRE(StepUntilSleeping(world, std::span<const BodyId>(&sphere, 1)));
        CHECK(std::abs(world.GetBodyPose(sphere).position.y - 5.0f) <= 0.0001f);

        world.SetBodyProperties(sphere, desc);
        CHECK(world.IsBodySleeping(sphere));

        desc.freeze_position[1] = false;
        world.SetBodyProperties(sphere, desc);
        StepTimes(world, 10);
        CHECK(std::abs(world.GetBodyPose(sphere).position.y - 4.7842f) <= 0.001f);
    }
    SUBCASE("a velocity is written")
    {
        desc.use_gravity = false;
        const BodyId sphere = Add(world, desc, MakeSphere(0.5f));
        REQUIRE(StepUntilSleeping(world, std::span<const BodyId>(&sphere, 1)));

        world.SetBodyVelocity(sphere, {});
        CHECK(world.IsBodySleeping(sphere));

        world.SetBodyVelocity(sphere, {{1.0f, 0.0f, 0.0f}, {}});
        CHECK_FALSE(world.IsBodySleeping(sphere));
    }
}

TEST_CASE("physics world: replacing shapes replaces the surfaces")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    AddFloor(world);
    ShapeDesc shape = MakeBox({0.5f, 0.5f, 0.5f});
    shape.surface.dynamic_friction = 0.0f;
    shape.surface.static_friction = 0.0f;
    shape.surface.friction_combine = CombineMode::Minimum;
    const BodyId box = Add(world, BodyMotion::Dynamic, {0.0f, 0.5f, 0.0f}, shape);
    world.SetBodyVelocity(box, BodyVelocity{{2.0f, 0.0f, 0.0f}, {}});
    StepTimes(world, 10);
    CHECK(std::abs(world.GetBodyVelocity(box).linear.x - 2.0f) <= 0.03f);

    // 1 刻みに減る速さは、摩擦 × 9.81 × 0.02。0.5 なら 0.098。
    shape.surface.dynamic_friction = 0.5f;
    shape.surface.static_friction = 0.5f;
    REQUIRE(world.SetBodyShapes(box, std::span<const ShapeDesc>(&shape, 1)).has_value());
    world.Step(STEP_SECONDS);
    CHECK(std::abs(world.GetBodyVelocity(box).linear.x - 1.9f) <= 0.03f);

    ShapeDesc broken = MakeSphere(NOT_A_NUMBER);
    broken.surface.dynamic_friction = 0.0f;
    broken.surface.static_friction = 0.0f;
    broken.surface.friction_combine = CombineMode::Minimum;
    const auto result = world.SetBodyShapes(box, std::span<const ShapeDesc>(&broken, 1));
    REQUIRE(!result.has_value());
    CHECK(result.error() == PhysicsError::InvalidShape);
    world.Step(STEP_SECONDS);
    CHECK(std::abs(world.GetBodyVelocity(box).linear.x - 1.8f) <= 0.03f);
}

namespace
{
    constexpr uint32_t INVALID_SURFACE_CASE_COUNT = 11;

    // 番号ごとに、Check で止まるはずの呼び出しを 1 つ行う。
    void CallWithInvalidSurface(uint32_t index)
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        ShapeDesc shape = MakeBox({0.5f, 0.5f, 0.5f});
        const BodyId body = Add(world, BodyMotion::Dynamic, {}, shape);
        std::array<SurfaceMaterial, 2> surfaces{};
        size_t surface_count = 1;
        switch (index)
        {
        case 0:
            surface_count = 0;
            break;
        case 1:
            surface_count = 2;
            break;
        case 2:
            surfaces[0].dynamic_friction = -1.0f;
            break;
        case 3:
            surfaces[0].static_friction = NOT_A_NUMBER;
            break;
        case 4:
            surfaces[0].bounciness = 1.1f;
            break;
        case 5:
            surfaces[0].bounciness = POSITIVE_INFINITY;
            break;
        case 6:
            surfaces[0].friction_combine = static_cast<CombineMode>(4);
            break;
        case 7:
            surfaces[0].bounce_combine = static_cast<CombineMode>(4);
            break;
        case 8:
            world.SetBodySurfaces(BodyId{}, std::span<const SurfaceMaterial>(surfaces).first(1));
            return;
        case 9:
            shape.surface.dynamic_friction = -1.0f;
            static_cast<void>(world.AddBody(MakeBody(BodyMotion::Dynamic, {}), std::span<const ShapeDesc>(&shape, 1)));
            return;
        default:
            shape.surface.dynamic_friction = -1.0f;
            static_cast<void>(world.SetBodyShapes(body, std::span<const ShapeDesc>(&shape, 1)));
            return;
        }
        world.SetBodySurfaces(body, std::span<const SurfaceMaterial>(surfaces).first(surface_count));
    }
}

// Check で止まるとプロセスが終わるので、子プロセスで 1 つずつ確かめる。
#define SD_INVALID_SURFACE_CHILD(index)                                                                                \
    TEST_CASE("child: physics world invalid surface " #index* doctest::skip())                                         \
    {                                                                                                                  \
        if (SDEngine::Tests::PrepareChildTestCase())                                                                   \
        {                                                                                                              \
            CallWithInvalidSurface(index);                                                                             \
        }                                                                                                              \
    }
SD_INVALID_SURFACE_CHILD(0)
SD_INVALID_SURFACE_CHILD(1)
SD_INVALID_SURFACE_CHILD(2)
SD_INVALID_SURFACE_CHILD(3)
SD_INVALID_SURFACE_CHILD(4)
SD_INVALID_SURFACE_CHILD(5)
SD_INVALID_SURFACE_CHILD(6)
SD_INVALID_SURFACE_CHILD(7)
SD_INVALID_SURFACE_CHILD(8)
SD_INVALID_SURFACE_CHILD(9)
SD_INVALID_SURFACE_CHILD(10)
#undef SD_INVALID_SURFACE_CHILD

TEST_CASE("physics world: invalid surfaces stop")
{
    for (uint32_t index = 0; index < INVALID_SURFACE_CASE_COUNT; ++index)
    {
        const std::string name = "child: physics world invalid surface " + std::to_string(index);
        const SDEngine::Tests::ChildProcessResult result = SDEngine::Tests::RunTestCaseInChildProcess(name.c_str());
        INFO(name);
        INFO(result.output);
        // Check の失敗は std::abort() まで届き、3 で終わる。
        CHECK(result.exit_code == 3);
    }
}
