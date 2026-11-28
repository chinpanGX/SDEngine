#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/AntiAliasingMode.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"

#include "DeferredTestFixture.h"

// TAA の GPU の確認。履歴を引く位置、静止カメラの安定度（許容は暫定値）、
// アウトラインのにじみ（記録だけ）。TAA のパスは、ここで初めて実行時にコンパイルされる。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t TARGET_SIZE = 256;
    constexpr float ASPECT = 1.0f;
    constexpr float CAMERA_DISTANCE = 5.0f;
    // 画面を覆う大きな箱。前を向く面は z = -BACKDROP_SCALE / 2。
    constexpr float BACKDROP_SCALE = 4.0f;
    constexpr Float3 KNOWN_CAMERA_OFFSET = {0.05f, 0.02f, 0.0f};
    constexpr uint32_t STABILITY_FRAMES = 60;
    constexpr uint32_t OUTLINE_TAA_FRAMES = 8;
    // EV100 = 0 の露出（f/1、1 秒、ISO 100）。既定（f/16、EV100 約 14.6）だと輝度 1 の環境光は黒に潰れる。
    constexpr float TEST_APERTURE = 1.0f;
    constexpr float TEST_SHUTTER_SPEED = 1.0f;
    constexpr float TEST_ISO = 100.0f;

    // 行ベクトルの行列で射影し、画素の位置（左上原点、y 下向き）を返す。
    Float2 ProjectToPixel(const Matrix4x4& view_projection, const Float3& world)
    {
        const float point[4] = {world.x, world.y, world.z, 1.0f};
        float clip[4] = {};
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                clip[column] += point[row] * view_projection.m[row][column];
            }
        }
        const float ndc_x = clip[0] / clip[3];
        const float ndc_y = clip[1] / clip[3];
        return {(ndc_x * 0.5f + 0.5f) * TARGET_SIZE, (0.5f - ndc_y * 0.5f) * TARGET_SIZE};
    }

    RenderPipeline::RenderScene MakeBackdropScene(const RenderPipeline::Camera& camera,
                                                  const RenderPipeline::Camera& previous)
    {
        RenderPipeline::RenderScene scene;
        scene.camera =
            RenderPipeline::RenderCamera{.camera = camera,
                                         .previous_camera = previous,
                                         .aperture = TEST_APERTURE,
                                         .shutter_speed = TEST_SHUTTER_SPEED,
                                         .iso = TEST_ISO,
                                         .anti_aliasing = RenderPipeline::AntiAliasingMode::TemporalAntiAliasing};
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        RenderPipeline::RenderMeshItem item;
        item.world = MakeScaling({BACKDROP_SCALE, BACKDROP_SCALE, BACKDROP_SCALE});
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::CUBE_MESH;
        scene.meshes.push_back(item);
        return scene;
    }

    // test_taa に近い配置。黒い背景の前に、細い縦の棒と斜めの棒（高いコントラストの縁）を置く。
    RenderPipeline::RenderScene MakeThinBarScene(RenderPipeline::AntiAliasingMode mode)
    {
        const RenderPipeline::Camera camera =
            RenderPipeline::Camera::LookAt({0, 0, -CAMERA_DISTANCE}, {0, 0, 0}, {0, 1, 0});
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera,
                                                    .previous_camera = camera,
                                                    .aperture = TEST_APERTURE,
                                                    .shutter_speed = TEST_SHUTTER_SPEED,
                                                    .iso = TEST_ISO,
                                                    .anti_aliasing = mode};
        scene.camera->solid_background = true;
        scene.camera->background_color = {0.0f, 0.0f, 0.0f};
        scene.uniform_environment = Float3{1.0f, 1.0f, 1.0f};
        constexpr std::array<float, 5> BAR_X = {-1.2f, -0.6f, 0.0f, 0.6f, 1.2f};
        constexpr float BAR_WIDTH = 0.03f;
        constexpr float BAR_HEIGHT = 3.0f;
        for (const float x : BAR_X)
        {
            RenderPipeline::RenderMeshItem item;
            item.world = Multiply(MakeScaling({BAR_WIDTH, BAR_HEIGHT, BAR_WIDTH}), MakeTranslation({x, 0.0f, 0.0f}));
            item.previous_world = item.world;
            item.model = DeferredFixture::BUILTIN_MODEL;
            item.mesh = DeferredFixture::CUBE_MESH;
            scene.meshes.push_back(item);
        }
        // 斜めの棒（z 軸まわりに 30 度）。画素の格子に沿わない縁を作る。
        constexpr float TILT_RADIANS = 0.5235988f;
        RenderPipeline::RenderMeshItem tilted;
        tilted.world =
            Multiply(MakeScaling({BAR_WIDTH, BAR_HEIGHT, BAR_WIDTH}),
                     MakeRotation({0.0f, 0.0f, std::sin(TILT_RADIANS * 0.5f), std::cos(TILT_RADIANS * 0.5f)}));
        tilted.previous_world = tilted.world;
        tilted.model = DeferredFixture::BUILTIN_MODEL;
        tilted.mesh = DeferredFixture::CUBE_MESH;
        scene.meshes.push_back(tilted);
        return scene;
    }

    float Luminance(const Tests::FloatImage& image, uint32_t x, uint32_t y)
    {
        return 0.2126f * image.At(x, y, 0) + 0.7152f * image.At(x, y, 1) + 0.0722f * image.At(x, y, 2);
    }

    bool IsOutline(const Tests::FloatImage& image, uint32_t x, uint32_t y)
    {
        // アウトラインは赤（outline_color = (1, 0, 0)、outline_lighting_mix = 0）。
        constexpr float RED_MARGIN = 0.2f;
        return image.At(x, y, 0) > image.At(x, y, 1) + RED_MARGIN && image.At(x, y, 0) > image.At(x, y, 2) + RED_MARGIN;
    }
}

