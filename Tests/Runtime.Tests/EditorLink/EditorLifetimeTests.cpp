#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

#include <doctest/doctest.h>

#include <winsock2.h>
#include <Windows.h>

#include "Common/LoopbackServer.h"
#include "EditorLink/EditorLifetime.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/FrameCodec.h"

namespace
{
    using SDEngine::EditorLink::EditorExitReason;
    using SDEngine::EditorLink::EditorLifetime;
    using SDEngine::EditorLink::EditorProcessWatcher;
    using SDEngine::EditorLink::EditorSession;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::FrameWriter;

    // すぐ終わる子プロセスを起動して、終わるのを待つ。終わったプロセスの ID を返す。
    uint32_t RunShortLivedProcess()
    {
        std::wstring command_line = L"cmd.exe /c exit 0";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION info{};
        REQUIRE(CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                               nullptr, &startup, &info));
        const uint32_t pid = info.dwProcessId;
        WaitForSingleObject(info.hProcess, 10000);
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
        return pid;
    }

    // 受信キューのメッセージを lifetime に見せる（ランタイムのフレームの先頭と同じ）。届くか切れるまで待つ。
    void PumpInto(EditorSession& session, EditorLifetime& lifetime, uint32_t count)
    {
        uint32_t seen = 0;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (seen < count && session.IsConnected() && std::chrono::steady_clock::now() < deadline)
        {
            seen += session.ProcessReceived([&](const Envelope& envelope) { lifetime.NoteMessage(envelope); });
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    void WaitUntilDisconnected(const EditorSession& session)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (session.IsConnected() && std::chrono::steady_clock::now() < deadline)
        {
            // IsConnected は受信スレッドが閉じを見つけると false になる。
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
}

TEST_CASE("EditorProcessWatcher without a pid never reports an exit")
{
    const EditorProcessWatcher watcher(std::nullopt);
    CHECK_FALSE(watcher.HasExited());
}

TEST_CASE("EditorProcessWatcher reports a running process as alive and a finished one as exited")
{
    const EditorProcessWatcher self(static_cast<uint32_t>(GetCurrentProcessId()));
    CHECK_FALSE(self.HasExited());

    const EditorProcessWatcher finished(RunShortLivedProcess());
    CHECK(finished.HasExited());
}

TEST_CASE("EditorLifetime keeps running while connected with no Shutdown")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    const EditorLifetime lifetime(std::nullopt, true);
    CHECK_FALSE(lifetime.CheckExit(**session).has_value());
    CHECK_FALSE(lifetime.IsShutdownRequested());
}

TEST_CASE("EditorLifetime ends on a Shutdown message and ignores other messages")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    EditorLifetime lifetime(std::nullopt, true);
    server.Write(FrameWriter::Encode(R"({"kind":"evt","type":"HelloAck","body":{}})"));
    PumpInto(**session, lifetime, 1);
    CHECK_FALSE(lifetime.CheckExit(**session).has_value());

    server.Write(FrameWriter::Encode(R"({"kind":"cmd","type":"Shutdown","body":{"reason":"test"}})"));
    PumpInto(**session, lifetime, 1);
    CHECK(lifetime.IsShutdownRequested());
    const auto reason = lifetime.CheckExit(**session);
    REQUIRE(reason.has_value());
    CHECK(*reason == EditorExitReason::SHUTDOWN);
}

TEST_CASE("EditorLifetime ends when the editor process has exited")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    const EditorLifetime lifetime(RunShortLivedProcess(), true);
    const auto reason = lifetime.CheckExit(**session);
    REQUIRE(reason.has_value());
    CHECK(*reason == EditorExitReason::EDITOR_PROCESS_EXITED);
}

TEST_CASE("EditorLifetime ends on disconnect unless exit on disconnect is off")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    const EditorLifetime exits(std::nullopt, true);
    const EditorLifetime stays(std::nullopt, false);
    server.ClosePeer();
    // 切断は、フレームの先頭で受信を処理すると分かる。
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((*session)->IsConnected() && std::chrono::steady_clock::now() < deadline)
    {
        (*session)->ProcessReceived([](const Envelope&) {});
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    WaitUntilDisconnected(**session);
    REQUIRE_FALSE((*session)->IsConnected());

    const auto reason = exits.CheckExit(**session);
    REQUIRE(reason.has_value());
    CHECK(*reason == EditorExitReason::DISCONNECTED);
    CHECK_FALSE(stays.CheckExit(**session).has_value());
}

TEST_CASE("EditorLifetime reports Shutdown before a process exit or a disconnect")
{
    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());

    EditorLifetime lifetime(RunShortLivedProcess(), true);
    server.Write(FrameWriter::Encode(R"({"kind":"cmd","type":"Shutdown","body":{}})"));
    PumpInto(**session, lifetime, 1);
    const auto reason = lifetime.CheckExit(**session);
    REQUIRE(reason.has_value());
    CHECK(*reason == EditorExitReason::SHUTDOWN);
}
