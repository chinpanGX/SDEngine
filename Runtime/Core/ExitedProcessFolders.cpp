#include "pch.h"
#include "Core/ExitedProcessFolders.h"

#include <charconv>
#include <string>
#include <system_error>
#include <vector>

namespace SDEngine
{
    void RemoveFoldersOfExitedProcesses(const std::filesystem::path& root)
    {
        std::vector<std::filesystem::path> exited;
        std::error_code error;
        for (std::filesystem::directory_iterator entry(root, error), end; !error && entry != end;
             entry.increment(error))
        {
            const std::string name = entry->path().filename().string();
            uint32_t process_id = 0;
            const auto [parsed_end, parse_error] = std::from_chars(name.data(), name.data() + name.size(), process_id);
            if (parse_error != std::errc{} || parsed_end != name.data() + name.size())
            {
                continue;
            }
            if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id))
            {
                CloseHandle(process);
                continue;
            }
            // 開けない理由が「その ID のプロセスが無い」のときだけ消す。権限が無くて開けないプロセスは、動いている。
            if (GetLastError() == ERROR_INVALID_PARAMETER)
            {
                exited.push_back(entry->path());
            }
        }
        for (const std::filesystem::path& directory : exited)
        {
            std::filesystem::remove_all(directory, error);
        }
    }
}
