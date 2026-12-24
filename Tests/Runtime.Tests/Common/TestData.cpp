#include "Common/TestData.h"

#include <filesystem>

#include "Common/TestFiles.h"

namespace SDEngine::Tests
{
    namespace
    {
        std::string ToUtf8String(const std::filesystem::path& path)
        {
            const std::u8string utf8 = path.generic_u8string();
            return std::string(utf8.begin(), utf8.end());
        }
    }

    std::string TestDataPath(std::string_view relative)
    {
        return ToUtf8String(std::filesystem::path(SDENGINE_TESTS_DIR) / "Data" / relative);
    }

    std::string AssetsPath(std::string_view relative)
    {
        return ToUtf8String(FindRepositoryRoot() / "Samples" / "Demo" / "Assets" / relative);
    }
}
