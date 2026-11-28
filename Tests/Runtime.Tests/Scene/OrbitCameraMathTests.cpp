#include <cmath>
#include <initializer_list>

#include <doctest/doctest.h>

#include "Common/OrbitReference.h"
#include "Core/Math.h"
#include "Scene/OrbitCameraMath.h"

// FR-PLAY-03: Orbit Camera の式（31 §2 の暫定値）。期待値は Common/OrbitReference.h が double で別に計算する。
namespace
{
    using SDEngine::Float3;
    using SDEngine::Scene::ApplyOrbitInput;
    using SDEngine::Scene::ComputeInitialOrbit;
    using SDEngine::Scene::ComputeOrbitTransform;
    using SDEngine::Scene::OrbitAngles;
    using SDEngine::Scene::OrbitTransform;
    using SDEngine::Tests::Double3;
    using SDEngine::Tests::MaxDifference;
    using SDEngine::Tests::OrbitReference;
    using SDEngine::Tests::OrbitStart;
    using SDEngine::Tests::PositionError;
    using SDEngine::Tests::ReferenceOrbit;
    using SDEngine::Tests::ReferenceStart;
    using SDEngine::Tests::RotationError;

    // 受け入れ条件 1 の許容値（位置は m、回転はクォータニオンの成分）。
    constexpr double TOLERANCE = 1e-5;
    // 角度（度）を float で持つときの丸めの分。
    constexpr double ANGLE_TOLERANCE = 1e-4;

    bool Near(double actual, double expected, double tolerance)
    {
        return std::abs(actual - expected) <= tolerance;
    }
}

TEST_CASE("orbit transform places the camera at distance from the pivot and looks at it")
{
    // 向きの決まり: yaw 0 は中心の -Z 側、yaw +90 度は -X 側、pitch が正なら中心より上。
    CHECK(PositionError(ComputeOrbitTransform({}, {0.0f, 0.0f, 2.0f}).position, {0.0, 0.0, -2.0}) <= TOLERANCE);
    CHECK(PositionError(ComputeOrbitTransform({}, {90.0f, 0.0f, 2.0f}).position, {-2.0, 0.0, 0.0}) <= TOLERANCE);
    CHECK(PositionError(ComputeOrbitTransform({}, {0.0f, 30.0f, 2.0f}).position, {0.0, 1.0, -std::sqrt(3.0)}) <=
          TOLERANCE);

    const Float3 center{1.5f, 1.0f, -2.0f};
    for (const OrbitAngles angles :
         {OrbitAngles{0.0f, 0.0f, 5.0f}, OrbitAngles{33.0f, 20.0f, 3.5f}, OrbitAngles{-135.0f, 80.0f, 10.0f},
          OrbitAngles{370.0f, -10.0f, 1.0f}, OrbitAngles{180.0f, 45.0f, 2.0f}})
    {
        CAPTURE(angles.yaw_degrees);
        CAPTURE(angles.pitch_degrees);
        CAPTURE(angles.distance);
        const OrbitTransform actual = ComputeOrbitTransform(center, angles);
        const OrbitReference expected =
            ReferenceOrbit({center.x, center.y, center.z}, angles.yaw_degrees, angles.pitch_degrees, angles.distance);
        CHECK(PositionError(actual.position, expected.position) <= TOLERANCE);
        CHECK(RotationError(actual.rotation, expected.rotation) <= TOLERANCE);

        // 式に頼らない確かめ: 回転の前がカメラから中心への向きと一致し、右が水平（ロールなし）。
        const double distance = angles.distance;
        const Double3 to_center{(center.x - actual.position.x) / distance, (center.y - actual.position.y) / distance,
                                (center.z - actual.position.z) / distance};
        CHECK(MaxDifference(SDEngine::Tests::Forward(actual.rotation), to_center) <= TOLERANCE);
        CHECK(std::abs(SDEngine::Tests::Right(actual.rotation).y) <= TOLERANCE);
    }
}

