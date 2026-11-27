#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/ExposureReport.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderPipeline/Exposure.h"

namespace
{
    struct MeasuredExposure
    {
        // ExposureState から読み戻した EV。
        float gpu_ev = 0.0f;
        // 最後のフレームのヒストグラムから CPU で求めた期待の EV。
        float expected_ev = 0.0f;
        // Limit Min / Max で切る前の期待の EV（記録用）。
        float unclamped_ev = 0.0f;
        // 期待の EV が Limit Min / Max に張り付いているか（D-PH-23 (3)。失敗にせず記録する）。
        bool is_at_limit_min = false;
        bool is_at_limit_max = false;
    };

    // テストシーンを Runtime.exe で frames フレーム描き、--report-exposure の JSON から EV と期待の EV を求める。
    // 経過時間は --fixed-delta で固定する（FR-PP-03 の決めたこと 9。結果が毎回同じになる）。
    MeasuredExposure MeasureExposure(const std::string& scene, uint32_t frames)
    {
        using namespace SDEngine;
        const std::filesystem::path runtime_exe = Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::filesystem::path json_path = Tests::MakeTemporaryDirectory() / (scene + ".json");
        const std::vector<std::string> arguments = {"--scene",           scene,
                                                    "--frames",          std::to_string(frames),
                                                    "--fixed-delta",     "0.0166667",
                                                    "--report-exposure", json_path.string(),
                                                    "--debug-layer",     "--gpu-validation"};
        const auto result = Tests::RunChildProcess(runtime_exe, arguments);
        INFO(result.output);
        REQUIRE(result.exit_code == 0);
        const auto report = Tests::LoadExposureReport(json_path);
        REQUIRE(report.has_value());
        // Automatic（ExposureMode の 1）で描けていること。
        REQUIRE(report->mode == 1);

        MeasuredExposure measured;
        measured.gpu_ev = report->ev;
        measured.expected_ev = RenderPipeline::ComputeTargetEv(
            report->histogram, report->ev_min, report->ev_max, report->low_percent, report->high_percent,
            report->limit_min, report->limit_max, report->compensation, report->ev);
        measured.unclamped_ev = RenderPipeline::ComputeTargetEv(
            report->histogram, report->ev_min, report->ev_max, report->low_percent, report->high_percent,
            report->ev_min, report->ev_max, report->compensation, report->ev);
        measured.is_at_limit_min = measured.expected_ev <= report->limit_min - report->compensation;
        measured.is_at_limit_max = measured.expected_ev >= report->limit_max - report->compensation;
        return measured;
    }
}

// FR-TOD-05 受け入れ条件 1〜3: 時刻を昼（0.5）と夜（0.0）に固定して auto_exposure_frames フレーム描くと、
// 読み戻した EV が CPU の期待の EV の許容に収まり、昼の EV が夜の EV より高い。許容値は FR-PP-03 と同じ項目から読む。
TEST_CASE("automatic exposure follows the day and night brightness of the time of day")
{
    using namespace SDEngine;
    const float tolerance_ev = static_cast<float>(Tests::GetTolerance("auto_exposure_convergence"));
    const uint32_t frames = static_cast<uint32_t>(Tests::GetTolerance("auto_exposure_frames"));

    const MeasuredExposure day = MeasureExposure("test_time_of_day_exposure_050", frames);
    const MeasuredExposure night = MeasureExposure("test_time_of_day_exposure_000", frames);
    LogInfo(std::format("time of day exposure day_ev={} day_expected_ev={} day_unclamped_ev={} day_at_limit_min={} "
                        "day_at_limit_max={} night_ev={} night_expected_ev={} night_unclamped_ev={} "
                        "night_at_limit_min={} night_at_limit_max={} frames={}",
                        day.gpu_ev, day.expected_ev, day.unclamped_ev, day.is_at_limit_min, day.is_at_limit_max,
                        night.gpu_ev, night.expected_ev, night.unclamped_ev, night.is_at_limit_min,
                        night.is_at_limit_max, frames));

    CHECK(std::abs(day.gpu_ev - day.expected_ev) <= tolerance_ev);
    CHECK(std::abs(night.gpu_ev - night.expected_ev) <= tolerance_ev);
    CHECK(day.gpu_ev > night.gpu_ev);
}
