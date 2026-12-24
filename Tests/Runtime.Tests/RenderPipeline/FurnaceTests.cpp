#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/Tolerances.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

#include "DeferredTestFixture.h"

// ホワイトファーネステスト（test_furnace と同じ配置）。
// 一様な環境（RenderScene::uniform_environment）は白、L = 1
// の一様な放射輝度で、ライトは置かない。球の画素と背景の画素の平均輝度の差を、球ごとに測って記録する。

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::DeferredFixture;

    constexpr uint32_t WIDTH = 512;
    constexpr uint32_t HEIGHT = 256;
    constexpr float SPHERE_SCALE = 1.6f;
    // Tests/Scenes/test_furnace.scene と同じ並び: 上の段が Metallic 0、下の段が Metallic 1。左から Smoothness
    // 0、0.5、1。
    constexpr std::array<float, 3> COLUMN_X = {-2.4f, 0.0f, 2.4f};
    constexpr std::array<float, 2> ROW_Y = {1.0f, -1.0f};
    constexpr float CAMERA_DISTANCE = 8.0f;
    constexpr size_t SPHERE_COUNT = 6;

    struct SphereCircle
    {
        float center_x = 0.0f;
        float center_y = 0.0f;
        float radius = 0.0f;
    };

    // Samples/Demo/Assets/VisualTests/Data/Material/Furnace/*.mat.meta の GUID（e1〜e6）。
    Guid FurnaceMaterialGuid(size_t index)
    {
        const std::string text = std::format("6a0000000000000000000000000000e{}", index + 1);
        const auto guid = Guid::Parse(text);
        REQUIRE(guid.has_value());
        return *guid;
    }

    // Scene Color にはプリエクスポージャが最初のフレームから掛かる。Fixed の露出で係数を 1 にして、
    // Scene Color を放射輝度のまま読む（既定の Physical Camera では約 3e-5 倍になり、half の精度が足りない）。
    struct UnitExposureVolume
    {
        RenderPipeline::VolumeProfile profile;
        RenderPipeline::VolumeStack stack;

        UnitExposureVolume()
        {
            auto& exposure = this->profile.Add<RenderPipeline::Exposure>();
            exposure.mode.value = RenderPipeline::ExposureMode::Fixed;
            exposure.mode.override_state = true;
            exposure.adaptation_mode.value = RenderPipeline::ExposureAdaptationMode::Fixed;
            exposure.adaptation_mode.override_state = true;
            // 露出係数 = 1 / (1.2 * 2^EV) が 1 になる EV。
            exposure.fixed_exposure.value = -std::log2(1.2f);
            exposure.fixed_exposure.override_state = true;
            RenderPipeline::VolumeInput input;
            input.mode = RenderPipeline::VolumeMode::Global;
            input.profile = &this->profile;
            RenderPipeline::VolumeManager manager;
            manager.Update(this->stack, std::span<const RenderPipeline::VolumeInput>(&input, 1),
                           Vector3{0.0f, 0.0f, 0.0f}, LayerMask{});
        }
    };

    RenderPipeline::RenderScene MakeFurnaceScene()
    {
        RenderPipeline::RenderScene scene;
        scene.uniform_environment = Float3{1, 1, 1}; // 白、L = 1 の一様な環境（空が物理的な大気になったため）
        scene.camera = RenderPipeline::RenderCamera{
            .camera = RenderPipeline::Camera::LookAt({0, 0, -CAMERA_DISTANCE}, {0, 0, 0}, {0, 1, 0})};
        for (size_t index = 0; index < SPHERE_COUNT; ++index)
        {
            RenderPipeline::RenderMeshItem item;
            item.world = Multiply(MakeScaling({SPHERE_SCALE, SPHERE_SCALE, SPHERE_SCALE}),
                                  MakeTranslation({COLUMN_X[index % 3], ROW_Y[index / 3], 0.0f}));
            item.previous_world = item.world;
            item.model = DeferredFixture::BUILTIN_MODEL;
            item.mesh = DeferredFixture::SPHERE_MESH;
            item.material_first = static_cast<uint32_t>(scene.materials.size());
            item.material_count = 1;
            scene.materials.push_back({.asset = {.guid = FurnaceMaterialGuid(index), .file_id = 2100000}});
            scene.meshes.push_back(item);
        }
        return scene;
    }

    // 球の投影の円（画素）。球の中心が光軸の近くなので、円で近似する。
    std::array<SphereCircle, SPHERE_COUNT> MakeCircles(const RenderPipeline::Camera& camera)
    {
        const float tan_half = std::tan(camera.fov_y * 0.5f);
        const float aspect = static_cast<float>(WIDTH) / static_cast<float>(HEIGHT);
        const float radius = 0.5f * SPHERE_SCALE;
        const float angular = radius / std::sqrt(CAMERA_DISTANCE * CAMERA_DISTANCE - radius * radius);
        std::array<SphereCircle, SPHERE_COUNT> circles;
        for (size_t index = 0; index < SPHERE_COUNT; ++index)
        {
            const float ndc_x = COLUMN_X[index % 3] / (CAMERA_DISTANCE * tan_half * aspect);
            const float ndc_y = ROW_Y[index / 3] / (CAMERA_DISTANCE * tan_half);
            circles[index] = {.center_x = (ndc_x * 0.5f + 0.5f) * static_cast<float>(WIDTH),
                              .center_y = (0.5f - ndc_y * 0.5f) * static_cast<float>(HEIGHT),
                              .radius = angular / tan_half * static_cast<float>(HEIGHT) * 0.5f};
        }
        return circles;
    }

    float Luminance(const Tests::FloatImage& image, uint32_t x, uint32_t y)
    {
        return 0.2126f * image.At(x, y, 0) + 0.7152f * image.At(x, y, 1) + 0.0722f * image.At(x, y, 2);
    }

    struct MaskedMean
    {
        double mean = 0.0;
        uint32_t count = 0;
    };

    template <typename Predicate> MaskedMean MeanLuminance(const Tests::FloatImage& image, Predicate&& inside)
    {
        double sum = 0.0;
        uint32_t count = 0;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                if (inside(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f))
                {
                    sum += Luminance(image, x, y);
                    ++count;
                }
            }
        }
        return {.mean = count == 0 ? 0.0 : sum / count, .count = count};
    }

    // 球の画素: 円から縁（2 画素）と、円の近似の余裕（半径の 5%）を除いた範囲。
    MaskedMean SphereMean(const Tests::FloatImage& image, const SphereCircle& circle)
    {
        const float radius = circle.radius * 0.95f - 2.0f;
        return MeanLuminance(
            image, [&](float x, float y) { return std::hypot(x - circle.center_x, y - circle.center_y) <= radius; });
    }

    // 背景の画素: どの球の円からも、半径の 10% と 2 画素より離れた範囲。
    MaskedMean BackgroundMean(const Tests::FloatImage& image, const std::array<SphereCircle, SPHERE_COUNT>& circles)
    {
        return MeanLuminance(image, [&](float x, float y) {
            return std::ranges::all_of(circles, [&](const SphereCircle& circle) {
                return std::hypot(x - circle.center_x, y - circle.center_y) > circle.radius * 1.1f + 2.0f;
            });
        });
    }
}

