#include "pch.h"

#include "Core/Log.h"

#include <chrono>
#include <fcntl.h>
#include <io.h>

namespace SDEngine
{
    namespace
    {
        // 複数のスレッドから書いても、行が混ざらないようにする。
        std::mutex log_mutex;

        // 受け手の一覧。受け手を呼んでいるあいだも持つので、RemoveLogSink は呼び出しの終わりを待てる。
        std::mutex sink_mutex;
        std::vector<std::pair<LogSinkHandle, LogSink>> sinks;
        LogSinkHandle next_sink_handle = 1;

        // 受け手の中で書いたログかどうか（受け手に渡さず、ロックの二重取りと再帰を避ける）。
        thread_local bool in_sink = false;

        void WriteLine(FILE* stream, std::string_view prefix, std::string_view category, std::string_view message)
        {
            const std::scoped_lock lock(log_mutex);
            // 既定のカテゴリは、これまでと同じ行の形にする。
            const std::string category_text = category == "General" ? std::string() : std::format("[{}] ", category);
            _setmode(_fileno(stream), _O_BINARY);
            std::fwrite(prefix.data(), 1, prefix.size(), stream);
            std::fwrite(category_text.data(), 1, category_text.size(), stream);
            std::fwrite(message.data(), 1, message.size(), stream);
            std::fputc('\n', stream);
            std::fflush(stream);

            // UTF-8 モード（D-ENG-21）なので、A 版にそのまま UTF-8 を渡せる。
            std::string line;
            line.reserve(prefix.size() + category_text.size() + message.size() + 1);
            line.append(prefix);
            line.append(category_text);
            line.append(message);
            line.push_back('\n');
            OutputDebugStringA(line.c_str());
        }

        void Write(LogLevel level, std::string_view category, std::string_view message)
        {
            LogEntry entry;
            entry.level = level;
            entry.category = std::string(category);
            entry.message = std::string(message);
            WriteLog(std::move(entry));
        }
    }

    void WriteLog(LogEntry entry)
    {
        if (entry.time == 0)
        {
            entry.time = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
        }
        switch (entry.level)
        {
        case LogLevel::Info:
            WriteLine(stdout, "[INFO] ", entry.category, entry.message);
            break;
        case LogLevel::Warning:
            WriteLine(stderr, "[WARN] ", entry.category, entry.message);
            break;
        case LogLevel::Error:
            WriteLine(stderr, "[ERROR] ", entry.category, entry.message);
            break;
        }
        if (in_sink)
        {
            return;
        }
        const std::scoped_lock lock(sink_mutex);
        in_sink = true;
        for (const auto& [handle, sink] : sinks)
        {
            sink(entry);
        }
        in_sink = false;
    }

    LogSinkHandle AddLogSink(LogSink sink)
    {
        const std::scoped_lock lock(sink_mutex);
        const LogSinkHandle handle = next_sink_handle++;
        sinks.emplace_back(handle, std::move(sink));
        return handle;
    }

    void RemoveLogSink(LogSinkHandle handle)
    {
        const std::scoped_lock lock(sink_mutex);
        std::erase_if(sinks, [handle](const auto& item) { return item.first == handle; });
    }

    void LogInfo(std::string_view message)
    {
        Write(LogLevel::Info, "General", message);
    }

    void LogInfo(std::string_view category, std::string_view message)
    {
        Write(LogLevel::Info, category, message);
    }

    void LogWarning(std::string_view message)
    {
        Write(LogLevel::Warning, "General", message);
    }

    void LogWarning(std::string_view category, std::string_view message)
    {
        Write(LogLevel::Warning, category, message);
    }

    void LogError(std::string_view message)
    {
        Write(LogLevel::Error, "General", message);
    }

    void LogError(std::string_view category, std::string_view message)
    {
        Write(LogLevel::Error, category, message);
    }
}
