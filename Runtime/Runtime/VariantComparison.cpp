#include "Runtime/VariantComparison.h"

#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "Core/ImageCompare.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/Device.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ImageComparison.h"

namespace SDEngine
{
    namespace
    {
        // 1 つの設定での描画の結果。
        struct VariantRun
        {
            std::string value;
            TestSceneImage image;
            PassTimingCapture timings;
            BarrierReport barrier;
        };

        const char* BarrierModeName(RenderHardwareInterface::BarrierMode mode)
        {
            return mode == RenderHardwareInterface::BarrierMode::Enhanced ? "enhanced" : "legacy";
        }

        bool WriteTextFile(const std::filesystem::path& path, const std::string& content)
        {
            std::error_code error;
            if (path.has_parent_path())
            {
                std::filesystem::create_directories(path.parent_path(), error);
            }
            std::ofstream stream(path, std::ios::binary | std::ios::trunc);
            stream.write(content.data(), static_cast<std::streamsize>(content.size()));
            stream.flush();
            if (!stream)
            {
                LogError(std::format("ファイルを書けない: {}", path.string()));
                return false;
            }
            return true;
        }

        nlohmann::json VariantToJson(const VariantRun& run)
        {
            nlohmann::json passes = nlohmann::json::array();
            for (const RenderGraph::PassTimingAverage& pass : run.timings.result.passes)
            {
                passes.push_back(
                    {{"name", pass.name}, {"average_ms", pass.average_milliseconds}, {"culled", pass.is_culled}});
            }
            return {{"value", run.value},
                    {"barrierMode", BarrierModeName(run.barrier.mode)},
                    {"barrierCount", run.barrier.count},
                    {"frame_ms", run.timings.result.frame_milliseconds},
                    {"sample_count", run.timings.sample_count},
                    {"queueOverlapUs", run.timings.queue_overlap_us},
                    {"clockCalibration", run.timings.clock_calibrated ? "ok" : "unavailable"},
                    {"passes", std::move(passes)}};
        }
    }

