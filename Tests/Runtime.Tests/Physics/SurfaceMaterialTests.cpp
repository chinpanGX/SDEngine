#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

#include <doctest/doctest.h>

#include "Physics/PhysicsWorld.h"
#include "Physics/SurfaceMaterial.h"

namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Physics;

    constexpr float STEP_SECONDS = 0.02f;
    constexpr float DEGREES_TO_RADIANS = 3.14159265f / 180.0f;

    SurfaceMaterial MakeSurface(float dynamic_friction, float static_friction,
                                CombineMode friction_combine = CombineMode::Average)
    {
        SurfaceMaterial surface;
        surface.dynamic_friction = dynamic_friction;
        surface.static_friction = static_friction;
        surface.friction_combine = friction_combine;
        return surface;
    }

    ShapeDesc MakeBox(const Vector3& half_extents, const SurfaceMaterial& surface, const Vector3& position = {})
    {
        ShapeDesc shape;
        shape.type = ShapeType::Box;
        shape.half_extents = half_extents;
        shape.position = position;
        shape.surface = surface;
        return shape;
    }

    BodyId Add(PhysicsWorld& world, BodyMotion motion, const Vector3& position, const Quaternion& rotation,
               std::span<const ShapeDesc> shapes)
    {
        BodyDesc desc;
        desc.motion = motion;
        desc.pose.position = position;
        desc.pose.rotation = rotation;
        const auto result = world.AddBody(desc, shapes);
        REQUIRE(result.has_value());
        return *result;
    }

    BodyId Add(PhysicsWorld& world, BodyMotion motion, const Vector3& position, const ShapeDesc& shape)
    {
        return Add(world, motion, position, Quaternion{0.0f, 0.0f, 0.0f, 1.0f}, std::span<const ShapeDesc>(&shape, 1));
    }

    void StepTimes(PhysicsWorld& world, uint32_t count)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            world.Step(STEP_SECONDS);
        }
    }

    float Length(const Vector3& value)
    {
        return std::sqrt(value.x * value.x + value.y * value.y + value.z * value.z);
    }

    // 1 辺 1 の箱を、Z 軸で回した坂の上面に接して置く。
    struct SlopeScene
    {
        BodyId slope;
        BodyId box;
        Vector3 start;
        // 坂を下る向き。長さ 1。
        Vector3 downhill;
    };

    SlopeScene AddSlope(PhysicsWorld& world, float degrees, const SurfaceMaterial& slope_surface,
                        const SurfaceMaterial& box_surface)
    {
        const float angle = degrees * DEGREES_TO_RADIANS;
        const Quaternion rotation{0.0f, 0.0f, std::sin(angle * 0.5f), std::cos(angle * 0.5f)};
        const ShapeDesc slope_shape = MakeBox({20.0f, 0.5f, 20.0f}, slope_surface);
        const ShapeDesc box_shape = MakeBox({0.5f, 0.5f, 0.5f}, box_surface);
        SlopeScene scene;
        // 坂の中心から上面までが 0.5、箱の中心までがもう 0.5。
        scene.start = {-std::sin(angle), std::cos(angle), 0.0f};
        scene.downhill = {-std::cos(angle), -std::sin(angle), 0.0f};
        scene.slope = Add(world, BodyMotion::Static, {}, rotation, std::span<const ShapeDesc>(&slope_shape, 1));
        scene.box = Add(world, BodyMotion::Dynamic, scene.start, rotation, std::span<const ShapeDesc>(&box_shape, 1));
        return scene;
    }

    float GetMovedDistance(const PhysicsWorld& world, const SlopeScene& scene)
    {
        const Vector3 position = world.GetBodyPose(scene.box).position;
        return Length({position.x - scene.start.x, position.y - scene.start.y, position.z - scene.start.z});
    }

    // 既定の床に、中心の高さ center_y から球を落とす。上向きの速さの最大を返す。
    float DropSphere(float center_y, float bounciness, CombineMode bounce_combine, uint32_t step_count)
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        Add(world, BodyMotion::Static, {0.0f, -0.5f, 0.0f}, MakeBox({20.0f, 0.5f, 20.0f}, SurfaceMaterial{}));
        ShapeDesc sphere_shape;
        sphere_shape.type = ShapeType::Sphere;
        sphere_shape.radius = 0.5f;
        sphere_shape.surface.bounciness = bounciness;
        sphere_shape.surface.bounce_combine = bounce_combine;
        const BodyId sphere = Add(world, BodyMotion::Dynamic, {0.0f, center_y, 0.0f}, sphere_shape);

        float max_up_speed = 0.0f;
        for (uint32_t i = 0; i < step_count; ++i)
        {
            world.Step(STEP_SECONDS);
            max_up_speed = std::max(max_up_speed, world.GetBodyVelocity(sphere).linear.y);
        }
        return max_up_speed;
    }
}