TEST_CASE("history reprojection lands within half a pixel after a known camera offset")
{
    DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
    const RenderPipeline::Camera first = RenderPipeline::Camera::LookAt({0, 0, -CAMERA_DISTANCE}, {0, 0, 0}, {0, 1, 0});
    (void)fixture.Render(MakeBackdropScene(first, first));

    RenderPipeline::Camera moved = first;
    moved.position = {first.position.x + KNOWN_CAMERA_OFFSET.x, first.position.y + KNOWN_CAMERA_OFFSET.y,
                      first.position.z + KNOWN_CAMERA_OFFSET.z};
    const Tests::DeferredFrame frame = fixture.Render(MakeBackdropScene(moved, first));
    CHECK(fixture.GetDebugMessageCount() == 0);

    // 目印は、前を向く面（z = -2）の上の既知のワールド位置。
    const float face_z = -BACKDROP_SCALE * 0.5f;
    const std::array<Float3, 5> markers = {Float3{0.0f, 0.0f, face_z}, Float3{-0.8f, 0.6f, face_z},
                                           Float3{0.7f, -0.5f, face_z}, Float3{-0.5f, -0.9f, face_z},
                                           Float3{0.9f, 0.8f, face_z}};
    const Matrix4x4 current_view_projection = moved.GetViewProjectionMatrix(ASPECT);
    const Matrix4x4 previous_view_projection = first.GetViewProjectionMatrix(ASPECT);

    std::vector<Float4> inputs;
    std::vector<Float2> pixel_offsets;
    for (const Float3& marker : markers)
    {
        // 目印が今のフレーム（ジッタ無し）で写る画素の中心で、TAA と同じ式で履歴の位置を求める。
        const Float2 current = ProjectToPixel(current_view_projection, marker);
        const uint32_t x = static_cast<uint32_t>(current.x);
        const uint32_t y = static_cast<uint32_t>(current.y);
        REQUIRE(x < TARGET_SIZE);
        REQUIRE(y < TARGET_SIZE);
        const Float2 center = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
        inputs.push_back({center.x / TARGET_SIZE, center.y / TARGET_SIZE, frame.motion_vectors.At(x, y, 0),
                          frame.motion_vectors.At(x, y, 1)});
        pixel_offsets.push_back({center.x - current.x, center.y - current.y});
    }

    Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<Float2> history_uvs =
        Tests::RunComputeAndReadBack<Float2>(gpu, "TaaReprojectionReadback.hlsl", inputs);
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
    REQUIRE(history_uvs.size() == markers.size());

    const double tolerance = Tests::GetTolerance("taa_reprojection_pixels");
    for (size_t index = 0; index < markers.size(); ++index)
    {
        // 正面向きの面とカメラの横の平行移動なので、面の上の画面の動きは一様。画素の中心と目印のずれを足して比べる。
        const Float2 previous = ProjectToPixel(previous_view_projection, markers[index]);
        const float expected_x = previous.x + pixel_offsets[index].x;
        const float expected_y = previous.y + pixel_offsets[index].y;
        const float dx = history_uvs[index].x * TARGET_SIZE - expected_x;
        const float dy = history_uvs[index].y * TARGET_SIZE - expected_y;
        const float error = std::sqrt(dx * dx + dy * dy);
        LogInfo(std::format("taa reprojection marker {}: {:.4f} px", index, error));
        CHECK(error <= tolerance);
    }
}

