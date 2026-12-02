#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

#include "RenderGraph/PassTimingAverager.h"
#include "Runtime/TestScenes.h"

namespace SDEngine::App
{
    // 通し再生の、隣り合うフレームの平均輝度の差の許容値を tolerances.json から読む。
    // 読めないときは理由を返す（判定を黙って既定値で通さない）。
    std::expected<float, std::string> ReadDemoFlickerTolerance();

    // --pass-timings の JSON を書く。判定の種類を返す。書けないときは nullopt。
    std::optional<RenderGraph::JudgeKind> WritePassTimings(const std::filesystem::path& path,
                                                           const PassTimingCapture& capture,
                                                           const std::string& adapter_name,
                                                           const TestSceneRequest& request,
                                                           uint32_t debug_layer_messages);

    // --report-exposure: 最後のフレームの自動露出の報告を JSON に書く。書けないときは理由を出して false。
    bool WriteExposureReport(const std::filesystem::path& path, const ExposureReport& report);

    // --capture: PNG を書き、線形の色があれば .pfm と、フレームごとの <名前>_fNN.pfm も書く。
    // 書けないときは理由を出して false。
    bool WriteCapture(const std::filesystem::path& path, const TestSceneImage& image);
} // namespace SDEngine::App
