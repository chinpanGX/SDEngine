#include "Common/TestData.h"

#include <filesystem>

namespace SDEngine::Tests
{
    std::string TestDataPath(std::string_view relative)
    {
        const std::filesystem::path path = std::filesystem::path(SDENGINE_TESTS_DIR) / "Data" / relative;
        const std::u8string utf8 = path.generic_u8string();
        return std::string(utf8.begin(), utf8.end());
    }
}
