#include "Runtime/ScriptAssemblyLoader.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <system_error>

#include <Windows.h>

#include "Core/Log.h"

namespace
{
    // 写しを置く根。この下に、プロセス ID の名前のフォルダを作る。
    std::filesystem::path GetCopyRoot()
    {
        std::error_code error;
        return std::filesystem::temp_directory_path(error) / "SDEngine" / "ScriptAssemblies";
    }

    // 読んでいる DLL は消せないので、自分の写しは終わるときに消せない。代わりに、次に起動したプロセスが、
    // 終わったプロセスの写しを消す。
    void RemoveCopiesOfExitedProcesses(const std::filesystem::path& copy_root)
    {
        std::vector<std::filesystem::path> exited;
        std::error_code error;
        for (std::filesystem::directory_iterator entry(copy_root, error), end; !error && entry != end;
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

    void LogLoadFailure(const std::filesystem::path& assembly, std::string_view reason)
    {
        SDEngine::LogError(
            std::format("スクリプトの DLL を読めないので飛ばす: {}（{}）", assembly.filename().string(), reason));
    }
}

namespace SDEngine
{
    std::vector<std::string> LoadScriptAssemblies(const std::filesystem::path& project_directory,
                                                  std::string_view folder_name)
    {
        std::vector<std::filesystem::path> assemblies;
        std::error_code error;
        for (std::filesystem::directory_iterator entry(project_directory / "Library" / folder_name, error), end;
             !error && entry != end; entry.increment(error))
        {
            if (entry->is_regular_file(error) && entry->path().extension() == ".dll")
            {
                assemblies.push_back(entry->path());
            }
        }
        std::vector<std::string> loaded;
        if (assemblies.empty())
        {
            return loaded;
        }
        // フォルダを列挙する順は決まっていないので、ログと登録の順が毎回同じになるよう、名前の順にする。
        std::ranges::sort(assemblies);

        const std::filesystem::path copy_root = GetCopyRoot();
        RemoveCopiesOfExitedProcesses(copy_root);
        // 写しは、読むフォルダごとに分ける。あとの呼び出しが、前の呼び出しで読んだ DLL の写しを消さないようにするため。
        const std::filesystem::path copy_directory = copy_root / std::to_string(GetCurrentProcessId()) / folder_name;
        // 同じ ID の前のプロセスの写しが残っていると、今のプロジェクトに無い DLL が参照の解決に使われる。
        std::filesystem::remove_all(copy_directory, error);
        std::filesystem::create_directories(copy_directory, error);

        // 読む前に、すべてを写す。参照する DLL が、同じフォルダの写しで見つかるようにするため。
        std::vector<std::filesystem::path> copies;
        for (const std::filesystem::path& assembly : assemblies)
        {
            const std::filesystem::path copy = copy_directory / assembly.filename();
            if (std::filesystem::copy_file(assembly, copy, std::filesystem::copy_options::overwrite_existing, error))
            {
                copies.push_back(copy);
            }
            else
            {
                LogLoadFailure(assembly, std::format("一時フォルダに写せない: {}", error.message()));
            }
        }

        // 壊れた DLL で、OS がエラーのダイアログを出して止まらないようにする。ヘッドレスでは、閉じる人がいない。
        DWORD previous_error_mode = 0;
        SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previous_error_mode);
        for (const std::filesystem::path& copy : copies)
        {
            // 参照の順は、OS に任せる。LOAD_WITH_ALTERED_SEARCH_PATH で、参照する DLL を写しのフォルダから探し、
            // 参照される DLL を先に読んで初期化する。先に読まれた DLL は、自分の番では読み直されない。
            if (LoadLibraryExW(copy.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) != nullptr)
            {
                loaded.push_back(copy.filename().string());
            }
            else
            {
                const DWORD code = GetLastError();
                LogLoadFailure(
                    copy, std::format("エラー {}: {}", code, std::system_category().message(static_cast<int>(code))));
            }
        }
        SetThreadErrorMode(previous_error_mode, nullptr);

        if (!loaded.empty())
        {
            std::string names;
            for (const std::string& name : loaded)
            {
                names += names.empty() ? name : ", " + name;
            }
            LogInfo(std::format("スクリプトの DLL を読んだ: {}", names));
        }
        return loaded;
    }

    bool LoadAllScriptAssemblies(const std::filesystem::path& project_directory, std::string_view folder_name)
    {
        const size_t loaded_count = LoadScriptAssemblies(project_directory, folder_name).size();
        std::error_code error;
        size_t assembly_count = 0;
        for (std::filesystem::directory_iterator entry(project_directory / "Library" / folder_name, error), end;
             !error && entry != end; entry.increment(error))
        {
            assembly_count += entry->is_regular_file(error) && entry->path().extension() == ".dll" ? 1 : 0;
        }
        return loaded_count == assembly_count;
    }
}
