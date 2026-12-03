#include <bit>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <vector>
#include <doctest/doctest.h>
#include "Common/SurfaceCacheMeasurements.h"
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

        // Scene Color（RGBA）を露出前で割り、放射輝度の RGB にする（SurfaceCacheMeasurements が受け取る形）。
        FloatRgbImage ToRadiance(const Tests::FloatImage& image, float pre_exposure)
        {
            FloatRgbImage radiance{WIDTH, HEIGHT, std::vector<float>(static_cast<size_t>(WIDTH) * HEIGHT * 3)};
            for (uint32_t y = 0; y < HEIGHT; ++y)
            {
                for (uint32_t x = 0; x < WIDTH; ++x)
                {
                    for (uint32_t c = 0; c < 3; ++c)
                    {
                        radiance.rgb[(static_cast<size_t>(y) * WIDTH + x) * 3 + c] = image.At(x, y, c) / pre_exposure;
                    }
                }
            }
            return radiance;
        }

        // 間接拡散だけのモードで 257 フレーム目の Scene Color を正解と比べる（受け入れ条件 1 と 4）。
        void CheckIndirectDiffuseAgainstReference(const char* label)
        {
            Tests::DeferredFixture fixture(WIDTH, HEIGHT);
            if (fixture.SkipWithoutRaytracing())
            {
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
            const double error =
                MeasureIndirectDiffuseError(ToRadiance(result.scene_color, pre_exposure), LoadReference());
            REQUIRE(error >= 0.0);
            LogInfo(std::format("{}: {:.4f}", label, error));
            CHECK(error <= SDEngine::Tests::GetTolerance("scgi_vs_path_tracer"));
            CHECK(fixture.GetDebugMessageCount() == 0);
        }
    }

    // 受け入れ条件 1。Resolve の出力 × アルベド / π は、間接拡散だけのモードの出力と同じ量（Deferred Lighting が
    // E / π に拡散色を掛ける）なので、その出力で測る（Resolve の出力は DeferredRenderer の中にあり、外から読めない）。
    TEST_CASE("resolved SCGI matches the path traced indirect diffuse within 15%" *
              doctest::test_suite("RequiresRaytracing"))
    {
        CheckIndirectDiffuseAgainstReference("scgi vs path tracer");
    }

    // 受け入れ条件 2。普段のライティングの Scene Color の、画素ごとの標準偏差 / 平均の平均。
    TEST_CASE("SCGI is temporally stable with a still camera over 60 frames" *
              doctest::test_suite("RequiresRaytracing"))
    {
        Tests::DeferredFixture fixture(WIDTH, HEIGHT);
        if (fixture.SkipWithoutRaytracing())
        {
            return;
        }
        ScgiVolume volume;
        fixture.volume_stack = &volume.stack;
        const RenderScene scene = MakeScene();
        for (uint32_t frame = 0; frame < WARM_UP_FRAMES; ++frame)
        {
            (void)fixture.Render(scene);
        }
        TemporalStability measurement(WIDTH, HEIGHT);
        for (uint32_t frame = 0; frame < CAPTURED_FRAMES; ++frame)
        {
            const Tests::DeferredFrame result = fixture.Render(scene);
            REQUIRE(measurement.Add(ToRadiance(result.scene_color, ReadPreExposure(fixture))));
        }
        const double stability = measurement.Measure();
        REQUIRE(stability >= 0.0);
        LogInfo(std::format("scgi temporal stability: {:.4f}", stability));
        CHECK(stability <= SDEngine::Tests::GetTolerance("scgi_temporal_stability"));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }

    // 受け入れ条件 4。DeferredLightingMode::IndirectDiffuseOnly の Scene Color（FR-DBG-11 の GI Only と同じモード）。
    TEST_CASE("GI-only lighting matches the path traced indirect diffuse within 15%" *
              doctest::test_suite("RequiresRaytracing"))
    {
        CheckIndirectDiffuseAgainstReference("scgi gi-only vs path tracer");
    }
}
