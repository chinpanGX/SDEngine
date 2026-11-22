#include "pch.h"

#include "RenderHardwareInterface/AgilitySdk.h"

#include "Core/StringConversion.h"

#pragma comment(lib, "version.lib")

namespace SDEngine::RenderHardwareInterface
{
    Result<AgilitySdkVersion> GetLoadedAgilitySdkVersion()
    {
        // 読み込まれた Agility SDK の版を直接返す API は無いので、D3D12Core.dll のファイルの版を読む。
        HMODULE module = GetModuleHandleW(L"D3D12Core.dll");
        if (module == nullptr)
        {
            return std::unexpected(HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND));
        }

        std::wstring path(MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
            if (length == 0)
            {
                return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
            }
            if (length < path.size())
            {
                path.resize(length);
                break;
            }
            path.resize(path.size() * 2);
        }

        DWORD ignored = 0;
        const DWORD info_size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
        if (info_size == 0)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        std::vector<uint8_t> info(info_size);
        if (!GetFileVersionInfoW(path.c_str(), 0, info_size, info.data()))
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        VS_FIXEDFILEINFO* fixed = nullptr;
        UINT fixed_size = 0;
        if (!VerQueryValueW(info.data(), L"\\", reinterpret_cast<void**>(&fixed), &fixed_size) || fixed == nullptr)
        {
            return std::unexpected(E_FAIL);
        }

        AgilitySdkVersion version;
        version.major = HIWORD(fixed->dwFileVersionMS);
        version.minor = LOWORD(fixed->dwFileVersionMS);
        version.build = HIWORD(fixed->dwFileVersionLS);
        version.revision = LOWORD(fixed->dwFileVersionLS);
        version.path = ToUtf8(path);
        return version;
    }
}
