#include "Runtime/TestScenes/TestSceneCommon.h"

#include <string>
#include <system_error>

#include <windows.h>

namespace SDEngine::TestScenes
{
    std::optional<std::filesystem::path>& DataDirectoryOverride()
    {
        static std::optional<std::filesystem::path> directory;
        return directory;
    }

    // 差し替えがあればそれを、無ければ exe の場所から上へたどって SDEngine.slnx のあるフォルダの Tests/Data
    // を返す。
    std::filesystem::path FindTestDataDirectory()
    {
        if (DataDirectoryOverride())
        {
            return *DataDirectoryOverride();
        }
        std::wstring buffer(MAX_PATH, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        buffer.resize(length);
        std::error_code error;
        for (std::filesystem::path directory = std::filesystem::path(buffer).parent_path(); !directory.empty();
             directory = directory.parent_path())
        {
            if (std::filesystem::exists(directory / "SDEngine.slnx", error))
            {
                return directory / "Tests" / "Data";
            }
            if (directory == directory.root_path())
            {
                break;
            }
        }
        return std::filesystem::path("Tests") / "Data";
    }
} // namespace SDEngine::TestScenes
