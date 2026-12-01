#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <vector>
#include <doctest/doctest.h>
#include "Common/Tolerances.h"
#include "Core/ImageCompare.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/PathTracerTestScene.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/Volume/VolumeInput.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"

// FR-GI-04: SCGI の精度。コーネルボックスの SCGI の間接拡散を、パストレーサの間接拡散だけの画像
// （Tests/Images/Reference/test_cornell_box_path_traced.pfm。640 × 360、4096 spp）と比べ、静止カメラでの時間方向の
// ゆらぎを測る。

namespace PathTracerTestSupport
{
    namespace
    {
        // パストレーサの正解と同じ解像度（RenderCornellBox の 640 × 360）。
        constexpr uint32_t WIDTH = 640;
        constexpr uint32_t HEIGHT = 360;
        // 受け入れ条件の「256 フレームのあと」。
        constexpr uint32_t WARM_UP_FRAMES = 256;
        constexpr uint32_t CAPTURED_FRAMES = 60;

        // SCGI を有効にした Global Volume（ほかの項目は既定値）。
        struct ScgiVolume
        {
            VolumeProfile profile;
            VolumeStack stack;
            VolumeManager manager;

            ScgiVolume()
            {
                auto& gi = this->profile.Add<SurfaceCacheGlobalIllumination>();
                gi.state.value = SurfaceCacheState::Enabled;
                gi.state.override_state = true;
                VolumeInput input;
                input.mode = VolumeMode::Global;
                input.profile = &this->profile;
                this->manager.Update(this->stack, std::span<const VolumeInput>(&input, 1), Vector3{0.0f, 0.0f, 0.0f},
                                     LayerMask{});
            }
        };

        RenderScene MakeScene()
        {
            RenderScene scene = MakeCornellBox();
            // RenderCornellBox と同じく環境光を 0 にする（パストレーサの正解は空の寄与を持たない）。
            scene.ambient = {0.0f, 0.0f, 0.0f};
            return scene;
        }

        FloatRgbImage LoadReference()
        {
            const auto path =
                std::filesystem::path(SDENGINE_TESTS_DIR) / "Images" / "Reference" / "test_cornell_box_path_traced.pfm";
            auto image = ReadPfm(path);
            REQUIRE(image.has_value());
            REQUIRE(image->width == WIDTH);
            REQUIRE(image->height == HEIGHT);
            return std::move(*image);
        }

        // Scene Color は露出前（pre-exposure）を掛けた値なので、それを割って放射輝度に戻す。
        float ReadPreExposure(Tests::DeferredFixture& fixture)
        {
            const std::vector<uint32_t> words = fixture.ReadExposureWords();
            REQUIRE(!words.empty());
            const float pre_exposure = std::bit_cast<float>(words[0]);
            return pre_exposure > 0.0f ? pre_exposure : 1.0f;
        }

        // 正解が 0 の画素（空）を除いた RGB を並べ、相対平均誤差 Σ|a − b| / Σ|b| を返す（GeometryMask）。
        double CompareWithReference(const Tests::FloatImage& image, float pre_exposure, const FloatRgbImage& reference)
        {
            std::vector<float> measured;
            std::vector<float> expected;
            for (uint32_t y = 0; y < HEIGHT; ++y)
            {
                for (uint32_t x = 0; x < WIDTH; ++x)
                {
                    const size_t base = (static_cast<size_t>(y) * WIDTH + x) * 3;
                    const float r = reference.rgb[base];
                    const float g = reference.rgb[base + 1];
                    const float b = reference.rgb[base + 2];
                    if (r + g + b <= 0.0f)
                    {
                        continue;
                    }
                    for (uint32_t c = 0; c < 3; ++c)
                    {
                        measured.push_back(image.At(x, y, c) / pre_exposure);
                        expected.push_back(reference.rgb[base + c]);
                    }
                }
            }
            REQUIRE(!expected.empty());
            return ComputeRelativeMeanError(measured, expected);
        }

