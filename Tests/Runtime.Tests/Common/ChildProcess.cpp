#include "Common/ChildProcess.h"

#include <array>
#include <csignal>
#include <cstdlib>
#include <format>
#include <stop_token>
#include <thread>
#include <utility>

#include <windows.h>

#include "Core/Thread.h"

namespace SDEngine::Tests
{
    namespace
    {
        constexpr const char* CHILD_ENVIRONMENT_VARIABLE = "SDENGINE_CHILD_TEST";
        constexpr uint32_t TIMEOUT_MILLISECONDS = 30'000;

        ChildProcessResult Fail(std::string message)
        {
            return {-1, std::move(message)};
        }

        // mark_as_test_case が true のときは、環境変数で子プロセスに印を付ける（PrepareChildTestCase が見る）。
        ChildProcessResult RunCommandLine(std::string command, bool mark_as_test_case, uint32_t timeout_milliseconds)
        {
            SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
            HANDLE read_pipe = nullptr;
            HANDLE write_pipe = nullptr;
            if (!CreatePipe(&read_pipe, &write_pipe, &attributes, 0))
            {
                return Fail("パイプを作れなかった");
            }
            // 読む側は子に渡さない。渡すと、子が終わってもパイプが閉じず、読み終わらない。
            SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

            STARTUPINFOA startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            startup.hStdOutput = write_pipe;
            startup.hStdError = write_pipe;

            PROCESS_INFORMATION process{};
            if (mark_as_test_case)
            {
                SetEnvironmentVariableA(CHILD_ENVIRONMENT_VARIABLE, "1");
            }
            const BOOL created = CreateProcessA(nullptr, command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                                                &startup, &process);
            if (mark_as_test_case)
            {
                SetEnvironmentVariableA(CHILD_ENVIRONMENT_VARIABLE, nullptr);
            }
            CloseHandle(write_pipe);
            if (!created)
            {
                CloseHandle(read_pipe);
                return Fail("子プロセスを起動できなかった");
            }

            // 子の出力でパイプが詰まると子が止まるので、待つあいだも別のスレッドで読み続ける。
            ChildProcessResult result;
            std::jthread reader = StartThread("ChildProcessReader", [&](std::stop_token) {
                std::array<char, 4096> buffer{};
                DWORD read = 0;
                while (ReadFile(read_pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) &&
                       read > 0)
                {
                    result.output.append(buffer.data(), read);
                }
            });

            const bool timed_out = WaitForSingleObject(process.hProcess, timeout_milliseconds) == WAIT_TIMEOUT;
            if (timed_out)
            {
                TerminateProcess(process.hProcess, 1);
                WaitForSingleObject(process.hProcess, INFINITE);
            }
            reader.join();

            DWORD exit_code = 0;
            GetExitCodeProcess(process.hProcess, &exit_code);
            result.exit_code = timed_out ? -2 : static_cast<int32_t>(exit_code);
            if (timed_out)
            {
                result.output += "\n[子プロセスが 30 秒で終わらなかったので止めた]\n";
            }

            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            CloseHandle(read_pipe);
            return result;
        }
    }

    ChildProcessResult RunTestCaseInChildProcess(std::string_view test_case_name)
    {
        std::array<char, 1024> exe_path{};
        const DWORD path_length = GetModuleFileNameA(nullptr, exe_path.data(), static_cast<DWORD>(exe_path.size()));
        // 戻り値がバッファの大きさと同じなら、パスが切り詰められている。
        if (path_length == 0 || path_length >= exe_path.size())
        {
            return Fail("テストの exe のパスを取れなかった（長すぎる）");
        }

        // cmd を通さずに起動するので、引用符や % の扱いに気を付けなくてよい。
        return RunCommandLine(
            std::format(R"("{}" --test-case="{}" --no-skip --no-breaks)", exe_path.data(), test_case_name), true,
            TIMEOUT_MILLISECONDS);
    }

    ChildProcessResult RunChildProcess(const std::filesystem::path& exe_path, std::span<const std::string> arguments)
    {
        return RunChildProcess(exe_path, arguments, TIMEOUT_MILLISECONDS);
    }

    ChildProcessResult RunChildProcess(const std::filesystem::path& exe_path, std::span<const std::string> arguments,
                                       uint32_t timeout_milliseconds)
    {
        std::string command = std::format(R"("{}")", exe_path.string());
        for (const std::string& argument : arguments)
        {
            command += std::format(R"( "{}")", argument);
        }
        return RunCommandLine(std::move(command), false, timeout_milliseconds);
    }

    bool PrepareChildTestCase()
    {
        std::array<char, 8> value{};
        if (GetEnvironmentVariableA(CHILD_ENVIRONMENT_VARIABLE, value.data(), static_cast<DWORD>(value.size())) == 0)
        {
            return false;
        }

        std::signal(SIGABRT, SIG_DFL);
        _set_abort_behavior(_WRITE_ABORT_MSG | _CALL_REPORTFAULT, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        SetErrorMode(0);
        return true;
    }
}
