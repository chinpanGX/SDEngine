#include <cmath>
#include <numbers>

#include <doctest/doctest.h>

#include "Core/Math.h"

namespace
{
    using namespace SDEngine;

    // 点に透視投影を掛けた深度（w で割った z）。
    float ProjectedDepth(const Matrix4x4& projection, float view_z)
    {
        const float z = view_z * projection.m[2][2] + projection.m[3][2];
        const float w = view_z * projection.m[2][3] + projection.m[3][3];
        return z / w;
    }
}

TEST_CASE("the Reverse-Z projection maps near to depth 1 and far to depth 0") // D-CNV-02
{
    const Matrix4x4 projection = MakePerspectiveReverseZ(std::numbers::pi_v<float> / 3, 16.0f / 9.0f, 0.1f, 1000.0f);
    CHECK(ProjectedDepth(projection, 0.1f) == doctest::Approx(1.0).epsilon(1e-5));
    CHECK(ProjectedDepth(projection, 1000.0f) == doctest::Approx(0.0).epsilon(1e-5));
    // 近いほど大きく、遠いほど小さい。
    CHECK(ProjectedDepth(projection, 1.0f) > ProjectedDepth(projection, 10.0f));
}

TEST_CASE("matrices use row vectors: the first matrix is applied first") // 02_規約の掛け順
{
    const Matrix4x4 scale_then_move = Multiply(MakeScaling({2, 2, 2}), MakeTranslation({1, 0, 0}));
    const Float3 point = TransformPoint({1, 1, 1}, scale_then_move);
    CHECK(point == Float3{3, 2, 2});
    const Matrix4x4 move_then_scale = Multiply(MakeTranslation({1, 0, 0}), MakeScaling({2, 2, 2}));
    CHECK(TransformPoint({1, 1, 1}, move_then_scale) == Float3{4, 2, 2});
}

TEST_CASE("a left-handed view matrix looks along +Z")
{
    const Matrix4x4 view = MakeLookAtLH({0, 0, 0}, {0, 0, 5}, {0, 1, 0});
    const Float3 in_front = TransformPoint({0, 0, 5}, view);
    CHECK(in_front.x == doctest::Approx(0));
    CHECK(in_front.y == doctest::Approx(0));
    CHECK(in_front.z == doctest::Approx(5));
}

TEST_CASE("a look rotation turns +Z to the forward direction")
{
    const Float4 rotation = MakeLookRotation({0, -1, 0}, {0, 0, 1});
    const Float3 forward = TransformPoint({0, 0, 1}, MakeRotation(rotation));
    CHECK(forward.x == doctest::Approx(0).epsilon(1e-5));
    CHECK(forward.y == doctest::Approx(-1).epsilon(1e-5));
    CHECK(forward.z == doctest::Approx(0).epsilon(1e-5));
}

TEST_CASE("glTF matrices are converted to left-handed row-vector form") // D-CNV-01
{
    // glTF（列ベクトル、列優先）で (1, 2, 3) へ移動する行列。
    const float translation[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1};
    const Matrix4x4 converted = FromGltfMatrix(translation);
    CHECK(TransformPoint({0, 0, 0}, converted) == Float3{1, 2, -3});
    // 移動、回転、拡大縮小を別々に渡しても同じ。
    const Matrix4x4 from_trs = FromGltfTrs({1, 2, 3}, {0, 0, 0, 1}, {1, 1, 1});
    CHECK(from_trs == converted);
}

TEST_CASE("bounds are expanded by the eight transformed corners")
{
    Bounds bounds;
    CHECK(bounds.IsEmpty());
    bounds.Expand(Float3{-1, -1, -1});
    bounds.Expand(Float3{1, 2, 3});
    const Matrix4x4 rotate_quarter =
        MakeRotation({0, 0, std::sin(std::numbers::pi_v<float> / 4), std::cos(std::numbers::pi_v<float> / 4)});
    const Bounds rotated = TransformBounds(bounds, rotate_quarter);
    // Z 軸まわりに 90 度回すと、x の幅と y の幅が入れ替わる。
    CHECK(rotated.min.x == doctest::Approx(-2).epsilon(1e-5));
    CHECK(rotated.max.x == doctest::Approx(1).epsilon(1e-5));
    CHECK(rotated.min.y == doctest::Approx(-1).epsilon(1e-5));
    CHECK(rotated.max.y == doctest::Approx(1).epsilon(1e-5));
    CHECK(rotated.min.z == doctest::Approx(-1).epsilon(1e-5));
    CHECK(rotated.max.z == doctest::Approx(3).epsilon(1e-5));
    CHECK(TransformBounds(Bounds{}, rotate_quarter).IsEmpty());
}

TEST_CASE("Float3 Add, Subtract, Scale, Dot and Length follow the component formulas")
{
    const SDEngine::Float3 a{1.0f, 2.0f, 3.0f};
    const SDEngine::Float3 b{4.0f, -5.0f, 6.0f};
    CHECK(SDEngine::Add(a, b) == SDEngine::Float3{5.0f, -3.0f, 9.0f});
    CHECK(SDEngine::Subtract(a, b) == SDEngine::Float3{-3.0f, 7.0f, -3.0f});
    CHECK(SDEngine::Scale(a, 2.0f) == SDEngine::Float3{2.0f, 4.0f, 6.0f});
    CHECK(SDEngine::Dot(a, b) == 12.0f);
    CHECK(SDEngine::Length(SDEngine::Float3{3.0f, 4.0f, 0.0f}) == 5.0f);
}

TEST_CASE("Float3 Normalize divides by the length, and returns the fallback at or below epsilon")
{
    const SDEngine::Float3 fallback{0.0f, 1.0f, 0.0f};
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.0f, 0.0f, 2.0f}, fallback) == SDEngine::Float3{0.0f, 0.0f, 1.0f});
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.0f, 0.0f, 0.0f}, fallback) == fallback);
    CHECK(SDEngine::Normalize(SDEngine::Float3{0.5f, 0.0f, 0.0f}, fallback, 0.5f) == fallback);
    CHECK(SDEngine::Normalize(SDEngine::Float3{1.0f, 0.0f, 0.0f}, fallback, 0.5f) ==
          SDEngine::Float3{1.0f, 0.0f, 0.0f});
}
