#include <array>
#include <cstdint>

#include <doctest/doctest.h>

#include "Common/ReferenceRaycaster.h"

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::ReferenceRaycaster;

    // z=0 の平面にある三角形（xy は -1〜1 の直角三角形）。
    struct Triangle
    {
        std::array<Asset::Vertex, 3> vertices = {
            {{.position = {-1, -1, 0}}, {.position = {1, -1, 0}}, {.position = {-1, 1, 0}}}};
        std::array<uint32_t, 3> indices = {0, 1, 2};
    };
}

TEST_CASE("the reference raycaster hits a triangle only inside it and only within the ray range")
{
    const Triangle triangle;
    ReferenceRaycaster raycaster;
    raycaster.AddMesh(triangle.vertices, triangle.indices, Matrix4x4{}, 7);
    REQUIRE(raycaster.GetTriangleCount() == 1);

    const auto inside = raycaster.Raycast({-0.5f, -0.5f, 2.0f}, {0, 0, -1}, 0.0, 100.0);
    REQUIRE(inside.has_value());
    CHECK(inside->t == doctest::Approx(2.0));
    CHECK(inside->instance == 7);
    // 法線はレイの向きと逆側（+Z）へ向く。
    CHECK(inside->normal.z == doctest::Approx(1.0f));
    // 裏側から撃っても当たり、法線は撃った側（-Z）を向く。
    const auto behind = raycaster.Raycast({-0.5f, -0.5f, -3.0f}, {0, 0, 1}, 0.0, 100.0);
    REQUIRE(behind.has_value());
    CHECK(behind->normal.z == doctest::Approx(-1.0f));

    CHECK_FALSE(raycaster.Raycast({0.9f, 0.9f, 2.0f}, {0, 0, -1}, 0.0, 100.0).has_value());
    CHECK_FALSE(raycaster.Raycast({-0.5f, -0.5f, 2.0f}, {0, 0, -1}, 0.0, 1.0).has_value());
    CHECK_FALSE(raycaster.Raycast({-0.5f, -0.5f, 2.0f}, {1, 0, 0}, 0.0, 100.0).has_value());
    CHECK(raycaster.Occluded({-0.5f, -0.5f, 2.0f}, {0, 0, -1}, 0.0, 100.0));
    CHECK_FALSE(raycaster.Occluded({-0.5f, -0.5f, 2.0f}, {0, 0, -1}, 0.0, 1.0));
}

TEST_CASE("the reference raycaster applies the world matrix and returns the nearest hit")
{
    const Triangle triangle;
    ReferenceRaycaster raycaster;
    raycaster.AddMesh(triangle.vertices, triangle.indices, MakeTranslation({0, 0, -5}), 1);
    raycaster.AddMesh(triangle.vertices, triangle.indices, MakeTranslation({0, 0, -2}), 2);
    const auto hit = raycaster.Raycast({-0.5f, -0.5f, 0.0f}, {0, 0, -1}, 0.0, 100.0);
    REQUIRE(hit.has_value());
    CHECK(hit->t == doctest::Approx(2.0));
    CHECK(hit->instance == 2);
}
