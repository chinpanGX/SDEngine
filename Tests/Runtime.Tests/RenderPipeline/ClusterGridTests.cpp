#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "RenderPipeline/ClusterGrid.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RenderScene.h"

// クラスタードライト（FR-RND-03）の CPU の式のテスト。クラスタの格子、減衰、ライトの詰め方、透明物の並べ方。
// HLSL の同じ式は、ClusteredLightCullingTests が GPU の結果と CPU の参照を比べて確かめる。

TEST_CASE("cluster depth slices are logarithmic between near and far")
{
    const SDEngine::RenderPipeline::ClusterGrid grid({.near_plane = 0.3f, .far_plane = 1000.0f});
    CHECK(grid.GetSliceNear(0) == doctest::Approx(0.3f));
    CHECK(grid.GetSliceFar(23) == doctest::Approx(1000.0f));
    for (uint32_t slice = 0; slice < 23; ++slice)
    {
        // 対数の分割では、隣り合う境界の比が一定。
        CHECK(grid.GetSliceFar(slice + 1) / grid.GetSliceFar(slice) ==
              doctest::Approx(grid.GetSliceFar(1) / grid.GetSliceFar(0)));
        // あるスライスの遠い側は、次のスライスの近い側。
        CHECK(grid.GetSliceNear(slice + 1) == doctest::Approx(grid.GetSliceFar(slice)));
    }
}

TEST_CASE("cluster slice index follows the slice boundaries and clamps outside near and far")
{
    const SDEngine::RenderPipeline::ClusterGrid grid({.near_plane = 0.3f, .far_plane = 1000.0f});
    for (uint32_t slice = 0; slice < SDEngine::RenderPipeline::CLUSTER_COUNT_Z; ++slice)
    {
        const float middle = std::sqrt(grid.GetSliceNear(slice) * grid.GetSliceFar(slice));
        CHECK(grid.ComputeSlice(middle) == slice);
    }
    CHECK(grid.ComputeSlice(0.01f) == 0);
    CHECK(grid.ComputeSlice(5000.0f) == 23);
}

TEST_CASE("cluster index combines the screen tile and the slice")
{
    const SDEngine::RenderPipeline::ClusterGrid grid({.near_plane = 0.1f, .far_plane = 100.0f});
    // 640 x 360 の画面は、40 x 40 画素のタイルに分かれる。
    CHECK(grid.ComputeClusterIndex(0, 0, 0.11f, 640, 360) == 0);
    CHECK(grid.ComputeClusterIndex(41, 0, 0.11f, 640, 360) == 1);
    CHECK(grid.ComputeClusterIndex(0, 41, 0.11f, 640, 360) == 16);
    // 右下の端の画素は、最後のタイル（範囲の外へ出ない）。
    CHECK(grid.ComputeClusterIndex(639, 359, 0.11f, 640, 360) == 16 * 9 - 1);
    const uint32_t slice = grid.ComputeSlice(10.0f);
    CHECK(grid.ComputeClusterIndex(100, 100, 10.0f, 640, 360) == 2 + 2 * 16 + slice * 16 * 9);
}

TEST_CASE("cluster bounds enclose the frustum corners of the slice and the screen tile")
{
    using namespace SDEngine::RenderPipeline;
    const ClusterGrid grid({.near_plane = 1.0f, .far_plane = 100.0f, .tan_half_fov_y = 1.0f, .aspect = 2.0f});
    // スライス 0 の最初のクラスタ（0, 0）は、画面の左上のタイル。
    const ClusterBounds corner = grid.ComputeClusterBounds(0);
    CHECK(corner.min.z == doctest::Approx(grid.GetSliceNear(0)));
    CHECK(corner.max.z == doctest::Approx(grid.GetSliceFar(0)));
    // 左上のタイル: NDC x は -1〜-0.875、y は 1〜0.7778。far 側の面が大きい。
    CHECK(corner.min.x == doctest::Approx(-1.0f * grid.GetSliceFar(0) * 2.0f));
    CHECK(corner.max.y == doctest::Approx(1.0f * grid.GetSliceFar(0)));
    CHECK(corner.max.x == doctest::Approx(-0.875f * grid.GetSliceNear(0) * 2.0f));
    CHECK(corner.min.y == doctest::Approx(0.77777778f * grid.GetSliceNear(0)));
    // 画面の中心の画素のクラスタは、光軸（x = 0、y = 0）を含む。
    const uint32_t center = grid.ComputeClusterIndex(8 * 40, 4 * 40 + 1, 5.0f, 640, 360);
    const ClusterBounds middle = grid.ComputeClusterBounds(center);
    CHECK(middle.min.x <= 0.0f);
    CHECK(middle.max.x >= 0.0f);
    CHECK(middle.min.z <= 5.0f);
    CHECK(middle.max.z >= 5.0f);
}

