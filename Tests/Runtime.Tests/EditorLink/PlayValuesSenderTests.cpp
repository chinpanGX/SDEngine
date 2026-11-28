#include <chrono>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Guid.h"
#include "EditorLink/PlayValuesSender.h"
#include "EditorLink/Protocol/Messages.h"

namespace
{
    using SDEngine::EditorLink::PlayValuesSender;
}

TEST_CASE("PlayValues is sent at most every 100 ms")
{
    std::vector<SDEngine::EditorLink::Envelope> sent;
    PlayValuesSender sender([&](const SDEngine::EditorLink::Envelope& envelope) { sent.push_back(envelope); });
    const SDEngine::Guid entity = SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef").value();
    const PlayValuesSender::Clock::time_point start{};
    for (int32_t step = 0; step < 10; ++step)
    {
        sender.Update(start + std::chrono::milliseconds(30 * step), entity, 0.1f * static_cast<float>(step));
    }
    // 0 ms、120 ms、240 ms に送る。
    CHECK(sent.size() == 3);
    CHECK(sent[0].type == "PlayValues");
}

TEST_CASE("PlayValues is not sent when the value did not change, and Reset sends again")
{
    int32_t count = 0;
    PlayValuesSender sender([&](const SDEngine::EditorLink::Envelope&) { ++count; });
    const SDEngine::Guid entity = SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef").value();
    const PlayValuesSender::Clock::time_point start{};
    sender.Update(start, entity, 0.5f);
    sender.Update(start + std::chrono::seconds(1), entity, 0.5f);
    CHECK(count == 1);
    sender.Reset();
    sender.Update(start + std::chrono::seconds(2), entity, 0.5f);
    CHECK(count == 2);
}