TEST_CASE("white furnace: every sphere is within 2% of the background luminance")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const UnitExposureVolume unit_exposure;
    fixture.volume_stack = &unit_exposure.stack;
    const RenderPipeline::RenderScene scene = MakeFurnaceScene();
    const auto circles = MakeCircles(scene.camera->camera);
    const Tests::DeferredFrame frame = fixture.Render(scene);

    const MaskedMean background = BackgroundMean(frame.scene_color, circles);
    REQUIRE(background.count > 1000);
    REQUIRE(background.mean > 0.0);
    const double tolerance = Tests::GetTolerance("white_furnace");
    for (size_t index = 0; index < SPHERE_COUNT; ++index)
    {
        const MaskedMean sphere = SphereMean(frame.scene_color, circles[index]);
        REQUIRE(sphere.count > 100);
        const double difference = std::abs(sphere.mean - background.mean) / background.mean;
        // 球ごとの輝度差を、ログに残す（Build/test-log.txt）。
        LogInfo(std::format("furnace sphere {} (Metallic {}, Smoothness {}): sphere {:.5f}, background {:.5f}, "
                            "difference {:.5f}",
                            index, index / 3, std::array{"0", "0.5", "1"}[index % 3], sphere.mean, background.mean,
                            difference));
        CHECK(difference <= tolerance);
    }
    CHECK(fixture.GetDebugMessageCount() == 0);
}

// 球が本当に描かれていることの確認。ファーネスでは球と背景が同じ値なので、描けていなくても通ってしまう。ライトを 1
// つ置くと、 球の画素だけが変わる。
TEST_CASE("deferred lighting: lighting the furnace spheres changes the sphere pixels but not the background")
{
    DeferredFixture fixture(WIDTH, HEIGHT);
    const UnitExposureVolume unit_exposure;
    fixture.volume_stack = &unit_exposure.stack;
    RenderPipeline::RenderScene scene = MakeFurnaceScene();
    scene.lights.push_back({.type = RenderPipeline::RenderLightType::Directional,
                            .to_light = {0.0f, 0.0f, -1.0f},
                            .color = {1, 1, 1},
                            .intensity = 1.0f});
    const auto circles = MakeCircles(scene.camera->camera);
    const Tests::DeferredFrame frame = fixture.Render(scene);

    const MaskedMean background = BackgroundMean(frame.scene_color, circles);
    CHECK(background.mean == doctest::Approx(1.0).epsilon(1e-3));
    // Metallic 0、Smoothness 0.5 の球（index 1）の中心は、拡散の光が足されて、背景より明るい。
    const MaskedMean sphere = SphereMean(frame.scene_color, circles[1]);
    CHECK(sphere.mean > background.mean * 1.1);
    CHECK(fixture.GetDebugMessageCount() == 0);
}
