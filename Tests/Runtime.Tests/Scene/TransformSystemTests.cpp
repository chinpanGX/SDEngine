#include <array>
#include <cmath>
#include <numbers>
#include <ostream>
#include <ranges>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Scene/Hierarchy.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

using SDEngine::Tests::TestGuid;

namespace
{
    using Matrix = std::array<double, 16>;

    struct TestTransform
    {
        std::array<double, 3> position;
        std::array<double, 4> rotation; // x, y, z, w
        std::array<double, 3> scale;
    };

    std::array<double, 4> AxisAngle(double x, double y, double z, double degrees)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        return {x * std::sin(half), y * std::sin(half), z * std::sin(half), std::cos(half)};
    }

    std::array<double, 4> Multiply(const std::array<double, 4>& a, const std::array<double, 4>& b)
    {
        return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    }

    // Unity と同じく、Z、X、Y の順に回す（02_規約 §3.1）。
    std::array<double, 4> EulerDegreesZXY(double x, double y, double z)
    {
        return Multiply(Multiply(AxisAngle(0, 1, 0, y), AxisAngle(1, 0, 0, x)), AxisAngle(0, 0, 1, z));
    }

    Matrix MultiplyMatrices(const Matrix& a, const Matrix& b)
    {
        Matrix result{};
        for (uint32_t row = 0; row < 4; ++row)
        {
            for (uint32_t column = 0; column < 4; ++column)
            {
                for (uint32_t k = 0; k < 4; ++k)
                {
                    result[row * 4 + column] += a[row * 4 + k] * b[k * 4 + column];
                }
            }
        }
        return result;
    }

    // 行ベクトル（v * M）、左手系の S * R * T。実装が読む値（float）を double に広げて使う。
    Matrix ReferenceLocalMatrix(const TestTransform& t)
    {
        const double x = static_cast<float>(t.rotation[0]);
        const double y = static_cast<float>(t.rotation[1]);
        const double z = static_cast<float>(t.rotation[2]);
        const double w = static_cast<float>(t.rotation[3]);
        const double norm = std::sqrt(x * x + y * y + z * z + w * w);
        const double qx = x / norm;
        const double qy = y / norm;
        const double qz = z / norm;
        const double qw = w / norm;
        const double sx = static_cast<float>(t.scale[0]);
        const double sy = static_cast<float>(t.scale[1]);
        const double sz = static_cast<float>(t.scale[2]);
        return {sx * (1 - 2 * (qy * qy + qz * qz)), sx * 2 * (qx * qy + qz * qw),
                sx * 2 * (qx * qz - qy * qw),       0,
                sy * 2 * (qx * qy - qz * qw),       sy * (1 - 2 * (qx * qx + qz * qz)),
                sy * 2 * (qy * qz + qx * qw),       0,
                sz * 2 * (qx * qz + qy * qw),       sz * 2 * (qy * qz - qx * qw),
                sz * (1 - 2 * (qx * qx + qy * qy)), 0,
                static_cast<float>(t.position[0]),  static_cast<float>(t.position[1]),
                static_cast<float>(t.position[2]),  1};
    }

    std::array<Matrix, 3> ReferenceWorldMatrices(const std::array<TestTransform, 3>& locals)
    {
        std::array<Matrix, 3> result;
        result[0] = ReferenceLocalMatrix(locals[0]);
        result[1] = MultiplyMatrices(ReferenceLocalMatrix(locals[1]), result[0]);
        result[2] = MultiplyMatrices(ReferenceLocalMatrix(locals[2]), result[1]);
        return result;
    }

    double MaxAbsDifference(const DirectX::XMFLOAT4X4& actual, const Matrix& expected)
    {
        double max_difference = 0.0;
        for (uint32_t row = 0; row < 4; ++row)
        {
            for (uint32_t column = 0; column < 4; ++column)
            {
                max_difference = std::max(
                    max_difference, std::abs(static_cast<double>(actual.m[row][column]) - expected[row * 4 + column]));
            }
        }
        return max_difference;
    }

    void SetTransform(SDEngine::Scene::Transform& transform, const TestTransform& t)
    {
        transform.local_position = {static_cast<float>(t.position[0]), static_cast<float>(t.position[1]),
                                    static_cast<float>(t.position[2])};
        transform.local_rotation = {static_cast<float>(t.rotation[0]), static_cast<float>(t.rotation[1]),
                                    static_cast<float>(t.rotation[2]), static_cast<float>(t.rotation[3])};
        transform.local_scale = {static_cast<float>(t.scale[0]), static_cast<float>(t.scale[1]),
                                 static_cast<float>(t.scale[2])};
    }

    std::array<SDEngine::Scene::Entity, 3> CreateChain(SDEngine::Scene::Scene& scene,
                                                       const std::array<TestTransform, 3>& locals)
    {
        std::array<SDEngine::Scene::Entity, 3> entities = {
            *scene.CreateEntity(TestGuid(1)), *scene.CreateEntity(TestGuid(2)), *scene.CreateEntity(TestGuid(3))};
        for (const auto& [index, entity] : std::views::enumerate(entities))
        {
            SDEngine::Scene::Transform transform;
            SetTransform(transform, locals[static_cast<uint32_t>(index)]);
            entity.Add(transform);
        }
        REQUIRE(scene.SetParent(entities[1], entities[0], 0).has_value());
        REQUIRE(scene.SetParent(entities[2], entities[1], 0).has_value());
        return entities;
    }
}

