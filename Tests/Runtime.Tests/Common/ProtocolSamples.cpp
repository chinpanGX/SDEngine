#include "Common/ProtocolSamples.h"

#include <algorithm>
#include <filesystem>

#include "Common/TestFiles.h"
#include "Core/Assert.h"

namespace SDEngine::Tests
{
    std::vector<ProtocolSample> LoadSharedProtocolSamples()
    {
        const std::filesystem::path directory = FindRepositoryRoot() / "Tests" / "Data" / "Protocol" / "messages";
        std::vector<ProtocolSample> samples;
        for (const auto& entry : std::filesystem::directory_iterator(directory))
        {
            if (entry.path().extension() == ".json")
            {
                samples.push_back({entry.path().stem().string(), ReadAllBytes(entry.path())});
            }
        }
        Check(!samples.empty(), "共有の見本のメッセージが 1 つも無い");
        std::ranges::sort(samples, {}, &ProtocolSample::name);
        return samples;
    }
}
