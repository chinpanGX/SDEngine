#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <string_view>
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

            // custom_size が 0 より大きいときは、Quality を Custom にして、一番粗い段の 1 辺をその値にする。
            explicit ScgiVolume(bool enabled = true, float custom_size = 0.0f)
            {
                auto& gi = this->profile.Add<SurfaceCacheGlobalIllumination>();
                gi.state.value = enabled ? SurfaceCacheState::Enabled : SurfaceCacheState::Disabled;
                gi.state.override_state = true;
                if (custom_size > 0.0f)
                {
                    gi.quality.value = SurfaceCacheQuality::Custom;
                    gi.quality.override_state = true;
                    gi.size.value = custom_size;
                    gi.size.override_state = true;
                }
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
        // anti_aliasing が TAA のときは、GBuffer がジッタ付きで描かれる（Game View の既定のカメラと同じ条件）。
        void CheckIndirectDiffuseAgainstReference(const char* label,
                                                  AntiAliasingMode anti_aliasing = AntiAliasingMode::None)
        {
            Tests::DeferredFixture fixture(WIDTH, HEIGHT);
            if (fixture.SkipWithoutRaytracing())
            {
                return;
            }
            ScgiVolume volume;
            fixture.volume_stack = &volume.stack;
            fixture.SetLightingMode(DeferredLightingMode::IndirectDiffuseOnly);
            RenderScene scene = MakeScene();
            REQUIRE(scene.camera.has_value());
            scene.camera->anti_aliasing = anti_aliasing;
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

    // エディタの Game View の条件（カメラが TAA で、GBuffer の画素の中心がジッタの分だけずれる）。ジッタを
    // 無視して面の位置を戻すと、斜めに見る面のパッチが面から浮くか埋まり、間接拡散が暗くなる。
    TEST_CASE("SCGI on the editor path condition matches the path traced indirect diffuse" *
              doctest::test_suite("RequiresRaytracing"))
    {
        CheckIndirectDiffuseAgainstReference("scgi vs path tracer (taa jitter)",
                                             AntiAliasingMode::TemporalAntiAliasing);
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

    namespace
    {
        constexpr float SKY_INTENSITY = 2.0f;

        // 一様な空の下の Cube。凸の形なので、パッチのレイはすべて空に届き、間接拡散は空の光だけになる。
        RenderScene MakeSkyCubeScene(float sky)
        {
            RenderScene scene;
            scene.ambient = {0.0f, 0.0f, 0.0f};
            scene.uniform_environment = Float3{sky, sky, sky};
            scene.environment_intensity = SKY_INTENSITY;
            scene.camera =
                RenderCamera{.camera = Camera::LookAt({2.0f, 2.0f, -3.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f})};
            RenderMeshItem item;
            item.world = MakeScaling({1.0f, 1.0f, 1.0f});
            item.previous_world = item.world;
            item.model = Tests::DeferredFixture::BUILTIN_MODEL;
            item.mesh = Tests::DeferredFixture::CUBE_MESH;
            scene.meshes.push_back(item);
            return scene;
        }

        // frames 回描き、最後のフレームの Cube の上の放射輝度の平均を返す。画面の中央は Cube の角で、
        // そのまわりの窓は Cube の内側に収まる（背景の空を平均に入れないため）。
        double RenderSkyCubeMean(Tests::DeferredFixture& fixture, const RenderScene& scene, uint32_t frames)
        {
            constexpr uint32_t WINDOW = 32;
            Tests::DeferredFrame result;
            for (uint32_t frame = 0; frame < frames; ++frame)
            {
                result = fixture.Render(scene);
            }
            const float pre_exposure = ReadPreExposure(fixture);
            double sum = 0.0;
            for (uint32_t y = (HEIGHT - WINDOW) / 2; y < (HEIGHT + WINDOW) / 2; ++y)
            {
                for (uint32_t x = (WIDTH - WINDOW) / 2; x < (WIDTH + WINDOW) / 2; ++x)
                {
                    for (uint32_t c = 0; c < 3; ++c)
                    {
                        sum += result.scene_color.At(x, y, c) / pre_exposure;
                    }
                }
            }
            return sum / (double{WINDOW} * WINDOW * 3);
        }

        // SCGI が無効のとき（SH9 の拡散に Environment Intensity を掛けた値）と、有効のときを比べる。
        void CheckSkyCubeAgainstSh9Diffuse(const char* label, float custom_size, uint32_t frames)
        {
            double means[2] = {};
            for (const bool enabled : {false, true})
            {
                Tests::DeferredFixture fixture(WIDTH, HEIGHT);
                if (fixture.SkipWithoutRaytracing())
                {
                    return;
                }
                ScgiVolume volume(enabled, custom_size);
                fixture.volume_stack = &volume.stack;
                fixture.SetLightingMode(DeferredLightingMode::IndirectDiffuseOnly);
                means[enabled ? 1 : 0] = RenderSkyCubeMean(fixture, MakeSkyCubeScene(1.0f), frames);
                CHECK(fixture.GetDebugMessageCount() == 0);
            }
            LogInfo(std::format("{}: disabled {:.4f}, enabled {:.4f}", label, means[0], means[1]));
            REQUIRE(means[0] > 0.0);
            CHECK(std::abs(means[1] - means[0]) / means[0] <= SDEngine::Tests::GetTolerance("scgi_vs_path_tracer"));
        }
    }

    TEST_CASE("SCGI receives the uniform sky with the environment intensity" *
              doctest::test_suite("RequiresRaytracing"))
    {
        CheckSkyCubeAgainstSh9Diffuse("scgi sky", 0.0f, WARM_UP_FRAMES + 1);
    }

    TEST_CASE("SCGI follows a change of the sky" * doctest::test_suite("RequiresRaytracing"))
    {
        Tests::DeferredFixture fixture(WIDTH, HEIGHT);
        if (fixture.SkipWithoutRaytracing())
        {
            return;
        }
        ScgiVolume volume;
        fixture.volume_stack = &volume.stack;
        fixture.SetLightingMode(DeferredLightingMode::IndirectDiffuseOnly);
        const double before = RenderSkyCubeMean(fixture, MakeSkyCubeScene(1.0f), WARM_UP_FRAMES + 1);
        const double after = RenderSkyCubeMean(fixture, MakeSkyCubeScene(0.25f), WARM_UP_FRAMES + 1);
        LogInfo(std::format("scgi sky change: before {:.4f}, after {:.4f}", before, after));
        REQUIRE(before > 0.0);
        const double expected = before * 0.25;
        CHECK(std::abs(after - expected) / expected <= SDEngine::Tests::GetTolerance("scgi_vs_path_tracer"));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }

    // 一番粗い段が 1 m（カメラから 0.5 m まで）なので、Cube のどの画素もパッチを持たず、Resolve は空の
    // 放射照度だけを使う。
    TEST_CASE("SCGI resolve falls back to the sky where no patch covers" * doctest::test_suite("RequiresRaytracing"))
    {
        CheckSkyCubeAgainstSh9Diffuse("scgi sky without patches", 1.0f, 8);
    }

    TEST_CASE("SCGI passes read the environment SH9 of the same frame" * doctest::test_suite("RequiresRaytracing"))
    {
        Tests::DeferredFixture fixture(WIDTH, HEIGHT);
        if (fixture.SkipWithoutRaytracing())
        {
            return;
        }
        ScgiVolume volume;
        fixture.volume_stack = &volume.stack;
        (void)fixture.Render(MakeSkyCubeScene(1.0f));
        const auto snapshot = fixture.CaptureGraphSnapshot();
        const auto reads_sh9 = [&snapshot](std::string_view pass) {
            return std::ranges::any_of(snapshot.accesses, [pass](const auto& access) {
                return access.pass == pass && access.resource == "Environment SH9" &&
                       access.kind == SDEngine::RenderGraph::AccessKind::Read;
            });
        };
        CHECK(reads_sh9("SurfaceCacheTrace"));
        CHECK(reads_sh9("SurfaceCacheResolve"));
        const auto position = [&snapshot](std::string_view pass) {
            const auto found =
                std::ranges::find_if(snapshot.passes, [pass](const auto& info) { return info.name == pass; });
            REQUIRE(found != snapshot.passes.end());
            return found - snapshot.passes.begin();
        };
        CHECK(position("Environment") < position("SurfaceCacheTrace"));
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}
