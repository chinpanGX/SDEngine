#include "Runtime/ScriptAssemblyLoader.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>

#include <Windows.h>

#include "Core/ExitedProcessFolders.h"
#include "Core/Log.h"

namespace
{
    // 写しを置く根。この下に、プロセス ID の名前のフォルダを作る。
    std::filesystem::path GetCopyRoot()
    {
        std::error_code error;
        return std::filesystem::temp_directory_path(error) / "SDEngine" / "ScriptAssemblies";
    }

    void LogLoadFailure(const std::filesystem::path& assembly, std::string_view reason)
    {
        SDEngine::LogError(
            std::format("スクリプトの DLL を読めないので飛ばす: {}（{}）", assembly.filename().string(), reason));
    }

    // DLL が、今のエンジンの版の印を持つか。
    // 印は、エンジンの DLL が export する名前。スクリプトの DLL は、それを import する。
    // DLL を読まずに、ファイルの中身から探す。
    // エンジンのヘッダが変わる前に作った DLL は、読んだときの初期化の中で落ちる。
    // そのため、OS に読ませる前に見分ける。
    bool IsBuiltForThisEngine(const std::filesystem::path& assembly)
    {
        constexpr std::string_view STAMP_PREFIX = "SDEngineAbi_";
        constexpr size_t STAMP_DIGIT_COUNT = 16;

        std::ifstream file(assembly, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const HMODULE engine = GetModuleHandleW(L"SDEngine.dll");
        for (size_t at = bytes.find(STAMP_PREFIX); at != std::string::npos; at = bytes.find(STAMP_PREFIX, at + 1))
        {
            const std::string name = bytes.substr(at, STAMP_PREFIX.size() + STAMP_DIGIT_COUNT);
            if (engine != nullptr && GetProcAddress(engine, name.c_str()) != nullptr)
            {
                return true;
            }
        }
        return false;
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
            if (!entry->is_regular_file(error) || entry->path().extension() != ".dll")
            {
                continue;
            }
            if (IsBuiltForThisEngine(entry->path()))
            {
                assemblies.push_back(entry->path());
            }
            else
            {
                LogLoadFailure(entry->path(), "今のエンジンで作った DLL ではない。スクリプトを作り直してください");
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
        // 読んでいる DLL は消せないので、自分の写しは終わるときに消せない。代わりに、次に起動したプロセスが、
        // 終わったプロセスの写しを消す。
        RemoveFoldersOfExitedProcesses(copy_root);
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