    int32_t RunVariantComparison(RenderHardwareInterface::Device& device, const CommandLineOptions& options,
                                 RenderTestSceneFunction scene, const TestSceneRequest& request)
    {
        const VariantComparisonRequest& variants = *options.compare_variants;
        const bool is_barrier_mode = variants.setting == "barrier-mode";
        if (is_barrier_mode && !device.SupportsEnhancedBarriers())
        {
            // 2 つとも従来のバリアになり、比べる意味が無いので SKIP にする（合格に数えない）。
            LogWarning("この GPU は Enhanced Barriers に対応しないので、--compare-variants barrier-mode は SKIP する");
            return ExitCode::MISSING_DATA;
        }

        const bool has_timings = options.pass_timings_path.has_value();
        std::array<VariantRun, 2> runs;
        const std::array<std::string, 2> values = {variants.value_a, variants.value_b};
        for (size_t index = 0; index < runs.size(); ++index)
        {
            VariantRun& run = runs[index];
            run.value = values[index];
            CommandLineOptions applied;
            if (const auto result = ApplyVariantSetting(applied, variants.setting, run.value); !result)
            {
                LogError(std::format("--compare-variants: {}", result.error()));
                return ExitCode::BAD_ARGUMENTS;
            }
            TestSceneRequest variant_request = request;
            variant_request.barrier_mode = applied.barrier_mode;
            variant_request.async_compute = applied.async_compute;
            variant_request.surface_cache_trace = applied.surface_cache_trace;
            variant_request.render_scale = applied.render_scale;
            variant_request.barrier_report = &run.barrier;
            if (is_barrier_mode)
            {
                // 1 フレーム目には、従来のレイアウトから COMMON へ出す 1 回きりのバリアが入る。
                // バリアの本数は、それが済んだ 2 フレーム目以降の定常のフレームで数える。
                variant_request.frame_count = std::max(request.frame_count, 2u);
            }
            variant_request.pass_timings = has_timings ? &run.timings : nullptr;
            LogInfo(std::format("--compare-variants: {}={} で描く", variants.setting, run.value));
            const auto image = scene(device, variant_request);
            if (!image)
            {
                if (image.error() == TEST_SCENE_DATA_MISSING)
                {
                    LogWarning("描くのに要るデータが無いので、このテストシーンは SKIP する");
                    return ExitCode::MISSING_DATA;
                }
                return ExitCode::FAIL;
            }
            run.image = *image;
            if (const auto waited = device.WaitForIdle(); !waited)
            {
                LogError("終わりの GPU の待ちに失敗した");
                return ExitCode::FAIL;
            }
        }

        const TestSceneImage& first = runs[0].image;
        const TestSceneImage& second = runs[1].image;
        if (first.width != second.width || first.height != second.height || first.pixels.size() != second.pixels.size())
        {
            LogError("2 つの設定で描いた画像の大きさが違う");
            return ExitCode::FAIL;
        }
        const auto tolerance = LoadImageTolerance(GetTestDataDirectory().parent_path() / "tolerances.json");
        if (!tolerance)
        {
            LogError(tolerance.error());
            return ExitCode::FAIL;
        }
        const ImageCompareResult difference = CompareImages(first.pixels, second.pixels, first.width, first.height);
        // 1 つ目の設定の画像を参照にする。
        const double flip_mean = ComputeFlipMean(first.pixels, second.pixels, first.width, first.height);
        bool image_matches = difference.mean_absolute_error <= tolerance->mean_absolute_error &&
                             difference.max_error <= tolerance->max_error;
        if (options.variant_tolerance)
        {
            // 名前の行があれば、画像テストの行の代わりに、FLIP の平均で判定する。
            const auto flip_tolerance =
                LoadFlipTolerance(GetTestDataDirectory().parent_path() / "tolerances.json", *options.variant_tolerance);
            if (!flip_tolerance)
            {
                LogError(flip_tolerance.error());
                return ExitCode::BAD_ARGUMENTS;
            }
            image_matches = flip_mean <= *flip_tolerance;
            LogInfo(std::format("compare-variants: FLIP の平均 {:.6f} 許容値 {}<={:.6f}", flip_mean,
                                *options.variant_tolerance, *flip_tolerance));
        }
        const uint32_t errors = device.GetDebugErrorCount();
        const uint32_t warnings = device.GetDebugWarningCount();
        // (c) Enhanced の本数が従来以下（barrier-mode のときだけ。A、B のどちらが Enhanced でもよい）。
        bool count_is_within = true;
        if (is_barrier_mode)
        {
            const bool a_is_legacy = runs[0].barrier.mode == RenderHardwareInterface::BarrierMode::Legacy;
            const VariantRun& legacy = a_is_legacy ? runs[0] : runs[1];
            const VariantRun& enhanced = a_is_legacy ? runs[1] : runs[0];
            count_is_within = runs[0].barrier.mode != runs[1].barrier.mode && legacy.barrier.is_valid &&
                              enhanced.barrier.is_valid && enhanced.barrier.count <= legacy.barrier.count;
        }
        const bool is_pass = image_matches && errors + warnings == 0 && count_is_within;

        LogInfo(std::format("compare-variants: {}={} と {} mean_absolute_error={:.8f} ({:.4f}/255) max_error={:.8f} "
                            "({:.4f}/255) 許容値 mean<={:.4f}/255 max<={:.4f}/255 バリア {} 本と {} 本 Debug Layer: "
                            "エラー {}、警告 {} -> {}",
                            variants.setting, runs[0].value, runs[1].value, difference.mean_absolute_error,
                            difference.mean_absolute_error * 255.0, difference.max_error, difference.max_error * 255.0,
                            tolerance->mean_absolute_error * 255.0, tolerance->max_error * 255.0, runs[0].barrier.count,
                            runs[1].barrier.count, errors, warnings, is_pass ? "PASS" : "FAIL"));

        if (has_timings)
        {
            const double frame_a = runs[0].timings.result.frame_milliseconds;
            const double frame_b = runs[1].timings.result.frame_milliseconds;
            const nlohmann::json json = {
                {"result", is_pass ? "pass" : "fail"},
                {"setting", variants.setting},
                {"adapter", std::string(device.GetAdapterName())},
                {"width", first.width},
                {"height", first.height},
                {"frames", is_barrier_mode ? std::max(request.frame_count, 2u) : request.frame_count},
                {"discarded_frames", runs[0].timings.discard_frames},
                {"image",
                 {{"mean_absolute_error", difference.mean_absolute_error},
                  {"max_error", difference.max_error},
                  {"flip_mean", flip_mean},
                  {"within_tolerance", image_matches}}},
                {"barrier_count_within_legacy", count_is_within},
                {"variants", nlohmann::json::array({VariantToJson(runs[0]), VariantToJson(runs[1])})},
                // 2 つ目の設定の frame_ms を、1 つ目で割った比。
                {"frame_time_ratio", frame_a > 0.0 ? frame_b / frame_a : 0.0},
                {"debug_layer_messages", errors + warnings}};
            if (!WriteTextFile(*options.pass_timings_path, json.dump(2) + "\n"))
            {
                return ExitCode::FAIL;
            }
        }
        return is_pass ? ExitCode::PASS : ExitCode::FAIL;
    }
}
