#include "pch.h"
#include "EditorLink/EditorLifetime.h"

#include <Windows.h>

namespace SDEngine::EditorLink
{
    EditorProcessWatcher::EditorProcessWatcher(std::optional<uint32_t> pid)
    {
        if (!pid)
        {
            return;
        }
        HANDLE opened = OpenProcess(SYNCHRONIZE, FALSE, *pid);
        this->handle = opened;
        this->gone = opened == nullptr && GetLastError() == ERROR_INVALID_PARAMETER;
    }

    EditorProcessWatcher::~EditorProcessWatcher()
    {
        if (this->handle != nullptr)
        {
            CloseHandle(static_cast<HANDLE>(this->handle));
        }
    }

    bool EditorProcessWatcher::HasExited() const
    {
        return this->gone ||
               (this->handle != nullptr && WaitForSingleObject(static_cast<HANDLE>(this->handle), 0) == WAIT_OBJECT_0);
    }

    EditorLifetime::EditorLifetime(std::optional<uint32_t> editor_pid, bool exit_on_disconnect)
        : watcher(editor_pid), exit_on_disconnect(exit_on_disconnect)
    {
    }

    void EditorLifetime::NoteMessage(const Envelope& envelope)
    {
        if (envelope.type == Shutdown::TYPE_NAME)
        {
            this->shutdown_requested = true;
        }
    }

    std::optional<EditorExitReason> EditorLifetime::CheckExit(const EditorSession& session) const
    {
        if (this->shutdown_requested)
        {
            return EditorExitReason::SHUTDOWN;
        }
        if (this->watcher.HasExited())
        {
            return EditorExitReason::EDITOR_PROCESS_EXITED;
        }
        if (this->exit_on_disconnect && !session.IsConnected())
        {
            return EditorExitReason::DISCONNECTED;
        }
        return std::nullopt;
    }

    bool EditorLifetime::IsShutdownRequested() const
    {
        return this->shutdown_requested;
    }

    const char* DescribeExitReason(EditorExitReason reason)
    {
        switch (reason)
        {
        case EditorExitReason::SHUTDOWN:
            return "エディタから Shutdown を受けた。終わる";
        case EditorExitReason::EDITOR_PROCESS_EXITED:
            return "エディタのプロセスが終わった。終わる";
        case EditorExitReason::DISCONNECTED:
            return "エディタとの接続が閉じた。終わる";
        }
        return "";
    }
}
