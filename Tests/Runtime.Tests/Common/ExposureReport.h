#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace SDEngine::Tests
{
    // Runtime.exe の --report-exposure が書いた JSON の中身（FR-TOD-05）。
    struct ExposureReport
    {
        // ExposureState から読み戻した EV（最後のフレームの適応のあと）。
        float ev = 0.0f;
        // 最後のフレームの Scene Color から CPU で数えたヒストグラムの度数。
        std::vector<uint32_t> histogram;
        // ヒストグラムの EV の範囲。
        float ev_min = 0.0f;
        float ev_max = 0.0f;
        // Exposure の設定（mode は ExposureMode の値）。
        int32_t mode = 0;
        float limit_min = 0.0f;
        float limit_max = 0.0f;
        float low_percent = 0.0f;
        float high_percent = 0.0f;
        float compensation = 0.0f;
    };

    // JSON を読む。ファイルが無い、JSON でない、項目が欠けているときは nullopt。
    [[nodiscard]] std::optional<ExposureReport> LoadExposureReport(const std::filesystem::path& path);
}