        // 間接拡散だけのモードで 257 フレーム目の Scene Color を正解と比べる（受け入れ条件 1 と 4）。
        void CheckIndirectDiffuseAgainstReference(const char* label)
        {
            Tests::DeferredFixture fixture(WIDTH, HEIGHT);
            if (!fixture.SupportsRayQuery())
            {
                MESSAGE("DXR Tier 1.1 が無いので SKIP した");
                return;
            }
            ScgiVolume volume;
            fixture.volume_stack = &volume.stack;
            fixture.SetLightingMode(DeferredLightingMode::IndirectDiffuseOnly);
            const RenderScene scene = MakeScene();
            for (uint32_t frame = 0; frame < WARM_UP_FRAMES; ++frame)
            {
                (void)fixture.Render(scene);
            }
            const Tests::DeferredFrame result = fixture.Render(scene);
            const float pre_exposure = ReadPreExposure(fixture);
            const double error = CompareWithReference(result.scene_color, pre_exposure, LoadReference());
            LogInfo(std::format("{}: {:.4f}", label, error));
            CHECK(error <= SDEngine::Tests::GetTolerance("scgi_vs_path_tracer"));
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
    }

    // 受け入れ条件 1。Resolve の出力 × アルベド / π は、間接拡散だけのモードの出力と同じ量（Deferred Lighting が
    // E / π に拡散色を掛ける）なので、その出力で測る（Resolve の出力は DeferredRenderer の中にあり、外から読めない）。
    TEST_CASE("resolved SCGI matches the path traced indirect diffuse within 15%")
    {
        CheckIndirectDiffuseAgainstReference("scgi vs path tracer");
    }

    // 受け入れ条件 2。普段のライティングの Scene Color の、画素ごとの標準偏差 / 平均の平均。
    TEST_CASE("SCGI is temporally stable with a still camera over 60 frames")
    {
        Tests::DeferredFixture fixture(WIDTH, HEIGHT);
        if (!fixture.SupportsRayQuery())
        {
            MESSAGE("DXR Tier 1.1 が無いので SKIP した");
            return;
        }
        ScgiVolume volume;
        fixture.volume_stack = &volume.stack;
        const RenderScene scene = MakeScene();
        for (uint32_t frame = 0; frame < WARM_UP_FRAMES; ++frame)
        {
            (void)fixture.Render(scene);
        }
        const size_t pixel_count = static_cast<size_t>(WIDTH) * HEIGHT;
        std::vector<double> sum(pixel_count, 0.0);
        std::vector<double> sum_squared(pixel_count, 0.0);
        for (uint32_t frame = 0; frame < CAPTURED_FRAMES; ++frame)
        {
            const Tests::DeferredFrame result = fixture.Render(scene);
            const double pre_exposure = ReadPreExposure(fixture);
            for (uint32_t y = 0; y < HEIGHT; ++y)
            {
                for (uint32_t x = 0; x < WIDTH; ++x)
                {
                    const double luminance =
                        (0.2126 * result.scene_color.At(x, y, 0) + 0.7152 * result.scene_color.At(x, y, 1) +
                         0.0722 * result.scene_color.At(x, y, 2)) /
                        pre_exposure;
                    const size_t index = static_cast<size_t>(y) * WIDTH + x;
                    sum[index] += luminance;
                    sum_squared[index] += luminance * luminance;
                }
            }
        }
        // 黒い画素（空と、光も GI も届かない画素）は比の分母が 0 になるので除く。
        double total = 0.0;
        size_t counted = 0;
        for (size_t index = 0; index < pixel_count; ++index)
        {
            const double mean = sum[index] / CAPTURED_FRAMES;
            if (mean <= 1.0e-6)
            {
                continue;
            }
            const double variance = std::max(0.0, sum_squared[index] / CAPTURED_FRAMES - mean * mean);
            total += std::sqrt(variance) / mean;
            ++counted;
        }
        REQUIRE(counted > 0);
        const double stability = total / static_cast<double>(counted);
        LogInfo(std::format("scgi temporal stability: {:.4f}", stability));
        CHECK(stability <= SDEngine::Tests::GetTolerance("scgi_temporal_stability"));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }

    // 受け入れ条件 4。DeferredLightingMode::IndirectDiffuseOnly の Scene Color（FR-DBG-11 の GI Only と同じモード）。
    TEST_CASE("GI-only lighting matches the path traced indirect diffuse within 15%")
    {
        CheckIndirectDiffuseAgainstReference("scgi gi-only vs path tracer");
    }
}