TEST_CASE("surface material: combine priority for all pairs")
{
    constexpr std::array<CombineMode, 4> MODES{CombineMode::Average, CombineMode::Multiply, CombineMode::Minimum,
                                               CombineMode::Maximum};
    // 行が a の混ぜ方、列が b の混ぜ方。a = 0.2、b = 0.8。
    constexpr std::array<std::array<float, 4>, 4> EXPECTED{{
        {0.5f, 0.16f, 0.2f, 0.8f},
        {0.16f, 0.16f, 0.16f, 0.8f},
        {0.2f, 0.16f, 0.2f, 0.8f},
        {0.8f, 0.8f, 0.8f, 0.8f},
    }};
    for (size_t a = 0; a < MODES.size(); ++a)
    {
        for (size_t b = 0; b < MODES.size(); ++b)
        {
            CAPTURE(a);
            CAPTURE(b);
            const float value = CombineValues(0.2f, 0.8f, SelectCombineMode(MODES[a], MODES[b]));
            CHECK(std::abs(value - EXPECTED[a][b]) <= 0.00001f);
        }
    }
}

TEST_CASE("surface material: bounce uses the combine mode")
{
    // 当たる刻みの速さは 9.81。Average は (0.8 + 0) / 2、Maximum は 0.8 を掛ける。
    const float average = DropSphere(5.5f, 0.8f, CombineMode::Average, 100);
    CHECK(average >= 3.8f);
    CHECK(average <= 4.2f);

    const float maximum = DropSphere(5.5f, 0.8f, CombineMode::Maximum, 100);
    CHECK(maximum >= 7.6f);
    CHECK(maximum <= 8.4f);
}

TEST_CASE("surface material: slow impact does not bounce")
{
    // 床まで 0.071 落ちると、当たる速さは 1.18。跳ね返りの閾値の 2 より遅い。
    CHECK(DropSphere(0.571f, 1.0f, CombineMode::Maximum, 60) < 0.05f);
}

TEST_CASE("surface material: friction on a slope")
{
    const SurfaceMaterial surface = MakeSurface(0.3f, 0.3f);
    {
        // tan 14 度は 0.249。摩擦 0.3 より小さいので滑らない。
        PhysicsWorld world{PhysicsWorldDesc{}};
        const SlopeScene scene = AddSlope(world, 14.0f, surface, surface);
        StepTimes(world, 100);
        CHECK(GetMovedDistance(world, scene) < 0.01f);
    }
    {
        // 加速は 9.81 × (sin 20 度 − 0.3 × cos 20 度) = 0.59。2 秒で 1.18。
        PhysicsWorld world{PhysicsWorldDesc{}};
        const SlopeScene scene = AddSlope(world, 20.0f, surface, surface);
        StepTimes(world, 100);
        const float distance = GetMovedDistance(world, scene);
        CHECK(distance >= 1.06f);
        CHECK(distance <= 1.30f);
    }
}

TEST_CASE("surface material: resting box uses static friction")
{
    const SurfaceMaterial surface = MakeSurface(0.1f, 0.6f);
    PhysicsWorld world{PhysicsWorldDesc{}};
    const SlopeScene scene = AddSlope(world, 20.0f, surface, surface);
    StepTimes(world, 100);
    CHECK(GetMovedDistance(world, scene) < 0.01f);
}

TEST_CASE("surface material: pushed box keeps sliding")
{
    const SurfaceMaterial surface = MakeSurface(0.1f, 0.6f);
    PhysicsWorld world{PhysicsWorldDesc{}};
    const SlopeScene scene = AddSlope(world, 20.0f, surface, surface);
    world.SetBodyVelocity(scene.box, BodyVelocity{scene.downhill, {}});

    float previous_speed = 1.0f;
    bool is_always_faster = true;
    for (uint32_t i = 0; i < 50; ++i)
    {
        world.Step(STEP_SECONDS);
        const float speed = Length(world.GetBodyVelocity(scene.box).linear);
        is_always_faster = is_always_faster && speed > previous_speed;
        previous_speed = speed;
    }
    CHECK(is_always_faster);
    // 加速は 9.81 × (sin 20 度 − 0.1 × cos 20 度) = 2.43。1 秒で 3.43。
    CHECK(previous_speed >= 2.5f);
    CHECK(previous_speed <= 4.0f);
}

