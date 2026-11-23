#include <algorithm>
#include <cmath>
#include <cstdint>

#include <doctest/doctest.h>

#include "Asset/BuiltinPrimitives.h"

// 受け入れ条件 1（FR-PLC-03）。頂点数、AABB、法線の向きを、テストの中で別に求めた期待値と比べる。
namespace
{
    using SDEngine::Float3;
    using SDEngine::Asset::MeshData;
    using SDEngine::Asset::MeshPrimitive;
    using SDEngine::Asset::Vertex;

    constexpr float TOLERANCE = 1e-5f;

    // 絶対誤差が TOLERANCE 以内か（doctest::Approx は相対の比較で、許容値が仕様より緩くなるため使わない）。
    bool NearlyEqual(float actual, float expected)
    {
        return std::fabs(actual - expected) <= TOLERANCE;
    }

    Float3 Subtract(const Float3& a, const Float3& b)
    {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }

    Float3 Cross(const Float3& a, const Float3& b)
    {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }

    float Dot(const Float3& a, const Float3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    float Length(const Float3& value)
    {
        return std::sqrt(Dot(value, value));
    }

    const MeshPrimitive& GetOnlyPrimitive(const MeshData& mesh)
    {
        REQUIRE(mesh.primitives.size() == 1);
        return mesh.primitives[0];
    }

    SDEngine::Bounds ComputeBounds(const MeshPrimitive& primitive)
    {
        SDEngine::Bounds bounds;
        for (const Vertex& vertex : primitive.vertices)
        {
            bounds.Expand(vertex.position);
        }
        return bounds;
    }

    void CheckBounds(const SDEngine::Bounds& bounds, const Float3& min, const Float3& max)
    {
        CHECK(NearlyEqual(bounds.min.x, min.x));
        CHECK(NearlyEqual(bounds.min.y, min.y));
        CHECK(NearlyEqual(bounds.min.z, min.z));
        CHECK(NearlyEqual(bounds.max.x, max.x));
        CHECK(NearlyEqual(bounds.max.y, max.y));
        CHECK(NearlyEqual(bounds.max.z, max.z));
    }

    // 三角形の幾何の法線（左手系で、表から見て時計回りの三角形が表に向ける向き。cross(b - a, c - a)）が、
    // 3 頂点の法線の向きと合うか。面積の合計を返す。
    float CheckTrianglesFaceOutward(const MeshPrimitive& primitive)
    {
        REQUIRE(primitive.indices.size() % 3 == 0);
        float total_area = 0.0f;
        for (uint32_t first = 0; first < primitive.indices.size(); first += 3)
        {
            const Vertex& a = primitive.vertices[primitive.indices[first]];
            const Vertex& b = primitive.vertices[primitive.indices[first + 1]];
            const Vertex& c = primitive.vertices[primitive.indices[first + 2]];
            const Float3 geometric = Cross(Subtract(b.position, a.position), Subtract(c.position, a.position));
            const float area = Length(geometric) / 2.0f;
            CHECK_MESSAGE(area > 1e-7f, "面積のない三角形がある（三角形 ", first / 3, "）");
            for (const Vertex* vertex : {&a, &b, &c})
            {
                CHECK_MESSAGE(Dot(geometric, vertex->normal) > 0.0f, "三角形 ", first / 3, " の向きが法線と逆");
            }
            total_area += area;
        }
        return total_area;
    }

    void CheckIndicesAndUnitNormals(const MeshPrimitive& primitive)
    {
        for (const uint32_t index : primitive.indices)
        {
            REQUIRE(index < primitive.vertices.size());
        }
        for (const Vertex& vertex : primitive.vertices)
        {
            CHECK(NearlyEqual(Length(vertex.normal), 1.0f));
            CHECK(vertex.uv.x >= 0.0f);
            CHECK(vertex.uv.x <= 1.0f);
            CHECK(vertex.uv.y >= 0.0f);
            CHECK(vertex.uv.y <= 1.0f);
        }
    }
}

TEST_CASE("the cube has 24 vertices (4 per face), 12 triangles and a 1 m box")
{
    const MeshData mesh = SDEngine::Asset::CreateCubeMesh();
    const MeshPrimitive& primitive = GetOnlyPrimitive(mesh);
    CHECK(primitive.material == 0);
    REQUIRE(primitive.vertices.size() == 24);
    CHECK(primitive.indices.size() == 36);
    CheckIndicesAndUnitNormals(primitive);
    CheckBounds(ComputeBounds(primitive), {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});
}

TEST_CASE("each cube face has one axis-aligned normal on its own plane, and faces outward")
{
    const MeshData mesh = SDEngine::Asset::CreateCubeMesh();
    const MeshPrimitive& primitive = GetOnlyPrimitive(mesh);
    REQUIRE(primitive.vertices.size() == 24);

    // 6 方向の法線が 4 頂点ずつ。頂点は、法線の向きに原点から 0.5 の面の上にある。
    const Float3 directions[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const Float3& direction : directions)
    {
        uint32_t count = 0;
        for (const Vertex& vertex : primitive.vertices)
        {
            if (Dot(vertex.normal, direction) > 0.999f)
            {
                ++count;
                CHECK(NearlyEqual(Dot(vertex.position, direction), 0.5f));
            }
        }
        CHECK(count == 4);
    }
    // 1 面 1 m² が 6 面。
    CHECK(CheckTrianglesFaceOutward(primitive) == doctest::Approx(6.0f).epsilon(TOLERANCE));
}

TEST_CASE("the sphere has 425 vertices, 720 triangles and a 1 m diameter")
{
    const MeshData mesh = SDEngine::Asset::CreateSphereMesh();
    const MeshPrimitive& primitive = GetOnlyPrimitive(mesh);
    CHECK(primitive.material == 0);
    // 経度 24、緯度 16。UV の継ぎ目と極で分けるので (24 + 1) × (16 + 1)。
    REQUIRE(primitive.vertices.size() == 25 * 17);
    // 極の行は三角形が 1 つずつ: 24 × (2 × 16 - 2)。
    CHECK(primitive.indices.size() == 3 * 24 * (2 * 16 - 2));
    CheckIndicesAndUnitNormals(primitive);
    CheckBounds(ComputeBounds(primitive), {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});
}

TEST_CASE("the sphere normals point away from the center and the triangles face outward")
{
    const MeshData mesh = SDEngine::Asset::CreateSphereMesh();
    const MeshPrimitive& primitive = GetOnlyPrimitive(mesh);
    for (const Vertex& vertex : primitive.vertices)
    {
        CHECK(NearlyEqual(Length(vertex.position), 0.5f));
        // 中心から頂点への向き（CPU で求めた期待値）と、法線が 1e-5 以内。
        const float length = Length(vertex.position);
        CHECK(NearlyEqual(vertex.normal.x, vertex.position.x / length));
        CHECK(NearlyEqual(vertex.normal.y, vertex.position.y / length));
        CHECK(NearlyEqual(vertex.normal.z, vertex.position.z / length));
    }
    // 多角形で近づけた球の表面積は、真の球（π）より小さく、その 9 割より大きい。
    const float area = CheckTrianglesFaceOutward(primitive);
    CHECK(area < 3.14159265f);
    CHECK(area > 0.9f * 3.14159265f);
}

TEST_CASE("the plane has 11 x 11 vertices, 200 triangles, a 10 m x 10 m extent and an upward normal")
{
    const MeshData mesh = SDEngine::Asset::CreatePlaneMesh();
    const MeshPrimitive& primitive = GetOnlyPrimitive(mesh);
    CHECK(primitive.material == 0);
    REQUIRE(primitive.vertices.size() == 11 * 11);
    CHECK(primitive.indices.size() == 3 * 2 * 10 * 10);
    CheckIndicesAndUnitNormals(primitive);
    CheckBounds(ComputeBounds(primitive), {-5.0f, 0.0f, -5.0f}, {5.0f, 0.0f, 5.0f});
    for (const Vertex& vertex : primitive.vertices)
    {
        CHECK(vertex.normal == Float3{0, 1, 0});
    }
    CHECK(CheckTrianglesFaceOutward(primitive) == doctest::Approx(100.0f).epsilon(TOLERANCE));
}
