#include "Common/ExposureReport.h"

#include <fstream>

#include <nlohmann/json.hpp>

namespace SDEngine::Tests
{
    std::optional<ExposureReport> LoadExposureReport(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return std::nullopt;
        }
        const nlohmann::json json = nlohmann::json::parse(file, nullptr, false);
        if (!json.is_object() || !json.contains("ev") || !json.contains("histogram") || !json.contains("ev_min") ||
            !json.contains("ev_max") || !json.contains("settings") || !json["histogram"].is_array() ||
            !json["settings"].is_object())
        {
            return std::nullopt;
        }
        const nlohmann::json& settings = json["settings"];
        for (const char* key : {"mode", "limit_min", "limit_max", "low_percent", "high_percent", "compensation"})
        {
            if (!settings.contains(key))
            {
                return std::nullopt;
            }
        }
        ExposureReport report;
        report.ev = json["ev"].get<float>();
        report.histogram = json["histogram"].get<std::vector<uint32_t>>();
        report.ev_min = json["ev_min"].get<float>();
        report.ev_max = json["ev_max"].get<float>();
        report.mode = settings["mode"].get<int32_t>();
        report.limit_min = settings["limit_min"].get<float>();
        report.limit_max = settings["limit_max"].get<float>();
        report.low_percent = settings["low_percent"].get<float>();
        report.high_percent = settings["high_percent"].get<float>();
        report.compensation = settings["compensation"].get<float>();
        return report;
    }
}
