#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/RaytracingSupport.h"
#include "Common/SurfaceCacheMeasurements.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/ImageCompare.h"
#include "Core/Log.h"

// FR-DEMO-02: デモの GI の精度。demo_outdoor.scene を時刻を固定して SCGI の間接拡散だけで描き、パストレーサの
// 間接拡散だけの正解（Tests/Images/Reference/demo_outdoor_pt_XXX.pfm。960 × 540、4096 spp）と比べ、静止カメラ
// 60 フレームの時間方向のゆらぎを測る。許容値を超えても FAIL として記録する（D-TST-25）。

namespace
{
    constexpr uint32_t WIDTH = 960;
    constexpr uint32_t HEIGHT = 540;
    // 受け入れ条件の「256 フレームのあと」の 60 フレーム。
    constexpr uint32_t WARM_UP_FRAMES = 256;
    constexpr uint32_t CAPTURED_FRAMES = 60;
    // 316 フレームを Debug Layer と GPU-based validation 付きで描くので、30 秒では足りない。
    constexpr uint32_t TIMEOUT_MILLISECONDS = 900'000;

    struct DemoTime
    {
        float time_of_day = 0.0f;
        // 正解の名前に付ける 3 桁（0.25 なら 025）。
        const char* suffix = "";
    };

    constexpr DemoTime TIMES[] = {{0.0f, "000"}, {0.25f, "025"}, {0.5f, "050"}, {0.75f, "075"}};

    SDEngine::FloatRgbImage ReadImage(const std::filesystem::path& path)
    {
        auto image = SDEngine::ReadPfm(path);
        REQUIRE_MESSAGE(image.has_value(), "読めない: " << path.string());
        REQUIRE(image->width == WIDTH);
        REQUIRE(image->height == HEIGHT);
        return std::move(*image);
    }

    // 1 つの時刻で Runtime.exe を起こし、正解との誤差と時間方向のゆらぎを測って、許容値と比べる。
    void CheckTimeOfDay(const DemoTime& time)
    {
        using namespace SDEngine;
        const std::filesystem::path runtime_exe = Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::filesystem::path reference_path = std::filesystem::path(SDENGINE_TESTS_DIR) / "Images" /
                                                     "Reference" / std::format("demo_outdoor_pt_{}.pfm", time.suffix);
        REQUIRE_MESSAGE(std::filesystem::exists(reference_path), "正解がまだ無い: " << reference_path.string());

        const std::filesystem::path directory = Tests::MakeTemporaryDirectory();
        const std::filesystem::path capture = directory / std::format("demo_gi_{}.png", time.suffix);
        const std::vector<std::string> arguments = {
            "--scene",
            (Tests::FindRepositoryRoot() / "Assets" / "Scenes" / "demo_outdoor.scene").string(),
            "--time-of-day",
            std::format("{}", time.time_of_day),
            "--resolution",
            std::format("{}x{}", WIDTH, HEIGHT),
            "--frames",
            std::format("{}", WARM_UP_FRAMES + CAPTURED_FRAMES),
            "--indirect-diffuse-frames",
            std::format("{}", CAPTURED_FRAMES),
            "--capture",
            capture.string(),
            "--debug-layer",
            "--gpu-validation",
        };
        const Tests::ChildProcessResult result = Tests::RunChildProcess(runtime_exe, arguments, TIMEOUT_MILLISECONDS);
        INFO(result.output);
        REQUIRE(result.exit_code == 0);

        // 最後のフレーム（<capture>.pfm）を正解と比べる。
        const FloatRgbImage reference = ReadImage(reference_path);
        const double error = PathTracerTestSupport::MeasureIndirectDiffuseError(
            ReadImage(std::filesystem::path(capture).replace_extension(".pfm")), reference);
        REQUIRE(error >= 0.0);

        // 最後の 60 フレーム（<stem>_f00.pfm 〜 _f59.pfm）でゆらぎを測る。
        PathTracerTestSupport::TemporalStability measurement(WIDTH, HEIGHT);
        for (uint32_t frame = 0; frame < CAPTURED_FRAMES; ++frame)
        {
            const std::filesystem::path frame_path =
                directory / std::format("{}_f{:02}.pfm", capture.stem().string(), frame);
            REQUIRE(measurement.Add(ReadImage(frame_path)));
        }
        const double stability = measurement.Measure();
        REQUIRE(stability >= 0.0);

        MESSAGE("demo-gi time=" << time.time_of_day << " relative_mean_error=" << error
                                << " temporal_stability=" << stability);
        LogInfo(std::format("demo-gi time={} relative_mean_error={:.4f} temporal_stability={:.4f}", time.time_of_day,
                            error, stability));
        CHECK(error <= Tests::GetTolerance("scgi_vs_path_tracer"));
        CHECK(stability <= Tests::GetTolerance("scgi_temporal_stability"));
    }
}

// 受け入れ条件 1〜3。4 つの時刻で、SCGI の間接拡散を正解と比べ、時間方向のゆらぎを測る。
// SCGI はインラインのレイクエリで描くので、RT のテストである。DXR Tier 1.1 が無いと Runtime.exe は SCGI を
// 何も言わずに外し、間接光が 0 のまま正解と比べることになる。先に確かめ、回せなければ「RT-SKIP:」の行を出して
// 終える。スイート RequiresRaytracing には入れない（RunTests.bat が demo-gi の行を別に持つため）。
// RT の印 [rt] は名前の末尾に付ける（RunTests.bat が名前の先頭「demo scene indirect light*」で絞るため）。
TEST_CASE("demo scene indirect light follows each fixed time of day [rt]")
{
    {
        // 判定のためだけのデバイス。Runtime.exe を起こす前に放す。
        const auto device = SDEngine::RenderHardwareInterface::Device::Create({.enable_debug_layer = true});
        REQUIRE(device.has_value());
        if (SDEngine::Tests::SkipWithoutRaytracing(**device))
        {
            return;
        }
    }
    for (const DemoTime& time : TIMES)
    {
        CAPTURE(time.time_of_day);
        CheckTimeOfDay(time);
    }
}