// 受け入れ条件 1
TEST_CASE("world matrices of a three level hierarchy match the double precision reference within 1e-5")
{
    SDEngine::Scene::Scene scene;
    // 位置は 10 m 以内。回転と拡大の値は、各段で違うものにする
    const std::array<TestTransform, 3> locals = {{
        {{1.0, 2.0, 3.0}, EulerDegreesZXY(0.0, 30.0, 0.0), {1.0, 1.0, 1.0}},
        {{-4.0, 0.5, 2.0}, EulerDegreesZXY(10.0, 0.0, 45.0), {2.0, 2.0, 2.0}},
        {{0.0, -3.0, 1.5}, EulerDegreesZXY(0.0, -60.0, 20.0), {0.5, 1.0, 1.5}},
    }};
    const auto entities = CreateChain(scene, locals); // 0 が根、2 が孫

    SDEngine::Scene::UpdateTransforms(scene);

    const std::array<Matrix, 3> expected = ReferenceWorldMatrices(locals);
    for (const auto& [index, entity] : std::views::enumerate(entities))
    {
        const auto& world = entity.Get<SDEngine::Scene::LocalToWorld>().matrix;
        CHECK(MaxAbsDifference(world, expected[static_cast<uint32_t>(index)]) <= 1e-5);
    }
}

TEST_CASE("the quaternion rotates in the left handed Unity direction")
{
    // Unity の Quaternion.Euler(0, 90, 0) は +Z を +X へ回す。
    SDEngine::Scene::Scene scene;
    auto entity = *scene.CreateEntity(TestGuid(1));
    SDEngine::Scene::Transform transform;
    SetTransform(transform, {{0.0, 0.0, 0.0}, EulerDegreesZXY(0.0, 90.0, 0.0), {1.0, 1.0, 1.0}});
    entity.Add(transform);

    SDEngine::Scene::UpdateTransforms(scene);

    const auto& m = entity.Get<SDEngine::Scene::LocalToWorld>().matrix;
    // 行ベクトル (0, 0, 1) * M = M の 3 行目
    CHECK(m.m[2][0] == doctest::Approx(1.0).epsilon(1e-6));
    CHECK(m.m[2][1] == doctest::Approx(0.0).epsilon(1e-6));
    CHECK(m.m[2][2] == doctest::Approx(0.0).epsilon(1e-6));
}

TEST_CASE("moving a parent updates the world matrix of the child in the same update")
{
    SDEngine::Scene::Scene scene;
    const std::array<TestTransform, 3> locals = {{
        {{1.0, 2.0, 3.0}, {0.0, 0.0, 0.0, 1.0}, {1.0, 1.0, 1.0}},
        {{0.0, 1.0, 0.0}, {0.0, 0.0, 0.0, 1.0}, {1.0, 1.0, 1.0}},
        {{0.0, 0.0, 1.0}, {0.0, 0.0, 0.0, 1.0}, {1.0, 1.0, 1.0}},
    }};
    const auto entities = CreateChain(scene, locals);
    SDEngine::Scene::UpdateTransforms(scene);
    const auto before = entities[2].Get<SDEngine::Scene::LocalToWorld>().matrix;

    entities[0].Get<SDEngine::Scene::Transform>().local_position = {4.0f, 2.0f, 3.0f};
    SDEngine::Scene::UpdateTransforms(scene);

    const auto& after = entities[2].Get<SDEngine::Scene::LocalToWorld>().matrix;
    CHECK(after.m[3][0] - before.m[3][0] == doctest::Approx(3.0).epsilon(1e-6));
    CHECK(after.m[3][1] == doctest::Approx(before.m[3][1]).epsilon(1e-6));
    CHECK(after.m[3][2] == doctest::Approx(before.m[3][2]).epsilon(1e-6));
}

TEST_CASE("an entity without a Transform passes the parent's matrix to its children")
{
    SDEngine::Scene::Scene scene;
    auto root = *scene.CreateEntity(TestGuid(1));
    auto middle = *scene.CreateEntity(TestGuid(2));
    auto leaf = *scene.CreateEntity(TestGuid(3));
    SDEngine::Scene::Transform transform;
    transform.local_position = {1.0f, 0.0f, 0.0f};
    root.Add(transform);
    transform.local_position = {0.0f, 2.0f, 0.0f};
    leaf.Add(transform);
    REQUIRE(scene.SetParent(middle, root, 0).has_value());
    REQUIRE(scene.SetParent(leaf, middle, 0).has_value());

    SDEngine::Scene::UpdateTransforms(scene);

    CHECK_FALSE(middle.Has<SDEngine::Scene::LocalToWorld>());
    const auto& m = leaf.Get<SDEngine::Scene::LocalToWorld>().matrix;
    CHECK(m.m[3][0] == doctest::Approx(1.0));
    CHECK(m.m[3][1] == doctest::Approx(2.0));
}