TEST_CASE("surface material: shapes in one body keep their own material")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    const std::array<ShapeDesc, 2> plates{
        MakeBox({4.0f, 0.5f, 4.0f}, MakeSurface(0.0f, 0.0f), {-5.0f, 0.0f, 0.0f}),
        MakeBox({4.0f, 0.5f, 4.0f}, MakeSurface(1.0f, 1.0f), {5.0f, 0.0f, 0.0f}),
    };
    Add(world, BodyMotion::Static, {0.0f, -0.5f, 0.0f}, Quaternion{0.0f, 0.0f, 0.0f, 1.0f}, plates);

    const ShapeDesc box_shape = MakeBox({0.5f, 0.5f, 0.5f}, MakeSurface(0.0f, 0.0f, CombineMode::Maximum));
    const BodyId slippery_box = Add(world, BodyMotion::Dynamic, {-5.0f, 0.5f, 0.0f}, box_shape);
    const BodyId rough_box = Add(world, BodyMotion::Dynamic, {5.0f, 0.5f, 0.0f}, box_shape);
    world.SetBodyVelocity(slippery_box, BodyVelocity{{1.0f, 0.0f, 0.0f}, {}});
    world.SetBodyVelocity(rough_box, BodyVelocity{{1.0f, 0.0f, 0.0f}, {}});

    StepTimes(world, 50);

    CHECK(world.GetBodyPose(slippery_box).position.x - -5.0f >= 0.95f);
    CHECK(world.GetBodyPose(rough_box).position.x - 5.0f < 0.2f);
}

namespace
{
    // 同じ高さで並んだ 2 枚の板に箱をまたがせて、板の境目に沿って速さ 1 で押す。1 秒で進んだ距離を返す。
    // 板のあいだを 0.5 空ける。くっつけると、境目の接触点だけで箱を支えられるので、板ごとの荷重が決まらない。
    // is_set_later のときは、同じ表面の値で体を作ってから、SetBodySurfaces で値を分ける。
    float PushBoxAlongSeam(const SurfaceMaterial& left, const SurfaceMaterial& right, bool is_set_later)
    {
        PhysicsWorld world{PhysicsWorldDesc{}};
        const std::array<SurfaceMaterial, 2> surfaces{left, right};
        const std::array<ShapeDesc, 2> plates{
            MakeBox({4.0f, 0.5f, 8.0f}, is_set_later ? SurfaceMaterial{} : left, {-4.25f, 0.0f, 0.0f}),
            MakeBox({4.0f, 0.5f, 8.0f}, is_set_later ? SurfaceMaterial{} : right, {4.25f, 0.0f, 0.0f}),
        };
        const BodyId ground =
            Add(world, BodyMotion::Static, {0.0f, -0.5f, 0.0f}, Quaternion{0.0f, 0.0f, 0.0f, 1.0f}, plates);
        if (is_set_later)
        {
            world.SetBodySurfaces(ground, surfaces);
        }

        const ShapeDesc box_shape = MakeBox({0.5f, 0.5f, 0.5f}, MakeSurface(0.0f, 0.0f, CombineMode::Maximum));
        const BodyId box = Add(world, BodyMotion::Dynamic, {0.0f, 0.5f, 0.0f}, box_shape);
        world.SetBodyVelocity(box, BodyVelocity{{0.0f, 0.0f, 1.0f}, {}});
        StepTimes(world, 50);
        return world.GetBodyPose(box).position.z;
    }
}

TEST_CASE("surface material: a box across two shapes of one body uses both materials")
{
    const SurfaceMaterial slippery = MakeSurface(0.0f, 0.0f);
    const SurfaceMaterial rough = MakeSurface(1.0f, 1.0f);
    // 当たりの順で結果が変わらないことを見るため、板の並びを入れ替えた場合も見る。
    for (const bool is_rough_left : {false, true})
    {
        for (const bool is_set_later : {false, true})
        {
            CAPTURE(is_rough_left);
            CAPTURE(is_set_later);
            const float distance = is_rough_left ? PushBoxAlongSeam(rough, slippery, is_set_later)
                                                 : PushBoxAlongSeam(slippery, rough, is_set_later);
            // 重さの半分が粗い板に載るので、減速は 9.81 × 0.5 = 4.9。止まるまでに 1 / (2 × 4.9) = 0.10 進む。
            // 粗い板の値だけなら 0.05、滑る板の値だけなら 1 進む。
            CHECK(distance >= 0.07f);
            CHECK(distance <= 0.12f);
        }
    }
}

TEST_CASE("surface material: changing a surface wakes the touching body")
{
    PhysicsWorld world{PhysicsWorldDesc{}};
    // 箱の Minimum が坂の Average より優先なので、混ぜた摩擦は小さいほうになる。
    const SlopeScene scene = AddSlope(world, 20.0f, SurfaceMaterial{}, MakeSurface(0.6f, 0.6f, CombineMode::Minimum));
    for (uint32_t i = 0; i < 300 && !world.IsBodySleeping(scene.box); ++i)
    {
        world.Step(STEP_SECONDS);
    }
    REQUIRE(world.IsBodySleeping(scene.box));
    REQUIRE(GetMovedDistance(world, scene) < 0.01f);

    const SurfaceMaterial slippery = MakeSurface(0.0f, 0.0f);
    world.SetBodySurfaces(scene.slope, std::span<const SurfaceMaterial>(&slippery, 1));
    StepTimes(world, 50);

    CHECK(GetMovedDistance(world, scene) >= 1.0f);
}
