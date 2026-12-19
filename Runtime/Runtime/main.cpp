#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>
#include <objbase.h>

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Core/TerminateHandler.h"
#include "Runtime/App/AppCommon.h"
#include "Runtime/App/HeadlessRun.h"
#include "Runtime/App/PlayerConfig.h"
#include "Runtime/App/PrintEnvironment.h"
#include "Runtime/App/ProtocolEmitter.h"
#include "Runtime/App/RuntimeApp.h"
#include "Runtime/CommandLine.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ScriptAssemblyLoader.h"

int main(int argc, char** argv)
{
    // 捕まえていない例外の内容をログに残す。ほかの処理より先に登録する。
    SDEngine::InstallTerminateHandler();
    // メモリの確保に失敗したら、その場所でログを書いて終える。
    SDEngine::InstallOutOfMemoryHandler();

    // UTF-8 モードでも、コンソールの出力のコードページは変わらない。
    // 日本語のログが化けないよう UTF-8 にし、終わるときに元へ戻す。
    // コンソールは起動した cmd や PowerShell と共有しているため。
    const UINT original_console_code_page = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);

    // WIC を使う画像の読み書きのため、COM(MTA) を終わりまで初期化しておく。
    const HRESULT com_result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // マニフェストが付いていないと、日本語のパスが OS の既定の文字コードで壊れる。
    // 気づかずに進まないよう、ここで止める。
    SDEngine::Check(GetACP() == CP_UTF8, "UTF-8 モードで動いていない（Cpp.Utf8.manifest が埋め込まれていない）");

    // 非同期処理のスケジューラ。作ったスレッドがメインスレッドになる。
    SDEngine::TaskScheduler scheduler;

    std::vector<std::string_view> arguments;
    for (int32_t index = 1; index < argc; ++index)
    {
        arguments.emplace_back(argv[index]);
    }
    int32_t exit_code = SDEngine::ExitCode::FAIL;
    if (auto options = SDEngine::ParseCommandLine(arguments))
    {
        // 配ったゲームのフォルダ（player.json がある）では、Runtime.exe のフォルダを根にする。開発機でも、
        // リポジトリの Assets/ やシェーダを読まないようにするため。
        const auto player_directory =
            SDEngine::App::FindPlayerDirectory(*options, SDEngine::App::GetExecutableDirectory());
        if (player_directory)
        {
            if (options->project_dir)
            {
                SDEngine::LogWarning("プレイヤーでは --project-dir を使わない");
            }
            options->project_dir = *player_directory;
            if (!options->shader_dir)
            {
                options->shader_dir = *player_directory / "Shaders";
            }
        }
        // スクリプトの DLL は、読んだときにコンポーネントとシステムを登録する。どの実行の種類でも
        // システムの順番を作る前に済むよう、振り分けの前に読む。シーンを動かさない種類では読まない。
        // スクリプトの型の書き出しは、シーンを動かさないが、DLL の登録を書くので読む。
        const bool loads_scripts = !options->print_environment && options->emit_protocol_directory.empty() &&
                                   !options->dump_debug_overlay_path;
        bool all_scripts_loaded = true;
        if (const auto project_directory = loads_scripts ? SDEngine::App::FindProjectDirectory(*options) : std::nullopt)
        {
            const size_t loaded_count = SDEngine::LoadScriptAssemblies(*project_directory).size();
            std::error_code error;
            size_t assembly_count = 0;
            for (std::filesystem::directory_iterator entry(*project_directory / "Library" / "ScriptAssemblies", error),
                 end;
                 !error && entry != end; entry.increment(error))
            {
                assembly_count += entry->is_regular_file(error) && entry->path().extension() == ".dll" ? 1 : 0;
            }
            all_scripts_loaded = loaded_count == assembly_count;
        }

        // 実行の種類を振り分ける: 動作環境の表示、プロトコルの書き出し、ヘッドレス、通常の起動。
        if (options->print_environment)
        {
            exit_code = SDEngine::App::PrintEnvironment();
        }
        else if (!options->emit_protocol_directory.empty())
        {
            exit_code = SDEngine::App::EmitProtocol(options->emit_protocol_directory);
        }
        else if (options->emit_script_schema_path && !all_scripts_loaded)
        {
            // 読めた DLL の型だけを書いて成功にすると、エディタは型が抜けた理由を知らないまま使う。
            // 書かずに失敗で終えて、呼び出し側が DLL のエラーのログを見られるようにする。
            SDEngine::LogError("スクリプトの DLL を読めなかったので、スクリプトの型の schema を書かない");
        }
        else if (options->emit_script_schema_path)
        {
            exit_code = SDEngine::App::EmitScriptSchema(*options->emit_script_schema_path);
        }
        else if (options->dump_debug_overlay_path)
        {
            exit_code = SDEngine::App::DumpDebugOverlay(*options->dump_debug_overlay_path);
        }
        else if (options->visual_item)
        {
            exit_code = SDEngine::App::RunVisualJudgement(*options);
        }
        else if (options->scene)
        {
            exit_code = SDEngine::App::RunHeadless(*options);
        }
        else if (player_directory)
        {
            exit_code = SDEngine::App::RunPlayer(*options);
        }
        else
        {
            exit_code = SDEngine::App::RunApp(*options);
        }
    }
    else
    {
        SDEngine::LogError(options.error());
        exit_code = SDEngine::ExitCode::BAD_ARGUMENTS;
    }

    if (SUCCEEDED(com_result))
    {
        CoUninitialize();
    }
    SetConsoleOutputCP(original_console_code_page);
    return exit_code;
}
