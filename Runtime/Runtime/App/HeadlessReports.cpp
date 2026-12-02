#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "Asset/ImageFile.h"
#include "Core/ImageCompare.h"
#include "Core/Log.h"
#include "RenderGraph/PassTimingAverager.h"
#include "Runtime/TestScenes.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/HeadlessReports.h"

namespace SDEngine::App
{
    std::expected<float, std::string> ReadDemoFlickerTolerance()
    {
        const std::filesystem::path path = SDEngine::GetTestDataDirectory().parent_path() / "tolerances.json";
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            return std::unexpected("tolerances.json を開けない: " + path.string());
        }
        const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false);
        if (json.is_discarded())
        {
            return std::unexpected("tolerances.json を JSON として読めない: " + path.string());
        }
        const auto found = json.find("demo_flicker_max_luminance_delta");
        if (found == json.end() || !found->is_object() || !found->contains("value") || !found->at("value").is_number())
        {
            return std::unexpected(std::string("tolerances.json に demo_flicker_max_luminance_delta.value が無い"));
        }
        return found->at("value").get<float>();
    }

    // パスごとの平均、合計、フレームの差、比、アダプタ名、判定を書く。
    std::optional<SDEngine::RenderGraph::JudgeKind> WritePassTimings(const std::filesystem::path& path,
                                                                     const SDEngine::PassTimingCapture& capture,
                                                                     const std::string& adapter_name,
                                                                     const SDEngine::TestSceneRequest& request,
                                                                     uint32_t debug_layer_messages)
    {
        namespace Rg = SDEngine::RenderGraph;
        if (capture.result.passes.empty())
        {
            SDEngine::LogError("このテストシーンは Render Graph のパスで描いていないので、パスの時間を測れない");
            return std::nullopt;
        }
        const Rg::JudgeResult judged = Rg::JudgePassTimings(capture.result, adapter_name);
        double total = 0.0;
        nlohmann::json passes = nlohmann::json::array();
        for (const Rg::PassTimingAverage& pass : capture.result.passes)
        {
            passes.push_back(
                {{"name", pass.name}, {"average_ms", pass.average_milliseconds}, {"culled", pass.is_culled}});
            total += pass.is_culled ? 0.0 : pass.average_milliseconds;
        }
        // Reflection Probe の撮影（面のパスと Prefilter）。判定の合計には入れない。
        nlohmann::json capture_passes = nlohmann::json::array();
        for (const Rg::PassTiming& pass : capture.capture_passes)
        {
            capture_passes.push_back({{"name", pass.name}, {"total_ms", pass.milliseconds}});
        }
        const double frame = capture.result.frame_milliseconds;
        const char* const result_name = judged.kind == Rg::JudgeKind::Pass   ? "pass"
                                        : judged.kind == Rg::JudgeKind::Skip ? "skip"
                                                                             : "fail";
        const nlohmann::json json = {{"result", result_name},
                                     {"reason", judged.reason},
                                     {"adapter", adapter_name},
                                     {"width", capture.width},
                                     {"height", capture.height},
                                     {"frames", request.frame_count},
                                     {"discarded_frames", capture.discard_frames},
                                     {"sample_count", capture.sample_count},
                                     {"passes", passes},
                                     {"capture_passes", capture_passes},
                                     {"total_ms", total},
                                     {"frame_ms", frame},
                                     {"ratio", frame > 0.0 ? total / frame : 0.0},
                                     {"debug_layer_messages", debug_layer_messages}};
        if (!WriteBinaryFile(path, json.dump(2) + "\n"))
        {
            return std::nullopt;
        }
        SDEngine::LogInfo(std::format("パスの時間（{}）: {}", result_name, judged.reason));
        return judged.kind;
    }

    bool WriteExposureReport(const std::filesystem::path& path, const SDEngine::ExposureReport& report)
    {
        if (!report.is_valid)
        {
            SDEngine::LogError("--report-exposure: このシーンから自動露出の状態を読み戻せない");
            return false;
        }
        const nlohmann::json json = {{"ev", report.ev},
                                     {"histogram", report.histogram},
                                     {"ev_min", report.histogram_ev_min},
                                     {"ev_max", report.histogram_ev_max},
                                     {"settings",
                                      {{"mode", report.mode},
                                       {"limit_min", report.limit_min},
                                       {"limit_max", report.limit_max},
                                       {"low_percent", report.low_percent},
                                       {"high_percent", report.high_percent},
                                       {"compensation", report.compensation}}}};
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << json.dump(2);
        if (!file)
        {
            SDEngine::LogError(std::format("--report-exposure の JSON を書けない: {}", path.string()));
            return false;
        }
        return true;
    }

    bool WriteCapture(const std::filesystem::path& path, const SDEngine::TestSceneImage& image)
    {
        const auto saved = SDEngine::Asset::SaveImagePng(path, image.pixels, image.width, image.height);
        if (!saved)
        {
            SDEngine::LogError(std::format("PNG を書けない: {}: {}", path.string(), DescribeHresult(saved.error())));
            return false;
        }
        SDEngine::LogInfo(std::format("キャプチャを書いた: {}", path.string()));
        // パストレーサの画像は、線形の float も同じ名前の .pfm に書く（正解の画像）。
        if (!image.linear_rgb.empty())
        {
            const std::filesystem::path pfm_path = std::filesystem::path(path).replace_extension(".pfm");
            if (!SDEngine::WritePfm(pfm_path, image.linear_rgb, image.width, image.height))
            {
                SDEngine::LogError(std::format("PFM を書けない: {}", pfm_path.string()));
                return false;
            }
            SDEngine::LogInfo(std::format("PFM を書いた: {}", pfm_path.string()));
        }
        // --indirect-diffuse-frames: フレームごとの線形の色を <名前>_fNN.pfm
        // に書く（時間方向のゆらぎ）。
        for (size_t index = 0; index < image.linear_frames.size(); ++index)
        {
            const std::filesystem::path frame_path =
                path.parent_path() / std::format("{}_f{:02}.pfm", path.stem().string(), index);
            if (!SDEngine::WritePfm(frame_path, image.linear_frames[index], image.width, image.height))
            {
                SDEngine::LogError(std::format("PFM を書けない: {}", frame_path.string()));
                return false;
            }
        }
        return true;
    }
} // namespace SDEngine::App
