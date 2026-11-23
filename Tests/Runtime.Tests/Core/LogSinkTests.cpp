#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Log.h"
#include "Core/Thread.h"

TEST_CASE("a registered sink receives entries written from another thread")
{
    std::vector<SDEngine::LogEntry> received;
    std::mutex mutex;
    const auto handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry& entry) {
        const std::scoped_lock lock(mutex);
        received.push_back(entry);
    });
    {
        auto thread = SDEngine::StartThread("LogTest", [](std::stop_token) { SDEngine::LogWarning("from worker"); });
    }
    SDEngine::RemoveLogSink(handle);
    REQUIRE(received.size() == 1);
    CHECK(received[0].level == SDEngine::LogLevel::Warning);
    CHECK(received[0].message == "from worker");
    // カテゴリを渡さないときの既定。
    CHECK(received[0].category == "General");
    CHECK(received[0].time > 0);
}

TEST_CASE("log functions with a category pass the category to the sink")
{
    std::vector<SDEngine::LogEntry> received;
    const auto handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry& entry) { received.push_back(entry); });
    SDEngine::LogInfo("Core", "info");
    SDEngine::LogWarning("Asset", "warning");
    SDEngine::LogError("Shader", "error");
    SDEngine::RemoveLogSink(handle);
    REQUIRE(received.size() == 3);
    CHECK(received[0].category == "Core");
    CHECK(received[0].level == SDEngine::LogLevel::Info);
    CHECK(received[1].category == "Asset");
    CHECK(received[1].level == SDEngine::LogLevel::Warning);
    CHECK(received[2].category == "Shader");
    CHECK(received[2].level == SDEngine::LogLevel::Error);
}

TEST_CASE("a sink that writes a log does not deadlock and is not called again for its own log")
{
    int calls = 0;
    const auto handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry& entry) {
        ++calls;
        if (entry.message == "outer")
        {
            SDEngine::LogInfo("inner");
        }
    });
    SDEngine::LogInfo("outer");
    SDEngine::RemoveLogSink(handle);
    CHECK(calls == 1);
}

TEST_CASE("a removed sink is not called")
{
    int calls = 0;
    const auto handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry&) { ++calls; });
    SDEngine::RemoveLogSink(handle);
    SDEngine::LogInfo("after remove");
    CHECK(calls == 0);
}
