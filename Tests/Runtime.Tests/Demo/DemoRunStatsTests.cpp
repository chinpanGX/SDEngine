#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>

#include <doctest/doctest.h>

#include "Runtime/DemoRunStats.h"

namespace
{
    SDEngine::DemoRunStats MakeStats(std::initializer_list<SDEngine::DemoFrameRecord> frames)
    {
        SDEngine::DemoRunStats stats;
        uint32_t index = 0;
        for (auto frame : frames)
        {
            frame.frame = index++;
            stats.frames.push_back(frame);
        }
        return stats;
    }
}

TEST_SUITE("demo run stats")
{
    TEST_CASE("demo run passes when every frame is finite, in range, smooth and the bones move")
    {
        const auto stats =
            MakeStats({{.mean_luminance = 0.20f}, {.mean_luminance = 0.25f, .bone_change_degrees = 3.0f}});
        const auto verdict = SDEngine::JudgeDemoRun(stats, 0.1f);
        CHECK(verdict.passed);
        CHECK(verdict.max_luminance_delta == doctest::Approx(0.05f));
    }

    TEST_CASE("each of the four conditions fails the demo run on its own")
    {
        // (a) NaN がある
        CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.nan_count = 1, .mean_luminance = 0.2f},
                                                      {.mean_luminance = 0.2f, .bone_change_degrees = 1.0f}}),
                                           0.1f)
                        .passed);
        // (a) Inf がある
        CHECK_FALSE(SDEngine::JudgeDemoRun(MakeStats({{.inf_count = 1, .mean_luminance = 0.2f},
                                                      {.mean_luminance = 0.2f, .bone_change_degrees = 1.0f}}),
                                           0.1f)
                        .passed);
        // (b) 平均輝度が 0
        CHECK_FALSE(
            SDEngine::JudgeDemoRun(
                MakeStats({{.mean_luminance = 0.0f}, {.mean_luminance = 0.0f, .bone_change_degrees = 1.0f}}), 0.1f)
                .passed);
        // (b) 平均輝度が 1
        CHECK_FALSE(
            SDEngine::JudgeDemoRun(
                MakeStats({{.mean_luminance = 1.0f}, {.mean_luminance = 1.0f, .bone_change_degrees = 1.0f}}), 0.1f)
                .passed);
        // (c) 隣との差が許容値を超える
        const auto flicker = SDEngine::JudgeDemoRun(
            MakeStats({{.mean_luminance = 0.2f}, {.mean_luminance = 0.31f, .bone_change_degrees = 1.0f}}), 0.1f);
        CHECK_FALSE(flicker.passed);
        CHECK(flicker.max_luminance_delta == doctest::Approx(0.11f));
        // (d) ボーンが動かない
        CHECK_FALSE(
            SDEngine::JudgeDemoRun(MakeStats({{.mean_luminance = 0.2f}, {.mean_luminance = 0.2f}}), 0.1f).passed);
    }

    TEST_CASE("demo run with no frames fails")
    {
        CHECK_FALSE(SDEngine::JudgeDemoRun({}, 0.1f).passed);
    }

    TEST_CASE("demo run csv has a header and one line per frame")
    {
        const auto stats = MakeStats({{.time = 0.0f, .mean_luminance = 0.2f},
                                      {.time = 0.5f, .mean_luminance = 0.25f, .bone_change_degrees = 3.0f}});
        const auto path = std::filesystem::temp_directory_path() / "sdengine_demo_run_stats_test.csv";
        REQUIRE(SDEngine::WriteDemoRunCsv(stats, path));

        std::ifstream file(path);
        std::string header;
        std::getline(file, header);
        CHECK(header == "frame,time,nan_count,inf_count,mean_luminance,bone_change_degrees");
        std::string line;
        int lines = 0;
        while (std::getline(file, line))
        {
            ++lines;
        }
        CHECK(lines == 2);
        file.close();
        std::filesystem::remove(path);
    }

    TEST_CASE("rotation change degrees measures small and large angles between quaternions")
    {
        const SDEngine::Quaternion identity;
        // z 軸まわりに 90 度。
        const float half = std::sqrt(0.5f);
        CHECK(SDEngine::RotationChangeDegrees(identity, {0.0f, 0.0f, half, half}) == doctest::Approx(90.0f));
        // q と -q は同じ回転。
        CHECK(SDEngine::RotationChangeDegrees(identity, {0.0f, 0.0f, 0.0f, -1.0f}) == doctest::Approx(0.0f));
        // 0.02 度（下限の 0.01 度を超える小さな差）も 0 にならない。
        const float angle = 0.02f * 3.14159265f / 180.0f;
        const float measured =
            SDEngine::RotationChangeDegrees(identity, {std::sin(angle / 2.0f), 0.0f, 0.0f, std::cos(angle / 2.0f)});
        CHECK(measured == doctest::Approx(0.02f).epsilon(0.05));
    }

    TEST_CASE("demo run frame time starts at the start time and ends at 1 without wrapping")
    {
        // デモの通し再生と同じ値: 60 秒で 1 日、1 フレーム 0.0333333 秒、1801 フレーム。
        constexpr double FIXED_DELTA = 0.0333333;
        constexpr float DAY_LENGTH = 60.0f;
        CHECK(SDEngine::DemoRunFrameTime(0.0f, 0, FIXED_DELTA, DAY_LENGTH) == 0.0f);
        CHECK(SDEngine::DemoRunFrameTime(0.0f, 900, FIXED_DELTA, DAY_LENGTH) == doctest::Approx(0.5f).epsilon(1e-4));
        const float last = SDEngine::DemoRunFrameTime(0.0f, 1800, FIXED_DELTA, DAY_LENGTH);
        CHECK(last > 0.9999f);
        CHECK(last <= 1.0f);
        // 時刻の並びは、最後まで増え続ける（途中で 0 に戻らない）。
        float previous = -1.0f;
        for (uint32_t frame = 0; frame <= 1800; ++frame)
        {
            const float time = SDEngine::DemoRunFrameTime(0.0f, frame, FIXED_DELTA, DAY_LENGTH);
            CHECK(time > previous);
            previous = time;
        }
        // 1 日を越えたぶんは、0〜1 に戻す。
        CHECK(SDEngine::DemoRunFrameTime(0.5f, 1200, FIXED_DELTA, DAY_LENGTH) ==
              doctest::Approx(0.16667f).epsilon(1e-3));
    }
}
