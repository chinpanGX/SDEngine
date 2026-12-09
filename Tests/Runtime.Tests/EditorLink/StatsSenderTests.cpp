#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/Protocol/Messages.h"
#include "EditorLink/StatsSender.h"

namespace
{
    using SDEngine::EditorLink::StatsSample;
    using SDEngine::EditorLink::StatsSender;
}

// Stats は 10 Hz まで。
TEST_CASE("Stats is sent at most every 100 ms")
{
    std::vector<std::string> sent;
    StatsSender sender([&](std::string_view json) { sent.emplace_back(json); });

    const StatsSample sample{.fps = 60.0f, .cpu_ms = 2.5f};
    const StatsSender::Clock::time_point start{};
    for (int32_t step = 0; step < 10; ++step)
    {
        sender.Update(start + std::chrono::milliseconds(30 * step), sample);
    }
    // 0 ms、120 ms、240 ms に送る。
    CHECK(sent.size() == 3);
}

TEST_CASE("the first Update sends, and a send right at the interval is allowed")
{
    int32_t count = 0;
    StatsSender sender([&](std::string_view) { ++count; });
    const StatsSender::Clock::time_point start{};
    CHECK(sender.Update(start, StatsSample{}));
    CHECK_FALSE(sender.Update(start + std::chrono::milliseconds(99), StatsSample{}));
    CHECK(sender.Update(start + StatsSender::MIN_INTERVAL, StatsSample{}));
    CHECK(count == 2);
}

TEST_CASE("the Stats text written into a fixed buffer has the same content as the registered Stats message")
{
    const StatsSample sample{.fps = 59.5f,
                             .cpu_ms = 1.25f,
                             .gpu_ms = -1.0f,
                             .debug_layer_enabled = true,
                             .debug_layer_error_count = 3,
                             .debug_layer_warning_count = 4};
    std::array<char, 256> buffer{};
    const std::string_view text = SDEngine::EditorLink::FormatStatsJson(sample, buffer);
    REQUIRE_FALSE(text.empty());

    SDEngine::EditorLink::Stats message;
    message.fps = sample.fps;
    message.cpu_ms = sample.cpu_ms;
    message.gpu_ms = sample.gpu_ms;
    message.debug_layer_enabled = sample.debug_layer_enabled;
    message.debug_layer_error_count = sample.debug_layer_error_count;
    message.debug_layer_warning_count = sample.debug_layer_warning_count;
    const auto expected = nlohmann::json::parse(SDEngine::EditorLink::MakeEnvelope(message).ToJson());
    CHECK(nlohmann::json::parse(text) == expected);
}

TEST_CASE("Stats text replaces nan with 0 and does not fit in a tiny buffer")
{
    StatsSample sample;
    sample.fps = std::numeric_limits<float>::quiet_NaN();
    std::array<char, 256> buffer{};
    const auto parsed = nlohmann::json::parse(SDEngine::EditorLink::FormatStatsJson(sample, buffer));
    CHECK(parsed["body"]["fps"] == 0.0);

    std::array<char, 8> tiny{};
    CHECK(SDEngine::EditorLink::FormatStatsJson(sample, tiny).empty());
}