TEST_CASE("distance attenuation reaches zero at the light range") // FR-RND-03
{
    using namespace SDEngine::RenderPipeline;
    CHECK(DistanceAttenuation(5.0f, 5.0f) == 0.0f);
    CHECK(DistanceAttenuation(7.0f, 5.0f) == 0.0f);
    // 窓関数がほぼ 1 の所は逆 2 乗。
    CHECK(DistanceAttenuation(1.0f, 100.0f) == doctest::Approx(1.0f).epsilon(1e-3));
    CHECK(DistanceAttenuation(2.0f, 100.0f) == doctest::Approx(0.25f).epsilon(1e-3));
    // range に近づくと単調に 0 へ落ちる。
    CHECK(DistanceAttenuation(4.0f, 5.0f) > DistanceAttenuation(4.5f, 5.0f));
    CHECK(DistanceAttenuation(4.5f, 5.0f) > DistanceAttenuation(4.9f, 5.0f));
}

TEST_CASE("lumens convert to candela by dividing by 4 pi")
{
    CHECK(SDEngine::RenderPipeline::LumensToCandela(4.0f * 3.14159265f) == doctest::Approx(1.0f));
}

TEST_CASE("spot attenuation is 1 inside the inner angle and 0 outside the outer angle")
{
    using namespace SDEngine::RenderPipeline;
    RenderScene scene;
    RenderLight light;
    light.type = RenderLightType::Spot;
    light.to_light = {0.0f, 1.0f, 0.0f};
    light.range = 10.0f;
    light.spot_angle = 60.0f;
    light.inner_spot_angle = 30.0f;
    scene.lights.push_back(light);
    std::array<PunctualLightGpu, 1> packed;
    REQUIRE(PackPunctualLights(scene, packed) == 1);
    const PunctualLightGpu& spot = packed[0];
    const float rad = 3.14159265f / 180.0f;
    // 軸の上（0 度）、内側の角度（15 度）の縁、外側の角度（30 度）の縁と、その外。
    CHECK(SpotAttenuation(1.0f, spot.spot_angle_scale, spot.spot_angle_offset) == doctest::Approx(1.0f));
    CHECK(SpotAttenuation(std::cos(15.0f * rad), spot.spot_angle_scale, spot.spot_angle_offset) ==
          doctest::Approx(1.0f));
    CHECK(SpotAttenuation(std::cos(30.0f * rad), spot.spot_angle_scale, spot.spot_angle_offset) ==
          doctest::Approx(0.0f).epsilon(1e-4));
    CHECK(SpotAttenuation(std::cos(40.0f * rad), spot.spot_angle_scale, spot.spot_angle_offset) == 0.0f);
    // 内側と外側のあいだは、0 と 1 のあいだ。
    const float between = SpotAttenuation(std::cos(22.0f * rad), spot.spot_angle_scale, spot.spot_angle_offset);
    CHECK(between > 0.0f);
    CHECK(between < 1.0f);
}

TEST_CASE("packed punctual lights skip directional lights and convert the intensity to candela")
{
    using namespace SDEngine::RenderPipeline;
    RenderScene scene;
    RenderLight directional;
    directional.type = RenderLightType::Directional;
    scene.lights.push_back(directional);
    RenderLight point;
    point.type = RenderLightType::Point;
    point.position = {1.0f, 2.0f, 3.0f};
    point.color = {1.0f, 0.5f, 0.25f};
    point.intensity = 4.0f * 3.14159265f;
    point.range = 7.0f;
    scene.lights.push_back(point);
    std::array<PunctualLightGpu, 4> packed;
    REQUIRE(PackPunctualLights(scene, packed) == 1);
    CHECK(packed[0].type == PUNCTUAL_LIGHT_POINT);
    CHECK(packed[0].position == SDEngine::Float3{1.0f, 2.0f, 3.0f});
    CHECK(packed[0].range == 7.0f);
    CHECK(packed[0].radiance.x == doctest::Approx(1.0f));
    CHECK(packed[0].radiance.y == doctest::Approx(0.5f));
    CHECK(packed[0].radiance.z == doctest::Approx(0.25f));
    // out の大きさを超えた分は無視する。
    std::array<PunctualLightGpu, 0> none;
    CHECK(PackPunctualLights(scene, none) == 0);
}

