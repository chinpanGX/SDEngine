#include "pch.h"
#include "Core/AtomicFile.h"

#include <limits>

namespace SDEngine
{
    namespace
    {
        HRESULT GetLastResult()
        {
            return HRESULT_FROM_WIN32(GetLastError());
        }

        HRESULT WriteAll(HANDLE file, std::string_view bytes)
        {
            while (!bytes.empty())
            {
                const DWORD size =
                    static_cast<DWORD>(std::min<uint64_t>(bytes.size(), std::numeric_limits<DWORD>::max()));
                DWORD written = 0;
                if (!WriteFile(file, bytes.data(), size, &written, nullptr))
                {
                    return GetLastResult();
                }
                bytes.remove_prefix(written);
            }
            // 置き換えだけがディスクに残り、中身が無いファイルになるのを防ぐ。
            return FlushFileBuffers(file) ? S_OK : GetLastResult();
        }
    }

    Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes)
    {
        // 2 つ起動しても重ならないよう、名前にプロセス ID を入れる。
        std::filesystem::path temporary = path;
        temporary += std::format(L".{}.tmp", GetCurrentProcessId());
        const HANDLE file =
            CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return std::unexpected(GetLastResult());
        }
        HRESULT result = WriteAll(file, bytes);
        CloseHandle(file);
        if (SUCCEEDED(result) &&
            !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            result = GetLastResult();
        }
        if (FAILED(result))
        {
            DeleteFileW(temporary.c_str());
            return std::unexpected(result);
        }
        return {};
    }
}
