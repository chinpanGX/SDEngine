#include "pch.h"
#include "Core/AtomicFile.h"

#include <array>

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

        // 2 つ起動しても重ならないよう、名前にプロセス ID を入れる。
        std::filesystem::path MakeTemporaryPath(const std::filesystem::path& path)
        {
            std::filesystem::path temporary = path;
            temporary += std::format(L".{}.tmp", GetCurrentProcessId());
            return temporary;
        }

        HRESULT WriteTemporary(const std::filesystem::path& temporary, std::string_view bytes)
        {
            const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                            FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                return GetLastResult();
            }
            const HRESULT result = WriteAll(file, bytes);
            CloseHandle(file);
            if (FAILED(result))
            {
                DeleteFileW(temporary.c_str());
            }
            return result;
        }

        HRESULT MoveOver(const std::filesystem::path& from, const std::filesystem::path& to)
        {
            return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                       ? S_OK
                       : GetLastResult();
        }

        HRESULT ReadAll(HANDLE file, uint64_t max_size, std::string& text)
        {
            LARGE_INTEGER file_size{};
            if (!GetFileSizeEx(file, &file_size))
            {
                return GetLastResult();
            }
            if (static_cast<uint64_t>(file_size.QuadPart) > max_size)
            {
                return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
            }
            std::array<char, 4096> buffer;
            DWORD size = 0;
            do
            {
                if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &size, nullptr))
                {
                    return GetLastResult();
                }
                text.append(buffer.data(), size);
            } while (size > 0);
            return S_OK;
        }
    }

    Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes)
    {
        const std::filesystem::path temporary = MakeTemporaryPath(path);
        if (const HRESULT result = WriteTemporary(temporary, bytes); FAILED(result))
        {
            return std::unexpected(result);
        }
        if (const HRESULT result = MoveOver(temporary, path); FAILED(result))
        {
            DeleteFileW(temporary.c_str());
            return std::unexpected(result);
        }
        return {};
    }

    Result<void> WriteFileAtomically(const std::filesystem::path& path, std::string_view bytes,
                                     const std::filesystem::path& backup_path)
    {
        const std::filesystem::path temporary = MakeTemporaryPath(path);
        if (const HRESULT result = WriteTemporary(temporary, bytes); FAILED(result))
        {
            return std::unexpected(result);
        }
        HRESULT result = MoveOver(path, backup_path);
        const bool is_moved = SUCCEEDED(result);
        if (is_moved || result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
        {
            result = MoveOver(temporary, path);
            if (FAILED(result) && is_moved)
            {
                // 戻せなくても、前の中身は backup_path に残る。返すのは、初めの失敗の理由。
                static_cast<void>(MoveOver(backup_path, path));
            }
        }
        if (FAILED(result))
        {
            DeleteFileW(temporary.c_str());
            return std::unexpected(result);
        }
        return {};
    }

    Result<std::optional<std::string>> ReadWholeFile(const std::filesystem::path& path, uint64_t max_size)
    {
        const HANDLE file =
            CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            const DWORD error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
            {
                return std::nullopt;
            }
            return std::unexpected(HRESULT_FROM_WIN32(error));
        }
        std::string text;
        const HRESULT result = ReadAll(file, max_size, text);
        CloseHandle(file);
        if (FAILED(result))
        {
            return std::unexpected(result);
        }
        return text;
    }
}