TEST_CASE("light bounding sphere of a point light is the range sphere and of a spot light encloses the cone")
{
    using namespace SDEngine::RenderPipeline;
    PunctualLightGpu point;
    point.position = {1.0f, 2.0f, 3.0f};
    point.range = 4.0f;
    const LightSphere point_sphere = ComputeLightBoundingSphere(point, SDEngine::Matrix4x4{});
    CHECK(point_sphere.center == SDEngine::Float3{1.0f, 2.0f, 3.0f});
    CHECK(point_sphere.radius == 4.0f);

    // 狭い円錐（半角 30 度）は、頂点と底面の縁を通る球。軸の長さ 10 のとき、中心は 10 / (2 cos^2) = 6.667、半径も同じ。
    PunctualLightGpu spot;
    spot.type = PUNCTUAL_LIGHT_SPOT;
    spot.range = 10.0f;
    spot.spot_direction = {0.0f, 0.0f, 1.0f};
    spot.cos_outer_angle = std::cos(30.0f * 3.14159265f / 180.0f);
    const LightSphere narrow = ComputeLightBoundingSphere(spot, SDEngine::Matrix4x4{});
    CHECK(narrow.center.z == doctest::Approx(10.0f / (2.0f * 0.75f)));
    CHECK(narrow.radius == doctest::Approx(10.0f / (2.0f * 0.75f)));
    // 広い円錐（半角 60 度）は、底面の中心の球（半径 = 軸の長さ x tan）。
    spot.cos_outer_angle = std::cos(60.0f * 3.14159265f / 180.0f);
    const LightSphere wide = ComputeLightBoundingSphere(spot, SDEngine::Matrix4x4{});
    CHECK(wide.center.z == doctest::Approx(10.0f));
    CHECK(wide.radius == doctest::Approx(10.0f * std::tan(60.0f * 3.14159265f / 180.0f)));
}

TEST_CASE("sphere and bounds intersection includes touching and excludes separated shapes")
{
    using namespace SDEngine::RenderPipeline;
    const SDEngine::Float3 min = {0.0f, 0.0f, 0.0f};
    const SDEngine::Float3 max = {1.0f, 1.0f, 1.0f};
    CHECK(SphereIntersectsBounds({.center = {0.5f, 0.5f, 0.5f}, .radius = 0.1f}, min, max));
    CHECK(SphereIntersectsBounds({.center = {2.0f, 0.5f, 0.5f}, .radius = 1.0f}, min, max));
    CHECK_FALSE(SphereIntersectsBounds({.center = {3.0f, 0.5f, 0.5f}, .radius = 1.0f}, min, max));
    // 角の近く: 角までの距離が sqrt(3) の球。
    CHECK_FALSE(SphereIntersectsBounds({.center = {2.0f, 2.0f, 2.0f}, .radius = 1.5f}, min, max));
    CHECK(SphereIntersectsBounds({.center = {2.0f, 2.0f, 2.0f}, .radius = 1.8f}, min, max));
}

TEST_CASE("transparent items are sorted back to front by the distance of their centers")
{
    using namespace SDEngine::RenderPipeline;
    // 距離 3、10、1 の 3 つを並べると 10、3、1 の順になる。同じ距離は登録の順を保つ。
    std::vector<TransparentDrawItem> items;
    const float distances[] = {3.0f, 10.0f, 1.0f, 3.0f, 3.0f};
    for (uint32_t index = 0; index < 5; ++index)
    {
        TransparentDrawItem item;
        item.sort_distance = distances[index];
        item.order = index;
        items.push_back(item);
    }
    SortTransparentBackToFront(items);
    const uint32_t expected_order[] = {1, 0, 3, 4, 2};
    for (uint32_t index = 0; index < 5; ++index)
    {
        CHECK(items[index].order == expected_order[index]);
    }
}
