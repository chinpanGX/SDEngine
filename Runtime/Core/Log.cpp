#include "pch.h"

#include "Core/Log.h"

#include <fcntl.h>
#include <io.h>

namespace SDEngine
{
    namespace
    {
        // 複数のスレッドから書いても、行が混ざらないようにする。
        std::mutex log_mutex;

        void WriteLine(FILE* stream, std::string_view prefix, std::string_view message)
        {
            const std::scoped_lock lock(log_mutex);
            _setmode(_fileno(stream), _O_BINARY);
            std::fwrite(prefix.data(), 1, prefix.size(), stream);
            std::fwrite(message.data(), 1, message.size(), stream);
            std::fputc('\n', stream);
            std::fflush(stream);

            // UTF-8 モード（D-ENG-21）なので、A 版にそのまま UTF-8 を渡せる。
            std::string line;
            line.reserve(prefix.size() + message.size() + 1);
            line.append(prefix);
            line.append(message);
            line.push_back('\n');
            OutputDebugStringA(line.c_str());
        }
    }

    void LogInfo(std::string_view message)
    {
        WriteLine(stdout, "[INFO] ", message);
    }

    void LogWarning(std::string_view message)
    {
        WriteLine(stderr, "[WARN] ", message);
    }

    void LogError(std::string_view message)
    {
        WriteLine(stderr, "[ERROR] ", message);
    }
}