TEST_CASE("static camera: mean per-pixel standard deviation over 60 frames")
{
    DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
    const RenderPipeline::RenderScene scene = MakeThinBarScene(RenderPipeline::AntiAliasingMode::TemporalAntiAliasing);
    const size_t pixel_count = static_cast<size_t>(TARGET_SIZE) * TARGET_SIZE;
    std::vector<double> sum(pixel_count, 0.0);
    std::vector<double> sum_squared(pixel_count, 0.0);
    float min_luminance = 1.0f;
    float max_luminance = 0.0f;
    for (uint32_t frame_index = 0; frame_index < STABILITY_FRAMES; ++frame_index)
    {
        const Tests::DeferredFrame frame = fixture.Render(scene);
        for (uint32_t y = 0; y < TARGET_SIZE; ++y)
        {
            for (uint32_t x = 0; x < TARGET_SIZE; ++x)
            {
                const float value = Luminance(frame.output, x, y);
                const size_t index = static_cast<size_t>(y) * TARGET_SIZE + x;
                sum[index] += value;
                sum_squared[index] += static_cast<double>(value) * value;
                min_luminance = std::min(min_luminance, value);
                max_luminance = std::max(max_luminance, value);
            }
        }
    }
    CHECK(fixture.GetDebugMessageCount() == 0);

    double deviation_sum = 0.0;
    for (size_t index = 0; index < pixel_count; ++index)
    {
        const double mean = sum[index] / STABILITY_FRAMES;
        const double variance = std::max(0.0, sum_squared[index] / STABILITY_FRAMES - mean * mean);
        deviation_sum += std::sqrt(variance);
    }
    const double mean_deviation = deviation_sum / static_cast<double>(pixel_count);
    LogInfo(std::format("taa temporal stability: mean per-pixel standard deviation {:.4f}/255 over {} frames "
                        "(luminance range {:.3f}..{:.3f})",
                        mean_deviation * 255.0, STABILITY_FRAMES, min_luminance, max_luminance));
    CHECK(mean_deviation <= Tests::GetTolerance("taa_temporal_stability") / 255.0);
}

TEST_CASE("outline contrast with and without TAA is recorded")
{
    const auto render = [](RenderPipeline::AntiAliasingMode mode, uint32_t frames) {
        DeferredFixture fixture(TARGET_SIZE, TARGET_SIZE);
        RenderPipeline::MToonMaterialGpu toon;
        toon.outline_width_mode = Asset::OutlineWidthMode::WorldCoordinates;
        toon.outline_width_factor = 0.05f;
        toon.outline_color = {1.0f, 0.0f, 0.0f};
        toon.outline_lighting_mix = 0.0f;
        const uint32_t toon_index = fixture.AddToonMaterial(toon);

        const RenderPipeline::Camera camera = RenderPipeline::Camera::LookAt({0, 0, -8}, {0, 0, 0}, {0, 1, 0});
        RenderPipeline::RenderScene scene;
        scene.camera = RenderPipeline::RenderCamera{.camera = camera,
                                                    .previous_camera = camera,
                                                    .aperture = TEST_APERTURE,
                                                    .shutter_speed = TEST_SHUTTER_SPEED,
                                                    .iso = TEST_ISO,
                                                    .anti_aliasing = mode};
        scene.uniform_environment = Float3{0.5f, 0.5f, 0.5f};
        scene.lights.push_back(
            {.type = RenderPipeline::RenderLightType::Directional, .to_light = {0.3f, 0.5f, -0.8f}, .intensity = 1.0f});
        scene.materials.push_back({.model = DeferredFixture::BUILTIN_MODEL, .material = toon_index, .mtoon = true});
        RenderPipeline::RenderMeshItem item;
        item.world = MakeScaling({2.0f, 2.0f, 2.0f});
        item.previous_world = item.world;
        item.model = DeferredFixture::BUILTIN_MODEL;
        item.mesh = DeferredFixture::SPHERE_MESH;
        item.material_first = 0;
        item.material_count = 1;
        scene.meshes.push_back(item);

        Tests::DeferredFrame frame;
        for (uint32_t index = 0; index < frames; ++index)
        {
            frame = fixture.Render(scene);
        }
        CHECK(fixture.GetDebugMessageCount() == 0);
        return frame;
    };

    const Tests::DeferredFrame none = render(RenderPipeline::AntiAliasingMode::None, 1);
    const Tests::DeferredFrame taa = render(RenderPipeline::AntiAliasingMode::TemporalAntiAliasing, OUTLINE_TAA_FRAMES);

    // None の画像で、中央付近の行ごとに、左からアウトラインの終わりと本体の始まりの境を探す。同じ画素の組で両方を測る。
    constexpr uint32_t ROW_HALF_RANGE = 32;
    double none_sum = 0.0;
    double taa_sum = 0.0;
    uint32_t pairs = 0;
    for (uint32_t y = TARGET_SIZE / 2 - ROW_HALF_RANGE; y < TARGET_SIZE / 2 + ROW_HALF_RANGE; ++y)
    {
        for (uint32_t x = 0; x + 1 < TARGET_SIZE / 2; ++x)
        {
            if (IsOutline(none.output, x, y) && !IsOutline(none.output, x + 1, y))
            {
                none_sum += std::abs(Luminance(none.output, x, y) - Luminance(none.output, x + 1, y));
                taa_sum += std::abs(Luminance(taa.output, x, y) - Luminance(taa.output, x + 1, y));
                ++pairs;
                break;
            }
        }
    }
    // 合否には使わない（記録だけ）。
    LogInfo(std::format("outline contrast (outline vs skin luminance): none {:.4f}, taa {:.4f} over {} rows",
                        pairs > 0 ? none_sum / pairs : 0.0, pairs > 0 ? taa_sum / pairs : 0.0, pairs));
}
