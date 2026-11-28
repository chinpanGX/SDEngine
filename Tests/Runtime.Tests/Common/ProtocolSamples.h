#pragma once

#include <string>
#include <vector>

namespace SDEngine::Tests
{
    struct ProtocolSample
    {
        std::string name;
        std::string json;
    };

    // Tests/Data/Protocol/messages/*.json（C# のテストと共有）。名前の順。1 つも無ければバグとして止める。
    [[nodiscard]] std::vector<ProtocolSample> LoadSharedProtocolSamples();
}
