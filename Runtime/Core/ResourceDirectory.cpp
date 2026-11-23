#include "pch.h"

#include "Core/ResourceDirectory.h"

namespace SDEngine
{
    std::filesystem::path GetResourceDirectory()
    {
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
