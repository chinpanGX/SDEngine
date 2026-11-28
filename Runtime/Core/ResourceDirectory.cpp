#include "pch.h"

#include "Core/ResourceDirectory.h"

namespace SDEngine
{
    std::filesystem::path GetResourceDirectory()
    {
#ifdef SDENGINE_RESOURCE_SOURCE_DIR
        const std::filesystem::path source_directory(SDENGINE_RESOURCE_SOURCE_DIR);
        std::error_code error;
        if (std::filesystem::is_directory(source_directory, error))
        {
            return source_directory;
        }
#endif
        std::wstring path(260, L'\0');
        for (;;)
        {
            const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
            if (size == 0)
            {
                return {};
            }
            if (size < path.size())
            {
                path.resize(size);
                return std::filesystem::path(path).parent_path() / "Resources";
            }
            path.resize(path.size() * 2);
        }
    }
}
