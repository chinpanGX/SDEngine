#include "pch.h"

#include "Core/FileWatcher.h"

#include <format>
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/Thread.h"

namespace SDEngine
{
    std::string NormalizePathKey(std::string_view path)
    {
        std::error_code error;
        const std::filesystem::path absolute =
            std::filesystem::weakly_canonical(std::filesystem::path(std::string(path)), error);
        std::wstring key =
            ToWide((error ? std::filesystem::path(std::string(path)) : absolute).lexically_normal().generic_string());
        if (!key.empty())
        {
            CharLowerBuffW(key.data(), static_cast<DWORD>(key.size()));
        }
        return ToUtf8(key);
    }

    Result<std::unique_ptr<FileWatcher>> FileWatcher::Create(const std::filesystem::path& directory)
    {
        std::unique_ptr<FileWatcher> watcher(new FileWatcher());
        watcher->directory = std::filesystem::absolute(directory);
        // FILE_FLAG_BACKUP_SEMANTICS が無いと、フォルダを開けない。
        watcher->directory_handle = CreateFileW(
            watcher->directory.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (watcher->directory_handle == INVALID_HANDLE_VALUE)
        {
            watcher->directory_handle = nullptr;
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        watcher->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (watcher->stop_event == nullptr)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        FileWatcher* raw = watcher.get();
        watcher->thread = StartThread("FileWatcher", [raw](std::stop_token stop_token) { raw->Watch(stop_token); });
        watcher->armed.wait();
        // 最初の監視を始められなかったら、呼び出し側に失敗を返す（スレッドは、デストラクタが止めて join する）。
        if (FAILED(watcher->start_result))
        {
            return std::unexpected(watcher->start_result);
        }
        return watcher;
    }

    FileWatcher::~FileWatcher()
    {
        if (this->thread.joinable())
        {
            this->thread.request_stop();
            SetEvent(this->stop_event);
            this->thread.join();
        }
        if (this->stop_event != nullptr)
        {
            CloseHandle(this->stop_event);
        }
        if (this->directory_handle != nullptr)
        {
            CloseHandle(this->directory_handle);
        }
    }

    std::span<const std::string> FileWatcher::TakeChangedPaths()
    {
        this->taken_paths.clear();
        const std::scoped_lock lock(this->mutex);
        this->taken_paths.swap(this->pending_paths);
        return this->taken_paths;
    }

    std::span<const std::string> FileWatcher::TakeRemovedPaths()
    {
        this->taken_removed_paths.clear();
        const std::scoped_lock lock(this->mutex);
        this->taken_removed_paths.swap(this->pending_removed_paths);
        return this->taken_removed_paths;
    }

    void FileWatcher::Watch(const std::stop_token& stop_token)
    {
        HANDLE watched_directory = static_cast<HANDLE>(this->directory_handle);
        HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (io_event == nullptr)
        {
            this->start_result = HRESULT_FROM_WIN32(GetLastError());
            LogError(
                std::format("ファイル監視のイベントを作れない: 0x{:08X}", static_cast<unsigned>(this->start_result)));
            this->armed.count_down();
            return;
        }
        // DWORD 単位の境目にそろえる必要がある（ReadDirectoryChangesW の決まり）。
        alignas(DWORD) std::array<std::byte, 64 * 1024> buffer;
        const HANDLE wait_handles[] = {io_event, static_cast<HANDLE>(this->stop_event)};

        bool is_armed = false;
        while (!stop_token.stop_requested())
        {
            OVERLAPPED overlapped = {};
            overlapped.hEvent = io_event;
            ResetEvent(io_event);
            // 保存の仕方（直接書く、別名で書いて入れ替える）によって届く種類が違うので、名前、大きさ、書き込みを見る。
            if (!ReadDirectoryChangesW(watched_directory, buffer.data(), static_cast<DWORD>(buffer.size()), TRUE,
                                       FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE |
                                           FILE_NOTIFY_CHANGE_LAST_WRITE,
                                       nullptr, &overlapped, nullptr))
            {
                const HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
                LogError(std::format("ファイル監視を始められない: 0x{:08X}", static_cast<unsigned>(hr)));
                if (!is_armed)
                {
                    this->start_result = hr;
                }
                break;
            }
            // 2 回目からは、読み取りの合間の変更も OS がバッファに溜めるので、最初の 1 回だけ知らせる。
            if (!is_armed)
            {
                is_armed = true;
                this->armed.count_down();
            }
            if (WaitForMultipleObjects(2, wait_handles, FALSE, INFINITE) != WAIT_OBJECT_0)
            {
                // 取り消しが終わるまで OS がバッファに書く可能性があるので、終わりを待ってから抜ける。
                CancelIoEx(watched_directory, &overlapped);
                DWORD ignored = 0;
                GetOverlappedResult(watched_directory, &overlapped, &ignored, TRUE);
                break;
            }
            DWORD bytes = 0;
            if (!GetOverlappedResult(watched_directory, &overlapped, &bytes, FALSE))
            {
                LogError(std::format("ファイル監視の結果を読めない: 0x{:08X}", GetLastError()));
                break;
            }
            if (bytes == 0)
            {
                LogWarning("ファイルの変更が多すぎて、監視のバッファからあふれた");
                continue;
            }

            const std::scoped_lock lock(this->mutex);
            const std::byte* cursor = buffer.data();
            for (;;)
            {
                const auto* information = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(cursor);
                const bool is_gone =
                    information->Action == FILE_ACTION_REMOVED || information->Action == FILE_ACTION_RENAMED_OLD_NAME;
                if (information->Action == FILE_ACTION_ADDED || information->Action == FILE_ACTION_MODIFIED ||
                    information->Action == FILE_ACTION_RENAMED_NEW_NAME || is_gone)
                {
                    const std::wstring_view name(information->FileName, information->FileNameLength / sizeof(WCHAR));
                    std::string path = ToUtf8((this->directory / name).native());
                    std::vector<std::string>& target = is_gone ? this->pending_removed_paths : this->pending_paths;
                    if (std::ranges::find(target, path) == target.end())
                    {
                        target.push_back(std::move(path));
                    }
                }
                if (information->NextEntryOffset == 0)
                {
                    break;
                }
                cursor += information->NextEntryOffset;
            }
        }
        CloseHandle(io_event);
        // 始められずに抜けても、Create が待ち続けないようにする。
        if (!is_armed)
        {
            this->armed.count_down();
        }
    }
}