TEST_CASE("drag of one pixel turns by 0.25 degrees and wheel scales the distance by 0.9")
{
    const OrbitAngles start{10.0f, 20.0f, 5.0f};

    // 右へ 1 画素: 左右が +0.25 度。
    const OrbitAngles right = ApplyOrbitInput(start, {1, 0}, 0.0f);
    CHECK(Near(right.yaw_degrees, 10.25, ANGLE_TOLERANCE));
    CHECK(right.pitch_degrees == start.pitch_degrees);
    CHECK(right.distance == start.distance);

    // 上へ 1 画素（画面の y は下が正）: 上下が +0.25 度。下へは -0.25 度。
    const OrbitAngles up = ApplyOrbitInput(start, {0, -1}, 0.0f);
    CHECK(up.yaw_degrees == start.yaw_degrees);
    CHECK(Near(up.pitch_degrees, 20.25, ANGLE_TOLERANCE));
    CHECK(Near(ApplyOrbitInput(start, {0, 1}, 0.0f).pitch_degrees, 19.75, ANGLE_TOLERANCE));

    // ホイール 1 ノッチ: 寄る向きは 0.9 倍、引く向きは 0.9 で割る。
    CHECK(Near(ApplyOrbitInput(start, {}, 1.0f).distance, 5.0 * 0.9, TOLERANCE));
    CHECK(Near(ApplyOrbitInput(start, {}, 2.0f).distance, 5.0 * 0.9 * 0.9, TOLERANCE));
    CHECK(Near(ApplyOrbitInput(start, {}, -1.0f).distance, 5.0 / 0.9, TOLERANCE));

    // 入力が無ければ、ビットまで同じ値を返す（Transform を書き直さないため）。
    const OrbitAngles same = ApplyOrbitInput(start, {}, 0.0f);
    CHECK(same.yaw_degrees == start.yaw_degrees);
    CHECK(same.pitch_degrees == start.pitch_degrees);
    CHECK(same.distance == start.distance);
}

// 受け入れ条件 2
TEST_CASE("pitch and distance are clamped and yaw is not")
{
    const OrbitAngles start{0.0f, 0.0f, 5.0f};
    CHECK(ApplyOrbitInput(start, {0, -100000}, 0.0f).pitch_degrees == 80.0f);
    CHECK(ApplyOrbitInput(start, {0, 100000}, 0.0f).pitch_degrees == -10.0f);
    CHECK(ApplyOrbitInput(start, {}, 1000.0f).distance == 1.0f);
    CHECK(ApplyOrbitInput(start, {}, -1000.0f).distance == 10.0f);

    // 左右は制限なし。
    CHECK(ApplyOrbitInput(start, {4000, 0}, 0.0f).yaw_degrees == 1000.0f);
    CHECK(ApplyOrbitInput(start, {-4000, 0}, 0.0f).yaw_degrees == -1000.0f);

    // 少しずつ動かしても、端で止まる。
    OrbitAngles angles = start;
    for (int frame = 0; frame < 1000; ++frame)
    {
        angles = ApplyOrbitInput(angles, {0, -3}, 1.0f);
        REQUIRE(angles.pitch_degrees <= 80.0f);
        REQUIRE(angles.distance >= 1.0f);
    }
    CHECK(angles.pitch_degrees == 80.0f);
    CHECK(angles.distance == 1.0f);
}

// 受け入れ条件 2（初期値が範囲の外でも収める）
TEST_CASE("initial orbit is computed from the camera position and clamped into range")
{
    const Float3 center{2.0f, 1.0f, 3.0f};
    const Double3 center_d{2.0, 1.0, 3.0};

    // 範囲の中: 位置から求めた角度と距離で置き直すと、同じ位置に戻る。
    {
        const OrbitAngles initial = ComputeInitialOrbit({4.0f, 2.5f, -1.0f}, center);
        const OrbitStart expected = ReferenceStart({4.0, 2.5, -1.0}, center_d);
        CHECK(Near(initial.yaw_degrees, expected.yaw_degrees, ANGLE_TOLERANCE));
        CHECK(Near(initial.pitch_degrees, expected.pitch_degrees, ANGLE_TOLERANCE));
        CHECK(Near(initial.distance, expected.distance, TOLERANCE));
        CHECK(PositionError(ComputeOrbitTransform(center, initial).position, {4.0, 2.5, -1.0}) <= TOLERANCE);
    }

    // 範囲の外: 上下の角度と距離を収める。左右はそのまま。
    {
        // 中心より下（-45 度）。
        const OrbitAngles below = ComputeInitialOrbit({2.0f, -2.0f, 0.0f}, center);
        CHECK(below.pitch_degrees == -10.0f);
        CHECK(Near(below.yaw_degrees, 0.0, ANGLE_TOLERANCE));
        CHECK(Near(below.distance, std::sqrt(18.0), TOLERANCE));

        // ほぼ真上。
        CHECK(ComputeInitialOrbit({2.0f, 6.0f, 2.9f}, center).pitch_degrees == 80.0f);

        // 遠すぎる、近すぎる。
        const OrbitAngles far_away = ComputeInitialOrbit({52.0f, 1.0f, 3.0f}, center);
        CHECK(far_away.distance == 10.0f);
        CHECK(Near(far_away.yaw_degrees, -90.0, ANGLE_TOLERANCE));
        CHECK(ComputeInitialOrbit({2.0f, 1.0f, 2.9f}, center).distance == 1.0f);
    }

    // カメラが中心と同じ位置: 向きが決まらないので、左右と上下は 0。
    {
        const OrbitAngles same = ComputeInitialOrbit(center, center);
        CHECK(same.yaw_degrees == 0.0f);
        CHECK(same.pitch_degrees == 0.0f);
        CHECK(same.distance == 1.0f);
    }
}
