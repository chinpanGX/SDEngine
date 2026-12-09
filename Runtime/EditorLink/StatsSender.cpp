#include "pch.h"
#include "EditorLink/StatsSender.h"

#include <cmath>

namespace SDEngine::EditorLink
{
    namespace
    {
        // float を、有効桁 9 桁で書く。JSON に nan と inf は書けないので 0 にする。
        float Finite(float value)
        {
            return std::isfinite(value) ? value : 0.0f;
        }
    }

    std::string_view FormatStatsJson(const StatsSample& sample, std::span<char> buffer)
    {
        // キーは名前の順に詰めて書く（Envelope::ToJson と同じ形）。
        const auto result = std::format_to_n(
            buffer.data(), static_cast<std::ptrdiff_t>(buffer.size()),
            R"({{"body":{{"cpuMs":{:.9g},"debugLayerEnabled":{},"debugLayerErrorCount":{},"debugLayerWarningCount":{},"fps":{:.9g},"gpuMs":{:.9g}}},"kind":"evt","type":"Stats"}})",
            Finite(sample.cpu_ms), sample.debug_layer_enabled, sample.debug_layer_error_count,
            sample.debug_layer_warning_count, Finite(sample.fps), Finite(sample.gpu_ms));
        if (result.size > static_cast<std::ptrdiff_t>(buffer.size()))
        {
            return {};
        }
        return std::string_view(buffer.data(), static_cast<size_t>(result.size));
    }

    StatsSender::StatsSender(SendFunction send_function) : send(std::move(send_function))
    {
    }

    bool StatsSender::Update(Clock::time_point now, const StatsSample& sample)
    {
        if (this->last_sent && now - *this->last_sent < MIN_INTERVAL)
        {
            return false;
        }
        const std::string_view json = FormatStatsJson(sample, this->buffer);
        if (json.empty())
        {
            return false;
        }
        this->last_sent = now;
        this->send(json);
        return true;
    }
}
